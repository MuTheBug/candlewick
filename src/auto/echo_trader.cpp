#include "auto/echo_trader.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <future>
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
constexpr double kFee = PaperBroker::kTakerFee;     // its fee estimate at market
constexpr double kWaited = PaperBroker::kMakerFee;  // and for a limit order that waited in the book
constexpr size_t kListed = 40;                      // the daily rebalance lists its orders one by one when there are no more
constexpr size_t kAtOnce = 6;                       // requests on their way to a real exchange together, when a lot has to be closed quickly
constexpr size_t kForcedKept = 2000;                // ids of forced fills it remembers

struct Tidy {  // made before a decision's market data, which takes hundreds of MB once an hour: hands them back when that is gone
    ~Tidy() { giveBackMemory(); }
};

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
            {"net", t.net},         {"scale", t.scale},   {"skipped", t.skipped},   {"error", t.error},
            {"note", t.note}};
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
    t.note = j.value("note", std::string());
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

// f(0) to f(n - 1), up to `most` of them at a time. One that throws has done nothing.
void together(size_t n, size_t most, const std::function<void(size_t)>& f) {
    std::atomic<size_t> next{0};
    const auto work = [&] {
        for (size_t i; (i = next++) < n;) {
            try {
                f(i);
            } catch (const std::exception& e) {
                logError(std::string("request to the exchange: ") + e.what());
            }
        }
    };
    std::vector<std::thread> pool;
    for (size_t t = 1; t < std::min(most, n); ++t) pool.emplace_back(work);
    work();
    for (auto& t : pool) t.join();
}

double priceOf(const EchoHolding& h) { return h.mark > 0 ? h.mark : h.entry; }
double stepOf(const EchoHolding& h) { return std::max(h.ins.qtyStep * 0.5, 1e-12); }  // sizes closer than that are the same

std::string clockUtc(double t) { return fmtTime(t, false).substr(11) + " UTC"; }

// The short guard is the daily book's: the learned engine sizes its shorts anew every hour.
bool guards(const EchoSettings& s) { return s.shortGuard && !s.learned; }

// More or less money to trade with. What it has made so far, and how far it is below its high, stays as it was.
void changeBudget(EchoStatus& st, double inAccount, double was, double now) {
    const double by = now - was, trading = inAccount - std::max(0.0, st.locked - st.lockedOut);
    if (trading > 0) st.stopHigh *= std::max(0.0, trading + by) / trading;
    st.cash += by;
    st.highValue = std::max(0.0, st.highValue + by);
    if (st.lockMark > 0) st.lockMark = std::max(0.0, st.lockMark + by);
    // With the first stake out, new money has to double what it trades with then.
    st.stakeFrom = by > 0 && st.locked >= was - 0.01 ? trading + by : std::max(10.0, st.stakeFrom + by);
    st.moves.push_back({nowSeconds(), by});
}

// The last known close of a coin (close.ffill().iloc[-1]).
double lastClose(const std::vector<Candle>& bars) { return bars.empty() ? 0.0 : bars.back().c; }

}  // namespace

std::map<std::string, double> cutEvenly(std::vector<EchoHolding> side, double share, double minOrder) {
    const auto worth = [](const EchoHolding& h) { return std::fabs(h.qty) * priceOf(h); };
    std::stable_sort(side.begin(), side.end(), [&](const EchoHolding& a, const EchoHolding& b) { return worth(a) > worth(b); });
    std::map<std::string, double> stays;
    for (const auto& h : side) stays[h.symbol] = share >= 1 ? 0.0 : std::fabs(h.qty);
    if (share >= 1 || !(share > 0)) return stays;
    double carry = 0;  // USDT that those before should have given and could not (below 0: gave too much)
    for (const bool first : {true, false}) {
        for (const auto& h : side) {
            double& q = stays[h.symbol];
            const double px = priceOf(h), have = q * px, want = (first ? share * have : 0) + carry;
            const double least = std::max({minOrder, h.ins.minNotional, h.ins.minOrderQty * px});
            double sell = 0;
            if (want > 0 && have > 0) {
                if (want >= have - 0.5 * least || (want < least && want >= 0.5 * have)) sell = q;  // closing it whole is always possible
                else if (want >= least) sell = floorToStep(want / px, h.ins.qtyStep);
                if (sell < q && sell * px < least * (1 - 1e-9)) sell = 0;
            }
            q -= sell;
            carry = want - sell * px;
        }
        if (!(carry > 0)) break;
    }
    return stays;
}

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
    if (const char* t = std::getenv("CANDLEWICK_STOP_SECONDS"); t && *t) testStopWait(std::max(0.0, std::atof(t)));  // for the tests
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
        if (j.contains("working") && j["working"].is_object())  // cut off in a rebalance: these may have opened something
            for (auto it = j["working"].begin(); it != j["working"].end(); ++it) out.insert(it.key());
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
            alert(1, book_.name + " stopped by an error: " + e.what() + ". Its positions stay as they are: start it again", true);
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
    s.stopLine = st_.settings.stopAt > 0 ? st_.locked + st_.stopHigh * (1 - st_.settings.stopAt) : 0;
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
    logTrade("[" + book_.file + "] " + text);
    appendLine(dataDir() + "/journal.jsonl",
               json({{"stage", book_.file + "-trader"}, {"time", fmtTime(nowSeconds(), false, true)}, {"env", envLabel(st_.env)}, {"event", text}})
                   .dump());
    if (sink_) sink_(line);
}

