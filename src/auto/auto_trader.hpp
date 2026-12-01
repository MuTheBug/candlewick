// Auto Trader: scans the market, picks the best pairs and trades them on its
// own thread, without the chart. Used by the Auto Trader window and by the
// terminal mode (`candlewick --auto`).
//
// Each loop it:
//   * refreshes the account (balance, equity, positions) and the prices;
//   * re-runs the scan every `rescanHours` and rotates pairs (a pair that is
//     dropped keeps being managed until its position is closed);
//   * when a bar closes on a traded pair, acts according to the mode:
//       Rules         - the backtested rules decide, no AI;
//       RulesAiCheck  - a rule signal is shown to the AI with news first; it
//                       may skip it or shrink it;
//       AiDecides     - the AI decides for the pair, with its backtested
//                       rules and the news as guidance.
//
// Sizing uses the account equity: risk per trade = the pair's backtested
// Kelly share (fraction set by the user) capped by the max risk per trade,
// leverage only as high as needed, and every order passes the risk manager.
// Open risk across all pairs and the daily loss are capped as well.
#pragma once

#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "app/config.hpp"
#include "backtest/scanner.hpp"
#include "bybit/rest.hpp"
#include "trading/broker.hpp"

namespace cw {

struct AutoSlot {
    std::string symbol;
    Instrument ins;
    bt::Spec spec;
    bt::Stats train, test;
    double riskPct = 0;      // risk per trade, % of equity
    bool retiring = false;   // dropped by the last scan; manage until flat
    double lastBar = 0;      // open time of the last closed bar handled
    double entryBarTime = 0;
    int trades = 0;
    std::string state = "waiting for the next bar";
    std::deque<std::string> aiMemory;  // recent AI decisions for this pair
};

struct AutoStatus {
    bool running = false;
    std::string phase;
    TradeEnv env = TradeEnv::Paper;
    Account account;
    double dayStartEquity = 0;
    int tradesToday = 0;
    bool haltedToday = false;
    std::vector<AutoSlot> slots;
    std::optional<bt::ScanResult> scan;
    double nextScanAt = 0;
    std::deque<std::string> log;
    double aiCost = 0;
    long aiTokens = 0;
};

class AutoTrader {
public:
    using LogSink = std::function<void(const std::string&)>;

    AutoTrader(std::shared_ptr<Broker> broker, std::string marketRest, Config cfg);
    ~AutoTrader();
    AutoTrader(const AutoTrader&) = delete;
    AutoTrader& operator=(const AutoTrader&) = delete;

    void start();
    void stop();
    bool running() const { return running_.load(); }
    void requestRescan() { rescan_ = true; }
    void setLogSink(LogSink sink) { sink_ = std::move(sink); }
    AutoStatus status() const;

    // For tests: handle one closed bar of `slot` right now (no scan, no loop).
    void testHandleBar(AutoSlot& slot, const std::vector<Candle>& closed);

private:
    void loop();
    void log(const std::string& text);
    void setPhase(const std::string& p);
    void refreshAccount(bool force);
    void pollPrices();
    void runScanNow();
    void handleBar(AutoSlot& slot, const std::vector<Candle>& closed);
    void ruleEntry(AutoSlot& slot, const std::vector<Candle>& closed, int signal);
    void aiDecide(AutoSlot& slot, const std::vector<Candle>& closed);
    bool aiCheck(AutoSlot& slot, const std::vector<Candle>& closed, bool isLong, double price, double stop, double target,
                 double* sizeFactor, std::string* reason);
    MarketSnapshot snapshotFor(const AutoSlot& slot, const std::vector<Candle>& closed);
    RiskLimits limitsNow() const;
    double openRiskPct() const;
    bool sleepFor(double seconds);

    std::shared_ptr<Broker> broker_;
    std::string marketRest_;
    Config cfg_;  // frozen copy taken at construction
    bybit::Rest rest_;
    LogSink sink_;

    std::thread th_;
    std::atomic<bool> stop_{false}, running_{false}, rescan_{false};
    mutable std::mutex mu_;
    AutoStatus st_;
    std::map<std::string, Ticker> tickers_;
    double lastRefresh_ = 0, lastPrices_ = 0;
    long day_ = -1;
};

}  // namespace cw
