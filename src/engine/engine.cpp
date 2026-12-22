#include "engine/engine.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ai/prompt.hpp"
#include "auto/flow_trader.hpp"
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

// 60 -> "01:00"
std::string timeOfDay(int minute) {
    char b[16];
    std::snprintf(b, sizeof b, "%02d:%02d", (minute / 60) % 24, minute % 60);
    return b;
}

void ensureDir(const std::string& p) { ::mkdir(p.c_str(), 0700); }

}  // namespace

Engine& Engine::get() {
    static Engine* e = new Engine();  // never destroyed: the process ends with it
    return *e;
}

namespace {
std::string strategyKeepPath() { return dataDir() + "/flow_keep_running.json"; }
std::string compareKeepPath() { return dataDir() + "/compare_keep_running.json"; }
}  // namespace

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
    logInfo("Candlewick " + (platform_ == "server" ? std::string("server") : "for " + platform_) + " started");
    migrateOldStrategies();
    resumeStrategyIfWanted();
    if (readFile(compareKeepPath())) startCompare();
    th_ = std::thread([this] { loop(); });
}

void Engine::shutdown() {
    if (!started_.load() || quit_.load()) return;
    auto done = std::make_shared<std::promise<void>>();
    auto fut = done->get_future();
    runOnEngine([this, done] {
        // Trading pauses but flow_keep_running.json stays: the next start carries on.
        if (strategy_) {
            strategyLast_ = strategy_->status();
            strategy_->stop(false);
            strategy_.reset();
        }
        stopCompare(false);
        saveConfig(cfg_);
        savedConfig_ = serializeConfig(cfg_);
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
            pollAi();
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
    stopStrategy("trading environment changed");
    strategyLast_.reset();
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
    TradeChart tc;
    tc.symbol = symbol;
    tc.tfIndex = cfg_.tfIndex;
    std::optional<EchoStatus> st = strategy_ ? std::optional<EchoStatus>(strategy_->status()) : strategyLast_;
    for (const auto& h : st ? st->holdings : std::vector<EchoHolding>{}) {
        if (h.symbol != symbol || h.qty == 0) continue;
        // The strategy's position: its daily candles (it trades daily closes).
        const double mark = h.mark > 0 ? h.mark : h.entry;
        tc.role = "Strategy";
        tc.name = "daily long/short book";
        tc.tfIndex = 10;
        tc.summary = std::string(h.qty > 0 ? "long " : "short ") + fmt(std::fabs(h.qty * mark), 2) + " USDT of its " + fmt(st->value, 2) +
                     " (target " + fmt(std::fabs(h.target * st->trading), 2) + ")";
    }
    changeSeries(Category::Linear, symbol, tc.tfIndex);
    tc.on = !tc.role.empty();
    tradeChart_ = std::move(tc);
    return {{"ok", true}, {"symbol", symbol}, {"tf", kTimeframes[static_cast<size_t>(tradeChart_.tfIndex)].label},
            {"type", static_cast<int>(cfg_.chart.type)}, {"role", tradeChart_.role}, {"strategy", tradeChart_.name}, {"bars", ""}};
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
    if (strategy_ && !strategy_->running() && strategy_->finished()) {
        // It closed its positions as asked and stopped.
        strategyLast_ = strategy_->status();
        strategy_.reset();
        forgetStrategyRunning();
        notice("The strategy closed its positions and stopped");
    }
    if (strategyOn_ && !quit_ && (!strategy_ || !strategy_->running()) && now - lastRestart_ > 60.0) {
        lastRestart_ = now;
        logWarn("the strategy had stopped; restarting it (it stays on until you stop it)");
        startStrategy();
    }
    if (compareOn_ && !quit_ && !(compare_[0] && compare_[0]->running() && compare_[1] && compare_[1]->running()) && now - lastCompareRestart_ > 60.0) {
        lastCompareRestart_ = now;
        logWarn("the paper comparison had stopped; restarting it");
        startCompare();
    }
    if (broker_->env() != TradeEnv::Paper && now - lastRefresh_ > 3.0) requestRefresh();
    if (now - lastSave_ > 5.0) {
        lastSave_ = now;
        std::string s = serializeConfig(cfg_);
        if (s != savedConfig_) {
            saveConfig(cfg_);
            savedConfig_ = s;
        }
    }
    pruneOldPositions();
}

std::unique_ptr<EchoTrader> Engine::makeStrategy() {
    return std::make_unique<EchoTrader>(broker_, bybit::endpointsFor(cfg_.env).marketRest, cfg_, cfg_.flow, flow::book());
}

void Engine::stopStrategy(const std::string& reason) {
    if (!strategy_) return;
    if (strategy_->running() && !reason.empty()) logInfo("strategy stopped: " + reason);
    strategyLast_ = strategy_->status();
    strategy_->stop();
    strategy_.reset();
}

void Engine::startStrategy() {
    stopStrategy("");
    strategy_ = makeStrategy();
    strategy_->start();
    strategyLast_.reset();
    // Survives the app being closed, killed or the phone restarting, until you stop it.
    writeFile(strategyKeepPath(), json{{"env", static_cast<int>(cfg_.env)}, {"since", nowSeconds()}}.dump());
    strategyOn_ = true;
    logInfo(std::string("strategy started on ") + envLabel(cfg_.env));
}

void Engine::forgetStrategyRunning() {
    std::remove(strategyKeepPath().c_str());
    strategyOn_ = false;
}

void Engine::resumeStrategyIfWanted() {
    auto text = readFile(strategyKeepPath());
    if (!text) return;
    TradeEnv env = cfg_.env;
    try {
        env = static_cast<TradeEnv>(std::clamp(json::parse(*text).value("env", 0), 0, 3));
    } catch (...) {
        forgetStrategyRunning();
        return;
    }
    if (env != cfg_.env) switchEnv(env);
    if (env != TradeEnv::Paper && !keys_.keys[env].valid())
        logWarn(std::string(envLabel(env)) + ": no API keys on " + deviceWord() + " any more; the strategy cannot trade until you add them");
    startStrategy();
    logWarn(std::string("the strategy resumed after ") + appWord() + " restarted (" + envLabel(env) + ")");
    feed::publish(1, std::string("[") + envLabel(env) + "] Strategy resumed after " + appWord() + " restarted");
}

// ---------------------------------------------------------------------------
// Positions of the strategies this app had before 0.21.0
// ---------------------------------------------------------------------------

namespace {
std::string oldPositionsPath() { return dataDir() + "/old_positions.json"; }
const char* envKey(TradeEnv e) {
    static const char* const kKeys[] = {"paper", "demo", "testnet", "live"};
    return kKeys[std::clamp(static_cast<int>(e), 0, 3)];
}
}  // namespace

// Once, after the update: the old traders do not start again, and what they left open is noted
// so the app can show it. Their files stay where they are.
void Engine::migrateOldStrategies() {
    int wasOn = 0;
    for (const char* f : {"keep_running", "odds_keep_running", "gainers_keep_running", "echo_keep_running"})
        wasOn += std::remove((dataDir() + "/" + f + ".json").c_str()) == 0;
    try {
        if (auto text = readFile(oldPositionsPath())) {
            oldPositions_ = json::parse(*text);
        } else {
            size_t n = 0;
            for (const char* env : {"paper", "demo", "testnet", "live"}) {
                std::set<std::string> held;
                for (const char* who : {"auto", "odds", "gainers", "echo"}) {
                    auto state = readFile(dataDir() + "/" + who + "_state_" + env + ".json");
                    const json j = state ? json::parse(*state, nullptr, false) : json();
                    if (!j.is_object()) continue;
                    const json slots = j.value("slots", json::array()), holdings = j.value("holdings", json::object());
                    for (const auto& s : slots)
                        if (s.value("open", json::object()).value("active", false)) held.insert(s.value("symbol", std::string()));
                    for (const auto& [symbol, h] : holdings.items())
                        if (h.value("qty", 0.0) != 0) held.insert(symbol);
                }
                held.erase(std::string());
                n += held.size();
                oldPositions_[env] = held;
            }
            writeFile(oldPositionsPath(), oldPositions_.dump());
            if (n) logWarn(std::to_string(n) + " positions of the removed strategies may still be open; the Strategy tab lists them");
        }
    } catch (const std::exception& e) {
        logWarn(std::string("could not read the positions of the removed strategies: ") + e.what());
        oldPositions_ = json::object();
    }
    if (!wasOn) return;
    const std::string text = "The old strategies were removed and do not trade any more. Check the Strategy tab for positions they left open.";
    notice(text, false);
    feed::publish(1, text);
}

std::vector<Position> Engine::openOldPositions() const {
    std::vector<Position> out;
    const json symbols = oldPositions_.value(envKey(cfg_.env), json::array());
    for (const auto& p : broker_->positions())
        if (p.size != 0 && std::find(symbols.begin(), symbols.end(), json(p.symbol)) != symbols.end()) out.push_back(p);
    return out;
}

// A symbol leaves the list for good once its position is closed.
void Engine::pruneOldPositions() {
    const Account a = broker_->account();
    json& symbols = oldPositions_[envKey(cfg_.env)];
    if (!a.valid || !a.error.empty() || !symbols.is_array() || symbols.empty()) return;
    json left = json::array();
    for (const auto& p : openOldPositions()) left.push_back(p.symbol);
    if (left.size() == symbols.size()) return;
    symbols = left;
    writeFile(oldPositionsPath(), oldPositions_.dump());
}

json Engine::oldPositionsJson() const {
    json arr = json::array();
    for (const auto& p : openOldPositions())
        arr.push_back({{"symbol", p.symbol}, {"usdt", p.size * (p.mark > 0 ? p.mark : p.entry)}, {"upnl", p.upnl}, {"stop", p.stopLoss > 0}});
    return arr;
}

json Engine::closeOldPositions() {
    std::vector<std::pair<std::string, Instrument>> todo;
    for (const auto& p : openOldPositions()) {
        const Instrument* ins = tradeInstrument(p.symbol);
        Instrument i = ins ? *ins : Instrument{};
        i.symbol = p.symbol;
        todo.push_back({p.symbol, i});
    }
    if (todo.empty()) return {{"error", "None of them is open any more."}};
    auto b = broker_;
    exec_->post([this, b, todo] {
        int failed = 0;
        for (const auto& [symbol, ins] : todo) {
            ActionResult r = b->closePosition(symbol, ins);
            if (!r.ok) {
                ++failed;
                logError("close " + symbol + ": " + r.message);
            }
        }
        b->refresh();
        const std::string text = failed ? std::to_string(failed) + " of " + std::to_string(todo.size()) + " positions could not be closed (see the log)"
                                        : std::to_string(todo.size()) + " old positions closed";
        postToMain([this, text, failed] { notice(text, failed == 0); });
    });
    return {{"ok", true}};
}

// ---------------------------------------------------------------------------
// The strategy
// ---------------------------------------------------------------------------

void Engine::setStrategySettings(const json& a) {
    auto& e = cfg_.flow;
    const EchoSettings was = e;
    if (a.contains("budget") && a["budget"].is_number()) e.budget = std::clamp(a["budget"].get<double>(), 10.0, 1e9);
    // Profit lock: the share of each new profit set aside at the daily rebalance (0 off, 0.5 half, 1 all).
    if (a.contains("lockShare") && a["lockShare"].is_number())
        e.lockShare = std::clamp(a["lockShare"].get<double>(), 0.0, 1.0);
    if (a.contains("lockToFunding") && a["lockToFunding"].is_boolean()) e.lockToFunding = a["lockToFunding"].get<bool>();
    if (a.contains("shortGuard") && a["shortGuard"].is_boolean()) e.shortGuard = a["shortGuard"].get<bool>();
    // How much it risks: the yearly volatility it aims at.
    if (a.contains("targetVol") && a["targetVol"].is_number()) {
        e.targetVol = std::clamp(a["targetVol"].get<double>(), 0.1, 0.8);
        // Above 40% it can hold up to 6x its money, which needs less margin per position to fit.
        e.leverage = e.targetVol > 0.401 ? 10 : flowDefaults().leverage;
    }
    if (e == was) return;
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    // A running strategy takes a new budget at once (its positions follow at the next rebalance).
    if (strategy_ && strategy_->running()) strategy_->setSettings(e);
}

json Engine::strategyStart(const json& j) {
    setStrategySettings(j);
    auto& e = cfg_.flow;
    const bool wasRunning = strategy_ && strategy_->running();
    e.on = true;
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    if (wasRunning) return {{"ok", true}};
    startStrategy();
    notice("The strategy trades a budget of " + fmt(e.budget, 2) + " USDT on " + envLabel(cfg_.env) + ": it rebalances now, then every day at " +
           timeOfDay(e.rebalanceMinute) + " UTC.");
    return {{"ok", true}};
}

json Engine::strategyStop() {
    auto& e = cfg_.flow;
    e.on = false;
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    if (strategy_ && strategy_->running()) {
        strategy_->closeAll();  // it stops by itself once they are closed
    } else {
        const auto held = EchoTrader::savedOpenSymbols(cfg_.env, "flow");
        if (held.empty()) {
            forgetStrategyRunning();
            notice("The strategy is off and holds no positions.");
            return {{"ok", true}};
        }
        stopStrategy("");
        strategy_ = makeStrategy();
        strategy_->startClosing();
        strategyLast_.reset();
    }
    notice("The strategy closes its positions, then stops.");
    return {{"ok", true}};
}

json Engine::strategyPause() {
    auto& e = cfg_.flow;
    e.on = false;
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    const size_t held = strategy_ ? strategy_->status().holdings.size() : EchoTrader::savedOpenSymbols(cfg_.env, "flow").size();
    stopStrategy("paused by you");
    forgetStrategyRunning();
    notice("The strategy stopped. " +
           (held ? std::to_string(held) + " positions stay open without stops: start it again to carry on, or close them."
                 : std::string("It holds no positions.")));
    return {{"ok", true}};
}

namespace {
json monthsJson(const EchoStatus& st) {
    json out = json::array();
    for (const auto& m : monthlyResults(st, nowSeconds()))
        out.push_back({{"month", monthText(m.year, m.month)}, {"profit", m.profit}, {"pct", m.pct}});
    return out;
}
}  // namespace

void Engine::startCompare() {
    stopCompare(false);
    auto shared = std::make_shared<flow::SharedDownload>();
    for (int g = 0; g < 2; ++g) {
        // More than its money on the account: the comparison is of the book, never cut by a balance.
        auto paper = std::make_shared<PaperBroker>(dataDir() + (g ? "/compare_paper_guard.json" : "/compare_paper_plain.json"), flow::kCompareMoney * 10);
        compare_[g] = std::make_unique<EchoTrader>(paper, bybit::endpointsFor(TradeEnv::Paper).marketRest, cfg_, flow::comparisonSettings(g == 1),
                                                   flow::comparisonBook(g == 1, shared));
        compare_[g]->start();
    }
    if (!readFile(compareKeepPath())) writeFile(compareKeepPath(), json{{"since", nowSeconds()}}.dump());
    compareOn_ = true;
}

void Engine::stopCompare(bool forget) {
    for (auto& c : compare_)
        if (c) {
            c->stop(false);
            c.reset();
        }
    if (forget) {
        std::remove(compareKeepPath().c_str());
        compareOn_ = false;
    }
}

json Engine::compareJson() const {
    json o = {{"running", compareOn_}, {"money", flow::kCompareMoney}};
    for (int g = 0; g < 2; ++g) {
        const std::string file = flow::comparisonBook(g == 1, nullptr).file;
        const std::optional<EchoStatus> st = compare_[g] ? std::optional<EchoStatus>(compare_[g]->status())
                                                         : EchoTrader::savedStatus(TradeEnv::Paper, flow::comparisonSettings(g == 1), file);
        if (!st) continue;
        o[g ? "guard" : "plain"] = {{"phase", st->phase}, {"value", st->value}, {"pnl", st->value - st->settings.budget},
                                    {"startedAt", st->startedAt}, {"lastRebalance", st->lastRebalance}, {"open", st->holdings.size()},
                                    {"maxDrawdownPct", maxDrawdownPct(*st)}, {"cuts", st->cuts}, {"months", monthsJson(*st)},
                                    {"lastLog", st->log.empty() ? std::string() : st->log.back()}};
    }
    return o;
}

json Engine::strategyJson() const {
    std::optional<EchoStatus> st;
    if (strategy_) st = strategy_->status();
    else if (strategyLast_) st = strategyLast_;
    else st = EchoTrader::savedStatus(cfg_.env, cfg_.flow, "flow");
    const auto& e = cfg_.flow;
    const bool running = strategy_ && strategy_->running();
    const auto& m = flow::kMeasured;
    json o = {{"running", running},
              {"env", static_cast<int>(cfg_.env)},
              {"keepRunning", strategyOn_},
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
                {"lockShare", e.lockShare},
                {"lockToFunding", e.lockToFunding},
                {"shortGuard", e.shortGuard}}},
              // What its backtest measured, for the screens to show beside the settings.
              {"measured",
               {{"monthPct", m.monthPct},
                {"month2026Pct", m.month2026Pct},
                {"bestMonthPct", m.bestMonthPct},
                {"worstMonthPct", m.worstMonthPct},
                {"months", m.months},
                {"monthsWon", m.monthsWon},
                {"maxDrawdownPct", m.maxDrawdownPct},
                {"worstDayPct", m.worstDayPct},
                {"tunedMonthPct", m.tunedMonthPct},
                {"monthPct200", m.monthPct200},
                {"maxDrawdownPct200", m.maxDrawdownPct200},
                {"guardMonthPct", m.guardMonthPct},
                {"guardWorstMonthPct", m.guardWorstMonthPct},
                {"guardMonth2026Pct", m.guardMonth2026Pct},
                {"guardBestMonthPct", m.guardBestMonthPct},
                {"guardWorstDayPct", m.guardWorstDayPct},
                {"guardMonthsWon", m.guardMonthsWon},
                {"guardMaxDrawdownPct", m.guardMaxDrawdownPct}}}};
    o["compare"] = compareJson();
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
                                {"upnl", h.upnl}});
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
                       {"targets", targets},
                       {"orders", st->lastOrders.size()},
                       {"failed", st->lastFailed},
                       {"equity", st->account.equity},
                       {"available", st->account.available},
                       {"accountError", st->account.error},
                       {"history", hist},
                       {"months", monthsJson(*st)},
                       {"cut", st->cut},
                       {"cuts", st->cuts},
                       {"log", log}};
    }
    o["holdings"] = holdings;
    json preview = {{"busy", preview_.busy()}, {"progress", preview_.progress()}, {"status", preview_.status()}};
    if (auto r = preview_.result()) {
        const auto& t = r->targets;
        json rows = json::array();
        std::vector<std::pair<std::string, double>> w(t.weights.begin(), t.weights.end());
        std::sort(w.begin(), w.end(), [](const auto& a, const auto& b) { return std::fabs(a.second) > std::fabs(b.second); });
        for (const auto& [sym, x] : w) {
            const double px = r->prices.count(sym) ? r->prices.at(sym) : 0.0;
            rows.push_back({{"symbol", sym}, {"weight", x}, {"usdt", x * r->money}, {"price", px}});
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
        preview["finishedAt"] = r->finishedAt;
    }
    o["preview"] = preview;
    return o;
}

