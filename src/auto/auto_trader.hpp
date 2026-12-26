// Auto Trader: scans the market, picks the best pairs and trades them on its
// own thread, without the chart. Used by the Auto Trader window and by the
// terminal mode (`candlewick --auto`).
//
// Each loop it:
//   * refreshes the account (balance, equity, positions) and the prices;
//   * notices positions that closed (stop, target, manual) and scores them in
//     R against what the backtest called normal; a pair that does clearly
//     worse is paused (the watchdog);
//   * re-runs the scan every `rescanHours` and rotates pairs (a pair that is
//     dropped keeps being managed until its position is closed);
//   * when a bar closes on a traded pair, acts according to the mode:
//       Rules         - the backtested rules decide, no AI;
//       RulesAiCheck  - a rule signal is shown to the AI with news first; it
//                       may skip it or shrink it;
//       AiDecides     - the AI decides for the pair, with its backtested
//                       rules and the news as guidance.
//     Trailing / break-even stops are moved on the exchange after each bar.
//
// Sizing uses the account equity: risk per trade = the pair's backtested
// Kelly share (fraction set by the user) capped by the max risk per trade,
// leverage only as high as needed, and every order passes the risk manager.
// Open risk is capped across all pairs and per side (alts move together),
// the daily loss is capped, and risk shrinks as the account falls below its
// high-water mark, stopping new trades at the last level.
//
// Every rule signal is also followed as a "shadow" trade on paper, so the
// window can show whether the AI adds money compared with the rules alone.
//
// State (pairs, open trades, live records, pauses, high-water mark) is saved
// to auto_state_<env>.json, so a restart carries on where it stopped and
// reconciles with the positions the exchange reports.
//
// The same class, in its Odds role, is the Odds trader: a separate trader with
// its own start and stop, state (odds_state_<env>.json), log, risk per trade,
// caps and leverage. It only trades the Odds chart's calls on the markets it
// watches (see odds_watch.hpp): no scans, no AI, no drawdown scaling, no
// watchdog. Each trader manages only the trades it opened itself; a shared
// SymbolClaims tells each which symbols the other holds.
//
// In its Gainers role it is the Gainers trader, built the same way as the Odds
// trader (state gainers_state_<env>.json): it reads the Gainers radar on the 1h
// bars of the markets it watches and buys a market whose chance of +10% within
// 24 hours reaches its line, with a stop below, a trailing stop and a time limit
// (see indicators/gainers.hpp for what was measured).
#pragma once

#include <atomic>
#include <deque>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "app/config.hpp"
#include "auto/odds_watch.hpp"
#include "auto/watchdog.hpp"
#include "backtest/scanner.hpp"
#include "bybit/rest.hpp"
#include "notify/notifier.hpp"
#include "trading/broker.hpp"

