#include "auto/echo_trader.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <nlohmann/json.hpp>

#include "auto/learned.hpp"
#include "core/log.hpp"
#include "core/util.hpp"
#include "notify/feed.hpp"
#include "trading/paper_broker.hpp"

namespace cw {

using json = nlohmann::json;

namespace {

constexpr double kDay = 86400.0;
constexpr double kFee = PaperBroker::kTakerFee;  // its fee estimate (market orders)
constexpr double kSlip = 0.0005;                 // slippage counted in a paper comparison

json insJson(const Instrument& i) {
    return {{"base", i.base},         {"quote", i.quote},           {"tickSizeStr", i.tickSizeStr},
            {"qtyStepStr", i.qtyStepStr}, {"tickSize", i.tickSize}, {"qtyStep", i.qtyStep},
            {"minOrderQty", i.minOrderQty}, {"maxOrderQty", i.maxOrderQty}, {"minNotional", i.minNotional},
            {"maxLeverage", i.maxLeverage}, {"symbolType", i.symbolType}, {"contractType", i.contractType}};
}

Instrument insFrom(const std::string& symbol, const json& j) {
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
    i.contractType = j.value("contractType", std::string());
    return i;
}

json targetsJson(const echo::Targets& t) {
    return {{"weights", t.weights}, {"asof", t.asof},     {"asofTime", t.asofTime}, {"universe", t.universe},
            {"eligible", t.eligible}, {"longs", t.longs}, {"shorts", t.shorts},     {"gross", t.gross},
            {"net", t.net},         {"scale", t.scale},   {"skipped", t.skipped},   {"error", t.error}};
}

echo::Targets targetsFrom(const json& j) {
    echo::Targets t;
    if (!j.is_object()) return t;
    if (j.contains("weights") && j["weights"].is_object())
        for (auto it = j["weights"].begin(); it != j["weights"].end(); ++it)
            if (it.value().is_number()) t.weights[it.key()] = it.value().get<double>();
    t.asof = j.value("asof", std::string());
    t.asofTime = j.value("asofTime", 0.0);
    t.universe = j.value("universe", 0);
    t.eligible = j.value("eligible", 0);
    t.longs = j.value("longs", 0);
    t.shorts = j.value("shorts", 0);
    t.gross = j.value("gross", 0.0);
    t.net = j.value("net", 0.0);
    t.scale = j.value("scale", 0.0);
    if (j.contains("skipped") && j["skipped"].is_array())
        for (const auto& s : j["skipped"])
            if (s.is_string()) t.skipped.push_back(s.get<std::string>());
    t.error = j.value("error", std::string());
    return t;
}

std::string usd(double v) { return fmt(v, 2) + " USDT"; }

std::string signedPct(double v) { return (v >= 0 ? "+" : "") + fmt(v, 1) + "%"; }

std::string durationText(double s) {
    if (s < 60) return "under a minute";
    const long m = static_cast<long>(s / 60);
    if (m < 60) return std::to_string(m) + " min";
    return std::to_string(m / 60) + " h " + std::to_string(m % 60) + " min";
}

// 5 -> "00:05"
std::string utcMinute(int m) {
    char b[16];
    std::snprintf(b, sizeof b, "%02d:%02d", (m / 60) % 24, m % 60);
    return b;
}

// 42 of 120 -> "35%"
std::string percent(int done, int total) { return std::to_string(total > 0 ? done * 100 / total : 0) + "%"; }

// The last known close of a coin (close.ffill().iloc[-1]).
double lastClose(const std::vector<Candle>& bars) { return bars.empty() ? 0.0 : bars.back().c; }

}  // namespace

echo::Params echoParams(const EchoSettings& s) {
    echo::Params p;
    p.topN = s.topN;
    p.targetVol = s.targetVol;
    p.maxGross = s.maxGross;
    p.minDollarVol = s.minDollarVolM * 1e6;
    return p;
}

EchoMarketData echoDownload(const bybit::Rest& rest, int minBars, const std::atomic<bool>* cancel,
                            const std::function<void(int, int)>& progress) {
    EchoMarketData d;
    std::string err;
    auto list = rest.instruments(Category::Linear, &err);
    if (list.empty()) {
        d.error = "could not load the markets" + (err.empty() ? std::string() : ": " + err);
        return d;
    }
    for (auto& ins : list)
        if (echo::inUniverse(ins) && !d.symbols.count(ins.base)) {
            d.symbols[ins.base] = ins.symbol;
            d.instruments[ins.symbol] = ins;
        }
    err.clear();
    for (const auto& t : rest.tickers(Category::Linear, &err))
        if (t.last > 0) d.prices[t.symbol] = t.last;
    if (d.prices.empty()) {
        d.error = "could not load the prices" + (err.empty() ? std::string() : ": " + err);
        return d;
    }
    std::vector<std::pair<std::string, std::string>> todo(d.symbols.begin(), d.symbols.end());
    std::vector<std::vector<Candle>> got(todo.size());
    std::vector<char> ok(todo.size(), 0);
    std::atomic<size_t> next{0}, done{0};
    std::mutex pmu;
    const double now = nowSeconds();
    auto work = [&] {
        for (size_t k; (k = next++) < todo.size();) {
            if (cancel && cancel->load()) return;
            std::string e;
            std::vector<Candle> bars;
            for (int attempt = 0; attempt < 3 && bars.empty(); ++attempt) {
                e.clear();
                bars = rest.klines(Category::Linear, todo[k].second, "D", 0, 300, &e);
                if (bars.empty() && e.empty()) break;  // a market with no bars yet
            }
            // Closed bars only: the bar of the day in progress is dropped.
            bars.erase(std::remove_if(bars.begin(), bars.end(), [&](const Candle& c) { return c.t + kDay > now; }), bars.end());
            got[k] = std::move(bars);
            ok[k] = e.empty();
            const size_t n = ++done;
            if (progress) {
                std::lock_guard lock(pmu);
                progress(static_cast<int>(n), static_cast<int>(todo.size()));
            }
        }
    };
    std::vector<std::thread> pool;
    for (size_t t = 0; t < std::min<size_t>(4, todo.size()); ++t) pool.emplace_back(work);
    for (auto& t : pool) t.join();
    if (cancel && cancel->load()) {
        d.error = "cancelled";
        return d;
    }
    for (size_t k = 0; k < todo.size(); ++k) {
        if (!ok[k]) ++d.failed;
        // Markets younger than the history it needs are not in the panel (as in echobot).
        if (static_cast<int>(got[k].size()) >= minBars) d.bars[todo[k].first] = std::move(got[k]);
    }
    return d;
}

BookStrategy echoBook() {
    BookStrategy b;
    b.about = [](const EchoSettings& s) {
        return "echobot 2.0 defaults (" + fmt(s.targetVol * 100, 0) + "% target volatility, " + std::to_string(s.topN) + " coins";
    };
    b.skipped = [](const EchoSettings& s) {
        return "smallest order over " + fmt(s.maxLotPct * 100, 0) + "% of its money, or held elsewhere";
    };
    b.download = [](const bybit::Rest& rest, const EchoSettings& s, const std::atomic<bool>* cancel, const BookStrategy::Progress& progress) {
        return echoDownload(rest, echoParams(s).minHistory, cancel, progress);
    };
    b.targets = [](const EchoMarketData& d, const EchoSettings& s, std::set<std::string> skip, double money) {
        // Coins too coarse for its money are left out on every day.
        for (const auto& [base, bars] : d.bars) {
            const double px = lastClose(bars);
            const Instrument& ins = d.instruments.at(d.symbols.at(base));
            if (px > 0 && echo::minTradeUsdt(ins, px) > s.maxLotPct * money) skip.insert(base);
        }
        const echo::Panel panel = echo::makePanel(d.bars);
        std::map<std::string, std::string> symbols;
        for (const auto& c : panel.coins) symbols[c] = d.symbols.at(c);
        return echo::computeTargets(panel, symbols, echoParams(s), skip, 1.0);
    };
    return b;
}

double BookStrategy::Times::slot(double t) const { return std::floor((t - after) / every) * every; }

double BookStrategy::Times::next(double now, double last) const {
    const double s = slot(now);
    return (s > last ? s : std::floor(last / every) * every + every) + after;
}

EchoTrader::EchoTrader(std::shared_ptr<Broker> broker, std::string marketRest, Config cfg, std::shared_ptr<SymbolClaims> claims)
    : EchoTrader(std::move(broker), std::move(marketRest), cfg, cfg.echo, echoBook(), std::move(claims)) {}

EchoTrader::EchoTrader(std::shared_ptr<Broker> broker, std::string marketRest, Config cfg, EchoSettings settings, BookStrategy book,
                       std::shared_ptr<SymbolClaims> claims)
    : broker_(std::move(broker)), marketRest_(std::move(marketRest)), cfg_(std::move(cfg)), book_(std::move(book)),
      claims_(std::move(claims)), rest_(marketRest_) {
    st_.env = broker_->env();
    st_.settings = settings;
    notify_ = std::make_unique<Notifier>(cfg_.telegramToken, cfg_.alerts.telegramChatId);
}

EchoTrader::~EchoTrader() { stop(); }

std::string EchoTrader::statePath(TradeEnv env, const std::string& file) {
    std::string name = env == TradeEnv::Live ? "live" : env == TradeEnv::Testnet ? "testnet" : env == TradeEnv::Demo ? "demo" : "paper";
    return dataDir() + "/" + file + "_state_" + name + ".json";
}

std::set<std::string> EchoTrader::savedOpenSymbols(TradeEnv env, const std::string& file) {
    std::set<std::string> out;
    auto text = readFile(statePath(env, file));
    if (!text) return out;
    try {
        json j = json::parse(*text);
        if (j.contains("holdings") && j["holdings"].is_object())
            for (auto it = j["holdings"].begin(); it != j["holdings"].end(); ++it)
                if (std::fabs(it.value().value("qty", 0.0)) > 0) out.insert(it.key());
    } catch (...) {
    }
    return out;
}

void EchoTrader::start() {
    if (running_) return;
    stop_ = false;
    finished_ = false;
    running_ = true;
    th_ = std::thread([this] {
        try {
            loop();
        } catch (const std::exception& e) {
            log(std::string("stopped by an error: ") + e.what());
            alert(1, book_.name + " stopped by an error: " + e.what());
        }
        running_ = false;
        setPhase("stopped");
    });
}

void EchoTrader::stop(bool announce) {
    announceStop_ = announce;
    stop_ = true;
    if (th_.joinable()) th_.join();
    running_ = false;
}

void EchoTrader::closeAll() { closeRequest_ = true; }

void EchoTrader::startClosing() {
    closeRequest_ = true;
    start();
}

void EchoTrader::rebalanceNow() { rebalanceRequest_ = true; }

void EchoTrader::setSettings(const EchoSettings& s) {
    std::lock_guard lock(mu_);
    settingsRequest_ = s;
}

EchoStatus EchoTrader::status() const {
    std::lock_guard lock(mu_);
    EchoStatus s = st_;
    s.running = running_;
    s.value = totalLocked();
    s.trading = tradingLocked();
    s.holdings.clear();
    for (const auto& [sym, h] : holdings_) s.holdings.push_back(h);
    s.nextRebalance = nextRebalanceAt();
    return s;
}

void EchoTrader::log(const std::string& text) {
    std::string line = fmtTime(nowSeconds(), true, true) + "  " + text;
    {
        std::lock_guard lock(mu_);
        st_.log.push_back(line);
        while (st_.log.size() > 400) st_.log.pop_front();
    }
    if (book_.comparison) return;
    logTrade("[" + book_.file + "] " + text);
    appendLine(dataDir() + "/journal.jsonl",
               json({{"stage", book_.file + "-trader"}, {"time", fmtTime(nowSeconds(), false, true)}, {"env", envLabel(st_.env)}, {"event", text}})
                   .dump());
    if (sink_) sink_(line);
}

void EchoTrader::alert(int kind, const std::string& text) {
    if (book_.comparison) return;
    feed::publish(kind, std::string("[") + envLabel(st_.env) + "] " + text);
    if (!notify_ || !notify_->enabled()) return;
    const auto& a = cfg_.alerts;
    if ((kind == 0 && !a.trades) || (kind == 1 && !a.problems) || (kind == 2 && !a.daily)) return;
    notify_->send(std::string("[") + envLabel(st_.env) + "] " + text);
}

void EchoTrader::setPhase(const std::string& p) {
    std::lock_guard lock(mu_);
    st_.phase = p;
}

bool EchoTrader::sleepFor(double seconds) {
    double until = monoSeconds() + seconds;
    while (!stop_ && monoSeconds() < until) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    return !stop_;
}

double EchoTrader::valueLocked() const {
    double v = st_.cash;
    for (const auto& [sym, h] : holdings_) v += h.qty * (h.mark > 0 ? h.mark : h.entry);
    return v;
}

double EchoTrader::totalLocked() const { return valueLocked() + st_.lockedOut; }

double EchoTrader::tradingLocked() const { return valueLocked() - std::max(0.0, st_.locked - st_.lockedOut); }

std::string EchoTrader::lockProfitLocked(const EchoSettings& set) {
    if (!(st_.lockMark > 0)) st_.lockMark = set.budget;
    if (!(set.lockShare > 0)) return "";
    const double trading = tradingLocked();
    const double mark = st_.lockMark;
    if (!(trading > mark)) return "";
    const double share = std::min(1.0, set.lockShare);
    const double take = std::floor((trading - mark) * share * 100 + 1e-9) / 100;  // whole cents
    if (take < 0.01) return "";
    st_.locked += take;
    st_.lockMark = trading - take;
    st_.lastLocked = take;
    st_.lastLockAt = nowSeconds();
    dirty_ = true;
    return "set aside " + usd(take) + " of new profit (" + (share >= 1 ? std::string("all of it") : fmt(share * 100, 0) + "%") +
           " above its mark " + usd(mark) + "); set aside so far " + usd(st_.locked) + ", never traded again. It now trades " +
           usd(tradingLocked());
}

void EchoTrader::moveLockedOut(const EchoSettings& set) {
    if (!set.lockToFunding) return;
    double pending = 0;
    {
        std::lock_guard lock(mu_);
        pending = std::floor((st_.locked - st_.lockedOut) * 100 + 1e-6) / 100;
    }
    if (pending < 1.0) return;  // at least 1 USDT a move
    ActionResult r = broker_->moveToFunding(pending);
    if (!r.ok) {
        log("the " + usd(pending) + " it set aside stays in this account, still never traded: " + r.message);
        return;
    }
    {
        std::lock_guard lock(mu_);
        st_.lockedOut += pending;
        st_.cash -= pending;
        dirty_ = true;
    }
    saveState();  // at once: a restart must never move the same money twice
    log("moved the " + usd(pending) + " it set aside to the Funding wallet (moved so far " + usd(status().lockedOut) + ")");
    alert(0, book_.name + " moved " + usd(pending) + " of profit to the Funding wallet");
}

BookStrategy::Times EchoTrader::times(const EchoSettings& s) const {
    return book_.times ? book_.times(s) : BookStrategy::Times{kDay, s.rebalanceMinute * 60.0};
}

std::string EchoTrader::timesText(const EchoSettings& s) const {
    const auto t = times(s);
    return t.every < kDay ? "every " + fmt(t.every / 3600, 0) + " hours" : "daily at " + utcMinute(static_cast<int>(t.after / 60)) + " UTC";
}

double EchoTrader::nextRebalanceAt() const { return times(st_.settings).next(nowSeconds(), lastSlot_); }

bool EchoTrader::due() const { return times(st_.settings).slot(nowSeconds()) > lastSlot_ && monoSeconds() >= retryAt_; }

void EchoTrader::applyRequests() {
    std::optional<EchoSettings> s;
    {
        std::lock_guard lock(mu_);
        s.swap(settingsRequest_);
    }
    if (!s) return;
    std::string note;
    {
        std::lock_guard lock(mu_);
        const double was = st_.settings.budget;
        if (s->budget != was) {
            // Its money moves by the change; the positions follow at the next rebalance.
            st_.cash += s->budget - was;
            st_.highValue = std::max(0.0, st_.highValue + s->budget - was);
            if (st_.lockMark > 0) st_.lockMark = std::max(0.0, st_.lockMark + s->budget - was);
            st_.moves.push_back({nowSeconds(), s->budget - was});
            note = "budget changed from " + usd(was) + " to " + usd(s->budget) + "; its money is now " + usd(totalLocked()) +
                   ", positions follow at the next rebalance";
        }
        if (s->lockShare != st_.settings.lockShare || s->lockToFunding != st_.settings.lockToFunding) {
            if (!(st_.lockMark > 0)) st_.lockMark = s->budget;
            std::string l = s->lockShare <= 0 ? std::string("profit lock off: it trades all its money")
                            : "profit lock on: at each daily rebalance " +
                                  (s->lockShare >= 1 ? std::string("all") : fmt(s->lockShare * 100, 0) + "%") +
                                  " of its trading money above " + usd(st_.lockMark) + " is set aside and never traded again" +
                                  (s->lockToFunding ? ", and moved to the Funding wallet on a real Bybit account" : "");
            note += (note.empty() ? "" : "; ") + l;
        }
        if (s->shortGuard != st_.settings.shortGuard)
            note += std::string(note.empty() ? "" : "; ") + (s->shortGuard ? "short guard on: checked every hour, a short up more than " + fmt(kGuardJump, 0) +
                        "x its daily volatility since the daily rebalance is closed until the next daily one" : std::string("short guard off"));
        if (s->learned != st_.settings.learned)
            note += std::string(note.empty() ? "" : "; ") + "learned engine " + (s->learned ? "on" : "off") + ": it trades " + book_.about(*s) + "), rebalanced " + timesText(*s);
        st_.settings = *s;
        savedBudget_ = s->budget;
        dirty_ = true;
    }
    if (!note.empty()) log(note);
}

bool EchoTrader::pollPrices(bool force) {
    const double now = monoSeconds();
    if (!force && now - lastPrices_ < 10) return true;
    lastPrices_ = now;
    std::string err;
    auto list = rest_.tickers(Category::Linear, &err);
    if (list.empty()) return false;
    const bool paper = broker_->env() == TradeEnv::Paper;
    const double wall = nowSeconds();
    std::lock_guard lock(mu_);
    for (const auto& t : list) {
        if (!(t.last > 0)) continue;
        marks_[t.symbol] = t.last;
        auto it = holdings_.find(t.symbol);
        if (it == holdings_.end()) continue;
        if (paper) broker_->onPrice(t.symbol, t.last);  // the simulator values and fills on these
        it->second.mark = t.mark > 0 ? t.mark : t.last;
        // Funding on Bybit: charged at each funding time on the position held then
        // (longs pay a positive rate). The paper simulator charges none; a comparison counts it.
        if (!paper || book_.comparison) {
            auto& f = funding_[t.symbol];
            if (f.next > 0 && wall >= f.next) {
                const double paid = it->second.qty * it->second.mark * f.rate;
                st_.cash -= paid;
                st_.fundingPaid += paid;
                f.next = 0;
                dirty_ = true;
            }
            if (t.nextFundingTime > wall) {
                f.rate = t.fundingRate;
                f.next = t.nextFundingTime;
            }
        }
    }
    return true;
}

double EchoTrader::paperSlip() const { return book_.comparison ? kSlip : 0.0; }

void EchoTrader::checkShortGuard() {
    const long hour = static_cast<long>(std::floor(nowSeconds() / 3600.0));
    bool on = false;
    {
        std::lock_guard lock(mu_);
        on = st_.settings.shortGuard;
    }
    if (!on) {
        guardHour_ = hour;  // switched on, it first looks at the next full hour
        guardRetryAt_ = 0;
        return;
    }
    const bool retry = guardRetryAt_ > 0 && monoSeconds() >= guardRetryAt_;
    if (hour == guardHour_ && !retry) return;
    if (!retry && guardRetryAt_ > 0) return;
    guardRetryAt_ = 0;
    if (!pollPrices(true)) {
        guardRetryAt_ = monoSeconds() + 20;
        return;
    }
    guardHour_ = hour;
    if (guardShorts() > 0) guardRetryAt_ = monoSeconds() + 60;
}

int EchoTrader::guardShorts() {
    syncHoldings();
    std::vector<EchoHolding> jumped;
    {
        std::lock_guard lock(mu_);
        for (const auto& [sym, h] : holdings_) {
            auto px = marks_.find(sym);
            if (h.qty < 0 && h.ref > 0 && h.vol > 0 && px != marks_.end() && px->second / h.ref - 1 > kGuardJump * h.vol) jumped.push_back(h);
        }
    }
    if (jumped.empty()) return 0;
    closeHoldings(jumped, paperSlip() * 2);  // in a squeeze it costs more
    int failed = 0;
    for (const auto& h : jumped) {
        double up = 0, left = 0;
        {
            std::lock_guard lock(mu_);
            up = (marks_[h.symbol] / h.ref - 1) * 100;
            auto it = holdings_.find(h.symbol);
            left = it == holdings_.end() ? 0.0 : it->second.qty;
            if (left == 0) {
                st_.cut[h.symbol] = nowSeconds();
                ++st_.cuts;
                dirty_ = true;
            }
        }
        failed += left != 0;
        const std::string text = "short guard: " + h.symbol + " is up " + fmt(up, 1) + "% since the daily rebalance (it moves " + fmt(h.vol * 100, 1) +
                                 "% on a normal day)" + (left == 0 ? "; its short is closed until the next daily one" : "; its short could not be closed, trying again in a minute");
        log(text);
        alert(left == 0 ? 0 : 1, book_.name + " " + text);
    }
    publishClaims();
    saveState();
    return failed;
}

int EchoTrader::testGuard(const std::map<std::string, double>& prices) {
    {
        std::lock_guard lock(mu_);
        for (const auto& [sym, px] : prices) marks_[sym] = px;
    }
    const int before = status().cuts;
    guardShorts();
    return status().cuts - before;
}

void EchoTrader::syncHoldings() {
    broker_->refresh();
    const auto positions = broker_->positions();
    Account a = broker_->account();
    std::vector<std::string> notes;
    {
        std::lock_guard lock(mu_);
        st_.account = a;
        for (auto it = holdings_.begin(); it != holdings_.end();) {
            auto& h = it->second;
            double actual = 0, mark = 0, entry = 0, upnl = 0;
            for (const auto& p : positions)
                if (p.symbol == h.symbol) {
                    actual = p.size;
                    mark = p.mark;
                    entry = p.entry;
                    upnl = p.upnl;
                }
            if (mark > 0) h.mark = mark;
            if (h.mark <= 0 && marks_.count(h.symbol)) h.mark = marks_[h.symbol];
            h.entry = entry > 0 ? entry : h.entry;
            h.upnl = upnl;
            const double tol = std::max(h.ins.qtyStep * 0.5, 1e-12);
            if (std::fabs(actual - h.qty) > tol) {
                // Closed or changed outside the Echo trader (by hand, a liquidation): the
                // difference counts as sold at the mark, so its money stays right.
                const double px = h.mark > 0 ? h.mark : h.entry;
                st_.cash += (h.qty - actual) * px;
                notes.push_back(h.symbol + ": the position changed outside the " + book_.name + " (" + fmt(h.qty, 8) + " -> " + fmt(actual, 8) +
                                "); its money counts the change at " + fmt(px, decimalsOf(h.ins.tickSizeStr)));
                h.qty = actual;
                dirty_ = true;
            }
            if (h.qty == 0) {
                it = holdings_.erase(it);
                dirty_ = true;
            } else {
                ++it;
            }
        }
        const double v = totalLocked();
        st_.highValue = std::max(st_.highValue, v);
    }
    for (const auto& n : notes) log(n);
    publishClaims();
}

void EchoTrader::publishClaims() {
    if (!claims_) return;
    std::set<std::string> mine;
    {
        std::lock_guard lock(mu_);
        for (const auto& [sym, h] : holdings_)
            if (h.qty != 0) mine.insert(sym);
    }
    claims_->set(book_.role, std::move(mine));
}

bool EchoTrader::rebalance() {
    const EchoSettings set = [&] {
        std::lock_guard lock(mu_);
        return st_.settings;
    }();
    setPhase("downloading the markets' " + book_.data);
    EchoMarketData d = book_.download(rest_, set, &stop_, [this](int done, int total) {
        setPhase("downloading the markets' " + book_.data + ": " + percent(done, total));
    });
    if (stop_) return false;
    if (!d.error.empty()) {
        log("rebalance put off: " + d.error + "; trying again in 5 min");
        return false;
    }
    const int total = static_cast<int>(d.symbols.size());
    if (total > 0 && d.failed * 10 > total) {
        log("rebalance put off: the " + book_.data + " of " + std::to_string(d.failed) + " of " + std::to_string(total) +
            " markets could not be downloaded; trying again in 5 min");
        return false;
    }
    return rebalanceWith(d);
}

bool EchoTrader::testRebalance(const EchoMarketData& d) {
    syncHoldings();
    return rebalanceWith(d);
}

bool EchoTrader::rebalanceWith(const EchoMarketData& d) {
    syncHoldings();
    const EchoSettings set = [&] {
        std::lock_guard lock(mu_);
        return st_.settings;
    }();
    const double slot = d.hours ? d.hours->at : times(set).slot(nowSeconds());
    // The day's first rebalance (the daily one), or another one on the same day? The shorts the guard closed come
    // back only with the new day, and only then is profit set aside when it rebalances more than once a day.
    const bool newDay = std::floor(slot / kDay) > std::floor(lastSlot_ / kDay);
    const bool daily = newDay || times(set).every >= kDay;
    Account acct = broker_->account();
    double money = 0;
    std::string lockNote;
    {
        std::lock_guard lock(mu_);
        for (auto& [sym, h] : holdings_)
            if (d.prices.count(sym)) h.mark = d.prices.at(sym);
        if (daily) lockNote = lockProfitLocked(set);  // new profit set aside first: it is never sized on
        money = tradingLocked();
    }
    if (!lockNote.empty()) log(lockNote);
    double sized = money;
    std::string cut;
    if (acct.valid && acct.equity < sized) {
        sized = acct.equity;
        cut = "; the account has only " + usd(acct.equity) + ", so it trades that";
    }
    if (!(sized >= 10)) {
        log("rebalance skipped: " + std::string(acct.valid ? "its money is " + usd(sized) : "no account balance yet") +
            " (it needs at least 10 USDT)");
        std::lock_guard lock(mu_);
        lastSlot_ = std::max(lastSlot_, slot);
        return true;
    }

    // Coins it must not hold: held by another trader, or with a position it did not open.
    std::set<std::string> skip;
    std::set<std::string> mine;
    {
        std::lock_guard lock(mu_);
        for (const auto& [sym, h] : holdings_) mine.insert(sym);
    }
    std::set<std::string> foreign;
    for (const auto& p : broker_->positions())
        if (!mine.count(p.symbol) && p.size != 0) foreign.insert(p.symbol);
    for (const auto& [base, sym] : d.symbols)
        if (!mine.count(sym) && (foreign.count(sym) || (claims_ && claims_->heldByOther(book_.role, sym)))) skip.insert(base);
    echo::Targets t = book_.targets(d, set, skip, sized);
    if (!t.error.empty()) {
        log("rebalance put off: " + t.error + "; trying again in 5 min");
        return false;
    }
    {
        std::lock_guard lock(mu_);
        if (newDay) st_.cut.clear();
        for (const auto& [sym, at] : st_.cut) {
            auto w = t.weights.find(sym);
            if (!set.shortGuard || w == t.weights.end() || w->second >= 0) continue;
            t.gross += w->second;
            t.net -= w->second;
            --t.shorts;
            t.weights.erase(w);
        }
    }

    // Orders: positions it holds to the targets for its money.
    std::map<std::string, double> positions, prices;
    std::map<std::string, Instrument> instruments;
    {
        std::lock_guard lock(mu_);
        for (const auto& [sym, h] : holdings_) {
            positions[sym] = h.qty;
            instruments[sym] = h.ins;
        }
    }
    for (const auto& sym : d.stale) {
        positions.erase(sym);
        t.weights.erase(sym);
    }
    for (const auto& [sym, w] : t.weights) instruments[sym] = d.instruments.at(sym);
    for (const auto& [sym, ins] : instruments) {
        auto pit = d.prices.find(sym);
        if (pit != d.prices.end()) prices[sym] = pit->second;
    }
    for (const auto& [sym, q] : positions)
        if (!prices.count(sym) && !t.weights.count(sym)) log(sym + ": no price for it now, so its position stays as it is");
    auto orders = echo::reconcile(t.weights, sized, positions, prices, instruments, set.minOrder, set.band);
    // Reductions first, so the margin they free is there for the rest.
    std::stable_partition(orders.begin(), orders.end(), [](const echo::PlannedOrder& o) { return o.reduceOnly; });

    setPhase("placing " + std::to_string(orders.size()) + " orders");
    const bool paper = broker_->env() == TradeEnv::Paper;
    int failed = 0;
    std::vector<std::string> lines;
    for (const auto& o : orders) {
        if (stop_) break;
        const Instrument& ins = instruments.at(o.symbol);
        const double px = prices.at(o.symbol);
        if (paper) broker_->onPrice(o.symbol, px);
        OrderRequest req;
        req.symbol = o.symbol;
        req.side = o.buy ? Side::Buy : Side::Sell;
        req.type = OrderType::Market;
        req.qty = o.qty;
        req.reduceOnly = o.reduceOnly;
        req.leverage = std::clamp(set.leverage, 1, std::max(1, static_cast<int>(ins.maxLeverage)));
        req.tag = book_.file;
        ActionResult r = broker_->placeOrder(req, ins);
        const std::string qtyText = formatStepFloor(o.qty, ins.qtyStep, decimalsOf(ins.qtyStepStr));
        lines.push_back(std::string(o.buy ? "buy " : "sell ") + qtyText + " " + o.symbol + " (" + o.reason + ", ~" + fmt(o.notional, 2) +
                        " USDT)" + (r.ok ? "" : " FAILED: " + r.message));
        if (!r.ok) ++failed;
    }

    // What the exchange now holds: its money counts each change at the price used.
    broker_->refresh();
    const auto after = broker_->positions();
    auto heldNow = [&](const std::string& sym) {
        for (const auto& p : after)
            if (p.symbol == sym) return p;
        return Position{};
    };
    {
        std::lock_guard lock(mu_);
        std::set<std::string> touched;
        for (const auto& o : orders) touched.insert(o.symbol);
        for (const auto& sym : touched) {
            const Position p = heldNow(sym);
            const double before = holdings_.count(sym) ? holdings_[sym].qty : 0.0;
            const double change = p.size - before;
            const double px = prices.at(sym);
            st_.cash -= change * px + std::fabs(change) * px * (kFee + paperSlip());
            st_.feesPaid += std::fabs(change) * px * kFee;
            if (p.size == 0) {
                holdings_.erase(sym);
                continue;
            }
            auto& h = holdings_[sym];
            if (before * p.size <= 0) h.ref = 0;  // new, or turned round
            h.symbol = sym;
            h.qty = p.size;
            h.ins = instruments.at(sym);
            h.mark = p.mark > 0 ? p.mark : px;
            h.entry = p.entry;
            h.upnl = p.upnl;
        }
        for (auto& [sym, h] : holdings_) {
            h.target = t.weights.count(sym) ? t.weights.at(sym) : 0.0;
            const bool fresh = newDay || !(h.ref > 0);
            if (fresh && prices.count(sym)) h.ref = prices.at(sym);
            if ((fresh || !(h.vol > 0)) && t.vol.count(sym)) h.vol = t.vol.at(sym);
        }
        st_.targets = t;
        st_.lastOrders = orders;
        st_.lastFailed = failed;
        st_.lastRebalance = nowSeconds();
        const double v = totalLocked();
        st_.highValue = std::max(st_.highValue, v);
        st_.history.push_back({nowSeconds(), v});
        trimHistory(st_.history, nowSeconds());
        lastSlot_ = std::max(lastSlot_, slot);
        dirty_ = true;
    }
    publishClaims();
    saveState();

    moveLockedOut(set);
    const EchoStatus done = status();
    const double v = done.value;
    const double budget = set.budget;
    std::string picks;
    if (daily) {
        std::vector<std::pair<std::string, double>> w(t.weights.begin(), t.weights.end());
        std::sort(w.begin(), w.end(), [](const auto& a, const auto& b) { return std::fabs(a.second) > std::fabs(b.second); });
        const size_t shown = w.size() > 12 ? 10 : w.size();  // the biggest; the app lists them all
        for (size_t i = 0; i < shown; ++i)
            picks += (picks.empty() ? "" : ", ") + std::string(w[i].second > 0 ? "long " : "short ") + w[i].first;
        if (shown < w.size()) picks += " and " + std::to_string(w.size() - shown) + " more";
    }
    std::string text = "rebalanced on the " + t.asof + " close: " + std::to_string(t.longs) + " long, " + std::to_string(t.shorts) +
                       " short" + (picks.empty() ? "" : " (" + picks + ")") + ", positions " + fmt(t.gross, 2) +
                       "x its " + (done.locked > 0 ? "trading " : "") + "money " + usd(sized) + cut + ", volatility scale " +
                       fmt(t.scale, 2) + ", " + std::to_string(orders.size()) + " orders" +
                       (failed ? ", " + std::to_string(failed) + " FAILED" : "") + ". Its money " + usd(v) + " (" +
                       signedPct((v / budget - 1) * 100) + " on its budget " + usd(budget) + ")";
    if (const auto months = monthlyResults(done, nowSeconds()); !months.empty())
        text += ", " + monthText(months.back().year, months.back().month) + " " + signedPct(months.back().pct);
    if (done.locked > 0)
        text += "; set aside " + usd(done.locked) + (!lockNote.empty() ? " (+" + fmt(done.lastLocked, 2) + " today)" : std::string()) +
                ", never traded again";
    if (!t.skipped.empty())
        text += "; left out " + std::to_string(t.skipped.size()) + " coins (" + book_.skipped(set) + ")";
    log(text);
    // The daily rebalance lists its orders; those in between take one line and send no summary.
    std::string brief;
    for (const auto& l : lines)
        if (daily || l.find("FAILED") != std::string::npos) log("  " + l);
        else brief += (brief.empty() ? "" : ", ") + l.substr(0, l.find(" ("));
    if (!brief.empty()) log("  " + brief);
    if (failed || daily) alert(failed ? 1 : 2, book_.name + " " + text);
    return true;
}

void EchoTrader::closeEverything() {
    {
        std::lock_guard lock(mu_);
        st_.closing = true;
    }
    setPhase("closing its positions");
    syncHoldings();
    pollPrices(true);
    std::vector<EchoHolding> list;
    {
        std::lock_guard lock(mu_);
        for (const auto& [sym, h] : holdings_) list.push_back(h);
    }
    const int failed = closeHoldings(list, paperSlip());
    {
        std::lock_guard lock(mu_);
        st_.targets.weights.clear();
        st_.cut.clear();
        st_.history.push_back({nowSeconds(), totalLocked()});
        dirty_ = true;
    }
    publishClaims();
    saveState();
    const double v = status().value;
    const std::string text = failed ? std::to_string(failed) + " of its positions could not be closed; close them on the Trade tab"
                                    : "closed its positions. Its money " + usd(v) + " (" + signedPct((v / st_.settings.budget - 1) * 100) +
                                          " on its budget)";
    log(text);
    alert(failed ? 1 : 0, book_.name + " " + text);
    std::lock_guard lock(mu_);
    st_.closing = false;
}

int EchoTrader::closeHoldings(const std::vector<EchoHolding>& list, double slip) {
    const bool paper = broker_->env() == TradeEnv::Paper;
    int failed = 0;
    std::set<std::string> sent;
    for (const auto& h : list) {
        double px = h.mark;
        {
            std::lock_guard lock(mu_);
            if (marks_.count(h.symbol)) px = marks_[h.symbol];
        }
        if (paper && px > 0) broker_->onPrice(h.symbol, px);
        ActionResult r = broker_->closePosition(h.symbol, h.ins);
        log(h.symbol + ": closed its " + std::string(h.qty > 0 ? "long" : "short") + (r.ok ? "" : " - FAILED: " + r.message));
        if (r.ok) sent.insert(h.symbol);
        else ++failed;
    }
    broker_->refresh();
    auto after = broker_->positions();
    // Bybit accepts an order before it fills it: the position can still be listed for a moment.
    auto listed = [&] { return std::any_of(after.begin(), after.end(), [&](const Position& p) { return p.size != 0 && sent.count(p.symbol) > 0; }); };
    for (int i = 0; i < 5 && listed() && sleepFor(1.0); ++i) {
        broker_->refresh();
        after = broker_->positions();
    }
    std::lock_guard lock(mu_);
    for (const auto& h : list) {
        auto it = holdings_.find(h.symbol);
        if (it == holdings_.end()) continue;
        double size = 0;
        for (const auto& p : after)
            if (p.symbol == it->first) size = p.size;
        const double change = size - it->second.qty;
        const double px = marks_.count(it->first) ? marks_[it->first] : it->second.mark;
        st_.cash -= change * px + std::fabs(change) * px * (kFee + slip);
        st_.feesPaid += std::fabs(change) * px * kFee;
        it->second.qty = size;
        if (size == 0) holdings_.erase(it);
        dirty_ = true;
    }
    return failed;
}

void EchoTrader::saveState() {
    json j;
    {
        std::lock_guard lock(mu_);
        json holds = json::object();
        for (const auto& [sym, h] : holdings_)
            holds[sym] = {{"qty", h.qty}, {"target", h.target}, {"entry", h.entry}, {"mark", h.mark}, {"ref", h.ref}, {"vol", h.vol}, {"ins", insJson(h.ins)}};
        json hist = json::array();
        for (const auto& [t, v] : st_.history) hist.push_back(json::array({t, v}));
        json moves = json::array();
        for (const auto& [t, v] : st_.moves) moves.push_back(json::array({t, v}));
        json lines = json::array();
        for (size_t i = st_.log.size() > 150 ? st_.log.size() - 150 : 0; i < st_.log.size(); ++i) lines.push_back(st_.log[i]);
        j = {{"version", 1},
             {"budget", savedBudget_ >= 0 ? savedBudget_ : st_.settings.budget},
             {"cash", st_.cash},
             {"highValue", st_.highValue},
             {"locked", st_.locked},
             {"lockedOut", st_.lockedOut},
             {"lockMark", st_.lockMark},
             {"lastLocked", st_.lastLocked},
             {"lastLockAt", st_.lastLockAt},
             {"fundingPaid", st_.fundingPaid},
             {"feesPaid", st_.feesPaid},
             {"startedAt", st_.startedAt},
             {"lastRebalance", st_.lastRebalance},
             {"lastSlot", lastSlot_},
             {"lastDay", static_cast<long>(std::floor(lastSlot_ / kDay))},  // for versions before 0.23.0
             {"holdings", holds},
             {"targets", targetsJson(st_.targets)},
             {"lastFailed", st_.lastFailed},
             {"history", hist},
             {"moves", moves},
             {"cut", st_.cut},
             {"cuts", st_.cuts},
             {"log", lines}};
        dirty_ = false;
    }
    writeFile(statePath(st_.env, book_.file), j.dump(1));
    lastSave_ = monoSeconds();
}

namespace {

// The saved state into a status, its holdings and the slot of its last rebalance.
void parseState(const json& j, EchoStatus& st, std::map<std::string, EchoHolding>& holdings, double& lastSlot) {
    const double budget = st.settings.budget;
    st.cash = j.value("cash", budget);
    st.highValue = j.value("highValue", budget);
    st.locked = std::max(0.0, j.value("locked", 0.0));
    st.lockedOut = std::clamp(j.value("lockedOut", 0.0), 0.0, st.locked);
    st.lockMark = j.value("lockMark", budget);
    st.lastLocked = j.value("lastLocked", 0.0);
    st.lastLockAt = j.value("lastLockAt", 0.0);
    st.fundingPaid = j.value("fundingPaid", 0.0);
    st.feesPaid = j.value("feesPaid", 0.0);
    st.startedAt = j.value("startedAt", nowSeconds());
    st.lastRebalance = j.value("lastRebalance", 0.0);
    st.lastFailed = j.value("lastFailed", 0);
    lastSlot = j.contains("lastSlot") ? j.value("lastSlot", -1.0) : static_cast<double>(j.value("lastDay", -1L)) * kDay;  // before 0.23.0: a day
    holdings.clear();
    if (j.contains("holdings") && j["holdings"].is_object())
        for (auto it = j["holdings"].begin(); it != j["holdings"].end(); ++it) {
            EchoHolding h;
            h.symbol = it.key();
            h.qty = it.value().value("qty", 0.0);
            h.target = it.value().value("target", 0.0);
            h.entry = it.value().value("entry", 0.0);
            h.mark = it.value().value("mark", 0.0);
            h.ref = it.value().value("ref", 0.0);
            h.vol = it.value().value("vol", 0.0);
            h.ins = insFrom(h.symbol, it.value().value("ins", json::object()));
            if (h.qty != 0) holdings[h.symbol] = h;
        }
    st.targets = targetsFrom(j.value("targets", json::object()));
    st.history.clear();
    if (j.contains("history") && j["history"].is_array())
        for (const auto& p : j["history"])
            if (p.is_array() && p.size() == 2 && p[0].is_number() && p[1].is_number())
                st.history.push_back({p[0].get<double>(), p[1].get<double>()});
    st.moves.clear();
    if (j.contains("moves") && j["moves"].is_array()) {
        for (const auto& p : j["moves"])
            if (p.is_array() && p.size() == 2 && p[0].is_number() && p[1].is_number()) st.moves.push_back({p[0].get<double>(), p[1].get<double>()});
    } else if (st.history.size() > 1) {
        // Saved before 0.22.0, which kept no budget changes. The first entry is its first budget less
        // fees; when that is not the budget now, it was changed at the step that fits best.
        const double change = j.value("budget", budget) - st.history.front().second;
        if (std::fabs(change) > 0.03 * st.history.front().second) {
            size_t at = 1;
            auto off = [&](size_t i) { return std::fabs(st.history[i].second - st.history[i - 1].second - change); };
            for (size_t i = 2; i < st.history.size(); ++i)
                if (off(i) < off(at)) at = i;
            if (off(at) < 0.3 * std::fabs(change)) st.moves.push_back({st.history[at].first, change});
            else st.moves.push_back({st.history.back().first + 1, change});  // since the last rebalance
        }
    }
    st.cut.clear();
    if (j.contains("cut") && j["cut"].is_object())
        for (auto it = j["cut"].begin(); it != j["cut"].end(); ++it)
            if (it.value().is_number()) st.cut[it.key()] = it.value().get<double>();
    st.cuts = j.value("cuts", 0);
    st.log.clear();
    if (j.contains("log") && j["log"].is_array())
        for (const auto& l : j["log"])
            if (l.is_string()) st.log.push_back(l.get<std::string>());
    // A budget changed while it was off: its money moves by the change.
    const double was = j.value("budget", budget);
    if (was != budget) {
        st.cash += budget - was;
        st.highValue = std::max(0.0, st.highValue + budget - was);
        st.lockMark = std::max(0.0, st.lockMark + budget - was);
        st.moves.push_back({nowSeconds(), budget - was});
    }
}

}  // namespace

std::string monthText(int year, int month) {
    static const char* const kNames[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    return std::string(kNames[std::clamp(month, 1, 12) - 1]) + " " + std::to_string(year);
}

void trimHistory(std::vector<std::pair<double, double>>& h, double now) {
    const double recent = (std::floor(now / kDay) - 30) * kDay;
    std::vector<std::pair<double, double>> kept;
    for (size_t i = 0; i < h.size();) {
        if (h[i].first >= recent) {
            kept.push_back(h[i++]);
            continue;
        }
        size_t end = i, low = i, high = i;
        for (; end < h.size() && std::floor(h[end].first / kDay) == std::floor(h[i].first / kDay); ++end) {
            if (h[end].second < h[low].second) low = end;
            if (h[end].second > h[high].second) high = end;
        }
        for (size_t k = i; k < end; ++k)
            if (k == i || k == low || k == high) kept.push_back(h[k]);
        i = end;
    }
    if (kept.size() > kMaxHistory) kept.erase(kept.begin(), kept.end() - static_cast<long>(kMaxHistory));
    h = std::move(kept);
}

std::vector<MonthResult> monthlyResults(const EchoStatus& st, double now) {
    // Its money at the start, after each rebalance and now.
    std::vector<std::pair<double, double>> v;
    double start = st.settings.budget;
    for (const auto& m : st.moves) start -= m.second;
    if (st.history.size() < kMaxHistory && st.startedAt > 0 && start > 0) v.push_back({st.startedAt, start});  // else the oldest are gone
    for (const auto& h : st.history)
        if (v.empty() || h.first >= v.back().first) v.push_back(h);
    if (st.lastRebalance > 0 && !v.empty() && now - v.back().first > 1) v.push_back({now, st.value});
    std::vector<MonthResult> out;
    std::vector<double> growth;
    for (size_t i = 1; i < v.size(); ++i) {
        const auto [from, was] = v[i - 1];
        const auto [to, is] = v[i];
        double moved = 0;
        for (const auto& m : st.moves)
            if (m.first > from && m.first <= to) moved += m.second;
        const std::time_t t = static_cast<std::time_t>(from);
        std::tm tm{};
#ifdef _WIN32
        gmtime_s(&tm, &t);
#else
        gmtime_r(&t, &tm);
#endif
        if (out.empty() || out.back().year != tm.tm_year + 1900 || out.back().month != tm.tm_mon + 1) {
            out.push_back({tm.tm_year + 1900, tm.tm_mon + 1, 0, 0});
            growth.push_back(1);
        }
        const double made = is - moved - was;
        out.back().profit += made;
        if (was > 0) growth.back() *= std::max(0.0, 1 + made / was);
        out.back().pct = (growth.back() - 1) * 100;
    }
    return out;
}

double maxDrawdownPct(const EchoStatus& st) {
    // On growth, so a changed budget is neither a gain nor a fall.
    double start = st.settings.budget, was = 0, at = st.startedAt, level = 1, high = 1, worst = 0;
    for (const auto& m : st.moves) start -= m.second;
    was = st.history.size() < kMaxHistory ? start : st.history.front().second;
    auto step = [&](double t, double v) {
        for (const auto& m : st.moves)
            if (m.first > at && m.first <= t) v -= m.second;
        if (was > 0) level *= std::max(0.0, v / was);
        high = std::max(high, level);
        worst = std::max(worst, 1 - level / high);
    };
    for (const auto& [t, v] : st.history) {
        step(t, v);
        was = v;
        at = t;
    }
    if (st.lastRebalance > 0) step(1e18, st.value);
    return worst * 100;
}

std::optional<EchoStatus> EchoTrader::savedStatus(TradeEnv env, const EchoSettings& settings, const std::string& file) {
    auto text = readFile(statePath(env, file));
    if (!text) return std::nullopt;
    EchoStatus st;
    st.env = env;
    st.settings = settings;
    st.phase = "stopped";
    std::map<std::string, EchoHolding> holdings;
    double lastSlot = -1;
    try {
        parseState(json::parse(*text), st, holdings, lastSlot);
    } catch (...) {
        return std::nullopt;
    }
    double inAccount = st.cash;
    for (const auto& [sym, h] : holdings) {
        inAccount += h.qty * (h.mark > 0 ? h.mark : h.entry);
        st.holdings.push_back(h);
    }
    st.value = inAccount + st.lockedOut;
    st.trading = inAccount - std::max(0.0, st.locked - st.lockedOut);
    return st;
}

void EchoTrader::loadState() {
    auto text = readFile(statePath(st_.env, book_.file));
    std::lock_guard lock(mu_);
    const double budget = st_.settings.budget;
    savedBudget_ = budget;
    dirty_ = true;
    if (!text) {
        st_.cash = budget;
        st_.highValue = budget;
        st_.lockMark = budget;
        st_.startedAt = nowSeconds();
        return;
    }
    try {
        const json j = json::parse(*text);
        parseState(j, st_, holdings_, lastSlot_);
        const double was = j.value("budget", budget);
        if (was != budget)
            st_.log.push_back(fmtTime(nowSeconds(), true, true) + "  budget changed from " + usd(was) + " to " + usd(budget) +
                              " while it was off; its money moves by the change");
    } catch (const std::exception& e) {
        logWarn(book_.file + " state unreadable, starting fresh: " + e.what());
        st_.cash = budget;
        st_.highValue = budget;
        st_.lockMark = budget;
        st_.startedAt = nowSeconds();
    }
}

void EchoTrader::loop() {
    setPhase("starting");
    loadState();
    pollPrices(true);
    syncHoldings();
    {
        const auto s = status();
        log(std::string("started on ") + envLabel(st_.env) + ": budget " + usd(s.settings.budget) + ", its money " + usd(s.value) + ", " +
            std::to_string(s.holdings.size()) + " positions; " + book_.about(s.settings) + "), rebalanced " + timesText(s.settings) +
            (s.settings.lockShare > 0 ? "; profit lock " + (s.settings.lockShare >= 1 ? std::string("all") : fmt(s.settings.lockShare * 100, 0) + "%") +
                                            " above " + usd(s.lockMark > 0 ? s.lockMark : s.settings.budget) + ", set aside so far " + usd(s.locked)
                                      : std::string()));
    }
    saveState();
    while (!stop_) {
        applyRequests();
        if (closeRequest_.exchange(false)) {
            closeEverything();
            finished_ = true;
            break;
        }
        pollPrices();
        if (monoSeconds() - lastSync_ > 15) {
            lastSync_ = monoSeconds();
            syncHoldings();
        }
        const bool now = rebalanceRequest_.exchange(false);
        const double wait = nextRebalanceAt() - nowSeconds();
        // As it was tested, the guard does not look at the hours of a rebalance.
        if (!now && !due() && !(wait > 0 && wait < 90)) checkShortGuard();
        if (now || due()) {
            if (now) log("rebalance asked for now");
            if (rebalance()) guardHour_ = static_cast<long>(std::floor(nowSeconds() / 3600.0));
            else retryAt_ = monoSeconds() + 300;
            if (stop_) break;
        } else {
            setPhase(monoSeconds() < retryAt_ ? "rebalance put off; trying again in " + durationText(retryAt_ - monoSeconds())
                                              : "holding; next rebalance in " + durationText(std::max(0.0, wait)));
        }
        if (dirty_ && monoSeconds() - lastSave_ > 30) saveState();
        sleepFor(1.0);
    }
    saveState();
    if (announceStop_ && !finished_) log("stopped; its positions stay open (no stops) until it is started again or you close them");
}

EchoPreview::~EchoPreview() {
    cancel_ = true;
    if (th_.joinable()) th_.join();
}

void EchoPreview::start(std::string marketRest, EchoSettings settings, double money, BookStrategy book) {
    if (busy_) return;
    if (th_.joinable()) th_.join();
    busy_ = true;
    cancel_ = false;
    progress_ = 0;
    {
        std::lock_guard lock(mu_);
        status_ = "loading the markets...";
    }
    th_ = std::thread([this, marketRest = std::move(marketRest), settings, money, book = std::move(book)] {
        bybit::Rest rest(marketRest);
        EchoMarketData d = book.download(rest, settings, &cancel_, [this, &book](int done, int total) {
            progress_ = total > 0 ? static_cast<float>(done) / static_cast<float>(total) : 0.f;
            std::lock_guard lock(mu_);
            status_ = "downloading the markets' " + book.data + ": " + percent(done, total);
        });
        Result r;
        r.money = money;
        r.prices = d.prices;
        if (d.error.empty()) r.targets = book.targets(d, settings, {}, money);
        else r.targets.error = d.error;
        r.finishedAt = nowSeconds();
        {
            std::lock_guard lock(mu_);
            status_ = r.targets.error.empty() ? "done" : r.targets.error;
            result_ = std::move(r);
        }
        progress_ = 1;
        busy_ = false;
    });
}

std::string EchoPreview::status() const {
    std::lock_guard lock(mu_);
    return status_;
}

std::optional<EchoPreview::Result> EchoPreview::result() const {
    std::lock_guard lock(mu_);
    return result_;
}

}  // namespace cw
