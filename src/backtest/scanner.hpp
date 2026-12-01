// Multi-symbol scanner: finds the pairs worth trading.
//
//   1. Universe: the most liquid USDT perpetuals (24h turnover), or the
//      user's own list.
//   2. Backtest every built-in strategy on each pair (train/test split).
//   3. Optionally ask the AI, once, with all results plus news headlines:
//      it can keep or skip pairs, weight them, and propose better rules for
//      its picks (those are backtested too).
//   4. Pick the best validated pairs and suggest a risk per trade for each
//      from its backtest (fractional Kelly, capped by the user's limit).
#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "ai/claude_cli.hpp"
#include "backtest/lab.hpp"
#include "news/news.hpp"

namespace cw::bt {

struct ScanSettings {
    int tfIndex = 5;                 // 1h
    int bars = 2000;
    int universe = 20;               // how many liquid symbols to test
    double minTurnoverMillions = 50; // 24h turnover filter (USDT)
    std::vector<std::string> symbols;  // explicit list (overrides the universe filter)
    int picks = 3;                   // pairs to trade
    bool useAi = true;
    bool useNews = true;
    bool cryptoOnly = true;          // skip TradFi perpetuals (gold, stocks, ETFs)
    double maxCorrelation = 0.8;     // do not pick two pairs that move together more than this
    double maxWeekMovePct = 60;      // skip pairs that moved more than this in the last 7 days
    double minHistoryShare = 0.8;    // need this share of `bars` (skips recently listed coins)
    double kellyFraction = 0.25;     // share of full Kelly used for sizing
    double maxRiskPct = 1.0;         // hard cap on risk per trade
    Config bt;
};

struct PairResult {
    std::string symbol;
    Instrument ins;
    Ticker ticker;
    LabEntry best;                     // best strategy for this pair (chosen on development data)
    int checkedCount = 0;              // strategies that passed the development and luck checks
    double luck = 0;                   // luck bar for this pair
    double weekMovePct = 0;
    std::string skipReason;            // why it cannot be picked (pump, correlation...)
    double buyHoldPct = 0;
    std::vector<news::Item> news;
    bool aiKeep = true;
    double aiWeight = 1.0;
    std::string aiReason;
    bool picked = false;
    double riskPct = 0;                // suggested risk per trade
};

struct ScanResult {
    std::string timeframe;
    int tfIndex = 5;
    std::vector<PairResult> pairs;     // best first
    std::vector<std::string> picks;    // symbols chosen to trade
    std::map<std::string, std::map<std::string, double>> correlations;  // between scanned pairs
    std::vector<news::Item> marketNews;
    std::string aiNotes;
    std::vector<std::string> warnings;
    std::string error;
    double aiCost = 0;
    long aiTokens = 0;
    double finishedAt = 0;
    const PairResult* find(const std::string& symbol) const;
};

using Progress = std::function<void(const std::string& status, float fraction)>;

// Blocking scan (use from a worker thread or the terminal mode).
ScanResult runScan(const std::string& marketRest, const ScanSettings& s, const ClaudeRequest& ai,
                   const std::string& aiName, const std::atomic<bool>* cancel, const Progress& progress);

// Risk per trade in % of equity: fraction x Kelly (E[R] / E[R^2]) of the
// backtest trades, capped at `capPct`. 0 when the backtest has no edge.
double kellyRiskPct(const Result& r, double fraction, double capPct);

// Background wrapper for the UI.
class Scanner {
public:
    ~Scanner();
    bool busy() const { return busy_.load(); }
    void start(std::string marketRest, ScanSettings s, ClaudeRequest ai, std::string aiName);
    void cancel() { cancel_ = true; }
    float progress() const { return progress_.load(); }
    std::string status() const;
    std::optional<ScanResult> take();

private:
    std::thread th_;
    std::atomic<bool> busy_{false}, cancel_{false};
    std::atomic<float> progress_{0};
    mutable std::mutex mu_;
    std::string status_;
    std::optional<ScanResult> result_;
};

}  // namespace cw::bt