namespace cw {

// Scan settings from the Auto Trader settings (shared by the window, the
// Auto Trader and the terminal).
// `equity`: the balance, so that every coin leaves out those too big for it (0 = not known).
bt::ScanSettings scanSettingsFrom(const Config& cfg, double equity = 0);

enum class TraderRole { Auto, Odds, Gainers, Echo };
// "Auto Trader", "Odds trader", "Gainers trader" or "Echo trader" (auto/echo_trader.hpp)
const char* traderName(TraderRole role);

// The symbols each trader has a trade open on, shared by the two traders so
// neither manages, adopts or trades over the other's positions.
class SymbolClaims {
public:
    void set(TraderRole who, std::set<std::string> symbols);
    void add(TraderRole who, const std::string& symbol);
    bool heldByOther(TraderRole me, const std::string& symbol) const;

private:
    mutable std::mutex mu_;
    std::map<int, std::set<std::string>> held_;
};

// A live position opened by the Auto Trader, kept to score it when it closes.
struct OpenTrade {
    bool active = false;
    bool isLong = true;
    double entry = 0, initialStop = 0, qty = 0;
    double time = 0;     // when it was opened (seconds)
    bool byAi = false;   // opened by the AI in "AI decides" mode
};

struct AutoSlot {
    std::string symbol;
    int tfIndex = 5;          // the timeframe this pair trades on (its best in the scan)
    bt::BarSource source;     // the bars its signals are read on (candles, Heikin-Ashi, Renko or volume candles;
                              // the Renko box and the volume per candle stay fixed at the scan's value)
    Instrument ins;
    bt::Spec spec;
    bt::Stats train, test;    // development and holdout results
    std::string verdict;      // the backtest checks, in words
    autotrade::Expectation expect;
    double riskPct = 0;       // risk per trade, % of equity
    double kellyPct = 0;      // full Kelly of its backtest: the risk follows the sizing setting (0 = use riskPct)
    int historyBars = 0;      // bars its signals are read on, as in its backtest (0: the scan's); a chart's calls need more
    bool every = false;       // one of the coins the one rule is traded on (bt::ScanRules::EveryCoin)
    bool retiring = false;    // dropped by the last scan; manage until flat
    bool pinned = false;      // a strategy you chose (AI suggestion, Strategy Lab): scans never replace it
    bool watch = false;       // one of the Odds watch's markets (pinned too)
    std::optional<oddswatch::Reading> odds;  // the Odds watch: its Odds chart at the last bar read
    double lastBar = 0;       // open time of the last closed bar handled
    double entryBarTime = 0;
    double tradedCallAt = 0;  // the Odds trader: when the last call it traded here was made (never traded twice)
    double restUntil = 0;     // the Odds trader: after a trade here lost, no new one before this time
                              // (the Gainers trader: after any trade here, from its entry)
    int trades = 0;
    std::string state = "waiting for the next bar";
    std::deque<std::string> aiMemory;  // recent AI decisions for this pair
    // Watchdog.
    autotrade::LiveStats live;
    bool paused = false;
    std::string pauseReason;
    OpenTrade open;
    std::vector<autotrade::ShadowTrade> shadows;  // rule trades followed on paper
};

// What the AI changed compared with the rules alone, in R.
struct AiValue {
    int signals = 0;        // finished shadow trades
    double rulesR = 0;      // what the rules alone made on them
    double withAiR = 0;     // the same trades sized by the AI's check (0 when skipped)
    int skipped = 0;
    int aiTrades = 0;       // "AI decides": the AI's own closed trades
    double aiTradesR = 0;
};

struct AutoStatus {
    bool running = false;
    std::string phase;
    TradeEnv env = TradeEnv::Paper;
    Account account;
    double dayStartEquity = 0;
    int tradesToday = 0;
    bool haltedToday = false;
    double highWater = 0;     // highest equity seen
    double drawdownPct = 0;   // from the high-water mark
    double riskScale = 1;     // 1, 0.5, 0.25 or 0
    bool drawdownStop = false;
    std::vector<AutoSlot> slots;
    std::optional<bt::ScanResult> scan;
    bool restored = false;    // pairs came from the saved state
    double nextScanAt = 0;
    std::deque<std::string> log;
    double aiCost = 0;
    long aiTokens = 0;
    AiValue aiValue;
    bool alertsOn = false;
    TraderRole role = TraderRole::Auto;
    OddsWatchSettings watch;  // the Odds trader's settings as it runs now
    int watchOpen = 0;        // its trades open now
    std::string watchNote;    // markets it left out, and why
    double openRiskPct = 0;   // the trader's own open risk, % of equity
};

class AutoTrader {
public:
    using LogSink = std::function<void(const std::string&)>;

    AutoTrader(std::shared_ptr<Broker> broker, std::string marketRest, Config cfg, TraderRole role = TraderRole::Auto,
               std::shared_ptr<SymbolClaims> claims = {});
    ~AutoTrader();
    AutoTrader(const AutoTrader&) = delete;
    AutoTrader& operator=(const AutoTrader&) = delete;

