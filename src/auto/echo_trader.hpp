// The Echo trader: echobot 2.0.1's daily trend book (auto/echo.hpp) traded on a budget
// of its own, beside the Auto, Odds and Gainers traders.
//
// Once a day, at 00:05 UTC, it downloads the last 300 closed daily bars of every USDT
// perpetual, works out echobot's targets for its money, and moves its positions there
// with market orders (a position is resized only when it is 10% or more off its target,
// and never by less than 5 USDT). A book may trade with limit orders first (LimitRule). Coins
// whose smallest order is more than 10% of its money are left out (on 200 USDT: BTC, ETH and a
// few others), as echobot does.
//
// Its money is the budget plus what it has made or lost since it started (positions at
// their mark price, its fees, and on Bybit the funding its positions paid), so the book
// grows and shrinks with its results; it never sizes on more than the account's equity.
//
// Profit lock (EchoSettings::lockShare, off by default): at each rebalance, before sizing,
// that share of its trading money above its mark is set aside and never traded again; the
// mark starts at the budget and rises by what is kept. With lockToFunding on a real Bybit
// account, what is set aside also moves to the Funding wallet, out of reach of any order.
//
// Stake out (EchoSettings::stakeOut): at the first rebalance at which its trading money has doubled, the budget is set
// aside in the same way, and moved to the Funding wallet. It trades on with what it made.
// It holds only coins no other trader holds and leaves positions it did not open alone.
// Positions have no stops: the book is rebalanced daily, as in echobot's backtest.
//
// Two safeguards (strategy/SAFEGUARDS.md). Hedge guard (EchoSettings::hedgeGuard): in a crash an exchange may close
// winning shorts by force to cover other traders' losses, and the longs then fall with nothing against them. It is
// seen within seconds; the same share of every position on the other side is closed at market at once, its open
// orders are cancelled, and nothing is opened for ten minutes at least. Emergency stop (EchoSettings::stopAt): when
// its trading money stays so far below its high for five minutes, it closes everything and stops until it is started again.
//
// It watches itself (checkHealth): a key Bybit no longer accepts, an account it cannot read, a rebalance that does not come
// about, a full disk. Its positions are then on their own, so the phone rings.
//
// The Flow strategy (auto/flow_trader.hpp) trades through the same class with its own data, targets and
// times: with its learned engine it rebalances for every full hour, a few minutes before it. The rebalance for
// 00:00 UTC (or the first after it) is then the "daily" one: it sets profit aside, lists its orders and sends the summary.
//
// State (its money, positions, last rebalance, value history, log) is saved to
// echo_state_<env>.json, so a restart carries on where it stopped.
#pragma once

#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "app/config.hpp"
#include "auto/claims.hpp"
#include "bybit/rest.hpp"
#include "trading/broker.hpp"
#include "auto/echo.hpp"
#include "bybit/rest.hpp"
#include "notify/notifier.hpp"
#include "trading/broker.hpp"