void EchoTrader::alert(int kind, const std::string& text, bool loud) {
    feed::publish(kind, std::string("[") + envLabel(st_.env) + "] " + text, loud);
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

void EchoTrader::setAsideLocked(double usdt) {
    const double trading = tradingLocked();
    st_.locked += usdt;
    st_.lockMark = trading - usdt;
    st_.lastLocked = usdt;
    st_.lastLockAt = nowSeconds();
    st_.stopHigh *= (trading - usdt) / trading;  // as many percent below its high as before
    below_ = above_ = {};
    dirty_ = true;
}

std::string EchoTrader::takeStakeLocked(const EchoSettings& set) {
    if (!(st_.stakeFrom > 0)) st_.stakeFrom = set.budget;
    const double trading = tradingLocked();
    if (!set.stakeOut || trading < 2 * st_.stakeFrom) return "";
    const double take = std::floor(std::min(set.budget - st_.locked, trading - st_.stakeFrom) * 100 + 1e-6) / 100;  // whole cents
    if (take < 1) return "";  // set aside already, as profit
    setAsideLocked(take);
    st_.stake += take;
    st_.stakeAt = st_.lastLockAt;
    return "its trading money has doubled to " + usd(trading) + ", so your stake of " + usd(take) + " is set aside and never traded again. It goes on with the " +
           usd(trading - take) + " it made";
}

std::string EchoTrader::lockProfitLocked(const EchoSettings& set) {
    if (!(st_.lockMark > 0)) st_.lockMark = set.budget;
    if (!(set.lockShare > 0)) return "";
    const double trading = tradingLocked();
    const double mark = st_.lockMark;
    if (!(trading > mark)) return "";
    const double share = std::min(1.0, set.lockShare);
    const double take = std::floor((trading - mark) * share * 100 + 1e-9) / 100;  // whole cents
    if (take < 0.01) return "";
    setAsideLocked(take);
    return "set aside " + usd(take) + " of new profit (" + (share >= 1 ? std::string("all of it") : fmt(share * 100, 0) + "%") +
           " above its mark " + usd(mark) + "); set aside so far " + usd(st_.locked) + ", never traded again. It now trades " +
           usd(tradingLocked());
}

void EchoTrader::moveLockedOut(const EchoSettings& set, bool again) {
    double pending = 0, here = 0, stake = 0;
    {
        std::lock_guard lock(mu_);
        pending = std::floor(((set.lockToFunding ? st_.locked : std::min(st_.locked, st_.stake)) - st_.lockedOut) * 100 + 1e-6) / 100;
        here = valueLocked();
        stake = st_.stake;
    }
    const bool paper = broker_->env() == TradeEnv::Paper || broker_->env() == TradeEnv::Demo;  // no Funding wallet
    if (pending < 1.0 || (notMoved_ && (!again || paper))) return;  // at least 1 USDT a move
    // Did you move it yourself? Then the account is that much short, and what it trades with stays.
    const Account a = broker_->account();
    const bool gone = !paper && a.valid && std::fabs(a.equity - (here - pending)) < 0.1 * pending;
    ActionResult r;
    if (gone) r.ok = true;
    else if (paper || (a.valid && a.equity > here - pending / 2)) r = broker_->moveToFunding(pending);
    else r.message = "the account holds only " + usd(a.equity);
    if (!r.ok) {
        log("the " + usd(pending) + " it set aside stays in this account, still never traded: " + r.message);
        if (stake > 0 && !notMoved_ && !paper)
            alert(1, book_.name + " could not move your stake to the Funding wallet: " + r.message + ". It is never traded again, but it still backs the positions. Move " +
                         usd(pending) + " yourself in the Bybit app (Assets, Transfer), or allow the API key to do it (Account Transfer)");
        notMoved_ = true;
        return;
    }
    notMoved_ = false;
    {
        std::lock_guard lock(mu_);
        st_.lockedOut += pending;
        st_.cash -= pending;
        dirty_ = true;
    }
    saveState();  // at once: a restart must never move the same money twice
    log(gone ? "the " + usd(pending) + " it set aside is no longer in the account: you have moved it"
             : "moved the " + usd(pending) + " it set aside to the Funding wallet (moved so far " + usd(status().lockedOut) + ")");
    if (!gone) alert(0, book_.name + " moved " + usd(pending) + (stake > 0 ? " to the Funding wallet: your stake is out" : " of profit to the Funding wallet"));
}

EchoStatus::Costs costsSince(const EchoStatus& st, double from) {
    EchoStatus::Costs all;
    for (auto it = st.costs.lower_bound(static_cast<long>(std::floor(from / kDay))); it != st.costs.end(); ++it) {
        all.value += it->second.value;
        all.cost += it->second.cost;
        all.waited += it->second.waited;
    }
    return all;
}

void EchoTrader::countCostsLocked(const std::vector<std::string>& turn) {
    const long today = static_cast<long>(std::floor(nowSeconds() / kDay));
    for (const auto& symbol : turn) {
        const Working& w = working_.at(symbol);
        if (!(w.done > 0) || !(w.first > 0)) continue;
        auto& c = st_.costs[today];
        c.value += w.value;
        c.cost += (w.buy ? 1 : -1) * (w.value - w.done * w.first) + w.fees;
        c.waited += w.waited;
    }
    st_.costs.erase(st_.costs.begin(), st_.costs.lower_bound(today - kCostDays + 1));
}

BookStrategy::Times EchoTrader::times(const EchoSettings& s) const {
    return book_.times ? book_.times(s) : BookStrategy::Times{kDay, s.rebalanceMinute * 60.0};
}

std::string EchoTrader::timesText(const EchoSettings& s) const {
    const auto t = times(s);
    return t.every >= kDay    ? "daily at " + utcMinute(static_cast<int>(t.after / 60)) + " UTC"
           : t.every == 3600 ? std::string("every hour")
                             : "every " + fmt(t.every / 3600, 0) + " hours";
}

int EchoTrader::leverage(const EchoSettings& s) const {
    const int most = book_.leverage ? book_.leverage(s) : s.leverage;
    // Where each position has only its own margin, a high leverage closes it after a small move.
    return broker_->account().marginMode == "ISOLATED_MARGIN" ? std::max(1, most / 2) : most;
}

double EchoTrader::nextRebalanceAt() const { return std::max(times(st_.settings).next(nowSeconds(), std::max(lastSlot_, slot_)), resumeAt_); }

bool EchoTrader::due() const { return times(st_.settings).slot(nowSeconds()) > lastSlot_ && monoSeconds() >= retryAt_ && nowSeconds() >= resumeAt_; }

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
            changeBudget(st_, valueLocked(), was, s->budget);
            below_ = above_ = {};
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
        if (s->stakeOut != st_.settings.stakeOut)
            note += std::string(note.empty() ? "" : "; ") + (!s->stakeOut ? std::string("the stake stays in")
                                                             : st_.locked >= s->budget - 0.01
                                                                 ? "stake out on: that much is set aside already"
                                                                 : "stake out on: once it trades with " + usd(2 * (st_.stakeFrom > 0 ? st_.stakeFrom : s->budget)) + ", your " + usd(s->budget - st_.locked) +
                                                                       " are set aside and never traded again");
        if (s->shortGuard != st_.settings.shortGuard)
            note += std::string(note.empty() ? "" : "; ") + (s->shortGuard ? "short guard on: checked every hour, a short up more than " + fmt(kGuardJump, 0) +
                        "x its daily volatility since the daily rebalance is closed until the next daily one" : std::string("short guard off"));
        if (s->hedgeGuard != st_.settings.hedgeGuard) {
            note += std::string(note.empty() ? "" : "; ") + (s->hedgeGuard ? "hedge guard on: when Bybit closes a part of its shorts or longs by force, the same share of the others is closed at once"
                                                                         : "hedge guard off");
            endGuardLocked();
        }
        const bool stopSet = s->stopAt != st_.settings.stopAt;
        if (stopSet)
            note += std::string(note.empty() ? "" : "; ") + (s->stopAt > 0 ? "emergency stop on: it closes everything and stops when its money has been " + fmt(s->stopAt * 100, 0) +
                                                                                 "% below its high for five minutes"
                                                                           : std::string("emergency stop off"));
        if (s->learned != st_.settings.learned)
            note += std::string(note.empty() ? "" : "; ") + "learned engine " + (s->learned ? "on" : "off") + ": it trades " + book_.about(*s) + "), rebalanced " + timesText(*s);
        st_.settings = *s;
        if (stopSet) measureStopLocked();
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
    auto list = tickers_ ? tickers_() : rest_.tickers(Category::Linear, &err);
    if (list.empty()) return false;
    const bool paper = broker_->env() == TradeEnv::Paper;
    const double wall = nowSeconds();
    std::lock_guard lock(mu_);
    for (const auto& t : list) {
        if (!(t.last > 0)) continue;
        marks_[t.symbol] = t.last;
        auto it = holdings_.find(t.symbol);
        if (const bool ordered = working_.count(t.symbol) > 0; ordered || it != holdings_.end()) {
            if (ordered) quotes_[t.symbol] = {t.last, t.bid, t.ask};
            if (paper) broker_->onPrice(t.symbol, t.last);  // the simulator values and fills on these
        }
        if (it == holdings_.end()) continue;
        it->second.mark = t.mark > 0 ? t.mark : t.last;
        // Funding on Bybit: charged at each funding time on the position held then
        // (longs pay a positive rate). The paper simulator charges none.
        if (!paper) {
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

void EchoTrader::checkShortGuard() {
    const long hour = static_cast<long>(std::floor(nowSeconds() / 3600.0));
    bool on = false;
    {
        std::lock_guard lock(mu_);
        on = guards(st_.settings);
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
    closeHoldings(jumped);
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
        if (!guards(st_.settings)) return 0;
    }
    const int before = status().cuts;
    guardShorts();
    return status().cuts - before;
}

void EchoTrader::syncHoldings(bool refresh) {
    if (refresh) broker_->refresh();
    const auto positions = broker_->positions();
    const auto fills = working_.empty() ? std::vector<Fill>{} : broker_->fills();
    Account a = broker_->account();
    std::vector<std::string> notes;
    {
        std::lock_guard lock(mu_);
        st_.account = a;
        takeForcedLocked(positions, fills, notes);
        for (auto& [sym, w] : working_) countFillsLocked(sym, w, positions, fills);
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
                // Closed or changed outside the Echo trader (by hand): the difference counts
                // as sold at the mark, so its money stays right.
                const double px = h.mark > 0 ? h.mark : h.entry;
                st_.cash += (h.qty - actual) * px;
                outside_[h.symbol] = {actual - h.qty, px, monoSeconds()};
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
        if (a.error.empty()) {
            syncedAt_ = nowSeconds();
            readAt_ = monoSeconds();
        }
    }
    for (const auto& n : notes) {
        log(n);
        if (n.rfind("Bybit closed", 0) == 0 && !guardRequest_) alert(1, book_.name + ": " + n);  // else the guard says so when it has acted
    }
    publishClaims();
    checkStop();
    checkHealth();
}

// ---------------------------------------------------------------------------
// Can it do its work?
// ---------------------------------------------------------------------------

// What does not mend itself is said aloud, again every three hours while it lasts, and once more when it is over. A few minutes
// without the exchange are usual; positions of several times its money that nobody looks after for longer are not.
void EchoTrader::checkHealth() {
    if (!(readAt_ > 0)) return;  // not under way yet
    const double now = monoSeconds();
    std::string text, key;
    bool over = false, lastDay = false;
    {
        std::lock_guard lock(mu_);
        const Account& a = st_.account;
        const size_t held = holdings_.size();
        const std::string left = held == 0 ? "" : held == 1 ? "; its position stays as it is" : "; its " + std::to_string(held) + " positions stay as they are";
        const bool behind = !st_.closing && times(st_.settings).slot(nowSeconds()) > lastSlot_ && nowSeconds() >= resumeAt_;
        int what = 0;
        double since = 0;
        const auto is = [&](int n, double from, double minutes) {
            if (what || !(from > 0) || now - from < minutes * minute_) return false;
            what = n;
            since = from;
            return true;
        };
        if (!a.error.empty() && is(1, readAt_, a.refused ? 2 : 10))
            text = a.refused ? "Bybit does not accept its API key (" + a.error + "): it can neither trade nor close anything" + left +
                                   ". Check the key on Bybit, under API, or make a new one and put it into the app's settings"
                             : "it cannot read its Bybit account (" + a.error + ")" + left;
        else if (is(2, unsavedSince_, 1))
            text = "it cannot save what it holds. Is the disk full? Make room: after a restart it would not know its latest positions";
        else if (idleTimes_ > 1 && (idleCoins_.empty() || idleCoins_.size() > 2) && is(3, idleSince_, 0))
            text = "it cannot trade: " + idleWhy_ + left;
        else if (behind && is(4, lateSince_, 90))
            text = "it could not rebalance" + (lateWhy_.empty() ? "" : ": " + lateWhy_) + left;
        if (!behind || (what && what != 4)) lateSince_ = 0;  // for another reason: it catches up when that is over
        else if (!(lateSince_ > 0)) lateSince_ = now;
        if (what) {
            if (what != trouble_) st_.trouble.since = nowSeconds() - (now - since);
            st_.trouble.text = text;
            if (what == trouble_ && now - troubleTold_ < 180 * minute_) text.clear();
            else {
                troubleTold_ = now;
                text += " (for " + durationText((now - since) * 60 / minute_) + " now)";
            }
        } else if (trouble_) {
            over = true;
            text = "it works again, after " + durationText(nowSeconds() - st_.trouble.since);
            st_.trouble = {};
        }
        trouble_ = what;
        // Bybit ends a key that is not tied to an IP address after three months.
        if (const double ends = a.key.expires, days = (ends - nowSeconds()) / kDay; a.key.known && ends > 0)
            for (const int d : {1, 3, 7, 14}) {
                if (days > d) continue;
                if (keyEnds_ == ends && keyDays_ <= d) break;  // it has said that
                key = "its API key ends " + (days < 1 ? std::string("within a day") : "on " + fmtTime(ends, false).substr(0, 10) + ", in " + fmt(std::floor(days), 0) + (days < 2 ? " day" : " days")) +
                      "; then it can neither trade nor close anything. Renew it on Bybit, under API. A key tied to an IP address, such as your server's, does not end";
                lastDay = d == 1;
                keyEnds_ = ends;
                keyDays_ = d;
                dirty_ = true;
                break;
            }
    }
    if (!text.empty()) {
        log(text);
        alert(1, book_.name + ": " + text, !over);
    }
    if (!key.empty()) {
        log(key);
        alert(1, book_.name + ": " + key, lastDay);
    }
}

bool EchoTrader::putOff(const std::string& why) {
    lateWhy_ = why;
    log("rebalance put off: " + why + "; trying again in 5 min");
    return false;
}

void EchoTrader::idle(const std::string& why) {
    if (why.empty()) {
        idleTimes_ = 0;
        idleSince_ = 0;
        idleCoins_.clear();
    } else if (idleTimes_++ == 0) {
        idleSince_ = monoSeconds();
    }
    idleWhy_ = why;
}

// ---------------------------------------------------------------------------
// The two safeguards (strategy/SAFEGUARDS.md)
// ---------------------------------------------------------------------------

// What the exchange closed by force since the last look: counted at the price of its fills, and as a part of that side
// of the book. The hedge guard has to act when one side has lost more of itself than the other.
void EchoTrader::takeForcedLocked(const std::vector<Position>& positions, const std::vector<Fill>& fills, std::vector<std::string>& notes) {
    std::erase_if(outside_, [](const auto& x) { return monoSeconds() - x.second.at > 900; });
    const auto list = broker_->forcedFills();
    double gone[2] = {0, 0};  // USDT of its longs, of its shorts
    std::set<std::string> coins[2];
    for (auto f = list.rbegin(); f != list.rend(); ++f) {  // the oldest first
        if (f->time < forcedSince_ || std::find(forcedSeen_.begin(), forcedSeen_.end(), f->id) != forcedSeen_.end()) continue;
        const double d = f->side == Side::Buy ? f->qty : -f->qty;
        const auto held = holdings_.find(f->symbol);
        const auto late = outside_.find(f->symbol);
        if (late != outside_.end() && late->second.qty * d > 0 && std::fabs(d) <= std::fabs(late->second.qty) * (1 + 1e-9)) {
            // The position showed it before the list of fills did, and it was counted at the mark: put right.
            st_.cash -= d * (f->price - late->second.price) + f->fee;
            late->second.qty -= d;
        } else if (held != holdings_.end() && held->second.qty * d < 0) {
            EchoHolding& h = held->second;
            double actual = 0, own = 0;
            for (const auto& p : positions)
                if (p.symbol == f->symbol) actual = p.size;
            if (const auto w = working_.find(f->symbol); w != working_.end()) {
                for (const auto& x : fills)
                    if (w->second.ids.count(x.order)) own += x.qty;
                own = std::max(0.0, own - w->second.done) * (w->second.buy ? 1 : -1);
            }
            const double left = actual - own - h.qty;  // of the change, not explained yet
            if (left * d <= 0 || std::fabs(left) < std::fabs(d) - stepOf(h)) {
                // The positions were read before it: at the next look. Unless they never show it: then it was made good by hand.
                if (nowSeconds() - f->time > 120) forcedSeen_.push_back(f->id);
                continue;
            }
            st_.cash -= d * f->price + f->fee;
            h.qty += d;
            if (std::fabs(h.qty) < stepOf(h)) h.qty = 0;
        } else {  // not a position of this trader
            forcedSeen_.push_back(f->id);
            continue;
        }
        st_.feesPaid += f->fee;
        forcedSeen_.push_back(f->id);
        gone[d > 0] += std::fabs(d) * f->price;
        coins[d > 0].insert(f->symbol);
    }
    while (forcedSeen_.size() > kForcedKept) forcedSeen_.pop_front();
    if (!(gone[0] + gone[1] > 0)) return;
    dirty_ = true;
    double held[2] = {0, 0};
    for (const auto& [sym, h] : holdings_) {
        const auto p = std::find_if(positions.begin(), positions.end(), [&](const Position& x) { return x.symbol == h.symbol; });
        held[h.qty < 0] += std::fabs(h.qty) * (p != positions.end() && p->mark > 0 ? p->mark : priceOf(h));
    }
    for (const int s : {0, 1}) {
        if (!(gone[s] > 0)) continue;
        const double share = gone[s] / (gone[s] + held[s]);
        keep_[s] *= 1 - share;
        forced_[s] += gone[s];
        notes.push_back("Bybit closed " + std::to_string(coins[s].size()) + (s ? " short" : " long") + (coins[s].size() == 1 ? "" : "s") + " by force: " +
                        usd(gone[s]) + ", " + fmt(share * 100, 0) + "% of its " + (s ? "shorts" : "longs"));
    }
    if (std::min(keep_[0], keep_[1]) >= (1 - kForcedShare) * std::max(keep_[0], keep_[1])) notes.back() += "; the next rebalance evens it out";
    else if (st_.settings.hedgeGuard) guardRequest_ = true;
    else notes.back() += "; the hedge guard is off, so the other side stays as it is";
}

void EchoTrader::watch() {
    if (broker_->env() == TradeEnv::Paper) return;
    if (monoSeconds() - broker_->refreshedAt() > book_.limits.looks) broker_->refresh();
    const double at = broker_->refreshedAt();
    if (at == watchedAt_) return;
    watchedAt_ = at;
    const auto list = broker_->forcedFills();
    const auto fresh = [&](const Fill& f) { return f.time >= forcedSince_ && std::find(forcedSeen_.begin(), forcedSeen_.end(), f.id) == forcedSeen_.end(); };
    if (std::any_of(list.begin(), list.end(), fresh)) syncHoldings(false);
}

void EchoTrader::endGuardLocked() {
    for (auto& [sym, h] : holdings_) h.cutTo = -1;
    for (const int s : {0, 1}) keep_[s] = 1, forced_[s] = 0;
    guardRequest_ = false;
    guardTries_ = 0;
}

// Its open orders come off the exchange and the cuts go at market, several at a time and the largest first; again, until
// every position is where it should be. What is not done after a few rounds is tried again from the loop.
void EchoTrader::guardHedge() {
    const double from = monoSeconds();
    guardRequest_ = false;  // another wave meanwhile sets it again
    double minOrder = 0;
    int weak = 0;
    {
        std::lock_guard lock(mu_);
        minOrder = st_.settings.minOrder;
        weak = keep_[0] < keep_[1] ? 0 : 1;
        const int other = 1 - weak;
        const double left = keep_[other] > 0 ? keep_[weak] / keep_[other] : 1;
        if (left < 1 - kForcedShare) {
            std::vector<EchoHolding> side;
            double before = 0, after = 0;
            for (const auto& [sym, h] : holdings_) {
                if (h.qty == 0 || (h.qty < 0) != (other == 1)) continue;
                side.push_back(h);
                if (h.cutTo >= 0) side.back().qty = std::copysign(std::min(std::fabs(h.qty), h.cutTo), h.qty);
                before += std::fabs(side.back().qty) * priceOf(h);
            }
            for (const auto& [sym, qty] : cutEvenly(std::move(side), left < 0.05 ? 1 : 1 - left, minOrder)) {
                EchoHolding& h = holdings_.at(sym);
                h.cutTo = qty;
                after += qty * priceOf(h);
            }
            keep_[other] = keep_[weak];
            // Nothing new in the middle of it: what it cut short goes on in the next hour that is at least ten minutes away, at the
            // time it would trade at (a daily book: a minute past the hour).
            auto t = times(st_.settings);
            if (t.every > 3600) t = {3600, 60};
            resumeAt_ = t.next(nowSeconds() + 600, t.slot(nowSeconds() + 600));
            const bool more = st_.hedge.at > 0 && st_.hedge.at > st_.lastRebalance;  // a second wave of the same event
            st_.hedge = {nowSeconds(), weak == 1, forced_[weak], 1 - keep_[weak], (more ? st_.hedge.cut : 0) + before - after, st_.hedge.times + (more ? 0 : 1)};
            guardTries_ = 0;
            dirty_ = true;
        }
    }
    setPhase(std::string("hedge guard: closing ") + (weak ? "longs" : "shorts"));
    struct Job {
        std::vector<std::string> cancel;
        OrderRequest req;
        Instrument ins;
        double usdt = 0;
        ActionResult did;
    };
    std::set<std::string> tooSmall;  // what is left of the cut, by the exchange's own word
    const auto todo = [&] {
        std::map<std::string, Job> jobs;
        for (const auto& o : ownOrders()) jobs[o.symbol].cancel.push_back(o.id);
        {
            std::lock_guard lock(mu_);
            for (const auto& [sym, h] : holdings_) {
                const double over = h.cutTo >= 0 ? std::fabs(h.qty) - h.cutTo : 0;
                if (over <= stepOf(h) || (h.cutTo > 0 && tooSmall.count(sym))) continue;
                Job& j = jobs[sym];
                j.req.side = h.qty > 0 ? Side::Sell : Side::Buy;
                j.req.qty = over + h.ins.qtyStep * 1e-6;  // the exact step, whatever the last digit says
                j.req.price = priceOf(h);
                j.req.reduceOnly = true;
                j.req.tag = book_.file;
                j.ins = h.ins;
                j.usdt = over * priceOf(h);
            }
        }
        std::vector<Job> list;
        for (auto& [sym, j] : jobs) {
            j.req.symbol = sym;
            list.push_back(std::move(j));
        }
        std::stable_sort(list.begin(), list.end(), [](const Job& a, const Job& b) { return a.usdt > b.usdt; });
        return list;
    };
    std::string error;
    for (int round = 0; round < 12 && !stop_ && !closeRequest_; ++round) {
        auto jobs = todo();
        if (jobs.empty()) break;
        std::map<std::string, double> done;  // before these orders
        for (const auto& j : jobs) {
            if (!(j.req.qty > 0)) continue;
            Working w;
            w.ins = j.ins;
            w.buy = j.req.side == Side::Buy;
            w.reduceOnly = w.market = true;
            w.price = j.req.price;
            w.qty = w.left = j.req.qty;
            if (const auto was = working_.find(j.req.symbol); was != working_.end() && was->second.buy == w.buy) {  // an order of the rebalance it cut short
                w.ids = was->second.ids;
                w.done = was->second.done;
                w.value = was->second.value;
                w.fees = was->second.fees;
                w.waited = was->second.waited;
                w.qty += w.done;
            }
            done[j.req.symbol] = w.done;
            working_[j.req.symbol] = std::move(w);
        }
        saveState();  // with what it is about to trade: after a restart it goes on from there
        together(jobs.size(), kAtOnce, [&](size_t i) {
            Job& j = jobs[i];
            for (const auto& id : j.cancel) broker_->cancelOrder(j.req.symbol, id);
            if (j.req.qty > 0) j.did = broker_->placeOrder(j.req, j.ins);
        });
        lastSent_ = monoSeconds();
        error.clear();
        for (const auto& j : jobs) {
            if (!(j.req.qty > 0)) continue;
            Working& w = working_.at(j.req.symbol);
            if (!j.did.id.empty()) w.ids.insert(j.did.id);
            w.error = j.did.ok ? std::string() : j.did.message;
            if (!j.did.ok && error.empty()) error = j.req.symbol + ": " + j.did.message;
            if (!j.did.ok && j.usdt < minOrder && j.did.message.find("retCode 110") != std::string::npos) tooSmall.insert(j.req.symbol);
        }
        // Bybit accepts an order before it fills it: the positions can take a moment to show it. What was turned down goes
        // again after half a second, and so does the rest of what has filled in part and moves no more.
        double rest = -1;
        for (int i = 0; i < 7 && !stop_; ++i) {
            if (i > 0) std::this_thread::sleep_for(std::chrono::milliseconds(500));
            syncHoldings();
            const auto open = todo();
            if (open.empty()) break;
            double usdt = 0;
            bool wait = i == 0;
            for (const auto& j : open) {
                usdt += j.usdt;
                const auto w = working_.find(j.req.symbol);
                wait |= !j.cancel.empty() || (w != working_.end() && w->second.error.empty() && w->second.done <= done[j.req.symbol]);
            }
            if (!wait && (usdt == rest || !error.empty())) break;
            rest = usdt;
        }
    }
    const bool done = todo().empty();
    if (done && !stop_ && !closeRequest_ && releaseOrders(10)) working_.clear();
    std::string text;
    {
        std::lock_guard lock(mu_);
        const auto& g = st_.hedge;
        const std::string closed = fmt(g.share * 100, 0) + "% of its " + (g.shorts ? "shorts" : "longs");
        const std::string others = g.shorts ? "longs" : "shorts";
        if (done) {
            for (auto& [sym, h] : holdings_) h.cutTo = -1;
            text = "hedge guard: Bybit closed " + closed + " by force (" + usd(g.forced) + "), so the same share of its " + others + " was closed too (" + usd(g.cut) +
                   ")" + (guardTries_ > 0 ? std::string() : " within " + fmt(std::max(1.0, std::ceil(monoSeconds() - from)), 0) + " s") + ". Its money is " +
                   usd(totalLocked()) + " now; it trades again at " + clockUtc(nextRebalanceAt());
            guardTries_ = 0;
        } else {
            guardRequest_ = true;
            guardTryAt_ = monoSeconds() + 3;
            if (guardTries_++ % 20 == 0 && !stop_ && !closeRequest_)
                text = "hedge guard: Bybit closed " + closed + " by force, and its " + others + " could not all be closed yet" + (error.empty() ? "" : " (" + error + ")") +
                       "; it goes on trying";
        }
        dirty_ = true;
    }
    if (!text.empty()) {
        log(text);
        alert(1, book_.name + " " + text);
    }
    publishClaims();
    saveState();
}

void EchoTrader::lookAfter() {
    checkHealth();
    watch();  // before the prices: a slow answer about those must not hold the hedge guard up
    if (guardRequest_ && monoSeconds() >= guardTryAt_) guardHedge();
    pollPrices();
    if (monoSeconds() - lastSync_ <= syncEvery_) return;
    lastSync_ = monoSeconds();
    if (working_.empty()) syncHoldings();
    // A market order that did not fill whole, or limits it could not cancel.
    else if (releaseOrders(2) && monoSeconds() - lastSent_ > 60) working_.clear();
}

// From its high, unless it is so far below that already that it would act at once: when it is switched on or set closer, or
// started again after it acted. Then from what its money is now.
void EchoTrader::measureStopLocked() {
    const double v = tradingLocked(), at = st_.settings.stopAt;
    if (!(st_.stopHigh > 0) || (at > 0 && v <= st_.stopHigh * (1 - at))) st_.stopHigh = v;
    below_ = above_ = {};
    dirty_ = true;
}

void EchoTrader::checkStop() {
    if (emergency_ || closeRequest_) return;
    std::string text;
    {
        std::lock_guard lock(mu_);
        if (st_.closing || !st_.account.error.empty()) return;  // no news: neither for nor against it
        const double at = st_.settings.stopAt, v = tradingLocked(), now = monoSeconds();
        // In a wild hour its money can jump for a minute, up as well as down: neither counts until it has lasted.
        if (v > st_.stopHigh) {
            aboveLeast_ = above_.looks == 0 ? v : std::min(aboveLeast_, v);
            if (above_.look(now, stopWait_)) {
                st_.stopHigh = aboveLeast_;
                above_ = {};
                dirty_ = true;
            }
        } else {
            above_ = {};
        }
        if (!(at > 0) || !(st_.stopHigh > 0) || v > st_.stopHigh * (1 - at)) {
            below_ = {};
            return;
        }
        if (!below_.look(now, stopWait_)) return;
        st_.stopped = {nowSeconds(), v, st_.stopHigh};
        text = std::string("emergency stop: its ") + (st_.locked > 0 ? "trading " : "") + "money is " + usd(v) + ", " + fmt((1 - v / st_.stopHigh) * 100, 0) + "% below its high of " + usd(st_.stopHigh) +
               ". It closes everything and stops, until you start it again";
        dirty_ = true;
        emergency_ = true;
        closeRequest_ = true;
    }
    log(text);
    alert(1, book_.name + " " + text, true);
    saveState();
}

void EchoTrader::publishClaims() {
    if (!claims_) return;
    std::set<std::string> mine;
    {
        std::lock_guard lock(mu_);
        for (const auto& [sym, h] : holdings_)
            if (h.qty != 0) mine.insert(sym);
    }
    for (const auto& [sym, w] : working_) mine.insert(sym);
    claims_->set(book_.role, std::move(mine));
}

// ---------------------------------------------------------------------------
// The orders of a rebalance
// ---------------------------------------------------------------------------

// What an order of its own has filled since the last look: the change of the position, at the price and fees of its
// fills (its limit, or the last price, as long as the exchange does not list them all).
void EchoTrader::countFillsLocked(const std::string& symbol, Working& w, const std::vector<Position>& positions, const std::vector<Fill>& fills) {
    if (w.left <= 0) return;
    const auto p = std::find_if(positions.begin(), positions.end(), [&](const Position& x) { return x.symbol == symbol; });
    const auto held = holdings_.find(symbol);
    const double before = held == holdings_.end() ? 0.0 : held->second.qty, dir = w.buy ? 1 : -1;
    const double tol = std::max(w.ins.qtyStep * 0.5, 1e-12);
    const double got = std::min(((p == positions.end() ? 0.0 : p->size) - before) * dir, w.left);
    if (got <= tol) return;
    double qty = 0, value = 0, fee = 0;
    for (const auto& f : fills)
        if (w.ids.count(f.order)) {
            qty += f.qty;
            value += f.qty * f.price;
            fee += f.fee;
        }
    const bool listed = std::fabs(qty - w.done - got) <= tol;
    value = listed ? value - w.value : got * w.price;
    fee = listed ? fee - w.fees : value * (w.market ? kFee : kWaited);
    w.done += got;
    w.value += value;
    w.fees += fee;
    if (!w.market) w.waited += value;
    w.left = w.left - got <= tol ? 0 : w.left - got;
    st_.cash -= dir * value + fee;
    st_.feesPaid += fee;
    dirty_ = true;
    const double now = before + dir * got;
    if (std::fabs(now) <= tol) {
        if (held != holdings_.end()) holdings_.erase(held);
        return;
    }
    auto& h = holdings_[symbol];
    if (before * now <= 0) {  // new, or turned round
        h.ref = w.ref;
        h.vol = w.vol;
    }
    h.symbol = symbol;
    h.ins = w.ins;
    h.qty = now;
    h.target = w.target;
    if (p != positions.end()) {
        h.mark = p->mark > 0 ? p->mark : w.price;
        h.entry = p->entry;
        h.upnl = p->upnl;
    }
}

std::vector<Order> EchoTrader::ownOrders() const {
    std::vector<Order> out;
    for (auto& o : broker_->openOrders())
        if (o.tag == book_.file) out.push_back(std::move(o));
    return out;
}

bool EchoTrader::releaseOrders(int tries) {
    const bool paper = broker_->env() == TradeEnv::Paper;
    int none = 0;
    for (int t = 0; t < tries && !(stop_ && t > 5); ++t) {
        if (t > 0) std::this_thread::sleep_for(std::chrono::milliseconds(500));
        syncHoldings();
        const auto open = ownOrders();
        together(open.size(), paper ? 1 : kAtOnce, [&](size_t i) { broker_->cancelOrder(open[i].symbol, open[i].id); });
        // None open, twice in a row: a moment after one went out or filled, the exchange may not show it yet.
        none = open.empty() && broker_->account().error.empty() && (paper || monoSeconds() - lastSent_ > 1) ? none + 1 : 0;
        if (none > (paper ? 0 : 1)) return true;
    }
    return false;
}

double EchoTrader::tradable(const Working& w, double price) const {
    const double qty = w.ins.qtyStep > 0 ? floorToStep(w.left, w.ins.qtyStep) : w.left;
    return w.reduceOnly || (qty >= w.ins.minOrderQty * (1 - 1e-9) && qty * price >= w.ins.minNotional) ? qty : 0;
}

// One tick better than the last price, and short of the other side of the book.
double EchoTrader::restingPrice(const std::string& symbol, const Working& w) const {
    const auto it = quotes_.find(symbol);
    const Quote q = it == quotes_.end() ? Quote{} : it->second;
    const double tick = w.ins.tickSize > 0 ? w.ins.tickSize : q.last * 1e-4;
    double p = w.buy ? q.last - tick : q.last + tick;
    if (w.buy && q.ask > 0) p = std::min(p, q.ask - tick);
    if (!w.buy && q.bid > 0) p = std::max(p, q.bid + tick);
    return std::max(1.0, w.buy ? std::floor(p / tick + 1e-6) : std::ceil(p / tick - 1e-6)) * tick;
}

ActionResult EchoTrader::send(const EchoSettings& set, const std::string& symbol, Working& w, double qty) {
    OrderRequest req;
    req.symbol = symbol;
    req.side = w.buy ? Side::Buy : Side::Sell;
    req.type = w.market ? OrderType::Market : OrderType::Limit;
    req.postOnly = !w.market;
    req.price = w.price;
    req.qty = qty;
    req.reduceOnly = w.reduceOnly;
    req.leverage = std::clamp(leverage(set), 1, std::max(1, static_cast<int>(w.ins.maxLeverage)));
    req.tag = book_.file;
    if (broker_->env() == TradeEnv::Paper) broker_->onPrice(symbol, quotes_[symbol].last);
    const ActionResult r = broker_->placeOrder(req, w.ins);
    lastSent_ = monoSeconds();
    w.error = r.ok ? std::string() : r.message;
    w.placed = !w.market;  // even when the answer was lost on the way
    if (!(w.first > 0)) w.first = quotes_[symbol].last;
    w.missing = 0;
    if (!r.id.empty()) w.ids.insert(r.id);
    return r;
}

bool EchoTrader::waitInBook(const EchoSettings& set, const std::vector<std::string>& turn, bool move) {
    std::map<std::string, std::vector<Order>> open;
    for (auto& o : ownOrders()) open[o.symbol].push_back(std::move(o));
    const bool answered = broker_->account().error.empty();
    bool left = false;
    for (const auto& symbol : turn) {
        watch();
        if (halted()) return true;
        Working& w = working_.at(symbol);
        auto& mine = open[symbol];
        for (size_t i = w.left > 0 ? 1 : 0; i < mine.size(); ++i) broker_->cancelOrder(symbol, mine[i].id);  // one is enough
        if (w.left <= 0) continue;
        if (!answered) {  // nothing is decided on old news
            left = true;
            continue;
        }
        if (monoSeconds() - lastPrices_ > 5) pollPrices(true);  // a long list takes a while to place
        const double price = restingPrice(symbol, w);
        if (!mine.empty()) {
            const Order& o = mine.front();
            left = true;
            w.ids.insert(o.id);
            w.placed = true;
            w.missing = 0;
            w.error.clear();
            w.price = o.price;
            if (!move || std::fabs(price - o.price) < 0.5 * w.ins.tickSize) continue;
            const ActionResult r = broker_->amendOrder(symbol, o.id, price, w.ins);
            if (r.ok) w.price = price;
            else if (!r.gone) w.error = r.message;
            continue;
        }
        // Not open: filled, or turned away because the price had come to it. A fill may show only at the next look.
        if (w.placed && ++w.missing < 2) {
            left = true;
            continue;
        }
        w.placed = false;
        const double qty = tradable(w, price);
        if (qty <= 0) continue;  // too little is left for an order
        left = true;
        if (monoSeconds() < w.tryAt) continue;
        w.price = price;
        if (!send(set, symbol, w, qty).ok) w.tryAt = monoSeconds() + book_.limits.moves;
    }
    return left;
}

bool EchoTrader::trade(const EchoSettings& set, const std::vector<std::string>& turn) {
    const LimitRule& rule = book_.limits;
    auto unfinished = [&] { return std::count_if(turn.begin(), turn.end(), [&](const std::string& s) { return working_.at(s).left > 0; }); };
    if (rule.lasts > 0 && !turn.empty()) {
        const double until = monoSeconds() + rule.lasts;
        double moveAt = 0;
        for (double now = monoSeconds(); !halted() && now < until; now = monoSeconds()) {
            const bool move = now >= moveAt;
            if (move) moveAt = now + rule.moves;
            pollPrices(move);
            syncHoldings();
            const bool waiting = waitInBook(set, turn, move);
            if (dirty_) saveState();
            if (!waiting) break;
            setPhase("buying and selling: " + std::to_string(turn.size() - static_cast<size_t>(unfinished())) + " of " + std::to_string(turn.size()) +
                     " orders filled, the rest at market in " + durationText(until - monoSeconds()));
            for (const double next = monoSeconds() + rule.looks; !halted() && monoSeconds() < next; watch())
                std::this_thread::sleep_for(std::chrono::duration<double>(std::clamp(next - monoSeconds(), 0.001, 0.1)));
        }
        if (guardRequest_ && !stop_ && !closeRequest_) return false;  // it takes the orders off the exchange itself, together with what it closes
        // Off the exchange before anything goes at market; what they filled until then is counted.
        if (!releaseOrders(40)) return false;
        if (unfinished() > 0 && !halted()) pollPrices(true);
    }
    std::vector<std::string> sent;
    bool cut = false;
    for (const auto& symbol : turn) {
        Working& w = working_.at(symbol);
        const double price = quotes_[symbol].last, qty = w.left > 0 ? tradable(w, price) : 0;
        if (qty <= 0) continue;
        watch();
        if ((cut = halted())) break;
        w.market = true;
        w.price = price;
        if (send(set, symbol, w, qty).ok) sent.push_back(symbol);
    }
    // Bybit accepts an order before it fills it: the position can take a moment to show it.
    syncHoldings();
    const auto waiting = [&] { return std::any_of(sent.begin(), sent.end(), [&](const std::string& s) { return working_.at(s).left > 0; }); };
    for (int i = 0; i < 5 && waiting() && !guardRequest_; ++i) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        syncHoldings();
    }
    return !cut;
}

bool EchoTrader::rebalance() {
    const EchoSettings set = [&] {
        std::lock_guard lock(mu_);
        return st_.settings;
    }();
    setPhase("downloading the markets' " + book_.data);
    const Tidy tidy;
    // It takes a minute or two, in which the account must not go unwatched.
    const double acted = st_.hedge.at;
    std::atomic<bool> giveUp{false};
    auto work = std::async(std::launch::async, [&] {
        return book_.download(rest_, set, &giveUp, [this](int done, int total) { setPhase("downloading the markets' " + book_.data + ": " + percent(done, total)); });
    });
    while (work.wait_for(std::chrono::milliseconds(200)) != std::future_status::ready) {
        if (stop_ || closeRequest_) giveUp = true;
        else lookAfter();
    }
    EchoMarketData d = work.get();
    if (stop_ || closeRequest_) return false;
    if (st_.hedge.at != acted) return false;  // the hedge guard did, meanwhile
    if (!d.error.empty()) {
        return putOff(d.error);
    }
    if (guardRequest_) {  // cuts it could not finish until now: every position is worked out anew
        std::lock_guard lock(mu_);
        endGuardLocked();
    }
    const int total = static_cast<int>(d.symbols.size());
    if (total > 0 && d.failed * 10 > total) {
        return putOff("the " + book_.data + " of " + std::to_string(d.failed) + " of " + std::to_string(total) + " markets could not be downloaded");
    }
    return rebalanceWith(d);
}

bool EchoTrader::testRebalance(const EchoMarketData& d) {
    syncHoldings();
    return rebalanceWith(d);
}

bool EchoTrader::rebalanceWith(const EchoMarketData& d) {
    syncHoldings();
    if (guardRequest_) return false;
    if (!working_.empty() || !ownOrders().empty()) {  // of a rebalance that was cut off
        if (!releaseOrders(10)) {
            return putOff(broker_->account().error + " (its open orders have to be cancelled first)");
        }
        working_.clear();
    }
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
    if (daily && acct.marginMode == "ISOLATED_MARGIN") {
        const std::string text = "your Bybit account is in isolated margin mode, where each position can be liquidated on its own. The strategy was "
                                 "tested with cross margin: switch to it in the Bybit app (Derivatives, Margin Mode)";
        log(text);
        alert(1, book_.name + ": " + text);
    }
    double money = 0;
    std::string lockNote, stakeNote;
    {
        std::lock_guard lock(mu_);
        for (auto& [sym, h] : holdings_)
            if (d.prices.count(sym)) h.mark = d.prices.at(sym);
        if (daily) lockNote = lockProfitLocked(set);  // new profit set aside first: it is never sized on
        stakeNote = takeStakeLocked(set);
        money = tradingLocked();
    }
    if (!lockNote.empty()) log(lockNote);
    if (!stakeNote.empty()) {
        log(stakeNote);
        alert(0, book_.name + ": " + stakeNote);
    }
    double sized = money;
    std::string cut;
    if (acct.valid && acct.equity < sized) {
        sized = acct.equity;
        cut = "; the account has only " + usd(acct.equity) + ", so it trades that";
    }
    if (!(sized >= 10)) {
        const std::string why = (acct.valid ? "its money is " + usd(sized) : "no account balance yet") + " (it needs at least 10 USDT)";
        log("rebalance skipped: " + why);
        idle(why);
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
        return putOff(t.error);
    }
    {
        std::lock_guard lock(mu_);
        if (newDay) st_.cut.clear();
        for (const auto& [sym, at] : st_.cut) {
            auto w = t.weights.find(sym);
            if (!guards(set) || w == t.weights.end() || w->second >= 0) continue;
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
    if (book_.more) book_.more(orders, set, t.weights, sized, positions, prices, instruments);
    // Reductions first, so the margin they free is there for the rest.
    std::stable_partition(orders.begin(), orders.end(), [](const echo::PlannedOrder& o) { return o.reduceOnly; });

    setPhase("placing " + std::to_string(orders.size()) + " orders");
    std::vector<std::string> turn;
    quotes_.clear();
    for (const auto& [sym, px] : d.prices) quotes_[sym].last = px;
    for (const auto& o : orders) {
        Working w;
        w.ins = instruments.at(o.symbol);
        w.buy = o.buy;
        w.reduceOnly = o.reduceOnly;
        w.qty = w.left = o.qty;
        w.price = w.ref = prices.at(o.symbol);
        w.target = t.weights.count(o.symbol) ? t.weights.at(o.symbol) : 0.0;
        w.vol = t.vol.count(o.symbol) ? t.vol.at(o.symbol) : 0.0;
        working_[o.symbol] = std::move(w);
        turn.push_back(o.symbol);
    }
    {
        std::lock_guard lock(mu_);
        st_.targets = t;
        st_.lastOrders = orders;
        for (auto& [sym, h] : holdings_) h.target = t.weights.count(sym) ? t.weights.at(sym) : 0.0;
        slot_ = slot;
    }
    publishClaims();
    saveState();  // with what it is about to trade: after a restart it knows its orders and the positions they opened
    const bool finished = trade(set, turn);
    {
        std::lock_guard lock(mu_);
        countCostsLocked(turn);
    }

    int failed = 0, filled = 0;
    double value = 0, waited = 0;
    std::vector<std::string> lines;
    for (const auto& o : orders) {
        const Working& w = working_.at(o.symbol);
        const auto coins = [&](double q) { return fmt(q, decimalsOf(w.ins.qtyStepStr)); };
        const bool left = w.left > 0 && tradable(w, w.price) > 0;
        const bool bad = left && !w.error.empty();
        std::string line = std::string(w.buy ? (w.done > 0 ? "bought " : "buy ") : w.done > 0 ? "sold " : "sell ") +
                           (w.done > 0 && left ? coins(w.done) + " of " : std::string()) + coins(w.done > 0 && !left ? w.done : w.qty) + " " + o.symbol;
        if (w.done > 0) line += " at " + fmt(w.value / w.done, decimalsOf(w.ins.tickSizeStr));
        line += " (" + o.reason + ", " + (w.done > 0 ? "" : "~") + fmt(w.done > 0 ? w.value : o.notional, 2) + " USDT)";
        lines.push_back(line + (bad ? " FAILED: " + w.error : left && finished ? " - not filled" : ""));
        failed += bad;
        filled += !left;
        value += w.value;
        waited += w.waited;
    }
    if (!finished) {
        // Asked to stop or to close, or the exchange does not answer. It counts as not done: it is made again, from
        // the start, when the strategy is started again or in 5 minutes.
        std::string error = broker_->account().error;
        if (halted() && error.empty() && ownOrders().empty()) working_.clear();
        {
            std::lock_guard lock(mu_);
            slot_ = -1;
            dirty_ = true;
        }
        publishClaims();
        saveState();
        if (error.empty()) error = "an order could not be cancelled";
        if (!halted()) lateWhy_ = error;
        log((guardRequest_ ? "the hedge guard cut a rebalance short, " : "stopped in the middle of a rebalance, ") + std::to_string(filled) + " of " +
            std::to_string(orders.size()) + " orders filled" + (halted() ? "" : ": " + error + "; trying again in 5 min"));
        std::erase_if(lines, [](const std::string& l) { return l.rfind("bought", 0) != 0 && l.rfind("sold", 0) != 0; });
        logOrders(lines, true);
        return false;
    }
    if (orders.empty() ? idleCoins_.empty() : value > 0 || failed < static_cast<int>(orders.size())) {
        idle("");
    } else if (!orders.empty()) {  // turned down, all of them
        for (const auto& o : orders) idleCoins_.insert(o.symbol);
        idle("none of its orders went through (" + working_.at(orders.front().symbol).error + ")");
    }
    std::erase_if(working_, [](const auto& x) { return x.second.left <= 0 || !x.second.market; });
    {
        std::lock_guard lock(mu_);
        for (auto& [sym, h] : holdings_) {
            h.target = t.weights.count(sym) ? t.weights.at(sym) : 0.0;
            const bool fresh = newDay || !(h.ref > 0);
            if (fresh && prices.count(sym)) h.ref = prices.at(sym);
            if ((fresh || !(h.vol > 0)) && t.vol.count(sym)) h.vol = t.vol.at(sym);
        }
        if (!guardRequest_) endGuardLocked();  // every position was worked out anew
        resumeAt_ = 0;
        slot_ = -1;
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

    moveLockedOut(set, daily);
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
    std::string text = "rebalanced " + (d.hours ? "for " + t.asof : "on the " + t.asof + " close") + ": " + std::to_string(t.longs) + " long, " + std::to_string(t.shorts) +
                       " short" + (picks.empty() ? "" : " (" + picks + ")") + ", positions " + fmt(t.gross, 2) +
                       "x its " + (done.locked > 0 ? "trading " : "") + "money " + usd(sized) + cut + ", " +
                       (d.forecasts ? "risk " : "volatility scale ") + fmt(t.scale, 2) + ", " + std::to_string(orders.size()) + " orders" +
                       (value > 0 && book_.limits.lasts > 0 ? " (" + fmt(waited / value * 100, 0) + "% as limit orders)" : "") +
                       (failed ? ", " + std::to_string(failed) + " FAILED" : "") + ". Its money " + usd(v) + " (" +
                       signedPct((v / budget - 1) * 100) + " on its budget " + usd(budget) + ")";
    if (const auto months = monthlyResults(done, nowSeconds()); !months.empty())
        text += ", " + monthText(months.back().year, months.back().month) + " " + signedPct(months.back().pct);
    if (done.locked > 0)
        text += "; set aside " + usd(done.locked) + (!lockNote.empty() ? " (+" + fmt(done.lastLocked, 2) + " today)" : std::string()) +
                ", never traded again";
    if (!t.skipped.empty())
        text += "; left out " + std::to_string(t.skipped.size()) + " coins (" + book_.skipped(set) + ")";
    if (!t.note.empty()) text += "; " + t.note;
    log(text);
    logOrders(lines, daily);
    if (failed || daily) alert(failed ? 1 : 2, book_.name + " " + text);
    return true;
}

// Those of the daily rebalance one by one, when they are not too many; the others in one line. One that failed gets its own.
void EchoTrader::logOrders(const std::vector<std::string>& lines, bool each) {
    std::string brief;
    size_t bad = 0, others = 0;
    for (const auto& l : lines) {
        const bool failed = l.find("FAILED") != std::string::npos;
        if (failed ? ++bad <= kListed : each && lines.size() <= kListed) log("  " + l);
        else if (!failed && ++others <= kListed) brief += (brief.empty() ? "" : ", ") + l.substr(0, l.find(" ("));
    }
    if (others > kListed) brief += " and " + std::to_string(others - kListed) + " more";
    if (bad > kListed) log("  " + std::to_string(bad - kListed) + " more FAILED");
    if (!brief.empty()) log("  " + brief);
}

void EchoTrader::closeEverything() {
    {
        std::lock_guard lock(mu_);
        st_.closing = true;
        endGuardLocked();
        resumeAt_ = 0;
    }
    setPhase("closing its positions");
    syncHoldings();
    if (!working_.empty() || !ownOrders().empty()) {
        releaseOrders(10);
        working_.clear();
    }
    // Bybit fills a market order only near the last price: what is left of a position goes again. The emergency stop does
    // not give up, a close you asked for after a few rounds.
    int failed = 0;
    for (int round = 0;; ++round) {
        if (round > 0 && !sleepFor(round < 12 ? 0.5 : round < 100 ? 3.0 : 15.0)) break;
        pollPrices(true);
        std::vector<EchoHolding> list;
        {
            std::lock_guard lock(mu_);
            for (const auto& [sym, h] : holdings_) list.push_back(h);
        }
        const int refused = closeHoldings(list, round % 240 != 0);
        {
            std::lock_guard lock(mu_);
            failed = static_cast<int>(holdings_.size());
        }
        if (failed == 0) break;
        if (!emergency_ && (round == 11 || (round > 1 && static_cast<size_t>(refused) == list.size()))) break;
        if (emergency_ && (round == 20 || (round > 0 && round % 240 == 0)))  // after a minute, then once an hour
            alert(1, book_.name + " emergency stop: " + std::to_string(failed) + " of its positions could not be closed yet; it goes on trying", true);
        if (emergency_) saveState();
    }
    if (failed > 0 && stop_) return;  // it goes on when it is started again
    {
        std::lock_guard lock(mu_);
        st_.targets.weights.clear();
        st_.cut.clear();
        st_.history.push_back({nowSeconds(), totalLocked()});
        emergency_ = false;
        st_.closing = false;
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
}

int EchoTrader::closeHoldings(const std::vector<EchoHolding>& list, bool quiet) {
    const bool paper = broker_->env() == TradeEnv::Paper;
    int failed = 0;
    std::set<std::string> sent;
    if (paper) {
        std::map<std::string, double> prices;
        {
            std::lock_guard lock(mu_);
            for (const auto& h : list) prices[h.symbol] = marks_.count(h.symbol) ? marks_[h.symbol] : h.mark;
        }
        for (const auto& [sym, px] : prices)
            if (px > 0) broker_->onPrice(sym, px);
    }
    std::vector<ActionResult> did(list.size());
    std::atomic<size_t> asked{0};
    together(list.size(), paper ? 1 : kAtOnce, [&](size_t i) {
        did[i] = broker_->closePosition(list[i].symbol, list[i].ins);
        if (const size_t n = ++asked; list.size() > kListed) setPhase("closing its positions: " + std::to_string(n) + " of " + std::to_string(list.size()));
    });
    std::map<std::string, std::string> ids;  // symbol -> the order that closes it
    for (size_t i = 0; i < list.size(); ++i) {
        const EchoHolding& h = list[i];
        const ActionResult& r = did[i];
        if (!r.ok) ++failed;
        else sent.insert(h.symbol);
        if (!r.id.empty()) ids[h.symbol] = r.id;
        if (!quiet && (list.size() <= kListed || (!r.ok && failed <= static_cast<int>(kListed))))
            log(h.symbol + ": closed its " + std::string(h.qty > 0 ? "long" : "short") + (r.ok ? "" : " - FAILED: " + r.message));
    }
    broker_->refresh();
    auto after = broker_->positions();
    // Bybit accepts an order before it fills it: the position can still be listed for a moment, as it was.
    std::map<std::string, double> had;
    for (const auto& h : list) had[h.symbol] = h.qty;
    auto listed = [&] {
        return std::any_of(after.begin(), after.end(), [&](const Position& p) { return sent.count(p.symbol) > 0 && std::fabs(p.size - had[p.symbol]) < 1e-12; });
    };
    for (int i = 0; i < 10 && listed() && sleepFor(0.5); ++i) {
        broker_->refresh();
        after = broker_->positions();
    }
    const auto fills = ids.empty() ? std::vector<Fill>{} : broker_->fills();
    std::lock_guard lock(mu_);
    for (const auto& h : list) {
        auto it = holdings_.find(h.symbol);
        if (it == holdings_.end()) continue;
        double size = 0;
        for (const auto& p : after)
            if (p.symbol == it->first) size = p.size;
        const double change = size - it->second.qty;
        // At what it filled at, when the exchange lists all of it; else at the last price, with the usual fee.
        double qty = 0, value = 0, fee = 0;
        if (const auto id = ids.find(h.symbol); id != ids.end())
            for (const auto& f : fills)
                if (f.order == id->second) {
                    qty += f.qty;
                    value += f.qty * f.price;
                    fee += f.fee;
                }
        if (!(qty > 0) || std::fabs(qty - std::fabs(change)) > stepOf(it->second)) {
            value = std::fabs(change) * (marks_.count(it->first) ? marks_[it->first] : it->second.mark);
            fee = value * kFee;
        }
        st_.cash -= std::copysign(value, change) + fee;
        st_.feesPaid += fee;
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
            holds[sym] = {{"qty", h.qty}, {"target", h.target}, {"entry", h.entry}, {"mark", h.mark}, {"ref", h.ref}, {"vol", h.vol}, {"cutTo", h.cutTo}, {"ins", insJson(h.ins)}};
        json hist = json::array();
        for (const auto& [t, v] : st_.history) hist.push_back(json::array({t, v}));
        json moves = json::array();
        for (const auto& [t, v] : st_.moves) moves.push_back(json::array({t, v}));
        json working = json::object();
        for (const auto& [sym, w] : working_)
            working[sym] = {{"buy", w.buy}, {"reduceOnly", w.reduceOnly}, {"qty", w.qty}, {"left", w.left}, {"price", w.price}, {"market", w.market}, {"ids", w.ids},
                            {"done", w.done}, {"value", w.value}, {"fees", w.fees}, {"first", w.first}, {"target", w.target}, {"ref", w.ref}, {"vol", w.vol}, {"ins", insJson(w.ins)}};
        json costs = json::array();
        for (const auto& [day, c] : st_.costs) costs.push_back({day, c.value, c.cost, c.waited});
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
             {"stakeFrom", st_.stakeFrom},
             {"stake", st_.stake},
             {"stakeAt", st_.stakeAt},
             {"costs", costs},
             {"fundingPaid", st_.fundingPaid},
             {"feesPaid", st_.feesPaid},
             {"startedAt", st_.startedAt},
             {"lastRebalance", st_.lastRebalance},
             {"lastSlot", lastSlot_},
             {"lastDay", static_cast<long>(std::floor(lastSlot_ / kDay))},  // for versions before 0.23.0
             {"holdings", holds},
             {"working", working},
             {"targets", targetsJson(st_.targets)},
             {"lastFailed", st_.lastFailed},
             {"history", hist},
             {"moves", moves},
             {"cut", st_.cut},
             {"cuts", st_.cuts},
             {"hedge", {{"at", st_.hedge.at}, {"shorts", st_.hedge.shorts}, {"forced", st_.hedge.forced}, {"share", st_.hedge.share}, {"cut", st_.hedge.cut}, {"times", st_.hedge.times}}},
             {"stopHigh", st_.stopHigh},
             {"stopOf", "trading"},  // before 0.28.0 of all its money
             {"stopped", {{"at", st_.stopped.at}, {"value", st_.stopped.value}, {"high", st_.stopped.high}}},
             {"closing", st_.closing || closeRequest_},
             {"emergency", emergency_.load()},
             {"guard", guardRequest_.load()},
             {"keep", {keep_[0], keep_[1]}},
             {"forced", {forced_[0], forced_[1]}},
             {"resumeAt", resumeAt_},
             {"syncedAt", syncedAt_},
             {"keyEnds", keyEnds_},
             {"keyDays", keyDays_},
             {"forcedSeen", forcedSeen_},
             {"log", lines}};
        dirty_ = false;
    }
    lastSave_ = monoSeconds();
    if (writeFile(statePath(st_.env, book_.file), j.dump(1))) unsavedSince_ = 0;
    else if (dirty_ = true; !(unsavedSince_ > 0)) unsavedSince_ = lastSave_;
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
    st.stake = std::clamp(j.value("stake", 0.0), 0.0, st.locked);
    st.stakeAt = j.value("stakeAt", 0.0);
    st.costs.clear();
    if (j.contains("costs") && j["costs"].is_array())
        for (const auto& c : j["costs"])
            if (c.is_array() && c.size() == 4 && std::all_of(c.begin(), c.end(), [](const json& x) { return x.is_number(); }))
                st.costs[c[0].get<long>()] = {c[1].get<double>(), c[2].get<double>(), c[3].get<double>()};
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
            h.cutTo = it.value().value("cutTo", -1.0);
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
    if (const json g = j.value("hedge", json::object()); g.is_object())
        st.hedge = {g.value("at", 0.0), g.value("shorts", true), g.value("forced", 0.0), g.value("share", 0.0), g.value("cut", 0.0), g.value("times", 0)};
    st.stopHigh = j.value("stopHigh", 0.0);
    if (!j.contains("stopOf")) st.stopHigh = std::max(0.0, st.stopHigh - st.locked);
    if (const json x = j.value("stopped", json::object()); x.is_object()) st.stopped = {x.value("at", 0.0), x.value("value", 0.0), x.value("high", 0.0)};
    st.log.clear();
    if (j.contains("log") && j["log"].is_array())
        for (const auto& l : j["log"])
            if (l.is_string()) st.log.push_back(l.get<std::string>());
    // A budget changed while it was off: its money moves by the change.
    const double was = j.value("budget", budget);
    st.stakeFrom = j.value("stakeFrom", was);
    if (was != budget) {
        double here = st.cash;
        for (const auto& [sym, h] : holdings) here += h.qty * priceOf(h);
        changeBudget(st, here, was, budget);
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
    st.stopLine = settings.stopAt > 0 ? st.locked + st.stopHigh * (1 - settings.stopAt) : 0;
    return st;
}

void EchoTrader::loadState() {
    auto text = readFile(statePath(st_.env, book_.file));
    std::lock_guard lock(mu_);
    const double budget = st_.settings.budget;
    savedBudget_ = budget;
    dirty_ = true;
    forcedSince_ = nowSeconds() - 60;  // what was closed by force before it held anything is not its business
    if (!text) {
        st_.cash = budget;
        st_.highValue = budget;
        st_.stopHigh = budget;
        st_.lockMark = budget;
        st_.stakeFrom = budget;
        st_.startedAt = nowSeconds();
        return;
    }
    try {
        const json j = json::parse(*text);
        parseState(j, st_, holdings_, lastSlot_);
        working_.clear();
        const json working = j.value("working", json::object());
        for (auto it = working.begin(); it != working.end(); ++it) {
            const json& x = it.value();
            Working w;
            w.ins = insFrom(it.key(), x.value("ins", json::object()));
            w.buy = x.value("buy", true);
            w.reduceOnly = x.value("reduceOnly", false);
            w.qty = x.value("qty", 0.0);
            w.left = x.value("left", 0.0);
            w.price = x.value("price", 0.0);
            w.market = x.value("market", false);
            w.ids = x.value("ids", std::set<std::string>{});
            w.done = x.value("done", 0.0);
            w.value = x.value("value", 0.0);
            w.fees = x.value("fees", 0.0);
            w.first = x.value("first", 0.0);
            w.target = x.value("target", 0.0);
            w.ref = x.value("ref", 0.0);
            w.vol = x.value("vol", 0.0);
            working_[it.key()] = std::move(w);
        }
        // The hedge guard goes on where it was cut off; what was closed by force since its last look is news (the ids say what it knows).
        keep_[0] = keep_[1] = 1;
        forced_[0] = forced_[1] = 0;
        if (const auto k = j.value("keep", std::vector<double>{}); k.size() == 2) keep_[0] = std::clamp(k[0], 0.0, 1.0), keep_[1] = std::clamp(k[1], 0.0, 1.0);
        if (const auto f = j.value("forced", std::vector<double>{}); f.size() == 2) forced_[0] = f[0], forced_[1] = f[1];
        guardRequest_ = j.value("guard", false) || std::any_of(holdings_.begin(), holdings_.end(), [](const auto& h) { return h.second.cutTo >= 0; });
        if (!st_.settings.hedgeGuard) endGuardLocked();  // switched off meanwhile
        resumeAt_ = j.value("resumeAt", 0.0);
        keyEnds_ = j.value("keyEnds", 0.0);
        keyDays_ = j.value("keyDays", 0);
        forcedSeen_.clear();
        for (const auto& id : j.value("forcedSeen", std::vector<std::string>{})) forcedSeen_.push_back(id);
        if (const double at = j.value("syncedAt", 0.0); at > 0) forcedSince_ = at - 600;
        // Cut off while it was closing everything: it goes on with that.
        emergency_ = j.value("emergency", false);
        if (emergency_ || j.value("closing", false)) closeRequest_ = true;
        if (st_.stopped.at > 0 && !emergency_) {  // started again after the emergency stop
            st_.stopped = {};
            st_.stopHigh = 0;
            measureStop_ = true;
        } else if (!(st_.stopHigh > 0)) {  // saved before 0.27.0
            st_.stopHigh = std::max(0.0, st_.highValue - st_.locked);
            measureStop_ = true;
        }
        const double was = j.value("budget", budget);
        if (was != budget)
            st_.log.push_back(fmtTime(nowSeconds(), true, true) + "  budget changed from " + usd(was) + " to " + usd(budget) +
                              " while it was off; its money moves by the change");
    } catch (const std::exception& e) {
        logWarn(book_.file + " state unreadable, starting fresh: " + e.what());
        st_.cash = budget;
        st_.highValue = budget;
        st_.stopHigh = budget;
        st_.lockMark = budget;
        st_.stakeFrom = budget;
        st_.startedAt = nowSeconds();
    }
}

void EchoTrader::loop() {
    setPhase("starting");
    loadState();
    pollPrices(true);
    readAt_ = monoSeconds();
    syncHoldings();
    // Cut off in the middle of a rebalance: its orders are cancelled, and what they filled is counted.
    if (!guardRequest_ && (!working_.empty() || !ownOrders().empty()) && releaseOrders(5)) working_.clear();
    if (measureStop_) {
        std::lock_guard lock(mu_);
        measureStopLocked();
        measureStop_ = false;
    }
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
            finished_ = !status().closing;  // still closing: it was stopped meanwhile, and goes on when it is started again
            break;
        }
        lookAfter();
        if (closeRequest_) continue;
        const bool now = rebalanceRequest_.exchange(false);
        const double wait = nextRebalanceAt() - nowSeconds();
        // As it was tested, the guard does not look at the hours of a rebalance.
        if (!now && !due() && !(wait > 0 && wait < 90)) checkShortGuard();
        if (now || due()) {
            if (now) log("rebalance asked for now");
            const long hour = static_cast<long>(std::floor(nowSeconds() / 3600.0));
            if (rebalance()) guardHour_ = hour;
            else retryAt_ = monoSeconds() + 300;
            if (stop_) break;
            if (closeRequest_ || (guardRequest_ && monoSeconds() >= guardTryAt_)) continue;
        } else {
            setPhase(nowSeconds() < resumeAt_    ? "paused after the hedge guard acted; next rebalance in " + durationText(std::max(0.0, wait))
                     : monoSeconds() < retryAt_ ? "rebalance put off; trying again in " + durationText(retryAt_ - monoSeconds())
                                                : "holding; next rebalance in " + durationText(std::max(0.0, wait)));
        }
        if (dirty_ && monoSeconds() - lastSave_ > 30) saveState();
        sleepFor(1.0);
    }
    if (announceStop_ && !finished_) {  // stopped by hand while it closed: started again, it trades
        std::lock_guard lock(mu_);
        st_.closing = false;
        closeRequest_ = false;
        emergency_ = false;
    }
    saveState();
    if (announceStop_ && !finished_) log("stopped; its positions stay open, unguarded and without stops, until it is started again or you close them");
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
        const Tidy tidy;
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