    void start();
    // `announce`: tell the user (log and alerts) that trading stopped; a server that only
    // restarts says so itself.
    void stop(bool announce = true);
    bool running() const { return running_.load(); }
    // The Odds trader ended on its own: stopped taking trades and none is left open.
    bool finished() const { return finished_.load(); }
    TraderRole role() const { return role_; }
    void requestRescan() { rescan_ = true; }
    // "*" resumes every paused pair. Applied by the trading thread.
    void resumePair(const std::string& symbol);
    // Trades a strategy you chose on its symbol until you unpin it; it replaces
    // whatever traded that symbol before (an open position stays managed).
    void pin(AutoSlot slot);
    // Stops opening trades with a pinned strategy; its position stays managed until flat.
    void unpin(const std::string& symbol);
    // The same on a stopped trader's saved state. Returns false when nothing changed.
    static bool unpinSaved(TradeEnv env, const std::string& symbol);
    // Starts, changes or (with `on` false) stops the Odds watch. Markets it stops watching
    // open no new trades; their open trades are managed until they close.
    void setWatch(OddsWatchSettings w);
    // Stops the Odds trader's watch in its saved state (while it is not running). Returns false when nothing changed.
    static bool stopWatchSaved(TradeEnv env, TraderRole role = TraderRole::Odds);
    // New risk settings for a running trader (the caps, the daily loss limit, risk per trade).
    void setLimits(const Config& cfg);
    void resetHighWater() { resetHwm_ = true; }
    void setLogSink(LogSink sink) { sink_ = std::move(sink); }
    AutoStatus status() const;

    static std::string statePath(TradeEnv env, TraderRole role = TraderRole::Auto);
    // Symbols with a trade open in a trader's saved state (to claim them before it starts).
    static std::set<std::string> savedOpenSymbols(TradeEnv env, TraderRole role);
    // Moves the Odds watch's markets from the Auto Trader's saved state (from before the
    // Odds trader was separate) into the Odds trader's. Returns how many moved.
    static int migrateWatchSlots(TradeEnv env);

    // For tests: handle one closed bar of `slot` right now (no scan, no loop).
    void testHandleBar(AutoSlot& slot, const std::vector<Candle>& closed);
    // For tests: score positions that closed and apply the watchdog.
    void testTrackClosed() { trackClosedTrades(); }
    void testSetSlots(std::vector<AutoSlot> slots);
    void testSave() { saveState(); }
    void testLoad() { loadState(); }
    void testApplyRequests() { applyRequests(); }
    void testApplyScan(bt::ScanResult r) { applyScan(std::move(r)); }
    void testApplyWatch(const OddsWatchSettings& w, const std::vector<Ticker>& tickers, const std::vector<Instrument>& instruments) {
        applyWatch(w, tickers, instruments);
    }
    // For tests: the watched markets' closed bars at one bar close (no network); calls are traded.
    void testWatchBars(const std::map<std::string, std::vector<Candle>>& bars);
    int testOpenWatchTrades() const { return openWatchTrades(); }
    // For tests: enter the open calls worth joining from the markets' last readings.
    void testJoinOpenCalls() { joinOpenCalls(); }
    double testRiskRoomPct(bool isLong) const { return riskRoomPct(isLong); }

private:
    void loop();
    void log(const std::string& text);
    void alert(int kind, const std::string& text);  // 0 trade, 1 problem, 2 daily
    void setPhase(const std::string& p);
    void refreshAccount(bool force);
    void pollPrices();
    void startScan();                  // runs the scan on its own thread; trading continues meanwhile
    void applyScan(bt::ScanResult r);  // rotates pairs (trading thread)
    void applyRequests();
    void trackClosedTrades();
    void handleBar(AutoSlot& slot, const std::vector<Candle>& closed);
    void manageOpen(AutoSlot& slot, const Position& pos, bt::Evaluator& ev, const std::vector<Candle>& closed);
    void advanceShadows(AutoSlot& slot, bt::Evaluator& ev);
    void ruleEntry(AutoSlot& slot, bt::Evaluator& ev, const std::vector<Candle>& closed, int signal, size_t signalBar);
    // The Odds watch.
    struct WatchCall {
        std::string symbol;
        int side = 0;
        double chance = 0, target = 0, stop = 0, close = 0, barTime = 0;
        bool join = false;  // a call made earlier and still open
    };
    void applyWatch(const OddsWatchSettings& w, const std::vector<Ticker>& tickers, const std::vector<Instrument>& instruments);
    void refreshWatch(const OddsWatchSettings& w);  // looks up the markets, then applyWatch
    void handleWatchBar(AutoSlot& slot, const std::vector<Candle>& closed, std::vector<WatchCall>* calls);
    void manageWatchOpen(AutoSlot& slot, const Position& pos, const std::vector<Candle>& closed);
    void enterWatchCalls(std::vector<WatchCall> calls);
    void joinOpenCalls();  // enters open calls with most of their reward left, while trades are free
    bool watchEntry(AutoSlot& slot, const WatchCall& k, int* openNow);
    int openWatchTrades() const;
    void readUnreadWatch();  // a first reading of markets just added, before their next bar close
    // The Odds and Gainers traders: a watch of markets, no scans, no AI.
    bool watcher() const { return role_ != TraderRole::Auto; }
    bool gainers() const { return role_ == TraderRole::Gainers; }
    void manageGainersOpen(AutoSlot& slot, const Position& pos, const std::vector<Candle>& closed);
    // How its Odds calls end: the stop and the rest after a loss it is set to.
    odds::Settings oddsExits() const {
        return oddswatch::exits(cfg_.autoTrade.watch.stopMoves, cfg_.autoTrade.watch.pauseHours);
    }
    bool heldByOther(const std::string& symbol) const { return claims_ && claims_->heldByOther(role_, symbol); }
    void publishClaims();
    bool capsOn() const;
    // Closed candles of a pair with enough history for its indicators, Renko
    // bricks and volume candles: downloaded once, then topped up with the latest bars.
    // Empty when it has fewer than `least`.
    std::vector<Candle> closedHistory(const std::string& symbol, int tfIndex, int bars = 0, size_t least = 300);
    void aiDecide(AutoSlot& slot, const std::vector<Candle>& closed);
    bool aiCheck(AutoSlot& slot, const std::vector<Candle>& closed, bool isLong, double price, double stop, double target,
                 double* sizeFactor, std::string* reason);
    void recordOpen(AutoSlot& slot, bool isLong, double fallbackEntry, double stop, bool byAi);
    MarketSnapshot snapshotFor(const AutoSlot& slot, const std::vector<Candle>& closed);
    RiskLimits limitsNow() const;
    double openRiskPct(int side = 0) const;  // 0 = both sides, +1 longs, -1 shorts
    double riskRoomPct(bool isLong) const;   // what the total and same-side caps still allow
    int everyCoinTrades() const;             // about how many trades those caps let the one rule on every coin hold
    bool sleepFor(double seconds);
    void saveState();
    void loadState();
    void reconcile();