namespace cw {

namespace flow {
struct Panel;
}
namespace learned {
struct Market;
struct Forecasts;
}

// What a rebalance reads: the markets, their closed daily bars and their prices.
struct EchoMarketData {
    std::map<std::string, Instrument> instruments;      // symbol -> contract (the universe)
    std::map<std::string, std::vector<Candle>> bars;    // base -> closed daily bars
    std::map<std::string, std::string> symbols;         // base -> symbol
    std::map<std::string, double> prices;               // symbol -> last price
    int failed = 0;                                     // markets whose bars could not be downloaded
    std::string error;
    std::shared_ptr<const flow::Panel> flow;            // the Flow strategy's daily history (no `bars` then)
    std::shared_ptr<const learned::Market> hours;       // and its hours, for the learned engine: the decision they are for is hours->at
    std::shared_ptr<const learned::Forecasts> forecasts;  // what that engine forecasts from them
    std::set<std::string> stale;                        // symbols not downloaded this time: positions in them stay as they are
};

// How a rebalance trades. With `lasts` it waits in the order book: post-only orders one tick better than the
// last price, moved along with it every `moves` seconds, and what has not filled after `lasts` goes at market
// (as tested in strategy/PROTOCOL12.md). Without, everything goes at market at once.
struct LimitRule {
    double lasts = 0, moves = 60;  // seconds
    double looks = 5;              // how often it looks what has filled
};

// What makes one daily book trader different from another: its name, its files, what it
// downloads and the targets it works out. Everything else (money, orders, restarts, the
// profit lock) is shared. The default is echobot's trend book; auto/flow_trader.hpp has
// the other one.
struct BookStrategy {
    using Progress = std::function<void(int, int)>;
    // It rebalances `after` seconds past every multiple of `every` seconds (UTC).
    struct Times {
        double every = 86400, after = 300;
        double slot(double t) const;                 // the rebalance that `t` belongs to: its multiple, unix seconds
        double next(double now, double last) const;  // when the next one is due after the one of slot `last`
    };
    std::string name = "Echo trader";
    std::string file = "echo";             // <file>_state_<env>.json, and the tag of its orders
    TraderRole role = TraderRole::Echo;
    std::string data = "daily bars";       // what it downloads, in words
    std::function<Times(const EchoSettings&)> times;        // none: once a day, rebalanceMinute past 00:00
    std::function<std::string(const EchoSettings&)> about;  // for the line it logs when it starts
    std::function<std::string(const EchoSettings&)> skipped;  // why Targets::skipped coins are left out
    std::function<int(const EchoSettings&)> leverage;       // on its markets, for the margin; none: the settings' own
    std::function<EchoMarketData(const bybit::Rest&, const EchoSettings&, const std::atomic<bool>*, const Progress&)> download;
    // `skip`: bases it must not hold; `money`: what it sizes on.
    std::function<echo::Targets(const EchoMarketData&, const EchoSettings&, std::set<std::string> skip, double money)> targets;
    // Adds to the orders that take its positions (symbol -> signed coins) to the targets for its money; none: nothing.
    using Numbers = std::map<std::string, double>;
    std::function<void(std::vector<echo::PlannedOrder>& orders, const EchoSettings&, const Numbers& weights, double money, const Numbers& positions,
                       const Numbers& prices, const std::map<std::string, Instrument>& instruments)> more;
    LimitRule limits;
};
BookStrategy echoBook();

// Downloads what a rebalance needs (4 at a time). `progress` gets "done of total".
EchoMarketData echoDownload(const bybit::Rest& rest, int minBars, const std::atomic<bool>* cancel,
                            const std::function<void(int, int)>& progress = {});
echo::Params echoParams(const EchoSettings& s);

struct EchoHolding {
    std::string symbol;
    double qty = 0;       // signed, held now
    double target = 0;    // target weight (share of its money) at the last rebalance
    double mark = 0, entry = 0, upnl = 0;
    double ref = 0;       // its price at the daily rebalance (or when it was opened since), and its daily volatility
    double vol = 0;       // then (0: not known): what the short guard measures a jump by
    double cutTo = -1;    // coins the hedge guard leaves of it (-1: it asks nothing of this one)
    Instrument ins;
};

// How much of each of these positions, one side of the book, stays when `share` of the side has to go: the same share
// of each, in steps the exchange takes and orders of at least `minOrder` USDT. What one is too small to give, the next
// one gives. symbol -> coins, positive.
std::map<std::string, double> cutEvenly(std::vector<EchoHolding> side, double share, double minOrder);

struct EchoStatus {
    bool running = false;
    std::string phase;
    TradeEnv env = TradeEnv::Paper;
    EchoSettings settings;
    double value = 0;          // its money now: budget plus what it made or lost (what it set aside included)
    double trading = 0;        // the part it trades with: its money less what it set aside
    double cash = 0;           // its money outside its positions' value, in this account
    double locked = 0;         // profit set aside so far, never traded again
    double lockedOut = 0;      // the part of it moved to the Funding wallet (no longer in this account)
    double lockMark = 0;       // trading money above this is new profit (starts at the budget)
    double lastLocked = 0;     // the last amount set aside, and when (unix seconds)
    double lastLockAt = 0;
    double stakeFrom = 0;      // the stake goes out when its trading money is twice this (starts at the budget)
    double stake = 0;          // of what it set aside: the stake, and when
    double stakeAt = 0;
    double highValue = 0;
    double fundingPaid = 0;    // estimated, Bybit accounts only
    double feesPaid = 0;       // estimated
    double startedAt = 0;
    double lastRebalance = 0;  // unix seconds
    double nextRebalance = 0;
    echo::Targets targets;     // the last rebalance's targets
    std::vector<echo::PlannedOrder> lastOrders;
    int lastFailed = 0;
    std::vector<EchoHolding> holdings;
    std::vector<std::pair<double, double>> history;  // (time, its money) after each rebalance; see trimHistory
    std::vector<std::pair<double, double>> moves;    // (time, change) of its budget since it started: not profit
    std::map<std::string, double> cut;  // shorts the guard closed since the last daily rebalance, and when
    int cuts = 0;                       // and all it closed since it started
    // What the exchange closed by force when the hedge guard last acted, and what it closed for it.
    struct Hedge {
        double at = 0;        // unix seconds; 0: never
        bool shorts = true;   // the exchange closed shorts (else longs)
        double forced = 0;    // USDT of them
        double share = 0;     // that part of the side, 0 to 1
        double cut = 0;       // USDT closed of the other side
        int times = 0;        // how often it acted
    } hedge;
    double stopHigh = 0;      // what the emergency stop measures a fall from: a high of its trading money
    double stopLine = 0;      // where it acts, of all its money (0: off)
    struct Stopped {          // it did, and everything is closed (at 0: it did not)
        double at = 0, value = 0, high = 0;
    } stopped;
    // What its orders cost beside the price at which each first one went out: fees included, below 0 when it gained.
    struct Costs {
        double value = 0, cost = 0;  // USDT traded, and what that cost
        double waited = 0;           // of `value`: its limit orders
    };
    std::map<long, Costs> costs;     // by day since 1970, the last kCostDays
    // What keeps it from trading or from looking after its positions, and since when (unix seconds): it needs you.
    struct Trouble {
        std::string text;     // "": nothing does
        double since = 0;
    } trouble;
    std::deque<std::string> log;
    Account account;
    bool closing = false;
};

// What it made in each calendar month (UTC), oldest first, the one in progress included. The return
// from one rebalance to the next belongs to the month it began in; budget changes are left out.
struct MonthResult {
    int year = 0, month = 0;  // month 1 to 12
    double profit = 0;        // USDT
    double pct = 0;           // compounded
};
std::vector<MonthResult> monthlyResults(const EchoStatus& st, double now);
inline constexpr long kCostDays = 90;
EchoStatus::Costs costsSince(const EchoStatus& st, double from);  // the days from that one on (unix seconds)
// Its money after each rebalance of the last 30 days; of older days the first, lowest and highest. At most
// kMaxHistory entries, about two years: then the oldest go.
inline constexpr size_t kMaxHistory = 3000;
void trimHistory(std::vector<std::pair<double, double>>& history, double now);
std::string monthText(int year, int month);  // "Dec 2026"
// Its deepest fall from a high at a rebalance (or now), percent, positive.
double maxDrawdownPct(const EchoStatus& st);

class EchoTrader {
public:
    static constexpr double kGuardJump = 2.0;    // daily volatilities a short may rise (strategy/PROTOCOL6.md)
    static constexpr double kForcedShare = 0.05;  // the hedge guard acts from this part of a side on; less is evened out at the next rebalance
    using LogSink = std::function<void(const std::string&)>;

