// The Echo trader: echobot 2.0.1's daily trend book (auto/echo.hpp) traded on a budget
// of its own, beside the Auto, Odds and Gainers traders.
//
// Once a day, at 00:05 UTC, it downloads the last 300 closed daily bars of every USDT
// perpetual, works out echobot's targets for its money, and moves its positions there
// with market orders (a position is resized only when it is 10% or more off its target,
// and never by less than 5 USDT). Coins whose smallest order is more than 10% of its
// money are left out (on 200 USDT: BTC, ETH and a few others), as echobot does.
//
// Its money is the budget plus what it has made or lost since it started (positions at
// their mark price, its fees, and on Bybit the funding its positions paid), so the book
// grows and shrinks with its results; it never sizes on more than the account's equity.
// It holds only coins no other trader holds and leaves positions it did not open alone.
// Positions have no stops: the book is rebalanced daily, as in echobot's backtest.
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
#include "auto/auto_trader.hpp"
#include "auto/echo.hpp"
#include "bybit/rest.hpp"
#include "notify/notifier.hpp"
#include "trading/broker.hpp"

namespace cw {

// What a rebalance reads: the markets, their closed daily bars and their prices.
struct EchoMarketData {
    std::map<std::string, Instrument> instruments;      // symbol -> contract (the universe)
    std::map<std::string, std::vector<Candle>> bars;    // base -> closed daily bars
    std::map<std::string, std::string> symbols;         // base -> symbol
    std::map<std::string, double> prices;               // symbol -> last price
    int failed = 0;                                     // markets whose bars could not be downloaded
    std::string error;
};

// Downloads what a rebalance needs (4 at a time). `progress` gets "done of total".
EchoMarketData echoDownload(const bybit::Rest& rest, int minBars, const std::atomic<bool>* cancel,
                            const std::function<void(int, int)>& progress = {});
echo::Params echoParams(const EchoSettings& s);

struct EchoHolding {
    std::string symbol;
    double qty = 0;       // signed, held now
    double target = 0;    // target weight (share of its money) at the last rebalance
    double mark = 0, entry = 0, upnl = 0;
    Instrument ins;
};

struct EchoStatus {
    bool running = false;
    std::string phase;
    TradeEnv env = TradeEnv::Paper;
    EchoSettings settings;
    double value = 0;          // its money now: budget plus what it made or lost
    double cash = 0;           // its money outside its positions' value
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
    std::vector<std::pair<double, double>> history;  // (time, its money) after each rebalance
    std::deque<std::string> log;
    Account account;
    bool closing = false;
};

class EchoTrader {
public:
    using LogSink = std::function<void(const std::string&)>;

    EchoTrader(std::shared_ptr<Broker> broker, std::string marketRest, Config cfg, std::shared_ptr<SymbolClaims> claims = {});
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

    static std::string statePath(TradeEnv env);
    // Symbols it holds in its saved state (to claim them before it starts).
    static std::set<std::string> savedOpenSymbols(TradeEnv env);
    // Its saved state as a status (while it is not running), if there is one.
    static std::optional<EchoStatus> savedStatus(TradeEnv env, const EchoSettings& settings);

    // For tests: one rebalance on this data now (no download, no loop).
    bool testRebalance(const EchoMarketData& d);
    void testLoad() { loadState(); }
    void testSave() { saveState(); }
    void testSync() { syncHoldings(); }
    void testClose() { closeEverything(); }
    void testApplySettings(const EchoSettings& s) {
        setSettings(s);
        applyRequests();
    }

private:
    void loop();
    void log(const std::string& text);
    void alert(int kind, const std::string& text);
    void setPhase(const std::string& p);
    bool sleepFor(double seconds);
    void applyRequests();
    void pollPrices(bool force = false);
    void syncHoldings();               // positions changed outside it, marks, its money
    double valueLocked() const;        // cash + positions at their marks
    bool due() const;
    double nextRebalanceAt() const;
    bool rebalance();                  // downloads, then rebalanceWith
    bool rebalanceWith(const EchoMarketData& d);
    void closeEverything();
    void publishClaims();
    void saveState();
    void loadState();

    std::shared_ptr<Broker> broker_;
    std::string marketRest_;
    Config cfg_;
    std::shared_ptr<SymbolClaims> claims_;
    bybit::Rest rest_;
    LogSink sink_;
    std::unique_ptr<Notifier> notify_;

    std::thread th_;
    std::atomic<bool> stop_{false}, running_{false}, finished_{false}, announceStop_{true};
    std::atomic<bool> closeRequest_{false}, rebalanceRequest_{false};
    mutable std::mutex mu_;
    EchoStatus st_;
    std::optional<EchoSettings> settingsRequest_;  // guarded by mu_
    std::map<std::string, EchoHolding> holdings_;   // guarded by mu_
    double savedBudget_ = -1;                       // the budget its money was last set from
    long lastDay_ = -1;                             // the UTC day (since 1970) of its last rebalance
    double retryAt_ = 0;                            // after a failed rebalance (monotonic seconds)
    double lastPrices_ = -1e9, lastSync_ = -1e9, lastSave_ = 0;
    bool dirty_ = false;
    struct Funding {
        double rate = 0, next = 0;
    };
    std::map<std::string, Funding> funding_;
    std::map<std::string, double> marks_;           // symbol -> last price
};

// Today's picks without trading, for the screens before the trader is started.
class EchoPreview {
public:
    ~EchoPreview();
    void start(std::string marketRest, EchoSettings settings, double money);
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
