#include "engine/engine.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ai/prompt.hpp"
#include "backtest/library.hpp"
#include "bybit/rest.hpp"
#include "core/log.hpp"
#include "core/util.hpp"
#include "indicators/indicators.hpp"
#include "notify/feed.hpp"
#include "notify/notifier.hpp"
#include "trading/bybit_broker.hpp"

namespace cw {

using json = nlohmann::json;

namespace {

constexpr const char* kClaudeUrl = "https://api.anthropic.com/v1";

// ImGui colors are 0xAABBGGRR; Android wants 0xAARRGGBB.
int64_t argb(uint32_t c) {
    uint32_t a = (c >> 24) & 0xFF, b = (c >> 16) & 0xFF, g = (c >> 8) & 0xFF, r = c & 0xFF;
    return static_cast<int64_t>((a << 24) | (r << 16) | (g << 8) | b);
}

int priceDecimals(const Instrument* ins, double px) {
    if (ins) return decimalsOf(ins->tickSizeStr);
    return px <= 0 ? 2 : px < 1 ? 6 : px < 100 ? 4 : 2;
}

json tickerJson(const Ticker& t) {
    return {{"s", t.symbol},     {"last", t.last},         {"chg", t.change24hPct}, {"high", t.high24h},
            {"low", t.low24h},   {"vol", t.volume24h},     {"turnover", t.turnover24h},
            {"funding", t.fundingRate}, {"mark", t.mark}, {"oi", t.openInterest}, {"nextFunding", t.nextFundingTime}};
}

json statsJson(const bt::Stats& s) {
    return {{"trades", s.trades}, {"wins", s.wins},      {"winRate", s.winRate}, {"netPct", s.netPct},
            {"pf", s.profitFactor}, {"maxDd", s.maxDrawdownPct}, {"avgR", s.avgR}, {"t", s.tStat}};
}

std::vector<double> downsample(const std::vector<double>& v, size_t maxPoints) {
    if (v.size() <= maxPoints || maxPoints < 2) return v;
    std::vector<double> out;
    out.reserve(maxPoints);
    for (size_t i = 0; i < maxPoints; ++i) out.push_back(v[i * (v.size() - 1) / (maxPoints - 1)]);
    return out;
}

const char* modeKey(AutoMode m) {
    switch (m) {
        case AutoMode::Rules: return "rules";
        case AutoMode::RulesAiCheck: return "ai-check";
        case AutoMode::AiDecides: return "ai";
    }
    return "rules";
}

void ensureDir(const std::string& p) { ::mkdir(p.c_str(), 0700); }

}  // namespace

Engine& Engine::get() {
    static Engine* e = new Engine();  // never destroyed: the process ends with it
    return *e;
}

void Engine::init(const std::string& filesDir, const std::string& platform) {
    if (started_.exchange(true)) return;
    platform_ = platform;
    filesDir_ = filesDir;
    // The shared core keeps its files under $XDG_CONFIG_HOME/candlewick and
    // $XDG_DATA_HOME/candlewick: point both into the app's private storage.
    ensureDir(filesDir + "/config");
    ensureDir(filesDir + "/data");
    setenv("HOME", filesDir.c_str(), 1);
    setenv("XDG_CONFIG_HOME", (filesDir + "/config").c_str(), 1);
    setenv("XDG_DATA_HOME", (filesDir + "/data").c_str(), 1);
    Log::get().setFile(dataDir() + "/candlewick.log");
    feed::setStore(dataDir() + "/alerts.json");

    const bool firstRun = !readFile(configDir() + "/config.json").has_value();
    cfg_ = loadConfig();
    keys_ = loadKeys();
    // No Claude Code CLI on a phone: the AI is always an HTTP API, Claude's by default.
    if (firstRun || !cfg_.useApi) {
        cfg_.useApi = true;
        if (firstRun || keys_.aiKey.empty()) {
            cfg_.api.name = "Claude";
            cfg_.api.baseUrl = kClaudeUrl;
            cfg_.api.model = "claude-opus-5-5";
        }
    }
    cfg_.aiApiKey = keys_.aiKey;
    cfg_.telegramToken = keys_.telegramToken;
    for (auto& [e, k] : keys_.keys) rememberKeys_[e] = !keys_.fromEnvironment[e];
    savedConfig_ = serializeConfig(cfg_);

    exec_ = std::make_unique<Worker>("exec");
    md_ = std::make_unique<MarketData>();
    paper_ = std::make_shared<PaperBroker>(dataDir() + "/paper_account.json", cfg_.paperStartBalance);
    md_->setPriceListener([this](const std::string& sym, double px) {
        // Testnet prices differ from mainnet; never feed them to the paper account.
        if (cfg_.env != TradeEnv::Testnet) paper_->onPrice(sym, px);
    });
    // Open where you left off: the same account (LIVE included, since you chose
    // it; without a LIVE key there is nothing to trade with, so Paper then).
    TradeEnv startEnv = cfg_.env;
    if (startEnv == TradeEnv::Live && !keys_.keys[TradeEnv::Live].valid()) {
        startEnv = TradeEnv::Paper;
        logWarn("no LIVE API key: started on Paper");
    }
    switchEnv(startEnv);
    changeSeries(cfg_.category, cfg_.symbol, cfg_.tfIndex);
    loadAiHistory();
    // Saved work can be megabytes (a Lab run on 10,000 bars): read it on the engine's own
    // thread, as its first job, so opening the app is not held up and every command sees it.
    runOnEngine([this] { loadSavedWork(); });
    logInfo("Candlewick " + (platform_ == "server" ? std::string("server") : "for " + platform_) + " started");
    // The Odds watch ran inside the Auto Trader before the Odds trader was separate: it carries on.
    const bool legacyWatch = cfg_.autoTrade.watch.on && readFile(dataDir() + "/keep_running.json").has_value();
    resumeIfWanted();
    resumeOddsIfWanted(legacyWatch);
    resumeGainersIfWanted();
    resumeEchoIfWanted();
    th_ = std::thread([this] { loop(); });
}

void Engine::shutdown() {
    if (!started_.load() || quit_.load()) return;
    auto done = std::make_shared<std::promise<void>>();
    auto fut = done->get_future();
    runOnEngine([this, done] {
        // Trading pauses but keep_running.json stays: the next start carries on.
        if (auto_) {
            const bool wasRunning = auto_->running();
            autoLast_ = auto_->status();
            auto_->stop(false);
            auto_.reset();
            if (wasRunning && keepRunning_)
                feed::publish(1, std::string("[") + envLabel(cfg_.env) + "] " + (platform_ == "server" ? "The server" : "The app") +
                                     " is restarting: trading pauses for a moment and carries on when it is back");
        }
        if (odds_) {
            oddsLast_ = odds_->status();
            odds_->stop(false);
            odds_.reset();
        }
        if (gainers_) {
            gainersLast_ = gainers_->status();
            gainers_->stop(false);
            gainers_.reset();
        }
        if (echo_) {
            echoLast_ = echo_->status();
            echo_->stop(false);
            echo_.reset();
        }
        runner_.stop(appWord() + " stopped");
        saveConfig(cfg_);
        savedConfig_ = serializeConfig(cfg_);
        saveSessionIfChanged();
        if (aiTrade_.dirty.exchange(false)) saveAiTradeJob();
        logInfo("Candlewick " + platform_ + " stopped");
        quit_ = true;  // before the loop's next round, so nothing restarts
        done->set_value();
    });
    fut.wait_for(std::chrono::seconds(60));
    quit_ = true;
    qcv_.notify_all();
    if (th_.joinable()) th_.join();
}

void Engine::runOnEngine(std::function<void()> fn) {
    {
        std::lock_guard lock(qmu_);
        queue_.push_back(std::move(fn));
    }
    qcv_.notify_one();
}

std::string Engine::call(const std::string& request) {
    if (!started_) return R"({"error":"not started"})";
    if (quit_) return R"({"error":"not running"})";
    json req;
    try {
        req = json::parse(request);
    } catch (const std::exception& e) {
        return json{{"error", std::string("bad request: ") + e.what()}}.dump();
    }
    auto prom = std::make_shared<std::promise<std::string>>();
    auto fut = prom->get_future();
    runOnEngine([this, req, prom] {
        try {
            prom->set_value(handle(req).dump(-1, ' ', false, json::error_handler_t::replace));
        } catch (const std::exception& e) {
            prom->set_value(json{{"error", e.what()}}.dump());
        }
    });
    if (fut.wait_for(std::chrono::seconds(20)) != std::future_status::ready) return R"({"error":"the engine is busy"})";
    return fut.get();
}

ChartFrame Engine::chartFrame() {
    std::lock_guard lock(chartMu_);
    return frame_;
}

void Engine::loop() {
    for (;;) {
        std::deque<std::function<void()>> jobs;
        {
            std::unique_lock lock(qmu_);
            qcv_.wait_for(lock, std::chrono::milliseconds(33), [this] { return !queue_.empty() || quit_.load(); });
            if (quit_) return;
            jobs.swap(queue_);
        }
        for (auto& j : jobs) {
            try {
                j();
            } catch (...) {
            }
        }
        if (quit_) return;  // shutdown(): nothing may start again (the Auto Trader's watchdog below)
        try {
            MainThreadQueue::get().drain();
            md_->update();
            periodic();
            runner_.tick({*md_, broker_, *exec_, cfg_});
            pollLab();
            pollAi();
            pollRiskSetup();
            if (auto r = scanner_.take()) {
                scanResult_ = std::move(*r);
                if (!scanResult_->error.empty()) notice(scanResult_->error, false);
                scanCache_ = scanJson(*scanResult_);
                writeFile(dataDir() + "/scan_last.json", scanCache_.dump(-1, ' ', false, json::error_handler_t::replace));
            }
            if (auto r = aiTester_.take()) {
                *aiTest_ = r->ok ? "OK - " + aiName(cfg_) + " answered (" + fmt(r->durationSec, 1) + " s)"
                                 : "Failed: " + r->error;
            }
            rebuildChart();
        } catch (const std::exception& e) {
            logError(std::string("engine loop: ") + e.what());
        }
    }
}

// ---------------------------------------------------------------------------
// Desktop behaviour
// ---------------------------------------------------------------------------

void Engine::notice(const std::string& text, bool ok) {
    notice_ = text;
    noticeOk_ = ok;
    ++noticeId_;
}

void Engine::switchEnv(TradeEnv env) {
    runner_.stop("trading environment changed");
    stopAuto("trading environment changed");
    stopOdds("trading environment changed");
    stopGainers("trading environment changed");
    stopEcho("trading environment changed");
    echoLast_.reset();
    cfg_.env = env;
    if (env == TradeEnv::Paper) {
        broker_ = paper_;
    } else {
        broker_ = std::make_shared<BybitBroker>(env, keys_.keys[env]);
        if (!keys_.keys[env].valid()) logWarn(std::string(envLabel(env)) + ": no API keys yet - add them in Settings");
    }
    md_->setEndpoints(bybit::endpointsFor(env));
    lastRefresh_ = 0;
    requestRefresh();
    logInfo(std::string("trading environment: ") + envLabel(env));
}

void Engine::changeSeries(Category cat, const std::string& symbol, int tf) {
    if (runner_.running() && (symbol != runner_.symbol() || tf != runner_.tfIndex())) {
        notice("Stop the running strategy before switching symbol or timeframe.", false);
        return;
    }
    cfg_.category = cat;
    cfg_.symbol = symbol;
    cfg_.tfIndex = std::clamp(tf, 0, static_cast<int>(kTimeframes.size()) - 1);
    md_->setSeries(cat, symbol, cfg_.tfIndex);
    if (tradeChart_.on && symbol != tradeChart_.symbol) tradeChart_.on = false;  // another market: the trade's strategy goes
}

// ---------------------------------------------------------------------------
// A trade's chart
// ---------------------------------------------------------------------------

json Engine::openTradeChart(const std::string& symbolIn) {
    const std::string symbol = toUpper(trim(symbolIn));
    if (symbol.empty()) return {{"error", "no symbol"}};
    if (runner_.running() && symbol != runner_.symbol())
        return {{"error", "Stop the running strategy before switching symbol or timeframe."}};
    TradeChart tc;
    tc.symbol = symbol;
    tc.tfIndex = cfg_.tfIndex;
    auto& ch = cfg_.chart;
    // Which trader holds it: the Odds trader, then the Auto Trader (its open trade first).
    auto findSlot = [&](const std::optional<AutoStatus>& st) -> const AutoSlot* {
        if (!st) return nullptr;
        const AutoSlot* any = nullptr;
        for (const auto& s : st->slots) {
            if (s.symbol != symbol) continue;
            if (s.open.active) return &s;
            if (!any) any = &s;
        }
        return any;
    };
    // The Gainers trader's open trade: its 1h candles with the Gainer odds under them.
    std::optional<AutoStatus> gainersSt = gainers_ ? std::optional<AutoStatus>(gainers_->status()) : gainersLast_;
    const AutoSlot* gainersSlot = findSlot(gainersSt);
    if (gainersSlot && !gainersSlot->open.active) gainersSlot = nullptr;
    std::optional<AutoStatus> oddsSt = odds_ ? std::optional<AutoStatus>(odds_->status()) : oddsLast_;
    std::optional<AutoStatus> autoSt = auto_ ? std::optional<AutoStatus>(auto_->status()) : autoLast_;
    const AutoSlot* oddsSlot = findSlot(oddsSt);
    const AutoSlot* autoSlot = findSlot(autoSt);
    // A trade open in one wins over a market only watched in the other.
    if (oddsSlot && autoSlot && autoSlot->open.active && !oddsSlot->open.active) oddsSlot = nullptr;
    std::optional<EchoStatus> echoSt = echo_ ? std::optional<EchoStatus>(echo_->status()) : echoLast_;
    const bool echoHolds = echoSt && std::any_of(echoSt->holdings.begin(), echoSt->holdings.end(),
                                                 [&](const EchoHolding& h) { return h.symbol == symbol && h.qty != 0; });
    if (echoHolds) {
        // The Echo trader's position: its daily candles (it trades daily closes).
        tc.role = "Echo trader";
        tc.name = "echobot trend book";
        tc.tfIndex = 10;
        for (const auto& h : echoSt->holdings) {
            if (h.symbol != symbol || h.qty == 0) continue;
            const double mark = h.mark > 0 ? h.mark : h.entry;
            tc.summary = std::string(h.qty > 0 ? "Long" : "Short") + " " + fmt(std::fabs(h.qty * mark), 2) + " USDT of its " +
                         fmt(echoSt->value, 2) + " (target " + fmt(std::fabs(h.target * echoSt->value), 2) +
                         "); it rebalances on each daily close, at 00:05 UTC.";
        }
        static const ChartType candleStyles[] = {ChartType::Candles, ChartType::HollowCandles, ChartType::Bars,
                                                 ChartType::Line, ChartType::StepLine, ChartType::Area, ChartType::Baseline};
        if (std::find(std::begin(candleStyles), std::end(candleStyles), ch.type) == std::end(candleStyles)) ch.type = ChartType::Candles;
    } else if (gainersSlot) {
        tc.role = "Gainers trader";
        tc.name = "Gainers radar";
        tc.tfIndex = 5;
        ch.type = ChartType::Candles;
        if (std::none_of(ch.indicators.begin(), ch.indicators.end(), [](const ind::Instance& i) { return i.id == "gainers"; }))
            if (const ind::IndicatorDef* d = ind::find("gainers")) ch.indicators.push_back(ind::makeInstance(*d, ch.nextUid++, ind::rgba(70, 200, 120)));
    } else if (oddsSlot) {
        tc.role = "Odds trader";
        tc.name = "Odds calls";
        tc.tfIndex = oddsSlot->tfIndex;
        ch.type = ChartType::Odds;
    } else if (autoSlot) {
        const AutoSlot& s = *autoSlot;
        tc.role = s.pinned ? "Your strategy" : "Auto Trader";
        tc.name = s.spec.name;
        tc.tfIndex = s.tfIndex;
        tc.verdict = s.verdict;
        tc.spec = s.spec;
        tc.bars = s.source.plain() ? "" : s.source.shortLabel();
        // The bars it reads: a chart's own calls on that chart, otherwise its bar type with
        // the scan's fixed Renko box or volume per candle.
        const std::string chart = bt::chartSignalOf(s.spec);
        if (chart == "compass") ch.type = ChartType::Compass;
        else if (chart == "tide") ch.type = ChartType::Tide;
        else if (chart == "proof") ch.type = ChartType::Proof;
        else if (chart == "odds") ch.type = ChartType::Odds;
        else if (chart == "forecast") ch.type = ChartType::Forecast;
        else switch (s.source.kind) {
            case bt::BarSource::Kind::HeikinAshi: ch.type = ChartType::HeikinAshi; break;
            case bt::BarSource::Kind::Renko:
                ch.type = ChartType::Renko;
                if (s.source.renkoBox > 0) {
                    ch.renkoUseAtr = false;
                    ch.renkoBox = s.source.renkoBox;
                }
                break;
            case bt::BarSource::Kind::Volume:
                ch.type = ChartType::VolumeCandles;
                ch.volumeEqual = true;
                if (s.source.barVolume > 0) {
                    ch.volumeUseAverage = false;
                    ch.volumePerCandle = s.source.barVolume;
                }
                break;
            case bt::BarSource::Kind::Pulse:
                ch.type = ChartType::Pulse;
                ch.pulseSize = pulse::kDefaultSize;
                break;
            default: {
                // Candles: any candle style shows them; a special chart goes back to candles.
                static const ChartType candleStyles[] = {ChartType::Candles, ChartType::HollowCandles, ChartType::Bars,
                                                         ChartType::Line, ChartType::StepLine, ChartType::Area, ChartType::Baseline};
                if (std::find(std::begin(candleStyles), std::end(candleStyles), ch.type) == std::end(candleStyles))
                    ch.type = ChartType::Candles;
            }
        }
        ch.showBacktestTrades = true;
    } else {
        tc.role = "";  // your own trade: just its chart
    }
    changeSeries(Category::Linear, symbol, tc.tfIndex);
    tc.on = !tc.role.empty();
    tradeChart_ = std::move(tc);
    json out = {{"ok", true}, {"symbol", symbol}, {"tf", kTimeframes[static_cast<size_t>(tradeChart_.tfIndex)].label},
                {"type", static_cast<int>(ch.type)}, {"role", tradeChart_.role}, {"strategy", tradeChart_.name},
                {"bars", tradeChart_.bars}};
    return out;
}

// The trade's strategy backtested on the chart's own bars, once per closed candle.
void Engine::updateTradeChartTrades(const std::vector<Candle>& c) {
    auto& tc = tradeChart_;
    if (!tc.on || !tc.spec || md_->symbol() != tc.symbol || md_->tfIndex() != tc.tfIndex || c.size() < 60) {
        if (tc.on && tc.spec) tc.trades = json::array();
        return;
    }
    const bt::BarSource src = chartBarSource();
    std::string key = std::to_string(md_->seriesId()) + "|" + std::to_string(c.size()) + "|" + std::to_string(c.back().t) + "|" +
                      std::to_string(static_cast<int>(src.kind)) + std::to_string(src.renkoBox) + std::to_string(src.barVolume) +
                      std::to_string(src.pulseUnit);
    if (key == tc.cacheKey) return;
    tc.cacheKey = key;
    std::vector<Candle> closed(c.begin(), c.end() - 1);  // the last candle is still forming
    bt::SignalSeries sig = src.plain() ? bt::SignalSeries{} : bt::makeSignalSeries(closed, src);
    if (!src.plain() && sig.bars.size() < 30) {
        tc.trades = json::array();
        tc.summary = "too few bars loaded to show its trades";
        return;
    }
    bt::Evaluator ev = src.plain() ? bt::Evaluator(closed) : bt::Evaluator(sig.bars, closed, sig.realIndex);
    bt::Config cfg;
    bt::Result r = bt::run(*tc.spec, ev, cfg);
    tc.trades = json::array();
    int wins = 0;
    double sumR = 0;
    for (size_t i = 0; i < r.trades.size(); ++i) {
        const auto& t = r.trades[i];
        wins += t.pnl > 0 ? 1 : 0;
        sumR += t.r;
        tc.trades.push_back({{"et", t.entryTime}, {"ep", t.entry}, {"xt", t.exitTime}, {"xp", t.exit}, {"sl", t.initialStop},
                             {"tp", t.target}, {"long", t.isLong}, {"win", t.pnl > 0},
                             {"label", "#" + std::to_string(i + 1) + " " + (t.isLong ? "L " : "S ") + fmt(t.r, 1) + "R"}});
    }
    tc.summary = r.trades.empty() ? "no trades on the loaded bars"
                                  : std::to_string(r.trades.size()) + " trades on the loaded bars, " +
                                        fmt(100.0 * wins / static_cast<double>(r.trades.size()), 0) + "% won, " +
                                        (sumR >= 0 ? "+" : "") + fmt(sumR, 1) + "R";
}

void Engine::requestRefresh() {
    lastRefresh_ = monoSeconds();
    if (broker_->env() == TradeEnv::Paper) return;
    if (refreshing_->exchange(true)) return;
    auto b = broker_;
    auto flag = refreshing_;
    exec_->post([b, flag] {
        b->refresh();
        flag->store(false);
    });
}

void Engine::periodic() {
    double now = monoSeconds();
    // The Strategy Lab was running when the app closed: run it again once the chart has its bars.
    if (!labRestart_.is_null()) {
        if (now - labRestartSince_ > 120) {
            labRestart_ = nullptr;
        } else if (!md_->loading() && md_->candles().size() > 50 && chartBarSource().complete() && !lab_.busy()) {
            json r = startLab(labRestart_);
            if (r.value("ok", false)) notice("The Strategy Lab run that was going when " + appWord() + " closed started again");
            labRestart_ = nullptr;
        }
    }
    // The user never stopped trading, but the Auto Trader stopped (an error): start it again.
    if (keepRunning_ && !quit_ && (!auto_ || !auto_->running()) && now - lastAutoRestart_ > 60.0) {
        lastAutoRestart_ = now;
        logWarn("the Auto Trader had stopped; restarting it (trading stays on until you stop it)");
        startAuto(autoScanPairs_);
    }
    if (odds_ && !odds_->running() && odds_->finished()) {
        // It stopped taking trades and its last one closed: done.
        oddsLast_ = odds_->status();
        odds_.reset();
        forgetOddsKeepRunning();
        notice("The Odds trader stopped: no trades left open");
    }
    if (oddsKeepRunning_ && !quit_ && (!odds_ || !odds_->running()) && now - lastOddsRestart_ > 60.0) {
        lastOddsRestart_ = now;
        logWarn("the Odds trader had stopped; restarting it (it stays on until you stop it)");
        startOdds();
    }
    if (gainers_ && !gainers_->running() && gainers_->finished()) {
        gainersLast_ = gainers_->status();
        gainers_.reset();
        forgetGainersKeepRunning();
        notice("The Gainers trader stopped: no trades left open");
    }
    if (gainersKeepRunning_ && !quit_ && (!gainers_ || !gainers_->running()) && now - lastGainersRestart_ > 60.0) {
        lastGainersRestart_ = now;
        logWarn("the Gainers trader had stopped; restarting it (it stays on until you stop it)");
        startGainers();
    }
    if (echo_ && !echo_->running() && echo_->finished()) {
        // It closed its positions as asked and stopped.
        echoLast_ = echo_->status();
        echo_.reset();
        forgetEchoKeepRunning();
        claimSaved(TraderRole::Auto);
        notice("The Echo trader closed its positions and stopped");
    }
    if (echoKeepRunning_ && !quit_ && (!echo_ || !echo_->running()) && now - lastEchoRestart_ > 60.0) {
        lastEchoRestart_ = now;
        logWarn("the Echo trader had stopped; restarting it (it stays on until you stop it)");
        startEcho();
    }
    if (broker_->env() != TradeEnv::Paper && now - lastRefresh_ > 3.0) requestRefresh();
    if (now - lastSave_ > 5.0) {
        lastSave_ = now;
        std::string s = serializeConfig(cfg_);
        if (s != savedConfig_) {
            saveConfig(cfg_);
            savedConfig_ = s;
        }
        saveSessionIfChanged();
    }
    if (aiTrade_.dirty.exchange(false)) saveAiTradeJob();
}

void Engine::stopAuto(const std::string& reason) {
    if (!auto_) return;
    if (auto_->running() && !reason.empty()) logInfo("Auto Trader stopped: " + reason);
    autoLast_ = auto_->status();
    auto_->stop();
    auto_.reset();
}

namespace {
std::string keepRunningPath() { return dataDir() + "/keep_running.json"; }
std::string oddsKeepRunningPath() { return dataDir() + "/odds_keep_running.json"; }
std::string gainersKeepRunningPath() { return dataDir() + "/gainers_keep_running.json"; }
std::string echoKeepRunningPath() { return dataDir() + "/echo_keep_running.json"; }
}  // namespace

void Engine::claimSaved(TraderRole except) {
    if (except != TraderRole::Auto && (!auto_ || !auto_->running()))
        claims_->set(TraderRole::Auto, AutoTrader::savedOpenSymbols(cfg_.env, TraderRole::Auto));
    if (except != TraderRole::Odds && (!odds_ || !odds_->running()))
        claims_->set(TraderRole::Odds, AutoTrader::savedOpenSymbols(cfg_.env, TraderRole::Odds));
    if (except != TraderRole::Gainers && (!gainers_ || !gainers_->running()))
        claims_->set(TraderRole::Gainers, AutoTrader::savedOpenSymbols(cfg_.env, TraderRole::Gainers));
    if (except != TraderRole::Echo && (!echo_ || !echo_->running()))
        claims_->set(TraderRole::Echo, EchoTrader::savedOpenSymbols(cfg_.env));
}

void Engine::stopEcho(const std::string& reason) {
    if (!echo_) return;
    if (echo_->running() && !reason.empty()) logInfo("Echo trader stopped: " + reason);
    echoLast_ = echo_->status();
    echo_->stop();
    echo_.reset();
}

void Engine::startEcho() {
    stopEcho("");
    claimSaved(TraderRole::Echo);
    echo_ = std::make_unique<EchoTrader>(broker_, bybit::endpointsFor(cfg_.env).marketRest, cfg_, claims_);
    echo_->start();
    echoLast_.reset();
    // Survives the app being closed, killed or the phone restarting, until you stop it.
    writeFile(echoKeepRunningPath(), json{{"env", static_cast<int>(cfg_.env)}, {"since", nowSeconds()}}.dump());
    echoKeepRunning_ = true;
    logInfo(std::string("Echo trader started on ") + envLabel(cfg_.env));
}

void Engine::forgetEchoKeepRunning() {
    std::remove(echoKeepRunningPath().c_str());
    echoKeepRunning_ = false;
}

void Engine::resumeEchoIfWanted() {
    auto text = readFile(echoKeepRunningPath());
    if (!text) return;
    TradeEnv env = cfg_.env;
    try {
        env = static_cast<TradeEnv>(std::clamp(json::parse(*text).value("env", 0), 0, 3));
    } catch (...) {
        forgetEchoKeepRunning();
        return;
    }
    if (env != cfg_.env) {
        if (keepRunning_ || oddsKeepRunning_ || gainersKeepRunning_) {
            // The traders share the account in use: the one that came back first keeps it.
            logWarn(std::string("the Echo trader ran on ") + envLabel(env) + " and another trader on " + envLabel(cfg_.env) +
                    "; the Echo trader stays off (start it again on this account)");
            forgetEchoKeepRunning();
            return;
        }
        switchEnv(env);
    }
    startEcho();
    logWarn(std::string("the Echo trader resumed after ") + appWord() + " restarted (" + envLabel(env) + ")");
    feed::publish(1, std::string("[") + envLabel(env) + "] Echo trader resumed after " + appWord() + " restarted");
}

void Engine::stopGainers(const std::string& reason) {
    if (!gainers_) return;
    if (gainers_->running() && !reason.empty()) logInfo("Gainers trader stopped: " + reason);
    gainersLast_ = gainers_->status();
    gainers_->stop();
    gainers_.reset();
}

void Engine::startGainers() {
    stopGainers("");
    claimSaved(TraderRole::Gainers);
    gainers_ = std::make_unique<AutoTrader>(broker_, bybit::endpointsFor(cfg_.env).marketRest, cfg_, TraderRole::Gainers, claims_);
    gainers_->start();
    gainersLast_.reset();
    // Survives the app being closed, killed or the phone restarting, until you stop it.
    writeFile(gainersKeepRunningPath(), json{{"env", static_cast<int>(cfg_.env)}, {"since", nowSeconds()}}.dump());
    gainersKeepRunning_ = true;
    logInfo(std::string("Gainers trader started on ") + envLabel(cfg_.env));
}

void Engine::forgetGainersKeepRunning() {
    std::remove(gainersKeepRunningPath().c_str());
    gainersKeepRunning_ = false;
}

void Engine::resumeGainersIfWanted() {
    auto text = readFile(gainersKeepRunningPath());
    if (!text) return;
    TradeEnv env = cfg_.env;
    try {
        env = static_cast<TradeEnv>(std::clamp(json::parse(*text).value("env", 0), 0, 3));
    } catch (...) {
        forgetGainersKeepRunning();
        return;
    }
    if (env != cfg_.env) {
        if (keepRunning_ || oddsKeepRunning_) {
            // The traders share the account in use: the one that came back first keeps it.
            logWarn(std::string("the Gainers trader ran on ") + envLabel(env) + " and another trader on " + envLabel(cfg_.env) +
                    "; the Gainers trader stays off (start it again on this account)");
            forgetGainersKeepRunning();
            return;
        }
        switchEnv(env);
    }
    startGainers();
    logWarn(std::string("the Gainers trader resumed after ") + appWord() + " restarted (" + envLabel(env) + ")");
    feed::publish(1, std::string("[") + envLabel(env) + "] Gainers trader resumed after " + appWord() + " restarted");
}

void Engine::stopOdds(const std::string& reason) {
    if (!odds_) return;
    if (odds_->running() && !reason.empty()) logInfo("Odds trader stopped: " + reason);
    oddsLast_ = odds_->status();
    odds_->stop();
    odds_.reset();
}

void Engine::startOdds() {
    stopOdds("");
    AutoTrader::migrateWatchSlots(cfg_.env);
    // Until the other traders run, the trades in their saved states are their own.
    claimSaved(TraderRole::Odds);
    odds_ = std::make_unique<AutoTrader>(broker_, bybit::endpointsFor(cfg_.env).marketRest, cfg_, TraderRole::Odds, claims_);
    odds_->start();
    oddsLast_.reset();
    // Survives the app being closed, killed or the phone restarting, until you stop it.
    writeFile(oddsKeepRunningPath(), json{{"env", static_cast<int>(cfg_.env)}, {"since", nowSeconds()}}.dump());
    oddsKeepRunning_ = true;
    logInfo(std::string("Odds trader started on ") + envLabel(cfg_.env));
}

void Engine::forgetOddsKeepRunning() {
    std::remove(oddsKeepRunningPath().c_str());
    oddsKeepRunning_ = false;
}

void Engine::resumeOddsIfWanted(bool legacy) {
    auto text = readFile(oddsKeepRunningPath());
    TradeEnv env = cfg_.env;
    if (text) {
        try {
            env = static_cast<TradeEnv>(std::clamp(json::parse(*text).value("env", 0), 0, 3));
        } catch (...) {
            forgetOddsKeepRunning();
            return;
        }
    } else if (!legacy) {
        return;
    }
    if (env != cfg_.env) {
        if (keepRunning_) {
            // Both traders share the account in use: the Auto Trader's came first.
            logWarn(std::string("the Odds trader ran on ") + envLabel(env) + " and the Auto Trader on " + envLabel(cfg_.env) +
                    "; the Odds trader stays off (start it again on this account)");
            forgetOddsKeepRunning();
            return;
        }
        switchEnv(env);
    }
    startOdds();
    logWarn(std::string("the Odds trader resumed after ") + appWord() + " restarted (" + envLabel(env) + ")");
    feed::publish(1, std::string("[") + envLabel(env) + "] Odds trader resumed after " + appWord() + " restarted");
}

void Engine::pushLimits() {
    if (auto_ && auto_->running()) auto_->setLimits(cfg_);
}

// ---------------------------------------------------------------------------
// Risk setup
// ---------------------------------------------------------------------------

RiskInputs Engine::riskInputs() const {
    RiskInputs in;
    in.env = cfg_.env;
    Account a = broker_->account();
    if (a.valid) {
        in.equity = a.equity;
        in.available = a.available;
    }
    in.openPositions = static_cast<int>(broker_->positions().size());
    in.everyCoin = cfg_.autoTrade.rules == bt::ScanRules::EveryCoin;
    const bool autoOn = auto_ && auto_->running();
    in.autoRunning = autoOn;
    in.oddsRunning = odds_ && odds_->running();
    if (autoOn) {
        auto st = auto_->status();
        in.drawdownPct = st.drawdownPct;
        if (st.dayStartEquity > 0 && in.equity > 0) in.todayPnlPct = (in.equity / st.dayStartEquity - 1.0) * 100.0;
    }
    return in;
}

void Engine::pollRiskSetup() {
    const double now = monoSeconds();
    if (!riskTuner_.busy() && now - riskCheckAt_ < 3) return;
    riskCheckAt_ = now;
    if (!cfg_.riskSetup.on && !riskTuner_.busy()) return;
    if (!riskTuner_.tick(cfg_, riskInputs())) return;
    // The settings changed: the running traders follow at once.
    pushLimits();
    if (odds_ && odds_->running()) odds_->setWatch(cfg_.autoTrade.watch);
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    const auto& R = cfg_.riskSetup;
    logInfo(std::string("Risk setup (") + riskModeName(R.mode) + ", by " + R.lastBy + "): " + R.lastReason);
    notice(std::string("Risk set for the balance (") + riskModeName(R.mode) + "): " +
               (R.lastChanges.empty() ? "nothing needed to change" : std::to_string(R.lastChanges.size()) + " settings changed"),
           true);
}

json Engine::riskSetupJson() const {
    const auto& R = cfg_.riskSetup;
    json modes = json::array();
    for (RiskMode m : {RiskMode::Conservative, RiskMode::Balanced, RiskMode::Aggressive, RiskMode::Gambler}) {
        const auto& b = riskBounds(m);
        modes.push_back({{"key", riskModeKey(m)}, {"name", riskModeName(m)}, {"blurb", riskModeBlurb(m)},
                         {"risk", fmt(b.lo.riskPerTradePct, 2) + "-" + fmt(b.hi.riskPerTradePct, 2)},
                         {"leverage", static_cast<int>(b.hi.maxLeverage)}});
    }
    json fields = json::array();
    const RiskPlan now = currentPlan(cfg_);
    const auto& b = riskBounds(R.mode);
    for (const auto& f : riskFields())
        fields.push_back({{"key", f.key}, {"label", f.label}, {"value", fieldValue(f, now.*(f.member))},
                          {"lo", fieldValue(f, b.lo.*(f.member))}, {"hi", fieldValue(f, b.hi.*(f.member))}});
    const bool aiReady = cfg_.aiEnabled && (!cfg_.useApi || !cfg_.aiApiKey.empty());
    std::string next;
    if (R.on && R.lastAt > 0) {
        double left = std::max(0.0, R.lastAt + R.retuneHours * 3600.0 - nowSeconds());
        next = "Set again when the balance moves " + fmt(R.retuneMovePct, 0) + "% from " + fmt(R.lastEquity, 2) +
               " USDT, when you change the mode or account, or in " +
               (left >= 3600 ? fmt(left / 3600.0, 0) + " h" : fmt(std::max(1.0, left / 60.0), 0) + " min");
    }
    return {{"on", R.on}, {"mode", riskModeKey(R.mode)}, {"modeName", riskModeName(R.mode)}, {"useAi", R.useAi},
            {"aiReady", aiReady}, {"aiEnabled", cfg_.aiEnabled}, {"aiName", aiName(cfg_)}, {"busy", riskTuner_.busy()},
            {"status", riskTuner_.status()}, {"lastAt", R.lastAt}, {"lastEquity", R.lastEquity},
            {"lastEnv", R.lastEnv >= 0 && R.lastEnv <= 3 ? envLabel(static_cast<TradeEnv>(R.lastEnv)) : ""},
            {"lastBy", R.lastBy}, {"lastReason", R.lastReason}, {"lastChanges", R.lastChanges}, {"next", next},
            {"modes", modes}, {"fields", fields}};
}

json Engine::setRiskSetup(const json& j) {
    auto& R = cfg_.riskSetup;
    const bool wasOn = R.on;
    if (j.contains("mode")) {
        auto m = riskModeFrom(j.value("mode", std::string()));
        if (!m) return {{"error", "unknown risk mode"}};
        R.mode = *m;
    }
    if (j.contains("useAi") && j["useAi"].is_boolean()) R.useAi = j["useAi"].get<bool>();
    if (j.contains("on") && j["on"].is_boolean()) R.on = j["on"].get<bool>();
    if (R.on && (!wasOn || j.value("now", false) || j.contains("mode") || j.contains("useAi"))) riskTuner_.requestNow();
    if (!R.on && wasOn) logInfo("Risk setup off: the risk settings stay as they are and are yours to change");
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    riskCheckAt_ = 0;  // look at once
    return riskSetupJson();
}

void Engine::startAuto(bool scanPairs) {
    stopAuto("");
    runner_.stop("the Auto Trader took over");
    Config c = cfg_;
    c.autoTrade.scanPairs = scanPairs;
    AutoTrader::migrateWatchSlots(cfg_.env);
    // Until the other traders run, the trades in their saved states are their own.
    claimSaved(TraderRole::Auto);
    auto_ = std::make_unique<AutoTrader>(broker_, bybit::endpointsFor(cfg_.env).marketRest, c, TraderRole::Auto, claims_);
    auto_->start();
    autoLast_.reset();
    autoScanPairs_ = scanPairs;
    // Survives the app being closed, killed or the phone restarting, until the user stops it.
    writeFile(keepRunningPath(), json{{"env", static_cast<int>(cfg_.env)}, {"scanPairs", scanPairs}, {"since", nowSeconds()}}.dump());
    keepRunning_ = true;
    logInfo(std::string("Auto Trader started on ") + envLabel(cfg_.env) +
            (scanPairs ? "" : " (your strategies only, no scanning)"));
}

void Engine::forgetKeepRunning() {
    std::remove(keepRunningPath().c_str());
    keepRunning_ = false;
    resumed_ = false;
}

void Engine::resumeIfWanted() {
    auto text = readFile(keepRunningPath());
    if (!text) return;
    json j;
    try {
        j = json::parse(*text);
    } catch (...) {
        forgetKeepRunning();
        return;
    }
    TradeEnv env = static_cast<TradeEnv>(std::clamp(j.value("env", 0), 0, 3));
    bool scanPairs = j.value("scanPairs", true);
    // The user started trading on this account and never stopped it: carry on, Live included.
    if (env != cfg_.env) switchEnv(env);
    if (env != TradeEnv::Paper && !keys_.keys[env].valid())
        logWarn(std::string(envLabel(env)) + ": no API keys on " + deviceWord() + " any more; the Auto Trader cannot trade until you add them");
    startAuto(scanPairs);
    resumed_ = true;
    resumedAt_ = nowSeconds();
    logWarn("trading resumed after " + appWord() + " restarted (" + envLabel(env) + ")");
    notice(std::string("Trading resumed on ") + envLabel(env) + " after " + appWord() + " restarted");
    feed::publish(1, std::string("[") + envLabel(env) + "] Trading resumed after " + appWord() + " restarted");
}

double Engine::defaultRiskPct(const bt::Result& r) const {
    double cap = cfg_.autopilot.limits.maxRiskPerTradePct;
    double kelly = bt::kellyRiskPct(r, kellyFractionFor(cfg_.autoTrade.sizing), cap);
    return kelly > 0 ? kelly : std::min(0.5, cap);
}

json Engine::pinStrategy(AutoSlot slot) {
    const std::string sym = slot.symbol, name = slot.spec.name;
    // Adding units (the Turtles' pyramid) is in the backtest only: live trading would trade one
    // unit and not match its backtest.
    if (slot.spec.pyramid.units > 1)
        return {{"error", "\"" + name + "\" adds units, which only the backtest does: pin its one-unit version instead"}};
    // Not trading yet: trade just this strategy (no scanning) until the user says otherwise.
    if (!auto_ || !auto_->running()) startAuto(false);
    auto_->pin(std::move(slot));
    notice("\"" + name + "\" now trades " + sym + " in the background on " + envLabel(cfg_.env) + ". Stop it in the Auto tab.");
    return {{"ok", true}};
}

json Engine::aiTradePrepare(int index) {
    if (aiTrade_.busy) {
        std::lock_guard lock(aiTrade_.mu);
        if (aiTrade_.analysis == index && aiTrade_.chart.empty()) return {{"ok", true}};
        return {{"error", "Another strategy is being backtested; wait for it or cancel it first."}};
    }
    if (index < 0 || index >= static_cast<int>(analyses_.size()) || !analyses_[static_cast<size_t>(index)].strategy)
        return {{"error", "that answer has no strategy"}};
    const Analysis& a = analyses_[static_cast<size_t>(index)];
    int tf = -1;
    for (size_t i = 0; i < kTimeframes.size(); ++i)
        if (a.timeframe == kTimeframes[i].label) tf = static_cast<int>(i);
    if (tf < 0) return {{"error", "unknown timeframe " + a.timeframe}};
    if (!tradeInstrument(a.symbol))
        return {{"error", "Auto-trading works on USDT perpetuals; " + a.symbol + " on this market is not one."}};
    if (cfg_.aiApiKey.empty()) return {{"error", "Add your " + aiName(cfg_) + " API key in Settings > AI first."}};
    // The strategy in words, as the AI wrote it.
    const Strategy& s = *a.strategy;
    std::string idea = "Name: " + s.name + "\nSummary: " + s.summary + "\n";
    if (!s.marketRead.empty()) idea += "Market read: " + s.marketRead + "\n";
    idea += "Rules:\n";
    for (const auto& r : s.rules) idea += "- " + r + "\n";
    if (!s.setup.bias.empty() && s.setup.bias != "none")
        idea += "Setup now: " + s.setup.bias + ", " + s.setup.trigger + "\n";
    if (!s.indicators.empty()) {
        idea += "Indicators it uses:";
        for (const auto& d : s.indicators) {
            idea += " " + d.id + "(";
            for (size_t k = 0; k < d.params.size(); ++k) idea += (k ? "," : "") + fmt(d.params[k], 0);
            idea += ")";
        }
        idea += "\n";
    }
    if (!s.risks.empty()) {
        idea += "Risks it names:\n";
        for (const auto& r : s.risks) idea += "- " + r + "\n";
    }
    std::vector<std::string> ids;
    for (const auto& d : ind::registry()) ids.push_back(d.id);
    ClaudeRequest req = aiRequest(cfg_);
    req.systemPrompt = bt::ideaToRulesSystemPrompt();
    req.prompt = bt::ideaToRulesPrompt(idea, a.symbol, kTimeframes[static_cast<size_t>(tf)]);
    req.jsonSchema = bt::proposalSchema(ids);
    req.timeoutSec = std::max(cfg_.claude.timeoutSec, 300);
    const std::string marketRest = bybit::endpointsFor(cfg_.env).marketRest;
    const std::string name = aiName(cfg_);
    if (aiTrade_.th.joinable()) aiTrade_.th.join();
    {
        std::lock_guard lock(aiTrade_.mu);
        aiTrade_.analysis = index;
        aiTrade_.chart.clear();
        aiTrade_.bars = 3000;
        aiTrade_.symbol = a.symbol;
        aiTrade_.tfIndex = tf;
        aiTrade_.status = "asking " + name + " to turn the strategy into rules the engine can run...";
        aiTrade_.error.clear();
        aiTrade_.notes.clear();
        aiTrade_.test.reset();
        aiTrade_.started = false;
    }
    aiTrade_.cancel = false;
    aiTrade_.busy = true;
    aiTrade_.th = std::thread([this, req, marketRest, name, sym = a.symbol, tf] {
        auto finish = [this](std::string err) {
            std::lock_guard lock(aiTrade_.mu);
            aiTrade_.error = std::move(err);
            aiTrade_.status = aiTrade_.error.empty() ? "done" : "stopped";
            aiTrade_.busy = false;
            aiTrade_.dirty = true;
        };
        ClaudeResult res = runAi(req, &aiTrade_.cancel);
        if (aiTrade_.cancel) return finish("cancelled");
        if (!res.ok) return finish(name + ": " + res.error);
        std::string notes = res.structured.value("notes", std::string());
        json list = res.structured.value("strategies", json::array());
        if (!list.is_array() || list.empty()) return finish(name + " did not write the rules (no strategy in its reply)");
        std::string perr;
        auto spec = bt::parseSpec(list[0], &perr);
        if (!spec) return finish("The rules could not be read: " + perr);
        if (!perr.empty()) notes += (notes.empty() ? "" : "\n") + perr;
        spec->source = name;
        {
            std::lock_guard lock(aiTrade_.mu);
            aiTrade_.notes = notes;
        }
        bt::StrategyTest t = bt::testStrategy(marketRest, sym, kTimeframes[static_cast<size_t>(tf)], 3000, *spec, bt::Config{},
                                              &aiTrade_.cancel, [this](const std::string& st) {
                                                  std::lock_guard lock(aiTrade_.mu);
                                                  aiTrade_.status = st;
                                              });
        std::string err = t.error;
        {
            std::lock_guard lock(aiTrade_.mu);
            if (err.empty()) aiTrade_.test = std::move(t);
        }
        finish(err);
    });
    return {{"ok", true}};
}

json Engine::aiTradeJson() {
    std::lock_guard lock(aiTrade_.mu);
    json o = {{"busy", aiTrade_.busy.load()}, {"status", aiTrade_.status}, {"error", aiTrade_.error}, {"analysis", aiTrade_.analysis},
              {"symbol", aiTrade_.symbol}, {"tf", kTimeframes[static_cast<size_t>(std::clamp(aiTrade_.tfIndex, 0, 12))].label},
              {"notes", aiTrade_.notes}, {"started", aiTrade_.started}, {"env", static_cast<int>(cfg_.env)},
              {"chart", aiTrade_.chart}, {"barsWanted", aiTrade_.bars},
              {"maxRisk", cfg_.autopilot.limits.maxRiskPerTradePct}};
    if (!aiTrade_.test) return o;
    const auto& t = *aiTrade_.test;
    const auto& r = t.entry.result;
    std::vector<double> hold;
    if (!t.candles.empty() && !r.equity.empty()) {
        double start = r.equity.front(), p0 = t.candles.front().c;
        for (size_t i = 0; i < t.candles.size() && i < r.equity.size(); ++i) hold.push_back(start * t.candles[i].c / p0);
    }
    o["result"] = {{"name", t.entry.spec.name},
                   {"rules", bt::describe(t.entry.spec, false)},  // the risk is chosen in the sheet
                   {"verdict", r.verdict},
                   {"validated", r.validated},
                   {"passesDev", r.passesDev},
                   {"holdoutOk", r.holdoutOk},
                   {"beatsLuck", r.beatsLuck},
                   {"robust", r.robust},
                   {"robustShare", r.robustShare},
                   {"foldsPositive", r.foldsPositive},
                   {"luck", t.luckThreshold},
                   {"train", statsJson(r.train)},
                   {"test", statsJson(r.test)},
                   {"all", statsJson(r.all)},
                   {"split", r.equity.empty() ? 0.0 : static_cast<double>(r.splitBar) / static_cast<double>(r.equity.size())},
                   {"equity", downsample(r.equity, 300)},
                   {"hold", downsample(hold, 300)},
                   {"bars", t.candles.size()},
                   {"from", t.candles.empty() ? 0.0 : t.candles.front().t},
                   {"to", t.candles.empty() ? 0.0 : t.candles.back().t},
                   {"warnings", t.warnings},
                   {"risk", defaultRiskPct(r)}};
    return o;
}

json Engine::aiTradeStart(const json& j) {
    AutoSlot s;
    {
        std::lock_guard lock(aiTrade_.mu);
        if (aiTrade_.busy || !aiTrade_.test) return {{"error", "the strategy's backtest is not ready"}};
        const auto& t = *aiTrade_.test;
        const auto& r = t.entry.result;
        s.symbol = aiTrade_.symbol;
        s.tfIndex = aiTrade_.tfIndex;
        s.ins = t.ins;
        s.spec = t.entry.spec;
        s.train = r.train;
        s.test = r.test;
        s.verdict = r.verdict;
        s.expect = {r.train.avgR, r.maxLossStreak, r.maxDrawdownR};
        s.riskPct = std::clamp(j.value("riskPct", defaultRiskPct(r)), 0.05, cfg_.autopilot.limits.maxRiskPerTradePct);
        if (!aiTrade_.chart.empty()) s.historyBars = aiTrade_.bars;  // a chart's record of its calls needs its history
        aiTrade_.started = true;
        aiTrade_.dirty = true;
    }
    double tfs = kTimeframes[static_cast<size_t>(s.tfIndex)].seconds;
    s.lastBar = std::floor(nowSeconds() / tfs) * tfs - tfs;  // act from the next bar close, like the backtest
    s.state = "waiting for the next bar close";
    return pinStrategy(std::move(s));
}

// Auto-trade the open chart: the Odds or Compass chart's calls, the Tide chart's
// strong turns or the Proof chart's strong signals, backtested with the Lab's checks
// on this market and timeframe, then traded like an AI strategy (aiTradeStart).
json Engine::chartTradePrepare() {
    const ChartType type = cfg_.chart.type;
    const char* spec = type == ChartType::Compass ? bt::kCompassStrategy
                       : type == ChartType::Tide  ? bt::kTideStrategy
                       : type == ChartType::Proof ? bt::kProofStrategy
                       : type == ChartType::Odds  ? bt::kOddsStrategy
                       : type == ChartType::Forecast ? bt::kForecastStrategy
                                                  : nullptr;
    if (!spec)
        return {{"error", "Auto-trading a chart works on the Odds, Compass, Tide, Proof and Forecast charts, which make their own calls. "
                          "For the other charts, the Lab tab backtests every built-in strategy on their bars."}};
    const std::string chart = type == ChartType::Compass ? "Compass"
                              : type == ChartType::Tide  ? "Tide"
                              : type == ChartType::Odds  ? "Odds"
                              : type == ChartType::Forecast ? "Forecast"
                                                         : "Proof";
    const std::string sym = md_->symbol();
    const int tf = md_->tfIndex();
    if (md_->category() != Category::Linear || !tradeInstrument(sym))
        return {{"error", "Auto-trading works on USDT perpetuals; " + sym + " on this market is not one."}};
    {
        std::lock_guard lock(aiTrade_.mu);
        const bool same = aiTrade_.chart == chart && aiTrade_.symbol == sym && aiTrade_.tfIndex == tf;
        if (same && (aiTrade_.busy || (aiTrade_.test && aiTrade_.error.empty()))) return {{"ok", true}};  // already tested or testing
        if (aiTrade_.busy) return {{"error", "Another strategy is being backtested; wait for it or cancel it first."}};
    }
    auto s = bt::libraryStrategy(spec);
    if (!s) return {{"error", std::string("missing built-in strategy: ") + spec}};
    // Compass and Odds read 30 days and switch each side by its own record: two years of bars.
    const double sec = kTimeframes[static_cast<size_t>(tf)].seconds;
    if (type == ChartType::Compass && sec < 900)
        return {{"error", "Compass calls last days to weeks: under 15 minutes a bar there is not enough history to "
                          "backtest them. Switch the chart to 15m or longer."}};
    if (type == ChartType::Odds && sec < 900)
        return {{"error", "Odds calls read the last 30 days: under 15 minutes a bar there is not enough history to "
                          "backtest them. Switch the chart to 15m or longer (they were measured on 15m and 1h)."}};
    const bool longHistory = type == ChartType::Compass || type == ChartType::Odds;
    const int bars = longHistory ? static_cast<int>(std::clamp(2 * 365 * 86400.0 / sec, 3000.0, 20000.0))
                                 : std::max(3000, cfg_.autoTrade.bars);
    const std::string marketRest = bybit::endpointsFor(cfg_.env).marketRest;
    if (aiTrade_.th.joinable()) aiTrade_.th.join();
    {
        std::lock_guard lock(aiTrade_.mu);
        aiTrade_.analysis = -1;
        aiTrade_.chart = chart;
        aiTrade_.bars = bars;
        aiTrade_.symbol = sym;
        aiTrade_.tfIndex = tf;
        aiTrade_.status = "downloading history...";
        aiTrade_.error.clear();
        aiTrade_.notes.clear();
        aiTrade_.test.reset();
        aiTrade_.started = false;
    }
    aiTrade_.cancel = false;
    aiTrade_.busy = true;
    aiTrade_.th = std::thread([this, marketRest, sym, tf, bars, spec = *s] {
        bt::StrategyTest t = bt::testStrategy(marketRest, sym, kTimeframes[static_cast<size_t>(tf)], bars, spec, bt::Config{},
                                              &aiTrade_.cancel, [this](const std::string& st) {
                                                  std::lock_guard lock(aiTrade_.mu);
                                                  aiTrade_.status = st;
                                              });
        std::lock_guard lock(aiTrade_.mu);
        aiTrade_.error = aiTrade_.cancel ? std::string("cancelled") : t.error;
        if (aiTrade_.error.empty()) aiTrade_.test = std::move(t);
        aiTrade_.status = aiTrade_.error.empty() ? "done" : "stopped";
        aiTrade_.busy = false;
        aiTrade_.dirty = true;
    });
    return {{"ok", true}};
}

json Engine::labPin(const json& j) {
    if (!labMatchesChart()) return {{"error", "Open the chart this backtest was made on first."}};
    if (labSelected_ < 0 || labSelected_ >= static_cast<int>(labResult_->entries.size())) return {{"error", "pick a strategy"}};
    const Instrument* ins = tradeInstrument(md_->symbol());
    if (md_->category() != Category::Linear || !ins) return {{"error", "Auto-trading works on USDT perpetuals."}};
    const auto& e = labResult_->entries[static_cast<size_t>(labSelected_)];
    const auto& r = e.result;
    AutoSlot s;
    s.symbol = md_->symbol();
    s.tfIndex = md_->tfIndex();
    s.source = labResult_->source;
    s.ins = *ins;
    s.spec = e.spec;
    s.train = r.train;
    s.test = r.test;
    s.verdict = r.verdict;
    s.expect = {r.train.avgR, r.maxLossStreak, r.maxDrawdownR};
    s.riskPct = std::clamp(j.value("riskPct", defaultRiskPct(r)), 0.05, cfg_.autopilot.limits.maxRiskPerTradePct);
    double tfs = kTimeframes[static_cast<size_t>(s.tfIndex)].seconds;
    s.lastBar = std::floor(nowSeconds() / tfs) * tfs - tfs;
    s.state = "waiting for the next bar close";
    return pinStrategy(std::move(s));
}

void Engine::setWatchSettings(const json& a) {
    if (!a.is_object()) return;
    auto& w = cfg_.autoTrade.watch;
    const OddsWatchSettings was = w;
    w.count = std::clamp(a.value("watchCount", w.count), 1, 50);
    w.list = a.value("watchList", w.list);
    if (a.contains("watchTf") && a["watchTf"].is_number_integer() && oddswatch::timeframeAllowed(a["watchTf"].get<int>()))
        w.tfIndex = a["watchTf"].get<int>();
    w.maxTrades = std::clamp(a.value("watchMaxTrades", w.maxTrades), 1, 20);
    w.riskPct = std::clamp(a.value("watchRiskPct", w.riskPct), 0.05, 100.0);
    w.maxLeverage = std::clamp(a.value("watchMaxLeverage", w.maxLeverage), 1, 100);
    w.joinOpen = a.value("watchJoinOpen", w.joinOpen);
    w.capsOn = a.value("watchCapsOn", w.capsOn);
    w.maxTotalRiskPct = std::clamp(a.value("watchMaxTotalRisk", w.maxTotalRiskPct), 0.1, 100.0);
    w.maxSideRiskPct = std::clamp(a.value("watchMaxSideRisk", w.maxSideRiskPct), 0.1, 100.0);
    w.dailyLossPct = std::clamp(a.value("watchDailyLoss", w.dailyLossPct), 0.1, 100.0);
    if (a.contains("watchStop") && a["watchStop"].is_number())
        w.stopMoves = std::clamp(a["watchStop"].get<double>(), odds::kStopTight, odds::kStopWide);
    if (a.contains("watchPause") && a["watchPause"].is_number())
        w.pauseHours = std::clamp(a["watchPause"].get<double>(), 0.0, 168.0);
    // A running Odds trader follows its new settings at once.
    if (w.on && !(w == was) && odds_ && odds_->running()) odds_->setWatch(w);
}

void Engine::setGainersSettings(const json& a) {
    if (!a.is_object()) return;
    auto& g = cfg_.autoTrade.gainers;
    const OddsWatchSettings was = g;
    g.count = std::clamp(a.value("gainersCount", g.count), 1, 100);
    g.list = a.value("gainersList", g.list);
    g.maxTrades = std::clamp(a.value("gainersMaxTrades", g.maxTrades), 1, 20);
    g.riskPct = std::clamp(a.value("gainersRiskPct", g.riskPct), 0.05, 100.0);
    g.maxLeverage = std::clamp(a.value("gainersMaxLeverage", g.maxLeverage), 1, 100);
    g.capsOn = a.value("gainersCapsOn", g.capsOn);
    g.maxTotalRiskPct = std::clamp(a.value("gainersMaxTotalRisk", g.maxTotalRiskPct), 0.1, 100.0);
    g.maxSideRiskPct = std::clamp(a.value("gainersMaxSideRisk", g.maxSideRiskPct), 0.1, 100.0);
    g.dailyLossPct = std::clamp(a.value("gainersDailyLoss", g.dailyLossPct), 0.1, 100.0);
    if (a.contains("gainersMinChance") && a["gainersMinChance"].is_number())
        g.minChance = std::clamp(a["gainersMinChance"].get<double>(), 0.05, 0.40);
    if (a.contains("gainersStop") && a["gainersStop"].is_number()) g.stopMoves = std::clamp(a["gainersStop"].get<double>(), 0.5, 2.0);
    if (a.contains("gainersTrail") && a["gainersTrail"].is_number()) g.trailMoves = std::clamp(a["gainersTrail"].get<double>(), 0.0, 3.0);
    if (a.contains("gainersHold") && a["gainersHold"].is_number()) g.holdHours = std::clamp(a["gainersHold"].get<int>(), 1, 168);
    if (a.contains("gainersPause") && a["gainersPause"].is_number())
        g.pauseHours = std::clamp(a["gainersPause"].get<double>(), 0.0, 168.0);
    g.tfIndex = 5;
    g.joinOpen = false;
    // A running Gainers trader follows its new settings at once.
    if (g.on && !(g == was) && gainers_ && gainers_->running()) gainers_->setWatch(g);
}

json Engine::gainersStart(const json& j) {
    setGainersSettings(j);
    auto& g = cfg_.autoTrade.gainers;
    if (!g.list.empty() && oddswatch::parseList(g.list).empty()) return {{"error", "List the markets to watch, like BTCUSDT, ETHUSDT."}};
    const bool wasRunning = gainers_ && gainers_->running() && g.on;
    g.on = true;
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    if (gainers_ && gainers_->running()) {
        gainers_->setWatch(g);
        if (!gainersKeepRunning_) {
            writeFile(gainersKeepRunningPath(), json{{"env", static_cast<int>(cfg_.env)}, {"since", nowSeconds()}}.dump());
            gainersKeepRunning_ = true;
        }
    } else {
        startGainers();  // it reads its settings from the config
    }
    if (!wasRunning)
        notice("The Gainers trader now buys Gainers setups (+10% chance " + gainers::chanceText(g.minChance) + " or more) on " +
               (g.list.empty() ? "the " + std::to_string(g.count) + " most traded USDT perpetuals" : std::string("your markets")) +
               " (1h), at most " + std::to_string(g.maxTrades) + " at a time, on " + envLabel(cfg_.env) + ".");
    return {{"ok", true}};
}

json Engine::gainersStop() {
    auto& g = cfg_.autoTrade.gainers;
    g.on = false;
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    const bool running = gainers_ && gainers_->running();
    if (running) {
        gainers_->setWatch(g);  // it ends by itself once its open trades have closed
    } else {
        AutoTrader::stopWatchSaved(cfg_.env, TraderRole::Gainers);
        forgetGainersKeepRunning();
    }
    notice(std::string("The Gainers trader takes no new trades. Open trades keep their stop") +
           (running ? " and are managed until they close." : "."));
    return {{"ok", true}};
}

json Engine::gainersStopNow() {
    auto& g = cfg_.autoTrade.gainers;
    g.on = false;
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    stopGainers("stopped by you");
    AutoTrader::stopWatchSaved(cfg_.env, TraderRole::Gainers);
    forgetGainersKeepRunning();
    notice("The Gainers trader stopped. Open trades keep their stop on the exchange (no trailing and no time limit while it is off).");
    return {{"ok", true}};
}

void Engine::setEchoSettings(const json& a) {
    auto& e = cfg_.echo;
    const EchoSettings was = e;
    if (a.contains("echoBudget") && a["echoBudget"].is_number()) e.budget = std::clamp(a["echoBudget"].get<double>(), 10.0, 1e9);
    // Profit lock: the share of each new profit set aside at the daily rebalance (0 off, 0.5 half, 1 all).
    if (a.contains("echoLockShare") && a["echoLockShare"].is_number())
        e.lockShare = std::clamp(a["echoLockShare"].get<double>(), 0.0, 1.0);
    if (a.contains("echoLockToFunding") && a["echoLockToFunding"].is_boolean()) e.lockToFunding = a["echoLockToFunding"].get<bool>();
    // The order-flow book beside the trend book (from the next rebalance).
    if (a.contains("echoFlow") && a["echoFlow"].is_boolean()) e.flow = a["echoFlow"].get<bool>();
    if (e == was) return;
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    // A running Echo trader takes a new budget at once (its positions follow at the next rebalance).
    if (echo_ && echo_->running()) echo_->setSettings(e);
}

json Engine::echoStart(const json& j) {
    setEchoSettings(j);
    auto& e = cfg_.echo;
    const bool wasRunning = echo_ && echo_->running();
    e.on = true;
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    if (wasRunning) return {{"ok", true}};
    startEcho();
    notice("The Echo trader trades echobot's daily trend book" + std::string(e.flow ? " and the order-flow book" : "") + " with a budget of " +
           fmt(e.budget, 2) + " USDT on " + envLabel(cfg_.env) +
           ": it rebalances now, then every day at 00:05 UTC.");
    return {{"ok", true}};
}

json Engine::echoStop() {
    auto& e = cfg_.echo;
    e.on = false;
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    if (echo_ && echo_->running()) {
        echo_->closeAll();  // it stops by itself once they are closed
    } else {
        const auto held = EchoTrader::savedOpenSymbols(cfg_.env);
        if (held.empty()) {
            forgetEchoKeepRunning();
            notice("The Echo trader is off and holds no positions.");
            return {{"ok", true}};
        }
        stopEcho("");
        claimSaved(TraderRole::Echo);
        echo_ = std::make_unique<EchoTrader>(broker_, bybit::endpointsFor(cfg_.env).marketRest, cfg_, claims_);
        echo_->startClosing();
        echoLast_.reset();
    }
    notice("The Echo trader closes its positions, then stops.");
    return {{"ok", true}};
}

json Engine::echoPause() {
    auto& e = cfg_.echo;
    e.on = false;
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    const size_t held = echo_ ? echo_->status().holdings.size() : EchoTrader::savedOpenSymbols(cfg_.env).size();
    stopEcho("paused by you");
    forgetEchoKeepRunning();
    notice("The Echo trader stopped. " +
           (held ? std::to_string(held) + " positions stay open without stops: start it again to carry on, or close them."
                 : std::string("It holds no positions.")));
    return {{"ok", true}};
}

json Engine::echoJson() const {
    std::optional<EchoStatus> st;
    if (echo_) st = echo_->status();
    else if (echoLast_) st = echoLast_;
    else st = EchoTrader::savedStatus(cfg_.env, cfg_.echo);
    const auto& e = cfg_.echo;
    const bool running = echo_ && echo_->running();
    const auto& m = echo::kMeasured;
    const auto& mf = echo::kMeasuredFlow;
    json o = {{"running", running},
              {"env", static_cast<int>(cfg_.env)},
              {"keepRunning", echoKeepRunning_},
              {"settings",
               {{"on", e.on},
                {"budget", e.budget},
                {"targetVol", e.targetVol},
                {"topN", e.topN},
                {"maxGross", e.maxGross},
                {"leverage", e.leverage},
                {"band", e.band},
                {"minOrder", e.minOrder},
                {"maxLotPct", e.maxLotPct},
                {"minDollarVolM", e.minDollarVolM},
                {"rebalanceMinute", e.rebalanceMinute},
                {"flow", e.flow},
                {"lockShare", e.lockShare},
                {"lockToFunding", e.lockToFunding}}},
              // What echobot's replay measured, for the screens to show beside the settings.
              {"measured",
               {{"yearlyPct", m.yearlyPct},
                {"sharpe", m.sharpe},
                {"maxDrawdownPct", m.maxDrawdownPct},
                {"heldOutYearlyPct", m.heldOutYearlyPct},
                {"heldOutSharpe", m.heldOutSharpe},
                {"worstDayPct", m.worstDayPct},
                {"usd200PerDay", m.usd200PerDay},
                {"usd200WorstDay", m.usd200WorstDay},
                {"usd200WorstMonth", m.usd200WorstMonth},
                {"usd200AfterYear", m.usd200AfterYear},
                {"usd200DaysOver2Pct", m.usd200DaysOver2Pct},
                {"usd200MonthsOver2Pct", m.usd200MonthsOver2Pct}}},
              // The same with the order-flow book beside it ("alone": without, in the same replay).
              {"measuredFlow",
               {{"yearlyPct", mf.yearlyPct},
                {"sharpe", mf.sharpe},
                {"maxDrawdownPct", mf.maxDrawdownPct},
                {"worstDayPct", mf.worstDayPct},
                {"heldOutYearlyPct", mf.heldOutYearlyPct},
                {"heldOutSharpe", mf.heldOutSharpe},
                {"heldOutDrawdownPct", mf.heldOutDrawdownPct},
                {"aloneYearlyPct", mf.aloneYearlyPct},
                {"aloneSharpe", mf.aloneSharpe},
                {"aloneDrawdownPct", mf.aloneDrawdownPct},
                {"aloneHeldOutYearlyPct", mf.aloneHeldOutYearlyPct},
                {"aloneHeldOutSharpe", mf.aloneHeldOutSharpe},
                {"aloneHeldOutDrawdownPct", mf.aloneHeldOutDrawdownPct},
                {"usd200PerDay", mf.usd200PerDay},
                {"usd200WorstDay", mf.usd200WorstDay},
                {"usd200WorstMonth", mf.usd200WorstMonth},
                {"usd200AfterYear", mf.usd200AfterYear},
                {"usd200DaysOver2Pct", mf.usd200DaysOver2Pct},
                {"usd200MonthsOver2Pct", mf.usd200MonthsOver2Pct},
                {"usd200End", mf.usd200End},
                {"aloneUsd200End", mf.aloneUsd200End},
                {"usd200HalfLocked", mf.usd200HalfLocked},
                {"usd200HalfAside", mf.usd200HalfAside},
                {"usd200HalfDrawdownPct", mf.usd200HalfDrawdownPct},
                {"usd200AllLocked", mf.usd200AllLocked},
                {"usd200AllAside", mf.usd200AllAside},
                {"usd200AllDrawdownPct", mf.usd200AllDrawdownPct}}}};
    json holdings = json::array();
    if (st) {
        const double money = st->value;
        const double trading = st->trading;  // targets are shares of what it trades
        for (const auto& h : st->holdings) {
            const double mark = h.mark > 0 ? h.mark : h.entry;
            holdings.push_back({{"symbol", h.symbol},
                                {"qty", h.qty},
                                {"target", h.target},
                                {"targetUsdt", h.target * trading},
                                {"usdt", h.qty * mark},
                                {"mark", mark},
                                {"entry", h.entry},
                                {"upnl", h.upnl},
                                {"why", st->targets.why.count(h.symbol) ? echo::whyText(st->targets.why.at(h.symbol)) : std::string()}});
        }
        json log = json::array();
        for (size_t i = st->log.size(); i-- > 0 && log.size() < 120;) log.push_back(st->log[i]);
        json hist = json::array();
        for (const auto& [t, v] : st->history) hist.push_back(json::array({t, v}));
        const auto& t = st->targets;
        json targets = json::array();
        {
            std::vector<std::pair<std::string, double>> w(t.weights.begin(), t.weights.end());
            std::sort(w.begin(), w.end(), [](const auto& a, const auto& b) { return std::fabs(a.second) > std::fabs(b.second); });
            for (const auto& [sym, x] : w) targets.push_back({{"symbol", sym}, {"weight", x}});
        }
        const double budget = st->settings.budget;
        o["status"] = {{"phase", st->phase},
                       {"closing", st->closing},
                       {"value", money},
                       {"trading", trading},
                       {"locked", st->locked},
                       {"lockedOut", st->lockedOut},
                       {"lockMark", st->lockMark > 0 ? st->lockMark : budget},
                       {"lastLocked", st->lastLocked},
                       {"lastLockAt", st->lastLockAt},
                       {"cash", st->cash},
                       {"budget", budget},
                       {"pnl", money - budget},
                       {"pnlPct", budget > 0 ? (money / budget - 1) * 100 : 0.0},
                       {"highValue", st->highValue},
                       {"drawdownPct", st->highValue > 0 ? std::max(0.0, (st->highValue - money) / st->highValue * 100) : 0.0},
                       {"fundingPaid", st->fundingPaid},
                       {"feesPaid", st->feesPaid},
                       {"startedAt", st->startedAt},
                       {"lastRebalance", st->lastRebalance},
                       {"nextRebalance", running ? st->nextRebalance : 0.0},
                       {"asof", t.asof},
                       {"universe", t.universe},
                       {"eligible", t.eligible},
                       {"longs", t.longs},
                       {"shorts", t.shorts},
                       {"gross", t.gross},
                       {"net", t.net},
                       {"scale", t.scale},
                       {"skipped", t.skipped},
                       {"flowUsed", t.flowUsed},    // the order-flow book took part in the last rebalance
                       {"flowCoins", t.flowCoins},  // the coins it ranked, the day of its newest volumes
                       {"flowAsof", t.flowAsof},
                       {"flowNote", t.flowNote},    // why it did not, when it was asked for
                       {"targets", targets},
                       {"orders", st->lastOrders.size()},
                       {"failed", st->lastFailed},
                       {"equity", st->account.equity},
                       {"available", st->account.available},
                       {"accountError", st->account.error},
                       {"history", hist},
                       {"log", log}};
    }
    o["holdings"] = holdings;
    json preview = {{"busy", echoPreview_.busy()}, {"progress", echoPreview_.progress()}, {"status", echoPreview_.status()}};
    if (auto r = echoPreview_.result()) {
        const auto& t = r->targets;
        json rows = json::array();
        std::vector<std::pair<std::string, double>> w(t.weights.begin(), t.weights.end());
        std::sort(w.begin(), w.end(), [](const auto& a, const auto& b) { return std::fabs(a.second) > std::fabs(b.second); });
        for (const auto& [sym, x] : w) {
            const double px = r->prices.count(sym) ? r->prices.at(sym) : 0.0;
            rows.push_back({{"symbol", sym}, {"weight", x}, {"usdt", x * r->money}, {"price", px},
                            {"why", t.why.count(sym) ? echo::whyText(t.why.at(sym)) : std::string()}});
        }
        preview["rows"] = rows;
        preview["money"] = r->money;
        preview["asof"] = t.asof;
        preview["error"] = t.error;
        preview["universe"] = t.universe;
        preview["eligible"] = t.eligible;
        preview["gross"] = t.gross;
        preview["scale"] = t.scale;
        preview["skipped"] = t.skipped;
        preview["flowUsed"] = t.flowUsed;
        preview["flowCoins"] = t.flowCoins;
        preview["flowAsof"] = t.flowAsof;
        preview["flowNote"] = t.flowNote;
        preview["finishedAt"] = r->finishedAt;
    }
    o["preview"] = preview;
    return o;
}

json Engine::oddsWatchStart(const json& j) {
    setWatchSettings(j);
    auto& w = cfg_.autoTrade.watch;
    if (!oddswatch::timeframeAllowed(w.tfIndex)) return {{"error", "The Odds trader reads 15m to 4h bars."}};
    if (!w.list.empty() && oddswatch::parseList(w.list).empty()) return {{"error", "List the markets to watch, like BTCUSDT, ETHUSDT."}};
    const bool wasRunning = odds_ && odds_->running() && w.on;
    w.on = true;
    // Saved at once: a restart in the next seconds must not find it off and wind it down.
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    if (odds_ && odds_->running()) {
        odds_->setWatch(w);
        if (!oddsKeepRunning_) {
            writeFile(oddsKeepRunningPath(), json{{"env", static_cast<int>(cfg_.env)}, {"since", nowSeconds()}}.dump());
            oddsKeepRunning_ = true;
        }
    } else {
        startOdds();  // it reads its settings from the config
    }
    const std::string tf = kTimeframes[static_cast<size_t>(w.tfIndex)].label;
    if (!wasRunning)
        notice("The Odds trader now trades Odds calls on " +
               (w.list.empty() ? "the " + std::to_string(w.count) + " most traded USDT perpetuals" : std::string("your markets")) + " (" +
               tf + "), at most " + std::to_string(w.maxTrades) + " at a time, on " + envLabel(cfg_.env) + ".");
    return {{"ok", true}};
}

json Engine::oddsWatchStop() {
    auto& w = cfg_.autoTrade.watch;
    w.on = false;
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    const bool running = odds_ && odds_->running();
    if (running) {
        odds_->setWatch(w);  // it ends by itself once its open trades have closed
    } else {
        AutoTrader::stopWatchSaved(cfg_.env);
        forgetOddsKeepRunning();
    }
    notice(std::string("The Odds trader takes no new trades. Open trades keep their target and stop") +
           (running ? " and are managed until they close." : "."));
    return {{"ok", true}};
}

json Engine::oddsStopNow() {
    auto& w = cfg_.autoTrade.watch;
    w.on = false;
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    stopOdds("stopped by you");
    AutoTrader::stopWatchSaved(cfg_.env);
    forgetOddsKeepRunning();
    notice("The Odds trader stopped. Open trades keep their target and stop on the exchange (no 7-day limit while it is off).");
    return {{"ok", true}};
}

void Engine::stopAll() {
    runner_.stop("stop-all pressed");
    stopAuto("stop-all pressed");
    forgetKeepRunning();
    stopOdds("stop-all pressed");
    forgetOddsKeepRunning();
    cfg_.autoTrade.watch.on = false;
    stopGainers("stop-all pressed");
    forgetGainersKeepRunning();
    cfg_.autoTrade.gainers.on = false;
    stopEcho("stop-all pressed");
    forgetEchoKeepRunning();
    cfg_.echo.on = false;
    auto b = broker_;
    std::vector<std::pair<std::string, Instrument>> syms;
    for (const auto& p : b->positions()) {
        const Instrument* ins = tradeInstrument(p.symbol);
        Instrument i = ins ? *ins : Instrument{};
        i.symbol = p.symbol;
        syms.push_back({p.symbol, i});
    }
    auto orders = b->openOrders();
    exec_->post([b, syms, orders] {
        for (const auto& o : orders) b->cancelOrder(o.symbol, o.id);
        for (const auto& [s, ins] : syms) {
            ActionResult r = b->closePosition(s, ins);
            if (!r.ok) logError("close " + s + ": " + r.message);
        }
        b->refresh();
        logWarn("stop-all: strategies stopped, orders cancelled, positions closed");
    });
}

const Instrument* Engine::tradeInstrument(const std::string& symbol) const {
    return md_->instrument(Category::Linear, symbol);
}

MarketSnapshot Engine::marketSnapshot() const {
    MarketSnapshot m;
    m.category = md_->category();
    m.symbol = md_->symbol();
    m.tf = md_->timeframe();
    m.candles = md_->candles();
    m.ticker = md_->ticker();
    if (const Instrument* ins = md_->currentInstrument()) m.ins = *ins;
    else m.ins.symbol = m.symbol;
    m.chartIndicators = cfg_.chart.indicators;
    m.bids = md_->bids(25);
    m.asks = md_->asks(25);
    const auto& tr = md_->trades();
    m.trades.assign(tr.begin(), tr.begin() + static_cast<long>(std::min<size_t>(tr.size(), 200)));
    return m;
}

AccountSnapshot Engine::accountSnapshot() const {
    AccountSnapshot a;
    a.env = broker_->env();
    a.account = broker_->account();
    for (auto& p : broker_->positionsFor(md_->symbol())) a.position = p;
    for (auto& o : broker_->openOrders())
        if (o.symbol == md_->symbol()) a.orders.push_back(o);
    return a;
}

bt::BarSource Engine::chartBarSource() const {
    bt::BarSource s;
    if (cfg_.chart.type == ChartType::HeikinAshi) {
        s.kind = bt::BarSource::Kind::HeikinAshi;
    } else if (cfg_.chart.type == ChartType::Renko) {
        s.kind = bt::BarSource::Kind::Renko;
        s.renkoBox = renkoBox_;
    } else if (cfg_.chart.type == ChartType::VolumeCandles && cfg_.chart.volumeEqual) {
        s.kind = bt::BarSource::Kind::Volume;
        s.barVolume = barVolume_;
    } else if (cfg_.chart.type == ChartType::Pulse) {
        s.kind = bt::BarSource::Kind::Pulse;
        s.pulseUnit = pulseUnit_;
    }
    return s;
}

bool Engine::labMatchesChart() const {
    return labResult_ && labResult_->error.empty() && labResult_->symbol == md_->symbol() &&
           labResult_->timeframe == md_->timeframe().label && labResult_->category == md_->category();
}

void Engine::pollLab() {
    auto res = lab_.take();
    if (!res) return;
    std::remove((dataDir() + "/lab_running.json").c_str());
    labResult_ = std::move(*res);
    labSelected_ = 0;
    if (!labResult_->error.empty()) {
        logError(labResult_->error);
        notice(labResult_->error, false);
    } else {
        logInfo("Strategy Lab finished: " + std::to_string(labResult_->entries.size()) + " strategies tested");
        saveLabResult();
    }
}

void Engine::pollAi() {
    auto res = analyst_.take();
    if (!res) return;
    Analysis a;
    a.time = nowSeconds();
    a.symbol = pendingSymbol_;
    a.timeframe = pendingTf_;
    a.question = pendingQuestion_;
    a.seconds = res->durationSec;
    a.tokens = res->inputTokens + res->outputTokens;
    a.isStrategy = pendingStrategy_;
    if (!res->ok) {
        a.error = res->error;
    } else if (pendingStrategy_) {
        std::string err;
        a.raw = res->structured;
        a.strategy = parseStrategy(res->structured, &err);
        if (!a.strategy) a.error = "The strategy could not be read: " + err;
        else verifyExamples(*a.strategy, pendingCandles_, pendingTfSeconds_);
    } else {
        a.text = res->text;
    }
    pendingCandles_.clear();
    analyses_.push_back(std::move(a));
    if (analyses_.size() > 30) analyses_.erase(analyses_.begin());
    Analysis& cur = analyses_.back();
    aiShown_ = cur.isStrategy && cur.strategy ? static_cast<int>(analyses_.size()) - 1 : aiShown_;
    saveAiHistory();
    if (!cur.error.empty()) {
        logError(aiName(cfg_) + ": " + cur.error);
        return;
    }
    if (cur.isStrategy) {
        std::string md = "\n\n---\n## Strategy: " + cur.strategy->name + " (" + cur.symbol + " " + cur.timeframe + ", " +
                         fmtTime(cur.time, true) + ")\n\n" + cur.strategy->summary + "\n\n" + strategyAsNotes(*cur.strategy) + "\n";
        appendLine(dataDir() + "/analyses.md", md);
    } else {
        std::string md = "\n\n---\n## " + cur.symbol + " " + cur.timeframe + " - " + fmtTime(cur.time, true) +
                         (cur.question.empty() ? "" : "\nQ: " + cur.question) + "\n\n" + cur.text + "\n";
        appendLine(dataDir() + "/analyses.md", md);
    }
    logAI(aiName(cfg_) + " answered (" + fmt(cur.seconds, 0) + " s)");
}

void Engine::saveAiHistory() const {
    json arr = json::array();
    for (const auto& a : analyses_)
        arr.push_back({{"time", a.time}, {"symbol", a.symbol}, {"timeframe", a.timeframe}, {"question", a.question},
                       {"text", a.text}, {"error", a.error}, {"seconds", a.seconds}, {"tokens", a.tokens},
                       {"isStrategy", a.isStrategy}, {"raw", a.raw}});
    writeFile(dataDir() + "/ai_history.json", arr.dump());
}

void Engine::loadAiHistory() {
    auto text = readFile(dataDir() + "/ai_history.json");
    if (!text) return;
    try {
        for (const auto& j : json::parse(*text)) {
            Analysis a;
            a.time = j.value("time", 0.0);
            a.symbol = j.value("symbol", "");
            a.timeframe = j.value("timeframe", "");
            a.question = j.value("question", "");
            a.text = j.value("text", "");
            a.error = j.value("error", "");
            a.seconds = j.value("seconds", 0.0);
            a.tokens = j.value("tokens", 0L);
            a.isStrategy = j.value("isStrategy", false);
            a.raw = j.value("raw", json());
            if (a.isStrategy && a.raw.is_object()) {
                std::string err;
                a.strategy = parseStrategy(a.raw, &err);
            }
            analyses_.push_back(std::move(a));
        }
    } catch (...) {
    }
}

// ---------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------

json Engine::handle(const json& req) {
    const std::string op = req.value("op", "");
    auto ok = [] { return json{{"ok", true}}; };

    if (op == "state") return state();
    if (!cfg_.aiEnabled && (op == "aiAsk" || op == "aiTradePrepare" || op == "aiTradeStart" || op == "testAi" || op == "aiAddIndicators")) {
        // Auto-trading the open chart's own calls goes through aiTradeStart too, and needs no AI.
        bool chartTrade = false;
        if (op == "aiTradeStart") {
            std::lock_guard lock(aiTrade_.mu);
            chartTrade = !aiTrade_.chart.empty();
        }
        if (!chartTrade) return {{"error", "AI is turned off. Turn it on in Settings to use it."}};
    }
    if (op == "setSeries") {
        int cat = req.value("cat", static_cast<int>(cfg_.category));
        changeSeries(static_cast<Category>(std::clamp(cat, 0, 2)), toUpper(req.value("symbol", cfg_.symbol)),
                     req.value("tf", cfg_.tfIndex));
        return ok();
    }
    if (op == "loadOlder") {
        if (!md_->loading() && !md_->historyExhausted()) md_->loadOlder();
        return ok();
    }
    if (op == "reload") {
        md_->reload();
        return ok();
    }
    if (op == "setChart") {
        auto& c = cfg_.chart;
        if (req.contains("type")) {
            const int type = req["type"].get<int>();
            if (type < 0 || type >= static_cast<int>(ChartType::Count))
                return {{"error", "This version of Candlewick does not have that chart type. Update it."}};
            c.type = static_cast<ChartType>(type);
        }
        c.showVolume = req.value("showVolume", c.showVolume);
        c.showPositions = req.value("showPositions", c.showPositions);
        c.showBacktestTrades = req.value("showBacktestTrades", c.showBacktestTrades);
        c.showAiTrades = req.value("showAiTrades", c.showAiTrades);
        c.showAiLevels = req.value("showAiLevels", c.showAiLevels);
        c.showFills = req.value("showFills", c.showFills);
        c.volumeEqual = req.value("volumeEqual", c.volumeEqual);
        c.volumeUseAverage = req.value("volumeUseAverage", c.volumeUseAverage);
        c.volumePerCandle = std::max(0.0, req.value("volumePerCandle", c.volumePerCandle));
        c.renkoUseAtr = req.value("renkoUseAtr", c.renkoUseAtr);
        c.renkoAtrLength = std::clamp(req.value("renkoAtrLength", c.renkoAtrLength), 1, 500);
        c.renkoBox = std::max(0.0, req.value("renkoBox", c.renkoBox));
        c.pulseSize = std::clamp(req.value("pulseSize", c.pulseSize), 1.0, 20.0);
        return ok();
    }
    if (op == "indicatorDefs") {
        json arr = json::array();
        for (const auto& d : ind::registry()) {
            json ps = json::array();
            for (const auto& p : d.params)
                ps.push_back({{"name", p.name}, {"def", p.def}, {"min", p.min}, {"max", p.max}, {"integer", p.integer}});
            arr.push_back({{"id", d.id}, {"name", d.name}, {"description", d.description},
                           {"pane", d.pane == ind::Pane::Overlay ? 0 : 1}, {"params", ps}});
        }
        return {{"defs", arr}};
    }
    if (op == "addIndicator") {
        const ind::IndicatorDef* d = ind::find(req.value("id", ""));
        if (!d) return {{"error", "unknown indicator"}};
        static const uint32_t palette[] = {ind::rgba(255, 183, 77), ind::rgba(100, 181, 246), ind::rgba(186, 104, 200),
                                           ind::rgba(77, 208, 225), ind::rgba(255, 138, 101), ind::rgba(174, 213, 129)};
        const int uid = cfg_.chart.nextUid++;
        auto inst = ind::makeInstance(*d, uid, palette[uid % 6]);
        if (req.contains("params") && req["params"].is_array() && req["params"].size() == inst.params.size())
            inst.params = req["params"].get<std::vector<double>>();
        cfg_.chart.indicators.push_back(inst);
        return {{"ok", true}, {"uid", inst.uid}};
    }
    if (op == "updateIndicator" || op == "removeIndicator") {
        int uid = req.value("uid", -1);
        auto& v = cfg_.chart.indicators;
        for (auto it = v.begin(); it != v.end(); ++it) {
            if (it->uid != uid) continue;
            if (op == "removeIndicator") {
                v.erase(it);
                return ok();
            }
            if (req.contains("params") && req["params"].is_array() && req["params"].size() == it->params.size()) {
                const ind::IndicatorDef* d = ind::find(it->id);
                auto p = req["params"].get<std::vector<double>>();
                for (size_t i = 0; d && i < p.size() && i < d->params.size(); ++i) {
                    p[i] = std::clamp(p[i], d->params[i].min, d->params[i].max);
                    if (d->params[i].integer) p[i] = std::round(p[i]);
                }
                it->params = p;
            }
            it->visible = req.value("visible", it->visible);
            return ok();
        }
        return {{"error", "no such indicator"}};
    }
    if (op == "markets") return markets(static_cast<Category>(std::clamp(req.value("cat", 1), 0, 2)));
    if (op == "watch") {
        std::string s = toUpper(req.value("symbol", ""));
        auto& w = cfg_.watchlist;
        auto it = std::find(w.begin(), w.end(), s);
        if (req.value("on", true)) {
            if (it == w.end() && !s.empty()) w.push_back(s);
        } else if (it != w.end()) {
            w.erase(it);
        }
        return ok();
    }
    if (op == "book") return book();
    if (op == "order") return placeOrder(req);
    if (op == "orderResult") return orderResult(req);
    if (op == "close") {
        std::string symbol = req.value("symbol", "");
        const Instrument* ins = tradeInstrument(symbol);
        Instrument insCopy = ins ? *ins : Instrument{};
        insCopy.symbol = symbol;
        auto b = broker_;
        exec_->post([this, b, symbol, insCopy] {
            ActionResult r = b->closePosition(symbol, insCopy);
            b->refresh();
            postToMain([this, r, symbol] { notice(r.ok ? symbol + " closed" : "Close failed: " + r.message, r.ok); });
        });
        return ok();
    }
    if (op == "cancel") {
        std::string symbol = req.value("symbol", ""), id = req.value("id", "");
        auto b = broker_;
        exec_->post([this, b, symbol, id] {
            ActionResult r = b->cancelOrder(symbol, id);
            b->refresh();
            if (!r.ok) postToMain([this, r] { notice("Cancel failed: " + r.message, false); });
        });
        return ok();
    }
    if (op == "stops") {
        std::string symbol = req.value("symbol", "");
        const Instrument* ins = tradeInstrument(symbol);
        if (!ins) return {{"error", "instrument data not loaded yet"}};
        Instrument insCopy = *ins;
        double sl = req.value("sl", 0.0), tp = req.value("tp", 0.0);
        auto b = broker_;
        exec_->post([this, b, symbol, sl, tp, insCopy] {
            ActionResult r = b->setStops(symbol, sl, tp, insCopy);
            b->refresh();
            postToMain([this, r] { notice(r.ok ? "Stops updated" : "Stops failed: " + r.message, r.ok); });
        });
        return ok();
    }
    if (op == "stopAll") {
        stopAll();
        return ok();
    }
    if (op == "env") {
        int e = std::clamp(req.value("env", 0), 0, 3);
        if (static_cast<TradeEnv>(e) != cfg_.env && auto_ && auto_->running()) forgetKeepRunning();
        if (static_cast<TradeEnv>(e) != cfg_.env && odds_ && odds_->running()) forgetOddsKeepRunning();
        if (static_cast<TradeEnv>(e) != cfg_.env && gainers_ && gainers_->running()) forgetGainersKeepRunning();
        if (static_cast<TradeEnv>(e) != cfg_.env && echo_ && echo_->running()) forgetEchoKeepRunning();
        switchEnv(static_cast<TradeEnv>(e));
        return ok();
    }
    if (op == "setKeys") {
        TradeEnv e = static_cast<TradeEnv>(std::clamp(req.value("env", 2), 1, 3));
        std::string k = trim(req.value("key", "")), s = trim(req.value("secret", ""));
        if (req.value("forget", false)) {
            keys_.keys[e] = {};
        } else {
            if (k.empty() || s.empty()) return {{"error", "paste both the API key and the secret"}};
            keys_.keys[e] = {k, s};
        }
        keys_.fromEnvironment[e] = false;
        rememberKeys_[e] = req.value("remember", true);
        saveKeys(keys_, rememberKeys_);
        if (cfg_.env == e) switchEnv(e);
        return ok();
    }
    if (op == "testKeys") {
        TradeEnv e = static_cast<TradeEnv>(std::clamp(req.value("env", 2), 1, 3));
        auto k = keys_.keys[e];
        auto out = keyTest_;
        *out = "Testing...";
        exec_->post([e, k, out] {
            BybitBroker b(e, k);
            b.refresh();
            Account a = b.account();
            std::string msg = a.error.empty() && a.valid ? "OK - equity " + fmt(a.equity, 2) + " USD"
                                                         : "Failed: " + (a.error.empty() ? std::string("no account data") : a.error);
            postToMain([out, msg] { *out = msg; });
        });
        return ok();
    }
    if (op == "demoFunds" || op == "fundTransfer") {
        // No money to trade with: Bybit demo money, or the USDT that sits in the Funding wallet.
        auto bb = std::dynamic_pointer_cast<BybitBroker>(broker_);
        if (!bb) return {{"error", "This is for Bybit accounts; the paper account has its own Reset."}};
        const bool demo = op == "demoFunds";
        const double usdt = std::clamp(req.value("usdt", 100000.0), 1.0, 100000.0);
        exec_->post([this, bb, demo, usdt] {
            ActionResult r = demo ? bb->addDemoFunds(usdt) : bb->moveFundingToTrading();
            bb->refresh();
            postToMain([this, r] { notice(r.message, r.ok); });
        });
        return ok();
    }
    if (op == "paperReset") {
        double bal = std::clamp(req.value("balance", 10000.0), 10.0, 1e9);
        if (broker_->env() == TradeEnv::Paper) {
            runner_.stop("paper account reset");
            if (auto_ && auto_->running()) forgetKeepRunning();
            stopAuto("paper account reset");
            if (odds_ && odds_->running()) forgetOddsKeepRunning();
            stopOdds("paper account reset");
            if (gainers_ && gainers_->running()) forgetGainersKeepRunning();
            stopGainers("paper account reset");
            if (echo_ && echo_->running()) forgetEchoKeepRunning();
            stopEcho("paper account reset");
            // Its paper positions are gone with the account: it starts again from its budget.
            std::remove(EchoTrader::statePath(TradeEnv::Paper).c_str());
            echoLast_.reset();
        }
        paper_->reset(bal);
        cfg_.paperStartBalance = bal;
        notice("Paper account reset to " + fmt(bal, 2) + " USDT");
        return ok();
    }
    if (op == "settings") return settingsJson();
    if (op == "riskSetup") return riskSetupJson();
    if (op == "openTradeChart") return openTradeChart(req.value("symbol", std::string()));
    if (op == "closeTradeChart") {
        tradeChart_.on = false;
        return ok();
    }
    if (op == "setRiskSetup") return setRiskSetup(req);
    if (op == "setSettings") {
        applySettings(req);
        return settingsJson();
    }
    if (op == "setAiKey") {
        keys_.aiKey = trim(req.value("key", ""));
        keys_.aiKeyFromEnvironment = false;
        keys_.rememberAiKey = req.value("remember", true);
        cfg_.aiApiKey = keys_.aiKey;
        saveKeys(keys_, rememberKeys_);
        return ok();
    }
    if (op == "testAi") {
        if (aiTester_.busy()) return ok();
        ClaudeRequest r = aiRequest(cfg_);
        r.systemPrompt = "You check that the connection works.";
        r.prompt = "Reply with the JSON object {\"ok\": true}.";
        r.jsonSchema = R"({"type":"object","properties":{"ok":{"type":"boolean"}},"required":["ok"],"additionalProperties":false})";
        r.timeoutSec = 90;
        *aiTest_ = "Testing...";
        aiTester_.start(r);
        return ok();
    }
    if (op == "setTelegram") {
        keys_.telegramToken = trim(req.value("token", keys_.telegramToken));
        keys_.telegramFromEnvironment = false;
        cfg_.telegramToken = keys_.telegramToken;
        cfg_.alerts.telegramChatId = trim(req.value("chatId", cfg_.alerts.telegramChatId));
        saveKeys(keys_, rememberKeys_);
        return ok();
    }
    if (op == "testTelegram") {
        auto out = alertTest_;
        *out = "Sending...";
        std::string token = cfg_.telegramToken, chat = cfg_.alerts.telegramChatId;
        std::string text = "Candlewick: test alert from " + deviceWord();
        exec_->post([out, token, chat, text] {
            Notifier n(token, chat);
            std::string err = n.enabled() ? n.sendNow(text) : "set the bot token and chat id first";
            postToMain([out, err] { *out = err.empty() ? "Sent - check Telegram" : "Failed: " + err; });
        });
        return ok();
    }
    if (op == "aiAsk") return startAi(req);
    if (op == "aiCancel") {
        analyst_.cancel();
        return ok();
    }
    if (op == "analyses") return analysesJson();
    if (op == "aiShow") {
        aiShown_ = req.value("index", -1);
        return ok();
    }
    if (op == "aiDelete") {
        int i = req.value("index", -1);
        if (i >= 0 && i < static_cast<int>(analyses_.size())) {
            analyses_.erase(analyses_.begin() + i);
            if (aiShown_ == i) aiShown_ = -1;
            else if (aiShown_ > i) --aiShown_;
            saveAiHistory();
        }
        return ok();
    }
    if (op == "aiAddIndicators") {
        int i = req.value("index", -1);
        if (i < 0 || i >= static_cast<int>(analyses_.size()) || !analyses_[static_cast<size_t>(i)].strategy) return ok();
        int added = 0;
        for (const auto& s : analyses_[static_cast<size_t>(i)].strategy->indicators) {
            const ind::IndicatorDef* d = ind::find(s.id);
            if (!d) continue;
            auto inst = ind::makeInstance(*d, cfg_.chart.nextUid++, ind::rgba(255, 213, 79));
            if (s.params.size() == inst.params.size()) inst.params = s.params;
            cfg_.chart.indicators.push_back(inst);
            ++added;
        }
        notice(std::to_string(added) + " indicators added to the chart");
        return ok();
    }
    if (op == "labStart") return startLab(req);
    if (op == "labCancel") {
        std::remove((dataDir() + "/lab_running.json").c_str());
        lab_.cancel();
        return ok();
    }
    if (op == "lab") return labJson();
    if (op == "labDetail") return labDetail(req.value("index", labSelected_));
    if (op == "labSelect") {
        labSelected_ = req.value("index", 0);
        return ok();
    }
    if (op == "runnerStart") return startRunner(req);
    if (op == "runnerStop") {
        runner_.stop("stopped by you");
        return ok();
    }
    if (op == "autoStart") {
        startAuto(cfg_.autoTrade.scanPairs);
        return ok();
    }
    if (op == "autoStop") {
        stopAuto("stopped by you");
        forgetKeepRunning();
        return ok();
    }
    // "odds": false when the other side is older than 0.9.1 and would refuse the Odds trader's files.
    // "gainers": false when it is older than 0.12.0 and would refuse the Gainers trader's files.
    // "echo": false when it is older than 0.14.0 and would refuse the Echo trader's files.
    if (op == "exportSetup") return exportSetup(req.value("odds", true), req.value("gainers", true), req.value("echo", true));
    if (op == "resumeTrading") {
        // Undoes exportSetup when the move to the VPS did not go through.
        TradeEnv env = static_cast<TradeEnv>(std::clamp(req.value("env", static_cast<int>(cfg_.env)), 0, 3));
        if (env != cfg_.env) switchEnv(env);
        if (req.value("auto", true)) startAuto(req.value("scanPairs", true));
        if (req.value("odds", false)) startOdds();
        if (req.value("gainers", false)) startGainers();
        if (req.value("echo", false)) startEcho();
        return ok();
    }
    if (op == "aiTradePrepare") return aiTradePrepare(req.value("index", -1));
    if (op == "aiTradeCancel") {
        aiTrade_.cancel = true;
        return ok();
    }
    if (op == "aiTrade") return aiTradeJson();
    if (op == "aiTradeStart") return aiTradeStart(req);
    if (op == "chartTradePrepare") return chartTradePrepare();
    if (op == "labPin") return labPin(req);
    if (op == "unpin") {
        std::string sym = req.value("symbol", "");
        if (auto_ && auto_->running()) auto_->unpin(sym);
        else if (!AutoTrader::unpinSaved(cfg_.env, sym)) return {{"error", "no strategy of yours trades " + sym}};
        notice("Your strategy on " + sym + " stopped; an open position keeps its stop and is managed until it closes");
        return ok();
    }
    if (op == "oddsScan") {
        setWatchSettings(req);
        const auto& w = cfg_.autoTrade.watch;
        if (!oddsScan_.busy())
            oddsScan_.start(bybit::endpointsFor(cfg_.env).marketRest, w.count, w.list, w.tfIndex,
                            oddswatch::exits(w.stopMoves, w.pauseHours));
        return ok();
    }
    if (op == "oddsScanCancel") {
        oddsScan_.cancel();
        return ok();
    }
    if (op == "gainersScan") {
        setGainersSettings(req);
        const auto& g = cfg_.autoTrade.gainers;
        if (!gainersScan_.busy()) gainersScan_.startGainers(bybit::endpointsFor(cfg_.env).marketRest, g.count, g.list, g.minChance, g.stopMoves);
        return ok();
    }
    if (op == "gainersScanCancel") {
        gainersScan_.cancel();
        return ok();
    }
    if (op == "echoStart") return echoStart(req);
    if (op == "echoStop") return echoStop();
    if (op == "echoPause") return echoPause();
    if (op == "echoStatus") return echoJson();
    if (op == "echoSettings") {
        setEchoSettings(req);
        return ok();
    }
    if (op == "echoRebalance") {
        if (!echo_ || !echo_->running()) return {{"error", "Start the Echo trader first."}};
        echo_->rebalanceNow();
        notice("The Echo trader rebalances now");
        return ok();
    }
    if (op == "echoPreview") {
        setEchoSettings(req);
        double money = cfg_.echo.budget;
        if (echo_ && echo_->running()) money = echo_->status().trading;
        const Account a = broker_->account();
        if (a.valid && a.equity > 0) money = std::min(money, a.equity);
        if (!echoPreview_.busy()) echoPreview_.start(bybit::endpointsFor(cfg_.env).marketRest, cfg_.echo, money);
        return ok();
    }
    if (op == "echoPreviewCancel") {
        echoPreview_.cancel();
        return ok();
    }
    if (op == "gainersStart") return gainersStart(req);
    if (op == "gainersStop") return gainersStop();
    if (op == "gainersStopNow") return gainersStopNow();
    if (op == "gainersStatus") return gainersJson();
    if (op == "gainersSettings") {
        setGainersSettings(req);
        return ok();
    }
    if (op == "oddsWatchStart") return oddsWatchStart(req);
    if (op == "oddsWatchStop") return oddsWatchStop();
    if (op == "oddsStopNow") return oddsStopNow();
    if (op == "oddsStatus") return oddsJson();
    if (op == "oddsSettings") {
        setWatchSettings(req);
        return ok();
    }
    if (op == "autoStatus") return autoJson();
    if (op == "autoScan") {
        if (!scanner_.busy()) {
            scanResult_.reset();
            scanCache_ = nullptr;
            std::remove((dataDir() + "/scan_last.json").c_str());
            scanner_.start(bybit::endpointsFor(cfg_.env).marketRest, scanSettingsFrom(cfg_, broker_->account().equity), aiRequest(cfg_), aiName(cfg_));
        }
        return ok();
    }
    if (op == "autoScanCancel") {
        scanner_.cancel();
        return ok();
    }
    if (op == "autoRescan") {
        if (auto_) auto_->requestRescan();
        return ok();
    }
    if (op == "autoResume") {
        if (auto_) auto_->resumePair(req.value("symbol", "*"));
        return ok();
    }
    if (op == "autoResetHwm") {
        if (auto_) auto_->resetHighWater();
        return ok();
    }
    if (op == "alerts") {
        // Trades, problems and daily summaries after `since` (the phone shows them as notifications).
        json items = json::array();
        for (const auto& it : feed::since(req.value("since", static_cast<int64_t>(0)), 50))
            items.push_back({{"seq", it.seq}, {"time", it.time}, {"kind", it.kind}, {"text", it.text}});
        return {{"seq", feed::lastSeq()}, {"items", items}};
    }
    if (op == "log") {
        json arr = json::array();
        auto entries = Log::get().snapshot();
        size_t from = entries.size() > 150 ? entries.size() - 150 : 0;
        for (size_t i = from; i < entries.size(); ++i)
            arr.push_back({{"t", entries[i].time}, {"level", static_cast<int>(entries[i].level)}, {"text", entries[i].text}});
        return {{"log", arr}};
    }
    return {{"error", "unknown op " + op}};
}

json Engine::state() {
    const Instrument* ins = md_->currentInstrument();
    // The live stream fills the ticker; until it does (or if it cannot connect), use the polled list.
    Ticker t = md_->ticker();
    if (t.change24hPct == 0 && t.turnover24h == 0)
        if (const Ticker* polled = md_->tickerFor(md_->category(), md_->symbol())) t = *polled;
    const Instrument* lin = tradeInstrument(md_->symbol());
    double px = md_->lastPrice();
    Account a = broker_->account();
    json positions = json::array();
    for (const auto& p : broker_->positions()) {
        const Instrument* pi = tradeInstrument(p.symbol);
        positions.push_back({{"symbol", p.symbol}, {"size", p.size}, {"entry", p.entry}, {"mark", p.mark},
                             {"lev", p.leverage}, {"upnl", p.upnl}, {"liq", p.liqPrice}, {"sl", p.stopLoss},
                             {"tp", p.takeProfit}, {"margin", p.margin}, {"pd", priceDecimals(pi, p.entry)}});
    }
    json orders = json::array();
    int open = static_cast<int>(positions.size());
    for (const auto& o : broker_->openOrders()) {
        if (!o.reduceOnly) ++open;
        const Instrument* oi = tradeInstrument(o.symbol);
        orders.push_back({{"id", o.id}, {"symbol", o.symbol}, {"buy", o.side == Side::Buy}, {"limit", o.type == OrderType::Limit},
                          {"price", o.price}, {"qty", o.qty}, {"filled", o.filled}, {"reduceOnly", o.reduceOnly},
                          {"sl", o.stopLoss}, {"tp", o.takeProfit}, {"time", o.created}, {"pd", priceDecimals(oi, o.price)}});
    }
    const HeldReason held = heldReason(a, open);  // why less is available than the account holds
    json fills = json::array();
    auto fl = broker_->fills();
    for (size_t i = fl.size(); i-- > 0 && fills.size() < 40;) {
        const auto& f = fl[i];
        fills.push_back({{"time", f.time}, {"symbol", f.symbol}, {"buy", f.side == Side::Buy}, {"price", f.price},
                         {"qty", f.qty}, {"fee", f.fee}, {"pnl", f.realizedPnl}, {"note", f.note}});
    }
    json s = {
        {"env", static_cast<int>(cfg_.env)},
        {"symbol", md_->symbol()},
        {"cat", static_cast<int>(md_->category())},
        {"tf", md_->tfIndex()},
        {"pd", priceDecimals(ins, px)},
        {"last", px},
        {"chg", t.change24hPct},
        {"high", t.high24h},
        {"low", t.low24h},
        {"turnover", t.turnover24h},
        {"funding", t.fundingRate},
        {"mark", t.mark},
        {"tradable", lin != nullptr},
        {"qtyStep", lin ? lin->qtyStep : 0.0},
        {"qtyDecimals", lin ? decimalsOf(lin->qtyStepStr) : 3},
        {"minQty", lin ? lin->minOrderQty : 0.0},
        {"minNotional", lin ? lin->minNotional : 0.0},
        {"maxLev", lin ? lin->maxLeverage : 1.0},
        {"base", ins ? ins->base : std::string()},
        {"quote", ins ? ins->quote : std::string("USDT")},
        {"ws", md_->wsConnected()},
        {"wsStatus", md_->wsStatus()},
        {"loading", md_->loading()},
        {"marketError", md_->error()},  // not "error": that key means the command failed
        {"account", {{"valid", a.valid}, {"equity", a.equity}, {"available", a.available}, {"wallet", a.wallet},
                     {"upnl", a.upnl}, {"funding", a.funding}, {"error", a.error}, {"im", a.initialMargin},
                     {"locked", a.locked}, {"nonMargin", a.nonMargin}, {"nonMarginCoins", a.nonMarginCoins},
                     {"marginMode", a.marginMode}, {"heldTitle", held.title}, {"heldText", held.text}}},
        {"positions", positions},
        {"orders", orders},
        {"fills", fills},
        {"runner", {{"running", runner_.running()}, {"status", runner_.status()}, {"symbol", runner_.symbol()},
                    {"name", runner_.spec().name}, {"bars", runner_.source().shortLabel()}}},
        {"auto", {{"running", auto_ && auto_->running()}}},
        {"keepRunning", keepRunning_},
        {"odds", {{"running", odds_ && odds_->running()}, {"keepRunning", oddsKeepRunning_}}},
        {"gainers", {{"running", gainers_ && gainers_->running()}, {"keepRunning", gainersKeepRunning_}}},
        {"echo", {{"running", echo_ && echo_->running()}, {"keepRunning", echoKeepRunning_}}},
        {"aiEnabled", cfg_.aiEnabled},
        {"riskSetup", {{"on", cfg_.riskSetup.on}, {"mode", riskModeName(cfg_.riskSetup.mode)}, {"busy", riskTuner_.busy()}}},
        {"resumed", resumed_},
        {"aiTradeBusy", aiTrade_.busy.load()},
        {"ai", {{"busy", analyst_.busy()}, {"elapsed", analyst_.elapsed()}, {"name", aiName(cfg_)},
                {"count", analyses_.size()}, {"hasKey", !cfg_.aiApiKey.empty()}}},
        {"lab", {{"busy", lab_.busy()}, {"progress", lab_.progress()}, {"status", lab_.status()},
                 {"has", labResult_.has_value()}, {"bars", chartBarSource().label()}}},
        {"scan", {{"busy", scanner_.busy()}, {"progress", scanner_.progress()}, {"status", scanner_.status()}}},
        {"keyTest", *keyTest_},
        {"aiTest", *aiTest_},
        {"alertTest", *alertTest_},
        {"notice", notice_},
        {"noticeOk", noticeOk_},
        {"noticeId", noticeId_},
        {"confirmReal", cfg_.confirmRealOrders},
        {"paperBalance", paper_->startingBalance()},
        {"keys", {{"demo", keys_.keys[TradeEnv::Demo].valid()},
                  {"testnet", keys_.keys[TradeEnv::Testnet].valid()},
                  {"live", keys_.keys[TradeEnv::Live].valid()}}},
    };
    if (auto_ && auto_->running()) {
        AutoStatus st = auto_->status();
        int pinned = 0;
        for (const auto& x : st.slots) pinned += x.pinned;
        s["auto"] = {{"running", true}, {"phase", st.phase}, {"pairs", st.slots.size()}, {"pinned", pinned},
                     {"equity", st.account.equity}, {"tradesToday", st.tradesToday}};
    }
    if (odds_ && odds_->running()) {
        AutoStatus st = odds_->status();
        s["odds"] = {{"running", true}, {"keepRunning", oddsKeepRunning_}, {"phase", st.phase}, {"open", st.watchOpen},
                     {"taking", st.watch.on}};
    }
    if (gainers_ && gainers_->running()) {
        AutoStatus st = gainers_->status();
        s["gainers"] = {{"running", true}, {"keepRunning", gainersKeepRunning_}, {"phase", st.phase}, {"open", st.watchOpen},
                        {"taking", st.watch.on}};
    }
    if (echo_ && echo_->running()) {
        EchoStatus st = echo_->status();
        s["echo"] = {{"running", true}, {"keepRunning", echoKeepRunning_}, {"phase", st.phase}, {"open", st.holdings.size()},
                     {"value", st.value}, {"budget", st.settings.budget}, {"locked", st.locked}};
    }
    return s;
}

json Engine::markets(Category cat) {
    json arr = json::array();
    for (const auto& t : md_->tickers(cat)) {
        if (cat == Category::Spot && t.symbol.size() > 4 && t.symbol.substr(t.symbol.size() - 4) != "USDT" &&
            t.symbol.substr(t.symbol.size() - 4) != "USDC")
            continue;
        arr.push_back(tickerJson(t));
    }
    if (arr.empty() && cat != md_->category() && cat != Category::Linear) {
        // MarketData only polls the chart's category: load this one once in the background.
        static std::map<Category, double> asked;
        if (monoSeconds() - asked[cat] > 20) {
            asked[cat] = monoSeconds();
            // Switching the series would move the chart; instead ask for the list through
            // a short-lived REST client and keep it until the next look.
            auto rest = std::make_shared<bybit::Rest>(bybit::endpointsFor(cfg_.env).marketRest);
            exec_->post([this, rest, cat] {
                std::string err;
                auto list = rest->tickers(cat, &err);
                postToMain([this, list = std::move(list), cat] {
                    json a2 = json::array();
                    for (const auto& t : list) a2.push_back(tickerJson(t));
                    otherTickers_[static_cast<int>(cat)] = a2;
                });
            });
        }
        auto it = otherTickers_.find(static_cast<int>(cat));
        if (it != otherTickers_.end()) arr = it->second;
    }
    return {{"tickers", arr}, {"watchlist", cfg_.watchlist}};
}

json Engine::book() {
    json bids = json::array(), asks = json::array(), trades = json::array();
    for (const auto& l : md_->bids(20)) bids.push_back({l.price, l.size});
    for (const auto& l : md_->asks(20)) asks.push_back({l.price, l.size});
    size_t n = 0;
    for (const auto& t : md_->trades()) {
        if (n++ >= 40) break;
        trades.push_back({t.time, t.price, t.size, t.buy});
    }
    return {{"bids", bids}, {"asks", asks}, {"trades", trades}};
}

json Engine::placeOrder(const json& j) {
    std::string symbol = toUpper(j.value("symbol", md_->symbol()));
    const Instrument* ins = tradeInstrument(symbol);
    if (!ins) return {{"error", "Trading is for USDT perpetuals; " + symbol + " is not one (or not loaded yet)."}};
    OrderRequest req;
    req.symbol = symbol;
    req.side = j.value("side", "buy") == "sell" ? Side::Sell : Side::Buy;
    req.type = j.value("type", "market") == "limit" ? OrderType::Limit : OrderType::Market;
    req.price = j.value("price", 0.0);
    double px = req.type == OrderType::Limit && req.price > 0 ? req.price : md_->lastPrice();
    if (symbol != md_->symbol()) {
        if (const Ticker* t = md_->tickerFor(Category::Linear, symbol)) px = req.type == OrderType::Limit && req.price > 0 ? req.price : t->last;
    }
    if (!(px > 0)) return {{"error", "no price yet"}};
    double qty = j.value("qty", 0.0);
    if (j.contains("usdt")) qty = j.value("usdt", 0.0) / px;
    qty = floorToStep(qty, ins->qtyStep);
    if (qty < ins->minOrderQty) return {{"error", "size is below the minimum of " + fmt(ins->minOrderQty, decimalsOf(ins->qtyStepStr)) + " " + ins->base}};
    req.qty = qty;
    req.stopLoss = j.value("sl", 0.0);
    req.takeProfit = j.value("tp", 0.0);
    req.reduceOnly = j.value("reduceOnly", false);
    req.leverage = std::clamp(j.value("leverage", 0), 0, static_cast<int>(std::max(1.0, ins->maxLeverage)));
    req.tag = "manual";
    auto b = broker_;
    Instrument insCopy = *ins;
    int64_t ticket = nextTicket_++;
    orders_[ticket] = {};
    while (orders_.size() > 50) orders_.erase(orders_.begin());
    exec_->post([this, b, req, insCopy, ticket] {
        ActionResult r = b->placeOrder(req, insCopy);
        b->refresh();
        postToMain([this, r, ticket] {
            std::string text = r.message.empty() ? (r.ok ? "Order sent" : "Order failed") : r.message;
            if (auto it = orders_.find(ticket); it != orders_.end()) it->second = {true, r.ok, text};
            notice(r.ok ? text : "Order failed: " + text, r.ok);
        });
    });
    return {{"ok", true}, {"qty", qty}, {"ticket", ticket}};
}

json Engine::orderResult(const json& j) const {
    auto it = orders_.find(j.value("ticket", int64_t{0}));
    if (it == orders_.end()) return {{"error", "no such order"}};
    return {{"done", it->second.done}, {"ok", it->second.ok}, {"message", it->second.message}};
}

json Engine::settingsJson() const {
    const auto& a = cfg_.autoTrade;
    const auto& l = cfg_.autopilot.limits;
    json tfs = json::array();
    for (const auto& t : kTimeframes) tfs.push_back(t.label);
    return {
        {"ai", {{"name", cfg_.api.name}, {"baseUrl", cfg_.api.baseUrl}, {"model", cfg_.api.model}, {"jsonMode", cfg_.api.jsonMode},
                {"effort", cfg_.claude.effort}, {"extraBody", cfg_.api.extraBody}, {"hasKey", !cfg_.aiApiKey.empty()},
                {"keyHint", cfg_.aiApiKey.size() > 8 ? cfg_.aiApiKey.substr(0, 6) + "..." + cfg_.aiApiKey.substr(cfg_.aiApiKey.size() - 3) : std::string()},
                {"candles", cfg_.claude.candlesInPrompt}, {"timeout", cfg_.claude.timeoutSec}, {"isClaude", isAnthropicApi(cfg_.api.baseUrl)}}},
        {"limits", {{"maxPositionUsdt", l.maxPositionUsdt}, {"maxLeverage", l.maxLeverage}, {"maxRiskPerTradePct", l.maxRiskPerTradePct},
                    {"requireStopLoss", l.requireStopLoss}, {"maxTradesPerDay", l.maxTradesPerDay}, {"maxDailyLossPct", l.maxDailyLossPct},
                    {"minRewardRisk", l.minRewardRisk}, {"allowShorts", l.allowShorts}}},
        {"auto", {{"mode", modeKey(a.mode)}, {"tf", a.tfIndex}, {"bars", a.bars}, {"universe", a.universe},
                  {"minTurnover", a.minTurnoverMillions}, {"symbols", a.symbols}, {"pairs", a.pairs}, {"aiInScan", a.aiInScan},
                  {"useNews", a.useNews}, {"cryptoOnly", a.cryptoOnly}, {"rescanHours", a.rescanHours}, {"sizing", a.sizing},
                  {"maxTotalRiskPct", a.maxTotalRiskPct}, {"maxSameSideRiskPct", a.maxSameSideRiskPct},
                  {"maxPositionPctEquity", a.maxPositionPctEquity}, {"ddHalf", a.ddHalfPct}, {"ddQuarter", a.ddQuarterPct},
                  {"ddStop", a.ddStopPct}, {"watchdog", a.watchdog}, {"scanRules", bt::scanRulesId(a.rules)}, {"allTimeframes", a.allTimeframes},
                  {"trendOnly", a.rules != bt::ScanRules::All},  // for apps before 0.21.0
                  {"tailorPairs", a.tailorPairs}, {"fillUniverse", a.fillUniverse}, {"heikinAshi", a.searchHeikinAshi},
                  {"renko", a.searchRenko}, {"volume", a.searchVolume}, {"pulse", a.searchPulse},
                  {"compass", a.searchCompass}, {"tide", a.searchTide}, {"proof", a.searchProof},
                  {"odds", a.searchOdds},
                  {"scanPairs", auto_ && auto_->running() ? autoScanPairs_ : a.scanPairs}, {"capsOn", a.capsOn},
                  {"watchOn", a.watch.on}, {"watchCount", a.watch.count}, {"watchList", a.watch.list},
                  {"watchTf", a.watch.tfIndex}, {"watchMaxTrades", a.watch.maxTrades}, {"watchRiskPct", a.watch.riskPct},
                  {"watchMaxLeverage", a.watch.maxLeverage}, {"watchJoinOpen", a.watch.joinOpen}, {"watchCapsOn", a.watch.capsOn},
                  {"watchMaxTotalRisk", a.watch.maxTotalRiskPct}, {"watchMaxSideRisk", a.watch.maxSideRiskPct},
                  {"watchDailyLoss", a.watch.dailyLossPct}, {"watchStop", a.watch.stopMoves},
                  {"watchPause", a.watch.pauseHours},
                  {"gainersOn", a.gainers.on}, {"gainersCount", a.gainers.count}, {"gainersList", a.gainers.list},
                  {"gainersMaxTrades", a.gainers.maxTrades}, {"gainersRiskPct", a.gainers.riskPct},
                  {"gainersMaxLeverage", a.gainers.maxLeverage}, {"gainersCapsOn", a.gainers.capsOn},
                  {"gainersMaxTotalRisk", a.gainers.maxTotalRiskPct}, {"gainersMaxSideRisk", a.gainers.maxSideRiskPct},
                  {"gainersDailyLoss", a.gainers.dailyLossPct}, {"gainersMinChance", a.gainers.minChance},
                  {"gainersStop", a.gainers.stopMoves}, {"gainersTrail", a.gainers.trailMoves},
                  {"gainersHold", a.gainers.holdHours}, {"gainersPause", a.gainers.pauseHours}}},
        {"aiEnabled", cfg_.aiEnabled},
        {"riskSetup", {{"on", cfg_.riskSetup.on}, {"mode", riskModeKey(cfg_.riskSetup.mode)},
                       {"modeName", riskModeName(cfg_.riskSetup.mode)}, {"by", cfg_.riskSetup.lastBy}}},
        {"chart", {{"type", static_cast<int>(cfg_.chart.type)}, {"showVolume", cfg_.chart.showVolume},
                   {"showPositions", cfg_.chart.showPositions}, {"showBacktestTrades", cfg_.chart.showBacktestTrades},
                   {"showAiTrades", cfg_.chart.showAiTrades}, {"showAiLevels", cfg_.chart.showAiLevels}, {"showFills", cfg_.chart.showFills},
                   {"volumeEqual", cfg_.chart.volumeEqual}, {"volumeUseAverage", cfg_.chart.volumeUseAverage},
                   {"volumePerCandle", cfg_.chart.volumePerCandle}, {"volumeInUse", barVolume_},
                   {"renkoUseAtr", cfg_.chart.renkoUseAtr}, {"renkoAtrLength", cfg_.chart.renkoAtrLength},
                   {"renkoBox", cfg_.chart.renkoBox}, {"boxInUse", renkoBox_}, {"pulseSize", cfg_.chart.pulseSize},
                   {"pulsePctInUse", pulse::unitPct(pulseUnit_)}, {"indicators", [&] {
                       json arr = json::array();
                       for (const auto& i : cfg_.chart.indicators)
                           arr.push_back({{"uid", i.uid}, {"id", i.id}, {"label", ind::label(i)}, {"params", i.params},
                                          {"visible", i.visible}, {"color", argb(i.color)}});
                       return arr;
                   }()}}},
        {"alerts", {{"chatId", cfg_.alerts.telegramChatId}, {"hasToken", !cfg_.telegramToken.empty()},
                    {"trades", cfg_.alerts.trades}, {"problems", cfg_.alerts.problems}, {"daily", cfg_.alerts.daily}}},
        {"confirmReal", cfg_.confirmRealOrders},
        {"watchlist", cfg_.watchlist},
        {"timeframes", tfs},
    };
}

void Engine::applySettings(const json& j) {
    if (j.contains("ai")) {
        const auto& a = j["ai"];
        cfg_.api.name = a.value("name", cfg_.api.name);
        cfg_.api.baseUrl = trim(a.value("baseUrl", cfg_.api.baseUrl));
        cfg_.api.model = trim(a.value("model", cfg_.api.model));
        cfg_.api.jsonMode = std::clamp(a.value("jsonMode", cfg_.api.jsonMode), 0, 2);
        cfg_.api.extraBody = a.value("extraBody", cfg_.api.extraBody);
        cfg_.claude.effort = a.value("effort", cfg_.claude.effort);
        cfg_.claude.candlesInPrompt = std::clamp(a.value("candles", cfg_.claude.candlesInPrompt), 30, 500);
        cfg_.claude.timeoutSec = std::clamp(a.value("timeout", cfg_.claude.timeoutSec), 30, 900);
        cfg_.useApi = true;
    }
    if (j.contains("limits")) {
        const auto& l = j["limits"];
        auto& L = cfg_.autopilot.limits;
        L.maxPositionUsdt = std::max(1.0, l.value("maxPositionUsdt", L.maxPositionUsdt));
        L.maxLeverage = std::clamp(l.value("maxLeverage", L.maxLeverage), 1, 100);
        L.maxRiskPerTradePct = std::clamp(l.value("maxRiskPerTradePct", L.maxRiskPerTradePct), 0.05, 100.0);
        L.requireStopLoss = l.value("requireStopLoss", L.requireStopLoss);
        L.maxTradesPerDay = std::clamp(l.value("maxTradesPerDay", L.maxTradesPerDay), 1, 200);
        L.maxDailyLossPct = std::clamp(l.value("maxDailyLossPct", L.maxDailyLossPct), 0.1, 100.0);
        L.minRewardRisk = std::clamp(l.value("minRewardRisk", L.minRewardRisk), 0.0, 10.0);
        L.allowShorts = l.value("allowShorts", L.allowShorts);
        pushLimits();
    }
    if (j.contains("auto")) {
        const auto& a = j["auto"];
        auto& A = cfg_.autoTrade;
        std::string m = a.value("mode", std::string(modeKey(A.mode)));
        A.mode = m == "ai" ? AutoMode::AiDecides : m == "ai-check" ? AutoMode::RulesAiCheck : AutoMode::Rules;
        A.tfIndex = std::clamp(a.value("tf", A.tfIndex), 3, 10);
        A.bars = std::clamp(a.value("bars", A.bars), 1000, 20000);
        A.universe = std::clamp(a.value("universe", A.universe), 1, 100);
        A.minTurnoverMillions = std::max(0.0, a.value("minTurnover", A.minTurnoverMillions));
        A.symbols = a.value("symbols", A.symbols);
        A.pairs = std::clamp(a.value("pairs", A.pairs), 1, 20);
        A.aiInScan = a.value("aiInScan", A.aiInScan);
        A.useNews = a.value("useNews", A.useNews);
        A.cryptoOnly = a.value("cryptoOnly", A.cryptoOnly);
        A.rescanHours = std::clamp(a.value("rescanHours", A.rescanHours), 1.0, 720.0);
        A.sizing = std::clamp(a.value("sizing", A.sizing), 0, 2);
        A.maxTotalRiskPct = std::clamp(a.value("maxTotalRiskPct", A.maxTotalRiskPct), 0.1, 100.0);
        A.maxSameSideRiskPct = std::clamp(a.value("maxSameSideRiskPct", A.maxSameSideRiskPct), 0.1, 100.0);
        A.capsOn = a.value("capsOn", A.capsOn);
        A.maxPositionPctEquity = std::clamp(a.value("maxPositionPctEquity", A.maxPositionPctEquity), 1.0, 2000.0);
        A.ddHalfPct = std::clamp(a.value("ddHalf", A.ddHalfPct), 0.5, 90.0);
        A.ddQuarterPct = std::clamp(a.value("ddQuarter", A.ddQuarterPct), A.ddHalfPct, 95.0);
        A.ddStopPct = std::clamp(a.value("ddStop", A.ddStopPct), A.ddQuarterPct, 99.0);
        A.watchdog = a.value("watchdog", A.watchdog);
        if (a.contains("scanRules")) {
            A.rules = bt::scanRulesFrom(a.value("scanRules", std::string()), A.rules);
        } else if (a.contains("trendOnly")) {
            // Apps before 0.21.0 know only "Trend rules only": off is every strategy, back on is the
            // trend rules (they show it as on while the one rule trades every coin).
            if (!a.value("trendOnly", true)) A.rules = bt::ScanRules::All;
            else if (A.rules == bt::ScanRules::All) A.rules = bt::ScanRules::Trend;
        }
        A.allTimeframes = a.value("allTimeframes", A.allTimeframes);
        A.tailorPairs = std::clamp(a.value("tailorPairs", A.tailorPairs), 0, 20);
        A.fillUniverse = a.value("fillUniverse", A.fillUniverse);
        A.searchHeikinAshi = a.value("heikinAshi", A.searchHeikinAshi);
        A.searchRenko = a.value("renko", A.searchRenko);
        A.searchVolume = a.value("volume", A.searchVolume);
        A.searchPulse = a.value("pulse", A.searchPulse);
        A.searchCompass = a.value("compass", A.searchCompass);
        A.searchTide = a.value("tide", A.searchTide);
        A.searchProof = a.value("proof", A.searchProof);
        A.searchOdds = a.value("odds", A.searchOdds);
        setWatchSettings(a);
        setGainersSettings(a);
        const bool running = auto_ && auto_->running();
        bool scan = a.value("scanPairs", running ? autoScanPairs_ : A.scanPairs);
        A.scanPairs = scan;
        if (running && scan != autoScanPairs_) startAuto(scan);  // restart; pairs and positions carry over
        else pushLimits();
    }
    if (j.contains("aiEnabled") && j["aiEnabled"].is_boolean() && j["aiEnabled"].get<bool>() != cfg_.aiEnabled) {
        cfg_.aiEnabled = j["aiEnabled"].get<bool>();
        if (!cfg_.aiEnabled) analyst_.cancel();
        logInfo(cfg_.aiEnabled ? "AI turned on" : "AI turned off: no AI answers, scans and trading without the AI");
        // A running Auto Trader follows at once (its pairs and positions carry over).
        if (auto_ && auto_->running()) startAuto(autoScanPairs_);
    }
    if (j.contains("alerts")) {
        const auto& a = j["alerts"];
        cfg_.alerts.trades = a.value("trades", cfg_.alerts.trades);
        cfg_.alerts.problems = a.value("problems", cfg_.alerts.problems);
        cfg_.alerts.daily = a.value("daily", cfg_.alerts.daily);
    }
    if (j.contains("confirmReal")) cfg_.confirmRealOrders = j["confirmReal"].get<bool>();
}

json Engine::startAi(const json& j) {
    if (analyst_.busy()) return {{"error", "the AI is still answering the last question"}};
    if (cfg_.aiApiKey.empty()) return {{"error", "Add your " + aiName(cfg_) + " API key in Settings > AI first."}};
    bool strategy = j.value("strategy", false);
    if (md_->candles().size() < (strategy ? 100u : 30u)) return {{"error", "wait until the chart has loaded"}};
    std::string question = trim(j.value("question", ""));
    MarketSnapshot m = marketSnapshot();
    bool withAcct = j.value("includeAccount", true) && md_->category() == Category::Linear;
    AccountSnapshot a = accountSnapshot();
    ClaudeRequest req = aiRequest(cfg_);
    if (strategy) {
        std::vector<std::string> ids;
        for (const auto& d : ind::registry()) ids.push_back(d.id);
        req.timeoutSec = std::max(cfg_.claude.timeoutSec, 300);
        req.systemPrompt = strategySystemPrompt();
        req.jsonSchema = strategySchema(ids);
        req.prompt = buildStrategyPrompt(m, withAcct ? &a : nullptr, std::max(cfg_.claude.candlesInPrompt, 300), question);
        pendingCandles_ = m.candles;
        pendingTfSeconds_ = m.tf.seconds;
    } else {
        req.systemPrompt = analysisSystemPrompt();
        req.prompt = buildAnalysisPrompt(m, withAcct ? &a : nullptr, cfg_.claude.candlesInPrompt, question);
    }
    pendingQuestion_ = question;
    pendingSymbol_ = m.symbol;
    pendingTf_ = m.tf.label;
    pendingStrategy_ = strategy;
    analyst_.start(std::move(req));
    logAI("asking " + aiName(cfg_) + (strategy ? " for a strategy on " : " to analyze ") + m.symbol + " " + m.tf.label);
    return {{"ok", true}};
}

json Engine::analysesJson() const {
    json arr = json::array();
    for (size_t i = analyses_.size(); i-- > 0;) {
        const auto& a = analyses_[i];
        json o = {{"index", i},       {"time", a.time},         {"symbol", a.symbol},   {"tf", a.timeframe},
                  {"question", a.question}, {"text", a.text}, {"error", a.error},   {"seconds", a.seconds},
                  {"tokens", a.tokens}, {"isStrategy", a.isStrategy}, {"shown", static_cast<int>(i) == aiShown_}};
        if (a.strategy) {
            const Strategy& s = *a.strategy;
            json ex = json::array();
            for (const auto& e : s.examples)
                ex.push_back({{"long", e.isLong}, {"entryTime", e.entryTime}, {"entry", e.entry}, {"sl", e.stopLoss},
                              {"tp", e.takeProfit}, {"claimed", e.claimedOutcome}, {"note", e.note}, {"result", e.result},
                              {"r", e.rMultiple}, {"check", e.check}, {"matches", e.matchesClaim}});
            json lv = json::array();
            for (const auto& l : s.levels) lv.push_back({{"price", l.price}, {"label", l.label}});
            json inds = json::array();
            for (const auto& d : s.indicators) inds.push_back(d.id);
            ExampleStats st = exampleStats(s);
            o["strategy"] = {{"name", s.name}, {"summary", s.summary}, {"marketRead", s.marketRead}, {"rules", s.rules},
                             {"risks", s.risks}, {"examples", ex}, {"levels", lv}, {"indicators", inds},
                             {"setup", {{"bias", s.setup.bias}, {"trigger", s.setup.trigger}, {"entry", s.setup.entry},
                                        {"sl", s.setup.stopLoss}, {"tp", s.setup.takeProfit}}},
                             {"wins", st.wins}, {"losses", st.losses}, {"open", st.open}, {"invalid", st.invalid}, {"totalR", st.totalR}};
        }
        arr.push_back(o);
    }
    return {{"analyses", arr}, {"busy", analyst_.busy()}, {"elapsed", analyst_.elapsed()}, {"name", aiName(cfg_)}};
}

json Engine::startLab(const json& j) {
    if (lab_.busy()) return {{"ok", true}};
    bt::LabRequest req;
    req.source = chartBarSource();
    if (!req.source.complete())
        return {{"error", "The chart has no " +
                              std::string(req.source.kind == bt::BarSource::Kind::Renko   ? "Renko box"
                                          : req.source.kind == bt::BarSource::Kind::Pulse ? "pulse size"
                                                                                          : "volume per candle") +
                              " yet: wait until it shows its bars."}};
    int bars = std::clamp(j.value("bars", 3000), 500, 20000);
    int rounds = std::clamp(j.value("rounds", 0), 0, 2);
    if (rounds > 0 && !cfg_.aiEnabled) return {{"error", "AI is turned off: run the Lab without AI rounds, or turn AI on in Settings."}};
    if (rounds > 0 && cfg_.aiApiKey.empty()) return {{"error", "AI rounds need your AI API key (Settings > AI)."}};
    req.marketRest = bybit::endpointsFor(cfg_.env).marketRest;
    req.category = md_->category();
    req.symbol = md_->symbol();
    req.tf = md_->timeframe();
    req.bars = bars;
    const auto& c = md_->candles();
    if (c.size() > static_cast<size_t>(bars)) req.candles.assign(c.end() - bars - 1, c.end() - 1);
    req.aiRounds = rounds;
    req.ai = aiRequest(cfg_);
    req.aiName = aiName(cfg_);
    req.snapshot = marketSnapshot();
    req.idea = trim(j.value("idea", ""));
    // If the app is closed before it finishes, it starts again the next time the app opens.
    writeFile(dataDir() + "/lab_running.json",
              json{{"bars", bars}, {"rounds", rounds}, {"idea", req.idea}, {"symbol", req.symbol}, {"tf", req.tf.label}}.dump());
    lab_.start(std::move(req));
    labResult_.reset();
    logInfo("Strategy Lab started for " + md_->symbol() + " " + md_->timeframe().label);
    return {{"ok", true}};
}

json Engine::labJson() const {
    json o = {{"busy", lab_.busy()}, {"progress", lab_.progress()}, {"status", lab_.status()},
              {"bars", chartBarSource().label()}, {"symbol", md_->symbol()}, {"tf", md_->timeframe().label},
              {"has", labResult_.has_value()}, {"selected", labSelected_}, {"matchesChart", labMatchesChart()},
              {"runner", {{"running", runner_.running()}, {"status", runner_.status()}, {"name", runner_.spec().name},
                          {"symbol", runner_.symbol()}, {"log", runner_.log()}}}};
    if (!labResult_) return o;
    const auto& R = *labResult_;
    json entries = json::array();
    for (size_t i = 0; i < R.entries.size() && i < 60; ++i) {
        const auto& e = R.entries[i];
        entries.push_back({{"name", e.spec.name}, {"source", e.round > 0 ? e.spec.source : "built-in"},
                           {"validated", e.result.validated}, {"passesDev", e.result.passesDev},
                           {"beatsLuck", e.result.beatsLuck}, {"all", statsJson(e.result.all)},
                           {"train", statsJson(e.result.train)}, {"test", statsJson(e.result.test)}});
    }
    o["result"] = {{"symbol", R.symbol}, {"tf", R.timeframe}, {"error", R.error}, {"warnings", R.warnings},
                   {"aiNotes", R.aiNotes}, {"luck", R.luckThreshold}, {"funding", R.fundingIncluded},
                   {"bars", R.source.label()}, {"signalBars", R.signalBars}, {"candles", R.candles.size()},
                   {"from", R.candles.empty() ? 0.0 : R.candles.front().t}, {"to", R.candles.empty() ? 0.0 : R.candles.back().t},
                   {"buyHold", R.buyHoldPct}, {"buyHoldTest", R.buyHoldTestPct}, {"library", R.libraryCount},
                   {"aiCount", R.aiCount}, {"aiTokens", R.aiTokens}, {"entries", entries}};
    return o;
}

json Engine::labDetail(int index) const {
    if (!labResult_ || index < 0 || index >= static_cast<int>(labResult_->entries.size())) return {{"error", "no such result"}};
    const auto& R = *labResult_;
    const auto& e = R.entries[static_cast<size_t>(index)];
    const auto& r = e.result;
    json trades = json::array();
    for (size_t i = r.trades.size(); i-- > 0 && trades.size() < 80;) {
        const auto& t = r.trades[i];
        trades.push_back({{"long", t.isLong}, {"entryTime", t.entryTime}, {"exitTime", t.exitTime}, {"entry", t.entry},
                          {"exit", t.exit}, {"r", t.r}, {"pnl", t.pnl}, {"reason", t.reason}});
    }
    // Buy and hold on the same equity scale, for the chart.
    std::vector<double> hold;
    if (!R.candles.empty() && !r.equity.empty()) {
        double start = r.equity.front(), p0 = R.candles.front().c;
        for (size_t i = 0; i < R.candles.size() && i < r.equity.size(); ++i) hold.push_back(start * R.candles[i].c / p0);
    }
    int sig = 0;
    if (labMatchesChart()) sig = bt::Runner::signalNow(e.spec, *md_, R.source);
    return {{"index", index},
            {"name", e.spec.name},
            {"source", e.round > 0 ? e.spec.source : "built-in"},
            {"rules", bt::describe(e.spec)},
            {"verdict", r.verdict},
            {"validated", r.validated},
            {"passesDev", r.passesDev},
            {"holdoutOk", r.holdoutOk},
            {"beatsLuck", r.beatsLuck},
            {"robust", r.robust},
            {"robustShare", r.robustShare},
            {"foldNet", r.foldNet},
            {"foldsPositive", r.foldsPositive},
            {"luck", r.luckThreshold},
            {"train", statsJson(r.train)},
            {"test", statsJson(r.test)},
            {"all", statsJson(r.all)},
            {"split", r.equity.empty() ? 0.0 : static_cast<double>(r.splitBar) / static_cast<double>(r.equity.size())},
            {"equity", downsample(r.equity, 300)},
            {"hold", downsample(hold, 300)},
            {"trades", trades},
            {"signalNow", sig},
            {"matchesChart", labMatchesChart()},
            {"bars", R.source.label()}};
}

json Engine::startRunner(const json& j) {
    if (!labMatchesChart()) return {{"error", "Open the chart this backtest was made on first."}};
    if (labSelected_ < 0 || labSelected_ >= static_cast<int>(labResult_->entries.size())) return {{"error", "pick a strategy"}};
    const auto& e = labResult_->entries[static_cast<size_t>(labSelected_)];
    if (auto_ && auto_->running()) forgetKeepRunning();
    stopAuto("a Strategy Lab strategy is now trading");
    runner_.start(e.spec, *md_, broker_->account().equity, j.value("enterNow", false), labResult_->source);
    labNotice_ = "Running \"" + e.spec.name + "\" on " + envLabel(cfg_.env) + ".";
    notice(labNotice_);
    return {{"ok", true}};
}

json Engine::autoJson() const {
    std::optional<AutoStatus> st;
    if (auto_) st = auto_->status();
    else if (autoLast_) st = autoLast_;
    json o = {{"running", auto_ && auto_->running()}, {"env", static_cast<int>(cfg_.env)},
              {"scanning", auto_ && auto_->running() ? autoScanPairs_ : cfg_.autoTrade.scanPairs}, {"keepRunning", keepRunning_}};
    if (st) {
        json slots = json::array();
        for (const auto& s : st->slots) {
            slots.push_back({{"symbol", s.symbol},
                             {"tf", kTimeframes[static_cast<size_t>(std::clamp(s.tfIndex, 0, 12))].label},
                             {"bars", s.source.shortLabel()},
                             {"barsLong", s.source.label()},
                             {"strategy", s.spec.name},
                             {"rules", bt::describe(s.spec)},
                             {"state", s.state},
                             {"riskPct", s.riskPct},
                             {"every", s.every},
                             {"retiring", s.retiring},
                             {"pinned", s.pinned},
                             {"watch", s.watch},
                             {"paused", s.paused},
                             {"pauseReason", s.pauseReason},
                             {"trades", s.live.trades},
                             {"liveR", s.live.sumR},
                             {"open", s.open.active},
                             {"long", s.open.isLong},
                             {"train", statsJson(s.train)},
                             {"test", statsJson(s.test)},
                             {"verdict", s.verdict}});
        }
        json log = json::array();
        for (size_t i = st->log.size(); i-- > 0 && log.size() < 120;) log.push_back(st->log[i]);
        o["status"] = {{"phase", st->phase},
                       {"equity", st->account.equity},
                       {"available", st->account.available},
                       {"accountError", st->account.error},
                       {"dayStartEquity", st->dayStartEquity},
                       {"tradesToday", st->tradesToday},
                       {"haltedToday", st->haltedToday},
                       {"highWater", st->highWater},
                       {"drawdownPct", st->drawdownPct},
                       {"riskScale", st->riskScale},
                       {"drawdownStop", st->drawdownStop},
                       {"nextScanAt", st->nextScanAt},
                       {"restored", st->restored},
                       {"aiTokens", st->aiTokens},
                       {"aiValue", {{"signals", st->aiValue.signals}, {"rulesR", st->aiValue.rulesR}, {"withAiR", st->aiValue.withAiR},
                                    {"skipped", st->aiValue.skipped}, {"aiTrades", st->aiValue.aiTrades}, {"aiTradesR", st->aiValue.aiTradesR}}},
                       {"slots", slots},
                       {"log", log}};
        if (st->scan) o["status"]["scanNotes"] = st->scan->aiNotes;
    }
    const std::optional<bt::ScanResult>& scan = scanResult_ ? scanResult_ : (st && st->scan ? st->scan : std::optional<bt::ScanResult>{});
    if (scan) o["scan"] = scanJson(*scan);
    else if (!scanCache_.is_null()) o["scan"] = scanCache_;  // the last scan, from before the app restarted
    o["scanBusy"] = scanner_.busy();
    o["scanProgress"] = scanner_.progress();
    o["scanStatus"] = scanner_.status();
    json scanRows = json::array();
    json oddsScan = {{"busy", oddsScan_.busy()}, {"progress", oddsScan_.progress()}, {"status", oddsScan_.status()}};
    if (auto r = oddsScan_.result()) {
        for (const auto& row : r->rows) scanRows.push_back(oddswatch::toJson(row));
        oddsScan["tf"] = kTimeframes[static_cast<size_t>(r->tfIndex)].label;
        oddsScan["rows"] = scanRows;
        oddsScan["note"] = r->note;
        oddsScan["error"] = r->error;
        oddsScan["finishedAt"] = r->finishedAt;
    }
    o["oddsScan"] = oddsScan;
    return o;
}

json Engine::gainersJson() const {
    std::optional<AutoStatus> st;
    if (gainers_) st = gainers_->status();
    else if (gainersLast_) st = gainersLast_;
    const auto& g = cfg_.autoTrade.gainers;
    const bool running = gainers_ && gainers_->running();
    json o = {{"running", running},
              {"env", static_cast<int>(cfg_.env)},
              {"keepRunning", gainersKeepRunning_},
              {"taking", running && st && st->watch.on},
              {"settings",
               {{"on", g.on},
                {"count", g.count},
                {"list", g.list},
                {"maxTrades", g.maxTrades},
                {"riskPct", g.riskPct},
                {"maxLeverage", g.maxLeverage},
                {"capsOn", g.capsOn},
                {"maxTotalRisk", g.maxTotalRiskPct},
                {"maxSideRisk", g.maxSideRiskPct},
                {"dailyLoss", g.dailyLossPct},
                {"minChance", g.minChance},
                {"stopMoves", g.stopMoves},
                {"trailMoves", g.trailMoves},
                {"holdHours", g.holdHours},
                {"pauseHours", g.pauseHours}}},
              // What the study measured, for the screens to show beside the settings.
              {"measured",
               {{"baseChance", gainers::kBaseChance},
                {"devPct", 0.33},
                {"testPct", 0.18},
                {"winPct", 39},
                {"medianPct", -2.6},
                {"years", {{"2020", 0.30}, {"2021", 0.60}, {"2022", -0.11}, {"2023", -0.27}, {"2024", 0.69}, {"2025", 0.20}, {"2026", -0.18}}},
                {"calibration", json::array({json::array({"10-20%", 12.3}), json::array({"20-30%", 18.9}), json::array({"30%+", 26.5})})}}}};
    json markets = json::array();
    if (st) {
        for (const auto& s : st->slots) {
            markets.push_back({{"symbol", s.symbol},
                               {"state", s.state},
                               {"retiring", s.retiring},
                               {"open", s.open.active},
                               {"long", s.open.isLong},
                               {"entry", s.open.entry},
                               {"trades", s.live.trades},
                               {"wins", s.live.wins},
                               {"liveR", s.live.sumR},
                               {"restUntil", s.restUntil},
                               {"reading", s.odds ? oddswatch::toJson(*s.odds) : json(nullptr)}});
        }
        json log = json::array();
        for (size_t i = st->log.size(); i-- > 0 && log.size() < 120;) log.push_back(st->log[i]);
        o["status"] = {{"phase", st->phase},
                       {"equity", st->account.equity},
                       {"available", st->account.available},
                       {"accountError", st->account.error},
                       {"dayStartEquity", st->dayStartEquity},
                       {"tradesToday", st->tradesToday},
                       {"haltedToday", st->haltedToday},
                       {"open", st->watchOpen},
                       {"openRiskPct", st->openRiskPct},
                       {"note", st->watchNote},
                       {"log", log}};
    }
    o["markets"] = markets;
    json scan = {{"busy", gainersScan_.busy()}, {"progress", gainersScan_.progress()}, {"status", gainersScan_.status()}};
    if (auto r = gainersScan_.result()) {
        json rows = json::array();
        for (const auto& row : r->rows) rows.push_back(oddswatch::toJson(row));
        scan["rows"] = rows;
        scan["note"] = r->note;
        scan["error"] = r->error;
        scan["finishedAt"] = r->finishedAt;
    }
    o["scan"] = scan;
    return o;
}

json Engine::oddsJson() const {
    std::optional<AutoStatus> st;
    if (odds_) st = odds_->status();
    else if (oddsLast_) st = oddsLast_;
    const auto& w = cfg_.autoTrade.watch;
    const bool running = odds_ && odds_->running();
    json o = {{"running", running},
              {"env", static_cast<int>(cfg_.env)},
              {"keepRunning", oddsKeepRunning_},
              {"taking", running && st && st->watch.on},
              {"settings",
               {{"on", w.on},
                {"count", w.count},
                {"list", w.list},
                {"tfIndex", w.tfIndex},
                {"tf", kTimeframes[static_cast<size_t>(w.tfIndex)].label},
                {"maxTrades", w.maxTrades},
                {"riskPct", w.riskPct},
                {"maxLeverage", w.maxLeverage},
                {"joinOpen", w.joinOpen},
                {"capsOn", w.capsOn},
                {"maxTotalRisk", w.maxTotalRiskPct},
                {"maxSideRisk", w.maxSideRiskPct},
                {"dailyLoss", w.dailyLossPct},
                {"stopMoves", w.stopMoves},
                {"stopName", odds::stopName(w.stopMoves)},
                {"pauseHours", w.pauseHours}}}};
    json markets = json::array();
    if (st) {
        for (const auto& s : st->slots) {
            markets.push_back({{"symbol", s.symbol},
                               {"tf", kTimeframes[static_cast<size_t>(std::clamp(s.tfIndex, 0, 12))].label},
                               {"state", s.state},
                               {"retiring", s.retiring},
                               {"open", s.open.active},
                               {"long", s.open.isLong},
                               {"entry", s.open.entry},
                               {"trades", s.live.trades},
                               {"wins", s.live.wins},
                               {"liveR", s.live.sumR},
                               {"restUntil", s.restUntil},
                               {"odds", s.odds ? oddswatch::toJson(*s.odds) : json(nullptr)}});
        }
        json log = json::array();
        for (size_t i = st->log.size(); i-- > 0 && log.size() < 120;) log.push_back(st->log[i]);
        o["status"] = {{"phase", st->phase},
                       {"equity", st->account.equity},
                       {"available", st->account.available},
                       {"accountError", st->account.error},
                       {"dayStartEquity", st->dayStartEquity},
                       {"tradesToday", st->tradesToday},
                       {"haltedToday", st->haltedToday},
                       {"open", st->watchOpen},
                       {"openRiskPct", st->openRiskPct},
                       {"note", st->watchNote},
                       {"log", log}};
    }
    o["markets"] = markets;
    json oddsScan = {{"busy", oddsScan_.busy()}, {"progress", oddsScan_.progress()}, {"status", oddsScan_.status()}};
    if (auto r = oddsScan_.result()) {
        json rows = json::array();
        for (const auto& row : r->rows) rows.push_back(oddswatch::toJson(row));
        oddsScan["tf"] = kTimeframes[static_cast<size_t>(r->tfIndex)].label;
        oddsScan["rows"] = rows;
        oddsScan["note"] = r->note;
        oddsScan["error"] = r->error;
        oddsScan["finishedAt"] = r->finishedAt;
    }
    o["oddsScan"] = oddsScan;
    return o;
}

json Engine::scanJson(const bt::ScanResult& scan) const {
    json pairs = json::array();
    for (const auto& p : scan.pairs) {
        pairs.push_back({{"symbol", p.symbol},
                         {"tf", kTimeframes[static_cast<size_t>(std::clamp(p.tfIndex, 0, 12))].label},
                         {"bars", p.source.shortLabel()},
                         {"strategy", p.best.spec.name},
                         {"validated", p.best.result.validated},
                         {"picked", p.picked},
                         {"skip", p.skipReason},
                         {"aiKeep", p.aiKeep},
                         {"aiReason", p.aiReason},
                         {"riskPct", p.riskPct},
                         {"all", statsJson(p.best.result.all)},
                         {"train", statsJson(p.best.result.train)},
                         {"test", statsJson(p.best.result.test)},
                         {"series", p.seriesTested},
                         {"dayTurnover", p.dayTurnover},
                         {"verdict", p.best.result.verdict}});
    }
    return {{"timeframe", scan.timeframe}, {"everyCoin", scan.everyCoin}, {"pairs", pairs}, {"picks", scan.picks}, {"warnings", scan.warnings},
            {"error", scan.error}, {"aiNotes", scan.aiNotes}, {"finishedAt", scan.finishedAt}};
}

// ---------------------------------------------------------------------------
// What you were doing, kept across restarts
// ---------------------------------------------------------------------------

namespace {

json instrumentJson(const Instrument& i) {
    return {{"base", i.base}, {"quote", i.quote}, {"tickSizeStr", i.tickSizeStr}, {"qtyStepStr", i.qtyStepStr},
            {"tickSize", i.tickSize}, {"qtyStep", i.qtyStep}, {"minOrderQty", i.minOrderQty}, {"maxOrderQty", i.maxOrderQty},
            {"minNotional", i.minNotional}, {"maxLeverage", i.maxLeverage}, {"symbolType", i.symbolType}};
}

Instrument instrumentFrom(const std::string& symbol, const json& j) {
    Instrument i;
    i.symbol = symbol;
    i.status = "Trading";
    i.base = j.value("base", std::string());
    i.quote = j.value("quote", std::string("USDT"));
    i.tickSizeStr = j.value("tickSizeStr", i.tickSizeStr);
    i.qtyStepStr = j.value("qtyStepStr", i.qtyStepStr);
    i.tickSize = j.value("tickSize", i.tickSize);
    i.qtyStep = j.value("qtyStep", i.qtyStep);
    i.minOrderQty = j.value("minOrderQty", i.minOrderQty);
    i.maxOrderQty = j.value("maxOrderQty", i.maxOrderQty);
    i.minNotional = j.value("minNotional", i.minNotional);
    i.maxLeverage = j.value("maxLeverage", i.maxLeverage);
    i.symbolType = j.value("symbolType", std::string());
    return i;
}

std::optional<json> readJson(const std::string& path) {
    auto s = readFile(path);
    if (!s) return std::nullopt;
    try {
        return json::parse(*s);
    } catch (const std::exception& e) {
        logWarn(path + " could not be read: " + e.what());
        return std::nullopt;
    }
}

}  // namespace

const std::vector<std::string>& Engine::setupFiles() {
    // Relative to the folder given to init(): what makes up "your setup" (settings, keys, the
    // Auto Trader's pinned strategies and positions, the paper account, trading on/off and the
    // work shown in the app). The VPS server accepts exactly these names.
    static const std::vector<std::string> files = {
        "config/candlewick/config.json",         "config/candlewick/keys.json",
        "data/candlewick/keep_running.json",     "data/candlewick/paper_account.json",
        "data/candlewick/auto_state_paper.json", "data/candlewick/auto_state_demo.json",
        "data/candlewick/auto_state_testnet.json", "data/candlewick/auto_state_live.json",
        "data/candlewick/engine_session.json",   "data/candlewick/ai_trade.json",
        "data/candlewick/ai_history.json",       "data/candlewick/lab_result.json",
        "data/candlewick/scan_last.json",        "data/candlewick/journal.jsonl",
        // The Odds trader (server 0.9.1 and later): on or off, and its markets and open trades.
        "data/candlewick/odds_keep_running.json",
        "data/candlewick/odds_state_paper.json", "data/candlewick/odds_state_demo.json",
        "data/candlewick/odds_state_testnet.json", "data/candlewick/odds_state_live.json",
        // The Gainers trader (server 0.12.0 and later).
        "data/candlewick/gainers_keep_running.json",
        "data/candlewick/gainers_state_paper.json", "data/candlewick/gainers_state_demo.json",
        "data/candlewick/gainers_state_testnet.json", "data/candlewick/gainers_state_live.json",
        // The Echo trader (server 0.14.0 and later).
        "data/candlewick/echo_keep_running.json",
        "data/candlewick/echo_state_paper.json", "data/candlewick/echo_state_demo.json",
        "data/candlewick/echo_state_testnet.json", "data/candlewick/echo_state_live.json",
    };
    return files;
}

bool Engine::isOddsSetupFile(const std::string& rel) {
    return rel.find("/odds_") != std::string::npos;
}

bool Engine::isGainersSetupFile(const std::string& rel) {
    return rel.find("/gainers_") != std::string::npos;
}

bool Engine::isEchoSetupFile(const std::string& rel) {
    return rel.find("/echo_") != std::string::npos;
}

json Engine::exportSetup(bool withOdds, bool withGainers, bool withEcho) {
    // Hands trading over (to the VPS, or from it back to a phone): stop here first (without
    // forgetting that it was on, which travels in keep_running.json and odds_keep_running.json),
    // save everything, then return the files.
    const char* where = platform_ == "server" ? "moved to the phone" : "moved to the VPS";
    std::optional<std::string> keep = readFile(keepRunningPath());
    std::optional<std::string> oddsKeep = readFile(oddsKeepRunningPath());
    const bool trading = keepRunning_ || (auto_ && auto_->running());
    const bool oddsTrading = oddsKeepRunning_ || (odds_ && odds_->running());
    std::optional<std::string> gainersKeep = readFile(gainersKeepRunningPath());
    const bool gainersTrading = gainersKeepRunning_ || (gainers_ && gainers_->running());
    std::optional<std::string> echoKeep = readFile(echoKeepRunningPath());
    const bool echoTrading = echoKeepRunning_ || (echo_ && echo_->running());
    stopAuto(where);
    if (echo_ || echoKeepRunning_) {
        // Its positions stay open meanwhile (it rebalances once a day).
        stopEcho(std::string("trading ") + where);
        forgetEchoKeepRunning();
        if (!withEcho)
            logWarn(std::string("the Echo trader stopped: trading ") + where + "; the other side is too old to take it over, " +
                    "start it there after updating");
    }
    if (gainers_ || gainersKeepRunning_) {
        // Its open trades keep their stop on the exchange meanwhile.
        stopGainers(std::string("trading ") + where);
        forgetGainersKeepRunning();
        if (!withGainers)
            logWarn(std::string("the Gainers trader stopped: trading ") + where + "; the other side is too old to take it over, " +
                    "start it there after updating");
    }
    if (odds_ || oddsKeepRunning_) {
        // Its open trades keep their target and stop on the exchange meanwhile.
        stopOdds(std::string("trading ") + where);
        forgetOddsKeepRunning();
        if (!withOdds) logWarn(std::string("the Odds trader stopped: trading ") + where + "; the other side is too old to take it over, " +
                               "start it there after updating");
    }
    runner_.stop("moved to the VPS");
    forgetKeepRunning();  // this phone must not resume: the VPS trades from now on
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    saveSessionIfChanged();
    if (aiTrade_.dirty.exchange(false)) saveAiTradeJob();
    json files = json::object();
    size_t total = 0;
    for (const auto& rel : setupFiles()) {
        if (!withOdds && isOddsSetupFile(rel)) continue;
        if (!withGainers && isGainersSetupFile(rel)) continue;
        if (!withEcho && isEchoSetupFile(rel)) continue;
        std::optional<std::string> text = rel == "data/candlewick/keep_running.json"           ? keep
                                          : rel == "data/candlewick/odds_keep_running.json"    ? oddsKeep
                                          : rel == "data/candlewick/gainers_keep_running.json" ? gainersKeep
                                          : rel == "data/candlewick/echo_keep_running.json"    ? echoKeep
                                                                                                : readFile(filesDir_ + "/" + rel);
        if (!text) continue;
        // Big extras (a Lab run on many bars, a long journal) stay behind on slow connections.
        const bool essential = rel.find("config/") == 0 || rel.find("auto_state_") != std::string::npos ||
                               rel.find("odds_state_") != std::string::npos || rel.find("gainers_state_") != std::string::npos ||
                               rel.find("echo_state_") != std::string::npos ||
                               rel.find("keep_running") != std::string::npos ||
                               rel.find("paper_account") != std::string::npos;
        if (!essential && text->size() > 1'000'000) continue;
        total += text->size();
        files[rel] = *text;
    }
    const bool oddsMoves = oddsTrading && withOdds;
    const bool gainersMoves = gainersTrading && withGainers;
    const bool echoMoves = echoTrading && withEcho;
    logInfo(std::string("setup exported (") + where + ", " + std::to_string(files.size()) + " files, " + std::to_string(total / 1024) +
            " KB" + (trading ? ", the Auto Trader moves along" : "") + (oddsMoves ? ", the Odds trader moves along" : "") +
            (gainersMoves ? ", the Gainers trader moves along" : "") + (echoMoves ? ", the Echo trader moves along" : "") + ")");
    return {{"ok", true}, {"files", files}, {"trading", trading || oddsTrading || gainersTrading || echoTrading}, {"autoTrading", trading},
            {"oddsTrading", oddsTrading}, {"gainersTrading", gainersTrading}, {"echoTrading", echoTrading},
            {"env", static_cast<int>(cfg_.env)}, {"scanPairs", autoScanPairs_}};
}

void Engine::saveLabResult() const {
    if (!labResult_) return;
    writeFile(dataDir() + "/lab_result.json",
              bt::labResultToJson(*labResult_).dump(-1, ' ', false, json::error_handler_t::replace));
}

void Engine::saveAiTradeJob() {
    std::lock_guard lock(aiTrade_.mu);
    const std::string path = dataDir() + "/ai_trade.json";
    if ((aiTrade_.analysis < 0 && aiTrade_.chart.empty()) || aiTrade_.busy) return;
    json j = {{"analysis", aiTrade_.analysis}, {"chart", aiTrade_.chart}, {"bars", aiTrade_.bars},
              {"symbol", aiTrade_.symbol}, {"tfIndex", aiTrade_.tfIndex},
              {"notes", aiTrade_.notes}, {"error", aiTrade_.error}, {"started", aiTrade_.started}};
    if (aiTrade_.test) {
        const auto& t = *aiTrade_.test;
        bt::LabResult R;
        R.symbol = aiTrade_.symbol;
        R.candles = t.candles;
        R.entries = {t.entry};
        R.luckThreshold = t.luckThreshold;
        R.fundingIncluded = t.fundingIncluded;
        R.warnings = t.warnings;
        j["test"] = bt::labResultToJson(R, 1);
        j["ins"] = instrumentJson(t.ins);
    }
    writeFile(path, j.dump(-1, ' ', false, json::error_handler_t::replace));
}

void Engine::saveSessionIfChanged() {
    std::string s = json{{"labSelected", labSelected_}, {"aiShown", aiShown_}}.dump();
    if (s == savedSession_) return;
    if (writeFile(dataDir() + "/engine_session.json", s)) savedSession_ = s;
}

void Engine::loadSavedWork() {
    if (auto j = readJson(dataDir() + "/lab_result.json")) {
        std::string err;
        if (auto r = bt::labResultFromJson(*j, &err)) labResult_ = std::move(*r);
        else logWarn("the saved Strategy Lab result could not be restored: " + err);
    }
    if (auto j = readJson(dataDir() + "/scan_last.json")) scanCache_ = *j;
    if (auto j = readJson(dataDir() + "/lab_running.json")) {
        // Only once: if this run is what stopped the app, it is not started again and again.
        std::remove((dataDir() + "/lab_running.json").c_str());
        if (j->value("symbol", std::string()) == cfg_.symbol && j->value("tf", std::string()) == kTimeframes[static_cast<size_t>(cfg_.tfIndex)].label) {
            labRestart_ = *j;
            labRestartSince_ = monoSeconds();
        }
    }
    if (auto j = readJson(dataDir() + "/engine_session.json")) {
        labSelected_ = j->value("labSelected", 0);
        aiShown_ = j->value("aiShown", -1);
    }
    if (!labResult_ || labSelected_ < 0 || labSelected_ >= static_cast<int>(labResult_->entries.size())) labSelected_ = 0;
    if (aiShown_ >= static_cast<int>(analyses_.size())) aiShown_ = -1;
    savedSession_ = json{{"labSelected", labSelected_}, {"aiShown", aiShown_}}.dump();
    if (auto j = readJson(dataDir() + "/ai_trade.json")) {
        std::lock_guard lock(aiTrade_.mu);
        aiTrade_.analysis = j->value("analysis", -1);
        aiTrade_.chart = j->value("chart", std::string());
        aiTrade_.bars = std::clamp(j->value("bars", 3000), 300, 20000);
        aiTrade_.symbol = j->value("symbol", std::string());
        aiTrade_.tfIndex = std::clamp(j->value("tfIndex", 5), 0, 12);
        aiTrade_.notes = j->value("notes", std::string());
        aiTrade_.error = j->value("error", std::string());
        aiTrade_.started = j->value("started", false);
        aiTrade_.status = aiTrade_.error.empty() ? "done" : "stopped";
        if (j->contains("test")) {
            std::string err;
            auto R = bt::labResultFromJson((*j)["test"], &err);
            if (R && !R->entries.empty()) {
                bt::StrategyTest t;
                t.entry = std::move(R->entries[0]);
                t.candles = std::move(R->candles);
                t.luckThreshold = R->luckThreshold;
                t.fundingIncluded = R->fundingIncluded;
                t.warnings = R->warnings;
                t.ins = instrumentFrom(aiTrade_.symbol, j->value("ins", json::object()));
                aiTrade_.test = std::move(t);
            }
        }
        if (aiTrade_.analysis >= static_cast<int>(analyses_.size())) aiTrade_.analysis = -1;
    }
}

// ---------------------------------------------------------------------------
// Chart data
// ---------------------------------------------------------------------------

std::string Engine::chartKey() const {
    const auto& s = cfg_.chart;
    std::string key = std::to_string(md_->version()) + "|" + std::to_string(md_->seriesId()) + "|" +
                      std::to_string(static_cast<int>(s.type)) + "|" + std::to_string(s.showVolume) +
                      std::to_string(s.showPositions) + std::to_string(s.showBacktestTrades) + std::to_string(s.showAiTrades) +
                      std::to_string(s.showAiLevels) + std::to_string(s.showFills) + "|" + std::to_string(s.volumeEqual) +
                      std::to_string(s.volumeUseAverage) + std::to_string(s.volumePerCandle) + "|" + std::to_string(s.renkoUseAtr) +
                      std::to_string(s.renkoAtrLength) + std::to_string(s.renkoBox) + "|" + std::to_string(s.pulseSize) + "|";
    for (const auto& in : s.indicators) {
        key += in.id + ":" + std::to_string(in.uid) + (in.visible ? "v" : "h");
        for (double p : in.params) key += "," + std::to_string(p);
        key += ";";
    }
    key += "|lab" + std::to_string(labResult_ ? labResult_->finishedAt : 0) + ":" + std::to_string(labSelected_);
    key += "|ai" + std::to_string(aiShown_) + ":" + std::to_string(analyses_.size());
    key += "|ov" + std::to_string(overlayHash_);
    key += "|tc" + std::to_string(tradeChart_.on) + tradeChart_.symbol + std::to_string(tradeChart_.tfIndex) + tradeChart_.name;
    return key;
}

void Engine::rebuildChart() {
    // Positions, orders and fills change the drawing too: hash them once a second.
    double now = monoSeconds();
    if (now - lastOverlayCheck_ > 1.0) {
        lastOverlayCheck_ = now;
        uint64_t h = 1469598103934665603ull;
        auto mix = [&](double v) {
            uint64_t x;
            std::memcpy(&x, &v, sizeof(x));
            h = (h ^ x) * 1099511628211ull;
        };
        for (const auto& p : broker_->positionsFor(md_->symbol())) {
            mix(p.size); mix(p.entry); mix(p.stopLoss); mix(p.takeProfit); mix(p.liqPrice);
        }
        for (const auto& o : broker_->openOrders())
            if (o.symbol == md_->symbol()) { mix(o.price); mix(o.qty); }
        auto fl = broker_->fills();
        mix(static_cast<double>(fl.size()));
        overlayHash_ = h;
    }
    std::string key = chartKey();
    if (key == frameKey_) return;

    const auto& s = cfg_.chart;
    const auto& c = md_->candles();
    const Instrument* ins = md_->currentInstrument();
    ChartFrame f;
    std::vector<Candle> disp;
    std::vector<pulse::Info> pulseInfo;
    bool indexMode = false;
    std::string msg;
    const bool volumeMode = s.type == ChartType::VolumeCandles && s.volumeEqual;
    if (volumeMode) {
        indexMode = true;
        std::string vs = std::to_string(s.volumeUseAverage) + "/" + std::to_string(s.volumePerCandle);
        std::string vk = std::to_string(md_->seriesId()) + "|" + vs;
        if (vk != volumeKey_ || barVolume_ <= 0) {
            double vol = 0;
            if (!s.volumeUseAverage && s.volumePerCandle > 0) vol = s.volumePerCandle;
            else if (c.size() > 20) vol = ind::averageCandleVolume(std::vector<Candle>(c.begin(), c.end() - 1));
            barVolume_ = vol > 0 ? vol : 0;
            if (barVolume_ > 0) volumeKey_ = vk;
        }
        if (barVolume_ > 0) disp = ind::volumeCandles(c, barVolume_, nullptr, true);
        else if (c.size() > 20) msg = "No volume reported for this market, so there are no volume candles";
    } else if (s.type == ChartType::Renko) {
        indexMode = true;
        std::string rs = std::to_string(s.renkoUseAtr) + "/" + std::to_string(s.renkoAtrLength) + "/" + std::to_string(s.renkoBox);
        std::string rk = std::to_string(md_->seriesId()) + "|" + rs;
        if (rk != renkoKey_ || renkoBox_ <= 0) {
            double box = 0;
            if (!s.renkoUseAtr && s.renkoBox > 0) box = s.renkoBox;
            else if (c.size() > static_cast<size_t>(s.renkoAtrLength) + 2)
                box = ind::renkoAtrBox(std::vector<Candle>(c.begin(), c.end() - 1), s.renkoAtrLength);
            if (box > 0) {
                if (ins && ins->tickSize > 0) box = std::max(ins->tickSize, roundToStep(box, ins->tickSize));
                box = std::max(box, c.back().c * 0.0002);
                renkoBox_ = box;
                renkoKey_ = rk;
            } else {
                renkoBox_ = 0;
            }
        }
        if (renkoBox_ > 0) disp = ind::renko(c, renkoBox_);
        if (disp.empty() && c.size() > 20) msg = "No Renko bricks yet: price has not moved one box";
    } else if (s.type == ChartType::Pulse) {
        // The unit is fixed per symbol, timeframe and size, like the Renko box,
        // so the candles do not shift on every tick.
        indexMode = true;
        std::string pk = std::to_string(md_->seriesId()) + "|" + fmt(s.pulseSize, 2);
        if (pk != pulseKey_ || pulseUnit_ <= 0) {
            pulseUnit_ = c.size() > 20 ? pulse::unitFor(std::vector<Candle>(c.begin(), c.end() - 1), s.pulseSize) : 0;
            if (pulseUnit_ > 0) {
                pulseKey_ = pk;
                pulseSizeUsed_ = s.pulseSize;
            }
        }
        if (pulseUnit_ > 0) disp = pulse::build(c, pulseUnit_, nullptr, true, &pulseInfo);
        else if (c.size() > 20) msg = "No pulse candles: the price has not moved in this history";
    } else {
        disp = s.type == ChartType::HeikinAshi ? ind::heikinAshi(c) : c;
    }
    const size_t n = disp.size();
    // Indicators follow what is drawn for Renko, equal-volume and pulse candles, the real candles otherwise.
    const std::vector<Candle>& src = indexMode ? disp : c;

    f.data.reserve(n * 8);
    auto push = [&](auto get) {
        size_t off = f.data.size();
        for (const auto& k : disp) f.data.push_back(get(k));
        return off;
    };
    push([](const Candle& k) { return k.t; });
    push([](const Candle& k) { return k.o; });
    push([](const Candle& k) { return k.h; });
    push([](const Candle& k) { return k.l; });
    push([](const Candle& k) { return k.c; });
    push([](const Candle& k) { return k.v; });

    // The Proof chart: fair value, noise band, state and salience per bar,
    // the graded signals, the chart's own record, the cone and the verdict.
    json proofJ = nullptr;
    if (s.type == ChartType::Proof && n > 0) {
        // Its grades need history: fetch older bars until there are a few thousand.
        if (c.size() < 3000 && !md_->loading() && !md_->historyExhausted()) md_->loadOlder();
        proof::Output pr = proof::compute(disp);
        std::string lk = std::to_string(md_->seriesId()) + "|" + std::to_string(n);
        if (lk != proofLuckKey_) {
            proofLuck_ = proof::luckBaseline(disp);
            proofLuckKey_ = lk;
        }
        auto pushSeries = [&](const auto& v) {
            size_t off = f.data.size();
            for (auto x : v) f.data.push_back(std::isfinite(static_cast<double>(x)) ? static_cast<double>(x) : NAN);
            return off;
        };
        size_t fairOff = pushSeries(pr.fair), hiOff = pushSeries(pr.bandHi), loOff = pushSeries(pr.bandLo);
        size_t stOff = pushSeries(pr.state), salOff = pushSeries(pr.salience), strOff = pushSeries(pr.strength);
        // The best signal per bar and direction, strong or promising (some
        // evidence, not enough yet); the others are not worth drawing.
        json sigs = json::array();
        const proof::Settings ps;
        for (size_t a = 0; a < pr.signals.size();) {
            size_t b = a;
            const proof::Signal* best[2] = {nullptr, nullptr};
            for (; b < pr.signals.size() && pr.signals[b].bar == pr.signals[a].bar; ++b) {
                const auto& g = pr.signals[b];
                bool promising = g.samples >= ps.minSamples && g.t >= 1.0;
                if (!g.strong && !promising) continue;
                const proof::Signal*& slot = best[g.dir > 0 ? 0 : 1];
                if (!slot || g.t > slot->t) slot = &g;
            }
            for (const proof::Signal* g : best) {
                if (!g) continue;
                sigs.push_back({{"bar", g->bar}, {"dir", g->dir}, {"setup", proof::setupName(g->setup)}, {"n", g->samples},
                                {"win", g->winRate}, {"avgR", g->avgR}, {"t", g->t}, {"strong", g->strong},
                                {"entry", g->entry}, {"stop", g->stop}, {"target", g->target}, {"done", g->done},
                                {"r", g->outcomeR}, {"exit", g->exitBar}});
            }
            a = b;
        }
        const Candle& lastBar = disp.back();
        bool forming = lastBar.t + md_->timeframe().seconds > nowSeconds();
        proofJ = {{"fair", fairOff}, {"hi", hiOff}, {"lo", loOff}, {"state", stOff}, {"sal", salOff}, {"str", strOff},
                  {"signals", sigs},
                  {"ledger", {{"signals", pr.ledger.signals}, {"wins", pr.ledger.wins}, {"open", pr.ledger.open},
                              {"avgR", pr.ledger.avgR}, {"t", pr.ledger.t}}},
                  {"luck", {{"runs", proofLuck_.runs}, {"per1000", proofLuck_.strongPer1000}, {"finished", proofLuck_.finished},
                            {"wins", proofLuck_.wins}, {"avgR", proofLuck_.avgR}}},
                  {"cone", {{"mid", pr.coneMid}, {"lo50", pr.cone50Lo}, {"hi50", pr.cone50Hi}, {"lo90", pr.cone90Lo},
                            {"hi90", pr.cone90Hi}}},
                  {"coneTests", pr.coneTests}, {"cone50", pr.cone50Hit}, {"cone90", pr.cone90Hit},
                  {"verdict", pr.verdict}, {"forming", forming}, {"strongT", ps.strongT}, {"minSamples", ps.minSamples}};
    }

    // The Tide chart: the trend at every time scale in noise units, its
    // strength, the turns with their walk-forward record, luck and the verdict.
    json tideJ = nullptr;
    if (s.type == ChartType::Tide && n > 0) {
        // Its record needs history: fetch older bars until there are a few thousand.
        if (c.size() < 3000 && !md_->loading() && !md_->historyExhausted()) md_->loadOlder();
        const double barSec = md_->timeframe().seconds;
        const bool forming = disp.back().t + barSec > nowSeconds();
        const tide::Settings ts;
        tide::Output td = tide::compute(disp, ts, barSec, forming);
        std::string lk = std::to_string(md_->seriesId()) + "|" + std::to_string(n);
        if (lk != tideLuckKey_) {
            tideLuck_ = tide::luckBaseline(disp, ts);
            tideLuckKey_ = lk;
        }
        // The spectrum to one decimal, toward zero: all a screen shows, and a cell's level (it changes
        // at whole noise units) stays exact. A tick then changes only the values that really moved,
        // and the first frame over a slow connection is smaller (these rows compress to about 60%).
        json rows = json::array(), scales = json::array();
        for (int k = 0; k < tide::kScales; ++k) {
            rows.push_back(f.data.size());
            for (float v : td.z[k]) f.data.push_back(std::isfinite(v) ? std::trunc(v * 10.0) / 10.0 : NAN);
            scales.push_back({{"bars", tide::kScaleBars[k]}, {"label", tide::scaleText(tide::kScaleBars[k], barSec)}});
        }
        size_t strOff = f.data.size();
        for (double v : td.strength) f.data.push_back(std::isfinite(v) ? std::round(v * 1000.0) / 1000.0 : NAN);
        // Tide bars: each bar's own move in noise units, the same way.
        size_t barOff = f.data.size();
        for (float v : td.bar) f.data.push_back(std::isfinite(v) ? std::trunc(v * 10.0) / 10.0 : NAN);
        json sigs = json::array();
        for (const auto& g : td.signals)
            sigs.push_back({{"bar", g.bar}, {"dir", g.dir}, {"strength", g.strength}, {"entry", g.entry}, {"n", g.samples},
                            {"wins", g.wins}, {"avg", g.avgPct}, {"t", g.t}, {"strong", g.strong}, {"done", g.done},
                            {"pct", g.outcomePct}, {"exit", g.exitBar}});
        auto rec = [](const tide::Record& r) {
            return json{{"signals", r.signals}, {"finished", r.finished}, {"wins", r.wins}, {"avg", r.avgPct}, {"t", r.t}};
        };
        tideJ = {{"rows", rows}, {"str", strOff}, {"bar", barOff}, {"scales", scales}, {"band", {tide::kStrengthFirst, tide::kStrengthLast}},
                 {"signals", sigs}, {"all", rec(td.all)}, {"strong", rec(td.strong)}, {"up", rec(td.up)},
                 {"down", rec(td.down)}, {"tendency", td.tendency},
                 {"luck", {{"runs", tideLuck_.runs}, {"per1000", tideLuck_.turnsPer1000}, {"finished", tideLuck_.finished},
                           {"wins", tideLuck_.wins}, {"avg", tideLuck_.avgPct}, {"strongPer1000", tideLuck_.strongPer1000}}},
                 {"verdict", td.verdict}, {"forming", forming}, {"hold", ts.hold}, {"turnAt", ts.turnAt},
                 {"strongT", ts.strongT}, {"minSamples", ts.minSamples}, {"cost", ts.costPct}};
    }

    // The Compass chart: LONG, SHORT or NEUTRAL from the trend over 4 to 30 days,
    // each side calling only while its own paper record on these bars pays.
    json compassJ = nullptr;
    if (s.type == ChartType::Compass && n > 0) {
        const double barSec = md_->timeframe().seconds;
        // It reads 30 days and judges itself on the calls before now: up to a year of bars.
        const double want = std::clamp(86400.0 / barSec * 365, 3000.0, 12000.0);
        if (static_cast<double>(c.size()) < want && !md_->loading() && !md_->historyExhausted()) md_->loadOlder();
        const bool forming = disp.back().t + barSec > nowSeconds();
        compass::Settings cs;
        if (md_->category() == Category::Spot) cs.fundingPct8h = 0;  // no funding on spot
        compass::Output co = compass::compute(disp, barSec, cs, forming);
        std::string lk = std::to_string(md_->seriesId()) + "|" + std::to_string(n);
        if (lk != compassLuckKey_) {
            compassLuck_ = compass::luckBaseline(disp, barSec, cs);
            compassLuckKey_ = lk;
        }
        size_t readOff = f.data.size();
        for (float v : co.reading) f.data.push_back(std::isfinite(v) ? std::round(v * 100.0) / 100.0 : NAN);
        auto r2 = [](double v) { return std::round(v * 100.0) / 100.0; };
        json calls = json::array();
        for (const auto& k : co.calls)
            if (k.shown)
                calls.push_back({{"side", k.side}, {"start", k.start}, {"end", k.end}, {"entry", k.entry}, {"exit", k.exit},
                                 {"pct", r2(k.pnlPct)}, {"open", k.open}});
        auto rec = [&](const compass::Record& r) {
            return json{{"calls", r.calls}, {"wins", r.wins}, {"avg", r2(r.avgPct)}, {"t", r2(r.t)}, {"sum", r2(r.sumPct)}};
        };
        compassJ = {{"reading", readOff}, {"calls", calls}, {"record", rec(co.record)}, {"longs", rec(co.longs)},
                    {"shorts", rec(co.shorts)}, {"longOn", co.longOn}, {"shortOn", co.shortOn}, {"now", co.now},
                    {"nowPct", r2(co.nowPct)}, {"nowBars", co.nowBars}, {"follow", r2(co.followPct)}, {"hold", r2(co.holdPct)},
                    {"followDrop", r2(co.followDrop)}, {"holdDrop", r2(co.holdDrop)}, {"verdict", co.verdict},
                    {"reason", co.reason}, {"warm", co.warmBars}, {"spans", co.spanBars}, {"enterAt", cs.enterAt},
                    {"fee", cs.feePct}, {"funding", cs.fundingPct8h}, {"minCalls", cs.minCalls}, {"proveT", cs.proveT},
                    {"luck", {{"runs", compassLuck_.runs}, {"calls", compassLuck_.calls}, {"wins", compassLuck_.wins},
                              {"avg", r2(compassLuck_.avgPct)}, {"follow", r2(compassLuck_.followPct)}}},
                    {"forming", forming}};
    }

    // The Odds chart: calls very likely to come true (a near target before a far stop),
    // how often they did, and how often the same call came true at every bar.
    json oddsJ = nullptr;
    if (s.type == ChartType::Odds && n > 0) {
        const double barSec = md_->timeframe().seconds;
        // It reads 30 days and judges each side on its calls before now: up to a year of bars.
        const double want = std::clamp(86400.0 / barSec * 365, 3000.0, 12000.0);
        if (static_cast<double>(c.size()) < want && !md_->loading() && !md_->historyExhausted()) md_->loadOlder();
        const bool forming = disp.back().t + barSec > nowSeconds();
        // The chart uses the Odds trader's exits, so it shows the calls that trader makes.
        odds::Settings os = oddswatch::exits(cfg_.autoTrade.watch.stopMoves, cfg_.autoTrade.watch.pauseHours);
        if (md_->category() == Category::Spot) os.fundingPct8h = 0;
        odds::Output oo = odds::compute(disp, barSec, os, forming);
        size_t moveOff = f.data.size();
        for (float v : oo.move) f.data.push_back(std::isfinite(v) ? std::round(v * 1e5) / 1e5 : NAN);
        size_t longOff = f.data.size();
        for (float v : oo.chanceLong) f.data.push_back(std::isfinite(v) ? std::round(v * 1000.0) / 1000.0 : NAN);
        size_t shortOff = f.data.size();
        for (float v : oo.chanceShort) f.data.push_back(std::isfinite(v) ? std::round(v * 1000.0) / 1000.0 : NAN);
        auto r2 = [](double v) { return std::round(v * 100.0) / 100.0; };
        auto r3 = [](double v) { return std::round(v * 1000.0) / 1000.0; };
        json calls = json::array();
        int nowIdx = -1;
        for (size_t j = 0; j < oo.calls.size(); ++j) {
            const auto& k = oo.calls[j];
            if (!k.shown) continue;
            if (static_cast<int>(j) == oo.nowCall) nowIdx = static_cast<int>(calls.size());
            calls.push_back({{"side", k.side}, {"start", k.start}, {"end", k.end}, {"entry", k.entry}, {"target", k.target},
                             {"stop", k.stop}, {"chance", r3(k.chance)}, {"result", k.result}, {"open", k.open},
                             {"exit", k.exit}, {"pct", r2(k.pnlPct)}});
        }
        auto rec = [&](const odds::Record& r) {
            return json{{"calls", r.calls}, {"kept", r.kept}, {"broken", r.broken}, {"ended", r.ended}, {"avg", r2(r.avgPct)},
                        {"sum", r2(r.sumPct)}, {"t", r2(r.t)}, {"chance", r3(r.avgChance)}};
        };
        oddsJ = {{"move", moveOff}, {"long", longOff}, {"short", shortOff}, {"calls", calls}, {"now", oo.now},
                 {"nowCall", nowIdx}, {"record", rec(oo.record)}, {"longs", rec(oo.longs)}, {"shorts", rec(oo.shorts)},
                 {"longOn", oo.longOn}, {"shortOn", oo.shortOn},
                 {"chanceAll", {{"long", r3(oo.chanceAllLong)}, {"short", r3(oo.chanceAllShort)},
                                {"racesLong", oo.racesLong}, {"racesShort", oo.racesShort}}},
                 {"verdict", oo.verdict}, {"reason", oo.reason}, {"warm", oo.warmBars},
                 {"targetMoves", oo.targetMoves}, {"stopMoves", os.stopMoves}, {"stopName", odds::stopName(os.stopMoves)},
                 {"pauseHours", os.pauseHours}, {"restUntil", oo.restUntil}, {"callLong", r3(oo.callLong)},
                 {"callShort", r3(oo.callShort)}, {"taker", os.takerPct}, {"maker", os.makerPct}, {"slip", os.slipPct},
                 {"funding", os.fundingPct8h}, {"maxDays", os.maxDays}, {"minCalls", os.minCalls},
                 {"proveT", os.proveT}, {"forming", forming}};
    }

    // The Forecast chart: candles with their swings, breaks and Wyckoff phases, and a line to
    // where the weighted readings expect the price 1 to 8 bars ahead inside the 8-in-10 band.
    json forecastJ = nullptr;
    if (s.type == ChartType::Forecast && n > 0) {
        const double barSec = md_->timeframe().seconds;
        // 250 bars warm it up and its record needs more: a year of bars, at least 1500.
        const double want = std::clamp(86400.0 / barSec * 365, 1500.0, 6000.0);
        if (static_cast<double>(c.size()) < want && !md_->loading() && !md_->historyExhausted()) md_->loadOlder();
        const bool forming = disp.back().t + barSec > nowSeconds();
        // It reads closed bars only: work it out again when one closes.
        const size_t lastClosed = forming ? n - 2 : n - 1;
        std::string fk = std::to_string(md_->seriesId()) + "|" + std::to_string(n) + "|" + std::to_string(forming) + "|" +
                         (n >= 2 ? fmt(disp[lastClosed].c, 10) + "@" + fmt(disp[lastClosed].t, 0) : std::string());
        if (fk != forecastKey_) {
            forecast_ = forecast::compute(disp, forming);
            forecastKey_ = fk;
        }
        const forecast::Output& fo = forecast_;
        size_t phaseOff = f.data.size();
        for (size_t i = 0; i < n; ++i) f.data.push_back(i < fo.phase.size() ? fo.phase[i] : 0);
        size_t expOff = f.data.size();
        for (size_t i = 0; i < n; ++i) f.data.push_back(i < fo.expect4.size() && std::isfinite(fo.expect4[i]) ? fo.expect4[i] : NAN);
        size_t zOff = f.data.size();
        for (size_t i = 0; i < n; ++i) f.data.push_back(i < fo.z4.size() && std::isfinite(fo.z4[i]) ? std::round(fo.z4[i] * 1000.0) / 1000.0 : NAN);
        auto r2 = [](double v) { return std::round(v * 100.0) / 100.0; };
        auto r3 = [](double v) { return std::round(v * 1000.0) / 1000.0; };
        // Drawn marks: the last 3000 bars are plenty for a screen.
        const size_t keepFrom = n > 3000 ? n - 3000 : 0;
        json swings = json::array(), breaks = json::array(), events = json::array();
        for (const auto& w : fo.swings)
            if (w.bar >= keepFrom) swings.push_back({{"b", w.bar}, {"p", w.price}, {"h", w.high}, {"l", w.label}});
        for (const auto& k : fo.breaks)
            if (k.bar >= keepFrom) breaks.push_back({{"f", k.from}, {"b", k.bar}, {"p", k.level}, {"d", k.dir}, {"c", k.choch}});
        for (const auto& e : fo.events)
            if (e.bar >= keepFrom) events.push_back({{"b", e.bar}, {"k", e.kind}, {"p", e.price}, {"n", forecast::eventName(e.kind)}});
        json path = json::array(), lo = json::array(), hi = json::array(), chance = json::array();
        for (int k = 0; k < forecast::kAhead; ++k) {
            path.push_back(fo.path[k]);
            lo.push_back(fo.lo[k]);
            hi.push_back(fo.hi[k]);
            chance.push_back(r3(fo.chance[k]));
        }
        json groups = json::array(), top = json::array();
        for (const auto& g : fo.groups) groups.push_back({{"name", g.name}, {"v", r3(g.value)}});
        for (const auto& g : fo.top) top.push_back({{"name", g.name}, {"v", r3(g.value)}});
        const auto& rc = fo.record;
        forecastJ = {{"phase", phaseOff}, {"expect", expOff}, {"z", zOff}, {"swings", swings}, {"breaks", breaks},
                     {"events", events}, {"ok", fo.ok}, {"from", fo.from}, {"base", fo.base}, {"sigma", fo.sigma},
                     {"path", path}, {"lo", lo}, {"hi", hi}, {"chance", chance}, {"z4", r3(fo.z[forecast::kJudge - 1])},
                     {"strength", fo.strength}, {"dir", fo.dir}, {"move", r2(fo.movePct)}, {"groups", groups}, {"top", top},
                     {"phaseNow", fo.phaseNow}, {"phaseName", forecast::phaseName(fo.phaseNow)}, {"trend", fo.trendNow},
                     {"lastBreak", fo.lastBreak}, {"lastChoch", fo.lastChoch},
                     {"record", {{"n", rc.n}, {"hits", rc.hits}, {"inBand", rc.inBand}, {"strongN", rc.strongN},
                                 {"strongHits", rc.strongHits}}},
                     {"verdict", fo.verdict}, {"ahead", forecast::kAhead}, {"judge", forecast::kJudge}, {"forming", forming}};
    }

    // Pulse candles: per candle, how it moved (conviction), the volume it took
    // (effort), how full it is, and how many real candles and seconds it took.
    json pulseJ = nullptr;
    if (s.type == ChartType::Pulse && n > 0 && pulseInfo.size() == n) {
        size_t zOff = f.data.size();
        for (const auto& in : pulseInfo) f.data.push_back(in.z);
        size_t effOff = f.data.size();
        for (const auto& in : pulseInfo) f.data.push_back(in.effort);
        size_t fillOff = f.data.size();
        for (const auto& in : pulseInfo) f.data.push_back(in.move);
        size_t cntOff = f.data.size();
        for (const auto& in : pulseInfo) f.data.push_back(static_cast<double>(in.last - in.first + 1));
        size_t durOff = f.data.size();
        for (const auto& in : pulseInfo) f.data.push_back(in.last < c.size() ? c[in.last].t + md_->timeframe().seconds - c[in.first].t : 0);
        pulse::Character ch = n > 1 ? pulse::character(disp, n - 1) : pulse::Character{};
        // The comparison with ordinary candles: once per closed candle, not per tick.
        std::string qk = pulseKey_ + "|" + std::to_string(c.size());
        if (qk != pulseQualityKey_) {
            pulseQuality_ = pulse::quality(std::vector<Candle>(c.begin(), c.end() - 1), pulseUnit_);
            pulseQualityKey_ = qk;
        }
        const pulse::Quality& q = pulseQuality_;
        pulseJ = {{"z", zOff}, {"effort", effOff}, {"fill", fillOff}, {"count", cntOff}, {"dur", durOff},
                  {"size", pulseSizeUsed_}, {"unit", pulseUnit_}, {"pct", pulse::unitPct(pulseUnit_)},
                  {"character", {{"n", ch.n}, {"rate", ch.rate}, {"t", ch.t}, {"tendency", ch.tendency},
                                 {"text", pulse::characterText(ch)}}},
                  {"quality", {{"pulses", q.pulses}, {"clockPer", q.clockPer}, {"sizeVarPulse", q.sizeVarPulse},
                               {"sizeVarClock", q.sizeVarClock}, {"extremePulse", q.extremePulse},
                               {"extremeClock", q.extremeClock}, {"kurtPulse", q.kurtPulse}, {"kurtClock", q.kurtClock},
                               {"text", pulse::qualityText(q)}}}};
    }

    json lines = json::array(), bands = json::array(), panes = json::array(), paths = json::array();
    for (const auto& in : s.indicators) {
        if (!in.visible || n == 0) continue;
        const ind::IndicatorDef* def = ind::find(in.id);
        if (!def) continue;
        ind::Output out = def->compute(src, in.params, in.color);
        json idx = json::array();
        int first = static_cast<int>(lines.size());
        for (const auto& l : out.lines) {
            if (l.hidden || l.v.size() != src.size()) {
                idx.push_back(-1);
                continue;
            }
            size_t off = f.data.size();
            for (double v : l.v) f.data.push_back(std::isfinite(v) ? v : NAN);
            long signOff = -1;
            if (!l.sign.empty() && l.sign.size() == l.v.size()) {
                signOff = static_cast<long>(f.data.size());
                for (int8_t sg : l.sign) f.data.push_back(sg);
            }
            idx.push_back(static_cast<int>(lines.size()));
            lines.push_back({{"uid", in.uid}, {"name", l.name}, {"label", ind::label(in)}, {"color", argb(l.color)}, {"draw", static_cast<int>(l.draw)},
                             {"width", l.width}, {"shift", l.shift}, {"off", off}, {"signOff", signOff}});
        }
        for (const auto& b : out.bands) {
            if (b.a < 0 || b.b < 0 || b.a >= static_cast<int>(idx.size()) || b.b >= static_cast<int>(idx.size())) continue;
            if (idx[static_cast<size_t>(b.a)] < 0 || idx[static_cast<size_t>(b.b)] < 0) continue;
            bands.push_back({{"a", idx[static_cast<size_t>(b.a)]}, {"b", idx[static_cast<size_t>(b.b)]},
                             {"above", argb(b.colorAbove)}, {"below", argb(b.colorBelow)}, {"pane", def->pane == ind::Pane::Overlay ? 0 : in.uid}});
        }
        if (def->pane == ind::Pane::Overlay && !out.paths.empty()) {
            // Drawings (chart patterns, Elliott counts): polylines over bar indices, with their
            // text and, for wave counts, a label at each point.
            json items = json::array();
            for (const auto& p : out.paths) {
                if (p.bar.empty() || p.bar.size() != p.price.size()) continue;
                bool ok = true;
                for (size_t k = 0; k < p.bar.size(); ++k) ok = ok && p.bar[k] < src.size() && std::isfinite(p.price[k]);
                if (!ok) continue;
                json it = {{"bar", p.bar}, {"price", p.price}, {"color", argb(p.color)}, {"width", p.width}};
                if (p.dashed) it["dashed"] = true;
                if (p.labels.size() == p.bar.size()) it["labels"] = p.labels;
                if (!p.text.empty()) {
                    it["text"] = p.text;
                    it["above"] = p.textAbove;
                }
                items.push_back(std::move(it));
            }
            paths.push_back({{"uid", in.uid}, {"label", ind::label(in)}, {"color", argb(out.pathColor)}, {"items", items}});
        }
        if (def->pane == ind::Pane::Separate) {
            json li = json::array();
            for (int k = first; k < static_cast<int>(lines.size()); ++k) li.push_back(k);
            panes.push_back({{"uid", in.uid}, {"name", ind::label(in)}, {"levels", out.levels}, {"min", out.fixedMin},
                             {"max", out.fixedMax}, {"lines", li}});
        } else {
            for (int k = first; k < static_cast<int>(lines.size()); ++k) lines[static_cast<size_t>(k)]["overlay"] = true;
        }
    }

    // Overlays: your position, stops, orders, fills, backtest trades and the AI's drawings.
    json priceLines = json::array(), markers = json::array(), trades = json::array();
    const int pd = priceDecimals(ins, c.empty() ? 0 : c.back().c);
    if (s.showPositions) {
        for (const auto& p : broker_->positionsFor(md_->symbol())) {
            bool L = p.size > 0;
            priceLines.push_back({{"price", p.entry}, {"label", std::string(L ? "LONG " : "SHORT ") + fmt(std::fabs(p.size), 4)},
                                  {"kind", L ? "long" : "short"}});
            if (p.stopLoss > 0) priceLines.push_back({{"price", p.stopLoss}, {"label", "SL"}, {"kind", "sl"}});
            if (p.takeProfit > 0) priceLines.push_back({{"price", p.takeProfit}, {"label", "TP"}, {"kind", "tp"}});
            if (p.liqPrice > 0) priceLines.push_back({{"price", p.liqPrice}, {"label", "LIQ"}, {"kind", "liq"}});
        }
        for (const auto& o : broker_->openOrders())
            if (o.symbol == md_->symbol() && o.price > 0)
                priceLines.push_back({{"price", o.price}, {"label", std::string(o.side == Side::Buy ? "BUY " : "SELL ") + fmt(o.qty, 4)},
                                      {"kind", "order"}});
    }
    if (s.showFills) {
        size_t k = 0;
        auto fl = broker_->fills();
        for (size_t i = fl.size(); i-- > 0 && k < 60;)
            if (fl[i].symbol == md_->symbol()) {
                markers.push_back({{"t", fl[i].time}, {"price", fl[i].price}, {"buy", fl[i].side == Side::Buy}});
                ++k;
            }
    }
    // The strategy of the trade opened from the Trade tab, on its own chart.
    updateTradeChartTrades(c);
    const bool tradeChartHere = tradeChart_.on && md_->symbol() == tradeChart_.symbol && md_->tfIndex() == tradeChart_.tfIndex;
    if (tradeChartHere && s.showBacktestTrades)
        for (const auto& t : tradeChart_.trades) trades.push_back(t);
    if (!tradeChartHere && s.showBacktestTrades && labMatchesChart() && labSelected_ >= 0 &&
        labSelected_ < static_cast<int>(labResult_->entries.size())) {
        const auto& tr = labResult_->entries[static_cast<size_t>(labSelected_)].result.trades;
        for (size_t i = 0; i < tr.size(); ++i) {
            const auto& t = tr[i];
            trades.push_back({{"et", t.entryTime}, {"ep", t.entry}, {"xt", t.exitTime}, {"xp", t.exit}, {"sl", t.initialStop},
                              {"tp", t.target}, {"long", t.isLong}, {"win", t.pnl > 0},
                              {"label", "#" + std::to_string(i + 1) + " " + (t.isLong ? "L " : "S ") + fmt(t.r, 1) + "R"}});
        }
    }
    if (aiShown_ >= 0 && aiShown_ < static_cast<int>(analyses_.size())) {
        const auto& a = analyses_[static_cast<size_t>(aiShown_)];
        if (a.strategy && a.symbol == md_->symbol() && a.timeframe == md_->timeframe().label) {
            if (s.showAiLevels)
                for (const auto& l : a.strategy->levels) priceLines.push_back({{"price", l.price}, {"label", l.label}, {"kind", "ai"}});
            if (s.showAiTrades)
                for (size_t i = 0; i < a.strategy->examples.size(); ++i) {
                    const auto& e = a.strategy->examples[i];
                    if (e.entryTime <= 0) continue;
                    trades.push_back({{"et", e.entryTime}, {"ep", e.entry},
                                      {"xt", e.resultTime > 0 ? e.resultTime : e.entryTime + md_->timeframe().seconds * 10.0},
                                      {"xp", e.resultPrice > 0 ? e.resultPrice : e.entry}, {"sl", e.stopLoss}, {"tp", e.takeProfit},
                                      {"long", e.isLong}, {"win", e.result > 0}, {"ai", true},
                                      {"label", "AI #" + std::to_string(i + 1) + (e.result > 0 ? " won" : e.result < 0 ? " lost" : "")}});
                }
        }
    }
    (void)pd;

    json header = {{"symbol", md_->symbol()},
                   {"tf", md_->timeframe().label},
                   {"tfSec", md_->timeframe().seconds},
                   {"series", md_->seriesId()},
                   {"type", static_cast<int>(s.type)},
                   {"indexMode", indexMode},
                   {"volumeMode", volumeMode},
                   {"n", n},
                   {"real", c.size()},
                   {"pd", priceDecimals(ins, c.empty() ? 0 : c.back().c)},
                   {"box", renkoBox_},
                   {"barVolume", barVolume_},
                   {"showVolume", s.showVolume},
                   {"msg", msg.empty() ? (md_->error().empty() ? (md_->loading() ? "Loading " + md_->symbol() + "..." : std::string())
                                                                : md_->error())
                                       : msg},
                   {"loading", md_->loading()},
                   {"exhausted", md_->historyExhausted()},
                   {"lines", lines},
                   {"bands", bands},
                   {"paths", paths},
                   {"panes", panes},
                   {"priceLines", priceLines},
                   {"markers", markers},
                   {"trades", trades},
                   {"strategy", tradeChartHere ? json{{"role", tradeChart_.role}, {"name", tradeChart_.name},
                                                      {"bars", tradeChart_.bars}, {"summary", tradeChart_.summary},
                                                      {"verdict", tradeChart_.verdict}}
                                               : json()},
                   {"proof", proofJ},
                   {"pulse", pulseJ},
                   {"tide", tideJ},
                   {"compass", compassJ},
                   {"odds", oddsJ},
                   {"forecast", forecastJ},
                   {"last", md_->lastPrice()}};
    f.header = header.dump(-1, ' ', false, json::error_handler_t::replace);
    {
        std::lock_guard lock(chartMu_);
        frame_ = std::move(f);
        frameKey_ = key;
    }
    ++chartVersion_;
}

}  // namespace cw