    EchoTrader(std::shared_ptr<Broker> broker, std::string marketRest, Config cfg, std::shared_ptr<SymbolClaims> claims = {});
    EchoTrader(std::shared_ptr<Broker> broker, std::string marketRest, Config cfg, EchoSettings settings, BookStrategy book,
               std::shared_ptr<SymbolClaims> claims = {});
    ~EchoTrader();
    EchoTrader(const EchoTrader&) = delete;
    EchoTrader& operator=(const EchoTrader&) = delete;

    void start();
    void stop(bool announce = true);
    bool running() const { return running_.load(); }
    // It closed its positions on request and stopped.
    bool finished() const { return finished_.load(); }
    // Closes every position it holds, then stops (finished() turns true).
    void closeAll();
    // Starts only to close the positions in its saved state, then stops.
    void startClosing();
    void rebalanceNow();
    // New settings (a new budget): its money changes by the budget's change; the
    // positions follow at the next rebalance.
    void setSettings(const EchoSettings& s);
    void setLogSink(LogSink sink) { sink_ = std::move(sink); }
    EchoStatus status() const;

    static std::string statePath(TradeEnv env, const std::string& file = "echo");
    // Symbols it holds in its saved state (to claim them before it starts).
    static std::set<std::string> savedOpenSymbols(TradeEnv env, const std::string& file = "echo");
    // Its saved state as a status (while it is not running), if there is one.
    static std::optional<EchoStatus> savedStatus(TradeEnv env, const EchoSettings& settings, const std::string& file = "echo");