    std::shared_ptr<Broker> broker_;
    std::string marketRest_;
    Config cfg_;  // frozen copy taken at construction (risk settings: setLimits)
    TraderRole role_ = TraderRole::Auto;
    std::shared_ptr<SymbolClaims> claims_;
    std::optional<Config> limitsRequest_;  // guarded by mu_
    std::atomic<bool> finished_{false};
    bool joinDirty_ = false;  // look for open calls to join (trading thread)
    bybit::Rest rest_;
    LogSink sink_;
    std::unique_ptr<Notifier> notify_;

    std::thread th_;
    std::atomic<bool> stop_{false}, running_{false}, rescan_{false}, resetHwm_{false}, announceStop_{true};
    mutable std::mutex mu_;
    AutoStatus st_;
    std::set<std::string> resumeRequests_;  // guarded by mu_
    std::vector<AutoSlot> pinRequests_;     // guarded by mu_
    std::set<std::string> unpinRequests_;   // guarded by mu_
    std::optional<OddsWatchSettings> watchRequest_;  // guarded by mu_
    double watchRefreshAt_ = 0;             // when to look up the most traded markets again (trading thread)
    std::future<bt::ScanResult> scanFuture_;
    std::string scanStatus_;                // guarded by mu_
    std::map<std::string, Ticker> tickers_;
    std::map<std::string, std::vector<Candle>> history_;  // "SYMBOL|tf" -> closed candles (trading thread)
    std::map<std::string, double> historyRetryAt_;        // after a failed download, wait before trying again
    std::map<std::string, int> historyWant_;              // bars asked for when it was downloaded
    std::set<std::string> unmanagedLogged_;
    double lastRefresh_ = 0, lastPrices_ = 0, lastSave_ = 0;
    double startedAt_ = 0;  // trades opened before this closed while the trader was off
    long day_ = -1;
};

}  // namespace cw