void Engine::stopAll() {
    stopStrategy("stop-all pressed");
    forgetStrategyRunning();
    cfg_.flow.on = false;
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
    if (!res->ok) {
        a.error = res->error;
    } else {
        a.text = res->text;
    }
    analyses_.push_back(std::move(a));
    if (analyses_.size() > 30) analyses_.erase(analyses_.begin());
    Analysis& cur = analyses_.back();
    saveAiHistory();
    if (!cur.error.empty()) {
        logError(aiName(cfg_) + ": " + cur.error);
        return;
    }
    {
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
                       {"isStrategy", false}});
    writeFile(dataDir() + "/ai_history.json", arr.dump());
}

void Engine::loadAiHistory() {
    auto text = readFile(dataDir() + "/ai_history.json");
    if (!text) return;
    try {
        bool ideas = false;
        for (const auto& j : json::parse(*text)) {
            if (j.value("isStrategy", false)) {
                ideas = true;  // the AI's strategy ideas went with the old strategies
                continue;
            }
            Analysis a;
            a.time = j.value("time", 0.0);
            a.symbol = j.value("symbol", "");
            a.timeframe = j.value("timeframe", "");
            a.question = j.value("question", "");
            a.text = j.value("text", "");
            a.error = j.value("error", "");
            a.seconds = j.value("seconds", 0.0);
            a.tokens = j.value("tokens", 0L);
            analyses_.push_back(std::move(a));
        }
        const std::string kept = dataDir() + "/ai_history_with_ideas.json";
        if (ideas && !readFile(kept)) writeFile(kept, *text);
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
    if (!cfg_.aiEnabled && (op == "aiAsk" || op == "testAi")) return {{"error", "AI is turned off. Turn it on in Settings to use it."}};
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
        if (static_cast<TradeEnv>(e) != cfg_.env && strategy_ && strategy_->running()) forgetStrategyRunning();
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
            if (strategy_ && strategy_->running()) forgetStrategyRunning();
            stopStrategy("paper account reset");
            // Its paper positions are gone with the account: it starts again from its budget.
            std::remove(EchoTrader::statePath(TradeEnv::Paper, "flow").c_str());
            strategyLast_.reset();
        }
        paper_->reset(bal);
        cfg_.paperStartBalance = bal;
        notice("Paper account reset to " + fmt(bal, 2) + " USDT");
        return ok();
    }
    if (op == "settings") return settingsJson();
    if (op == "openTradeChart") return openTradeChart(req.value("symbol", std::string()));
    if (op == "closeTradeChart") {
        tradeChart_.on = false;
        return ok();
    }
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
    if (op == "aiDelete") {
        int i = req.value("index", -1);
        if (i >= 0 && i < static_cast<int>(analyses_.size())) {
            analyses_.erase(analyses_.begin() + i);
            saveAiHistory();
        }
        return ok();
    }
    if (op == "exportSetup") return exportSetup();
    if (op == "resumeTrading") {
        // Undoes exportSetup when the move to the VPS did not go through.
        TradeEnv env = static_cast<TradeEnv>(std::clamp(req.value("env", static_cast<int>(cfg_.env)), 0, 3));
        if (env != cfg_.env) switchEnv(env);
        if (req.value("strategy", false)) startStrategy();
        if (req.value("compare", false)) startCompare();
        return ok();
    }
    if (op == "strategyStart") return strategyStart(req);
    if (op == "strategyStop") return strategyStop();
    if (op == "strategyPause") return strategyPause();
    if (op == "strategyStatus") return strategyJson();
    if (op == "compareStart") {
        if (!compareOn_) startCompare();
        return ok();
    }
    if (op == "compareStop") {
        stopCompare(true);
        return ok();
    }
    if (op == "compareReset") {  // both from the start again
        const bool on = compareOn_;
        stopCompare(true);
        for (const char* f : {"compare_plain", "compare_guard"}) std::remove(EchoTrader::statePath(TradeEnv::Paper, f).c_str());
        for (const char* f : {"/compare_paper_plain.json", "/compare_paper_guard.json"}) std::remove((dataDir() + f).c_str());
        if (on) startCompare();
        return ok();
    }
    if (op == "strategySettings") {
        setStrategySettings(req);
        return ok();
    }
    if (op == "strategyRebalance") {
        if (!strategy_ || !strategy_->running()) return {{"error", "Start the strategy first."}};
        strategy_->rebalanceNow();
        notice("The strategy rebalances now");
        return ok();
    }
    if (op == "strategyPreview") {
        setStrategySettings(req);
        double money = cfg_.flow.budget;
        if (strategy_ && strategy_->running()) money = strategy_->status().trading;
        const Account a = broker_->account();
        if (a.valid && a.equity > 0) money = std::min(money, a.equity);
        if (!preview_.busy()) preview_.start(bybit::endpointsFor(cfg_.env).marketRest, cfg_.flow, money, flow::book());
        return ok();
    }
    if (op == "strategyPreviewCancel") {
        preview_.cancel();
        return ok();
    }
    if (op == "closeOldPositions") return closeOldPositions();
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
        {"strategy", {{"running", strategy_ && strategy_->running()}, {"keepRunning", strategyOn_}}},
        {"comparing", compareOn_},
        {"aiEnabled", cfg_.aiEnabled},
        {"ai", {{"busy", analyst_.busy()}, {"elapsed", analyst_.elapsed()}, {"name", aiName(cfg_)},
                {"count", analyses_.size()}, {"hasKey", !cfg_.aiApiKey.empty()}}},
        {"oldPositions", oldPositionsJson()},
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
    if (strategy_ && strategy_->running()) {
        EchoStatus st = strategy_->status();
        s["strategy"] = {{"running", true}, {"keepRunning", strategyOn_}, {"phase", st.phase}, {"open", st.holdings.size()},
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
    json tfs = json::array();
    for (const auto& t : kTimeframes) tfs.push_back(t.label);
    return {
        {"ai", {{"name", cfg_.api.name}, {"baseUrl", cfg_.api.baseUrl}, {"model", cfg_.api.model}, {"jsonMode", cfg_.api.jsonMode},
                {"effort", cfg_.claude.effort}, {"extraBody", cfg_.api.extraBody}, {"hasKey", !cfg_.aiApiKey.empty()},
                {"keyHint", cfg_.aiApiKey.size() > 8 ? cfg_.aiApiKey.substr(0, 6) + "..." + cfg_.aiApiKey.substr(cfg_.aiApiKey.size() - 3) : std::string()},
                {"candles", cfg_.claude.candlesInPrompt}, {"timeout", cfg_.claude.timeoutSec}, {"isClaude", isAnthropicApi(cfg_.api.baseUrl)}}},
        {"aiEnabled", cfg_.aiEnabled},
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
    if (j.contains("aiEnabled") && j["aiEnabled"].is_boolean() && j["aiEnabled"].get<bool>() != cfg_.aiEnabled) {
        cfg_.aiEnabled = j["aiEnabled"].get<bool>();
        if (!cfg_.aiEnabled) analyst_.cancel();
        logInfo(cfg_.aiEnabled ? "AI turned on" : "AI turned off: no AI answers");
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
    if (md_->candles().size() < 30u) return {{"error", "wait until the chart has loaded"}};
    std::string question = trim(j.value("question", ""));
    MarketSnapshot m = marketSnapshot();
    bool withAcct = j.value("includeAccount", true) && md_->category() == Category::Linear;
    AccountSnapshot a = accountSnapshot();
    ClaudeRequest req = aiRequest(cfg_);
    req.systemPrompt = analysisSystemPrompt();
    req.prompt = buildAnalysisPrompt(m, withAcct ? &a : nullptr, cfg_.claude.candlesInPrompt, question);
    pendingQuestion_ = question;
    pendingSymbol_ = m.symbol;
    pendingTf_ = m.tf.label;
    analyst_.start(std::move(req));
    logAI("asking " + aiName(cfg_) + " to analyze " + m.symbol + " " + m.tf.label);
    return {{"ok", true}};
}

json Engine::analysesJson() const {
    json arr = json::array();
    for (size_t i = analyses_.size(); i-- > 0;) {
        const auto& a = analyses_[i];
        json o = {{"index", i},       {"time", a.time},         {"symbol", a.symbol},   {"tf", a.timeframe},
                  {"question", a.question}, {"text", a.text}, {"error", a.error},   {"seconds", a.seconds},
                  {"tokens", a.tokens}};
        arr.push_back(o);
    }
    return {{"analyses", arr}, {"busy", analyst_.busy()}, {"elapsed", analyst_.elapsed()}, {"name", aiName(cfg_)}};
}

// ---------------------------------------------------------------------------
// What you were doing, kept across restarts
// ---------------------------------------------------------------------------

const std::vector<std::string>& Engine::setupFiles() {
    // Relative to the folder given to init(): what makes up "your setup" (settings, keys, the
    // strategy's positions and money, the paper account, trading on/off and the AI's answers).
    // The VPS server accepts exactly these names.
    static const std::vector<std::string> files = {
        "config/candlewick/config.json",          "config/candlewick/keys.json",
        "data/candlewick/paper_account.json",     "data/candlewick/flow_keep_running.json",
        "data/candlewick/flow_state_paper.json",  "data/candlewick/flow_state_demo.json",
        "data/candlewick/flow_state_testnet.json", "data/candlewick/flow_state_live.json",
        "data/candlewick/compare_keep_running.json",
        "data/candlewick/compare_plain_state_paper.json", "data/candlewick/compare_guard_state_paper.json",
        "data/candlewick/compare_paper_plain.json", "data/candlewick/compare_paper_guard.json",
        "data/candlewick/old_positions.json",     "data/candlewick/ai_history.json",
        "data/candlewick/journal.jsonl",
    };
    return files;
}

json Engine::exportSetup() {
    // Hands trading over (to the VPS, or from it back to a phone): stop here first (without
    // forgetting that it was on, which travels in flow_keep_running.json), save everything,
    // then return the files. The positions stay open meanwhile (it rebalances once a day).
    const char* where = platform_ == "server" ? "moved to the phone" : "moved to the VPS";
    const std::optional<std::string> keep = readFile(strategyKeepPath());
    const bool trading = strategyOn_ || (strategy_ && strategy_->running());
    stopStrategy(std::string("trading ") + where);
    forgetStrategyRunning();  // this side must not resume: the other one trades from now on
    const std::optional<std::string> keepCompare = readFile(compareKeepPath());
    stopCompare(true);
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    json files = json::object();
    size_t total = 0;
    for (const auto& rel : setupFiles()) {
        const std::optional<std::string> text = rel == "data/candlewick/flow_keep_running.json"      ? keep
                                                : rel == "data/candlewick/compare_keep_running.json" ? keepCompare
                                                                                                     : readFile(filesDir_ + "/" + rel);
        if (!text) continue;
        // Big extras (a long journal) stay behind on slow connections.
        const bool extra = rel.find("journal") != std::string::npos || rel.find("ai_history") != std::string::npos;
        if (extra && text->size() > 1'000'000) continue;
        total += text->size();
        files[rel] = *text;
    }
    logInfo(std::string("setup exported (") + where + ", " + std::to_string(files.size()) + " files, " + std::to_string(total / 1024) +
            " KB" + (trading ? ", the strategy moves along" : "") + ")");
    return {{"ok", true}, {"files", files}, {"trading", trading}, {"compare", keepCompare.has_value()}, {"env", static_cast<int>(cfg_.env)}};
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
        odds::Settings os;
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

    // Overlays: your position, stops, orders, fills.
    json priceLines = json::array(), markers = json::array();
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
    const bool tradeChartHere = tradeChart_.on && md_->symbol() == tradeChart_.symbol && md_->tfIndex() == tradeChart_.tfIndex;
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
                   {"trades", json::array()},
                   {"strategy", tradeChartHere ? json{{"role", tradeChart_.role}, {"name", tradeChart_.name},
                                                      {"bars", ""}, {"summary", tradeChart_.summary},
                                                      {"verdict", ""}}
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