    // For tests: one rebalance on this data now (no download, no loop).
    bool testRebalance(const EchoMarketData& d);
    void testLoad() { loadState(); }
    void testSave() { saveState(); }
    void testSync() { syncHoldings(); }
    void testClose() { closeEverything(); }
    // The short guard at these prices now; the number of shorts it closed.
    int testGuard(const std::map<std::string, double>& prices);
    // Where its prices come from, instead of the exchange's public address.
    void testPrices(std::function<std::vector<Ticker>()> f) { tickers_ = std::move(f); }
    void testNextDay() { lastSlot_ -= 86400; }
    // The emergency stop waits so long, and the account is looked at ten times in it.
    void testStopWait(double seconds) {
        stopWait_ = seconds;
        syncEvery_ = seconds / 10;
    }
    void testLastSlot(double t) { lastSlot_ = t; }
    double testLastSlot() const { return lastSlot_; }
    void testMinute(double seconds) { minute_ = seconds; }  // of the times after which it says that something is wrong
    void testApplySettings(const EchoSettings& s) {
        setSettings(s);
        applyRequests();
    }

private:
    void loop();
    void log(const std::string& text);
    void logOrders(const std::vector<std::string>& lines, bool each);
    void alert(int kind, const std::string& text, bool loud = false);  // loud: the phone rings
    void setPhase(const std::string& p);
    bool sleepFor(double seconds);
    void applyRequests();
    bool pollPrices(bool force = false);  // false: no prices came
    void checkShortGuard();               // at each full hour
    int guardShorts();                    // closes the shorts that jumped; how many could not be closed
    int closeHoldings(const std::vector<EchoHolding>& list, bool quiet = false);  // at market; how many failed
    void lookAfter();                  // prices, the account and the hedge guard: between rebalances, and while one is being prepared
    void syncHoldings(bool refresh = true);  // positions changed outside it, marks, its money
    void takeForcedLocked(const std::vector<Position>& positions, const std::vector<Fill>& fills, std::vector<std::string>& notes);  // what the exchange closed by force
    void watch();                         // looks for that; between two looks at the account it costs nothing
    void guardHedge();                    // cuts the other side
    void endGuardLocked();                // forgets what it has not done: everything is worked out anew
    void checkStop();                     // the emergency stop
    void measureStopLocked();             // where it measures from, when it starts or its settings change
    void checkHealth();                   // can it still trade and look after its positions? It says so when not
    double valueLocked() const;        // cash + positions at their marks
    double totalLocked() const;        // its money: valueLocked() + what it moved to Funding
    double tradingLocked() const;      // what it trades with: valueLocked() less what it set aside and still holds
    void setAsideLocked(double usdt);
    std::string lockProfitLocked(const EchoSettings& set);  // sets aside new profit; a note for the log
    std::string takeStakeLocked(const EchoSettings& set);   // and the stake
    void moveLockedOut(const EchoSettings& set, bool again);  // to the Funding wallet, when asked. again: what it could not move
    void countCostsLocked(const std::vector<std::string>& turn);
    BookStrategy::Times times(const EchoSettings& s) const;
    std::string timesText(const EchoSettings& s) const;  // "every hour"
    int leverage(const EchoSettings& s) const;
    bool due() const;
    double nextRebalanceAt() const;
    bool rebalance();                  // downloads, then rebalanceWith
    bool putOff(const std::string& why);  // says so; false
    void idle(const std::string& why);    // could it trade at this rebalance? ("": yes)
    bool rebalanceWith(const EchoMarketData& d);
    bool halted() const { return stop_ || closeRequest_ || guardRequest_; }
    // An order of the rebalance under way: what is left of it, and what of it is in its money already.
    struct Working {
        Instrument ins;
        bool buy = true, reduceOnly = false;
        double qty = 0, left = 0;    // coins: ordered, and still to trade
        double price = 0;            // its limit, or the last price once it went at market
        bool market = false;
        std::set<std::string> ids;   // its orders on the exchange
        double done = 0, value = 0, fees = 0, waited = 0;  // counted: coins, USDT, fees, and the USDT its limits brought
        double first = 0;            // the last price when its first order went out
        double target = 0, ref = 0, vol = 0;               // of the position it opens (EchoHolding)
        std::string reason, error;
        bool placed = false;         // a limit order of it went out, and was not seen gone
        int missing = 0;             // looks at which that was neither open nor filled
        double tryAt = 0;            // after one that was refused: when to try again (monotonic seconds)
    };
    bool trade(const EchoSettings& set, const std::vector<std::string>& turn);  // working_, in this order; false: halted before it was done
    bool waitInBook(const EchoSettings& set, const std::vector<std::string>& turn, bool move);  // a look at its limits; false: nothing is left
    bool releaseOrders(int tries);                           // cancels them and counts what they filled; false: some may still be there
    std::vector<Order> ownOrders() const;                    // its limits that are open
    ActionResult send(const EchoSettings& set, const std::string& symbol, Working& w, double qty);
    double tradable(const Working& w, double price) const;   // what is left of it, as an order the exchange takes (0: too little)
    double restingPrice(const std::string& symbol, const Working& w) const;
    void countFillsLocked(const std::string& symbol, Working& w, const std::vector<Position>& positions, const std::vector<Fill>& fills);
    void closeEverything();
    void publishClaims();
    void saveState();
    void loadState();

    std::shared_ptr<Broker> broker_;
    std::string marketRest_;
    Config cfg_;
    BookStrategy book_;
    std::shared_ptr<SymbolClaims> claims_;
    bybit::Rest rest_;
    LogSink sink_;
    std::unique_ptr<Notifier> notify_;

    std::thread th_;
    std::atomic<bool> stop_{false}, running_{false}, finished_{false}, announceStop_{true};
    std::atomic<bool> closeRequest_{false}, rebalanceRequest_{false};
    std::atomic<bool> guardRequest_{false};         // the hedge guard has something to do
    std::atomic<bool> emergency_{false};            // the emergency stop is closing everything
    mutable std::mutex mu_;
    EchoStatus st_;
    std::optional<EchoSettings> settingsRequest_;  // guarded by mu_
    std::map<std::string, EchoHolding> holdings_;   // guarded by mu_
    double savedBudget_ = -1;                       // the budget its money was last set from
    double lastSlot_ = -1;                          // the slot of its last rebalance (BookStrategy::Times), unix seconds
    double retryAt_ = 0;                            // after a failed rebalance (monotonic seconds)
    long guardHour_ = -1;                           // the hour (since 1970) the short guard last looked in
    double guardRetryAt_ = 0;                       // look again then (monotonic seconds); 0: at the next full hour
    double keep_[2] = {1, 1};                       // what the exchange left of its longs and shorts since the last rebalance, and what the guard made of it
    double forced_[2] = {0, 0};                     // USDT it closed of them by force
    double resumeAt_ = 0;                           // no rebalance before that (unix seconds), after the hedge guard acted
    double guardTryAt_ = 0;                         // after a try that did not do it all (monotonic seconds)
    int guardTries_ = 0;
    std::deque<std::string> forcedSeen_;            // the ids of forced fills it has counted
    double forcedSince_ = 0, syncedAt_ = 0;         // older ones are not its business; its last good look at the account (unix seconds)
    struct Outside {
        double qty = 0, price = 0, at = 0;          // a change it did not make, counted at that price; monotonic seconds
    };
    std::map<std::string, Outside> outside_;        // the last quarter of an hour: the fill that explains it may be listed later
    double watchedAt_ = -1e9;                       // the look at the account that watch() has seen (monotonic seconds)
    bool measureStop_ = false;                      // the emergency stop's high is not known yet
    struct Lasting {                                // something is so at every look since then
        double since = 0;
        int looks = 0;
        bool look(double now, double seconds) {
            if (looks++ == 0) since = now;
            return now - since >= seconds && looks >= 5;
        }
    };
    Lasting below_, above_;                         // its money is under the emergency stop's line; above its high
    double aboveLeast_ = 0;                         // the least it was meanwhile
    double stopWait_ = 300;                         // seconds either has to last to count
    double syncEvery_ = 15;                         // seconds between looks at the account when nothing happens
    double lastPrices_ = -1e9, lastSync_ = -1e9, lastSave_ = 0;
    bool dirty_ = false;
    struct Funding {
        double rate = 0, next = 0;
    };
    std::map<std::string, Funding> funding_;
    std::map<std::string, double> marks_;           // symbol -> last price
    std::function<std::vector<Ticker>()> tickers_;
    // Only its own thread uses these.
    std::map<std::string, Working> working_;        // by symbol; saved, so that a restart knows its orders and what they opened
    struct Quote {
        double last = 0, bid = 0, ask = 0;
    };
    std::map<std::string, Quote> quotes_;
    double lastSent_ = -1e9;                        // when its last order went out (monotonic seconds)
    // What checkHealth() goes by. Monotonic seconds, 0: it is not so.
    double minute_ = 60;
    double readAt_ = 0;                             // its last good look at the account
    double unsavedSince_ = 0;                       // its state could not be written since then
    double idleSince_ = 0;                          // it could trade nothing at a rebalance since then,
    int idleTimes_ = 0;                             // so many times in a row,
    std::string idleWhy_;                           // for this,
    std::set<std::string> idleCoins_;               // and the exchange turned down orders in these
    bool notMoved_ = false;                         // the last move to the Funding wallet did not work
    double lateSince_ = 0;                          // a rebalance is due since then,
    std::string lateWhy_;                           // and was put off for this
    int trouble_ = 0;                               // which of them it is, 0: none
    double troubleTold_ = 0;                        // when it last said so
    double keyEnds_ = 0;                            // it has said that the API key ends then (unix seconds),
    int keyDays_ = 0;                               // when so many days or fewer were left
    double slot_ = -1;                              // the slot of the rebalance under way, guarded by mu_
};

// Today's picks without trading, for the screens before the trader is started.
class EchoPreview {
public:
    ~EchoPreview();
    void start(std::string marketRest, EchoSettings settings, double money, BookStrategy book = echoBook());
    bool busy() const { return busy_.load(); }
    float progress() const { return progress_.load(); }
    std::string status() const;
    struct Result {
        echo::Targets targets;
        double money = 0;
        std::map<std::string, double> prices;
        double finishedAt = 0;
    };
    std::optional<Result> result() const;
    void cancel() { cancel_ = true; }

private:
    std::thread th_;
    std::atomic<bool> busy_{false}, cancel_{false};
    std::atomic<float> progress_{0};
    mutable std::mutex mu_;
    std::string status_;
    std::optional<Result> result_;
};

}  // namespace cw
