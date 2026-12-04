// Strategy Lab: finds the best strategy for one symbol and timeframe.
//
//   1. Download the history (or reuse the chart's candles).
//   2. Backtest every built-in strategy variant.
//   3. Show the best results to the AI and ask it for better strategies in
//      the engine's JSON format; backtest those. Optionally a second round in
//      which the AI sees how its first ideas did and refines them.
//   4. Rank everything on the development data with the luck and robustness
//      checks; the holdout decides at the end. The AI never sees the holdout.
// Runs on its own thread; the UI polls progress() and take().
#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "ai/claude_cli.hpp"
#include "ai/prompt.hpp"
#include "backtest/engine.hpp"
#include "backtest/spec.hpp"

namespace cw::bt {

using LabEntry = Candidate;  // spec, result, round (0 = built-in, 1.. = AI round)

struct LabRequest {
    std::string marketRest;  // REST base for history downloads
    Category category = Category::Linear;
    std::string symbol;
    Timeframe tf = kTimeframes[5];
    int bars = 3000;
    std::vector<Candle> candles;  // optional: the chart's candles, used if there are enough
    int aiRounds = 1;             // 0 = built-in library only
    ClaudeRequest ai;             // provider settings; the lab fills in the prompt
    std::string aiName = "AI";
    MarketSnapshot snapshot;      // live context for the AI (book, trades, indicators)
    std::string idea;             // optional wish from the user ("trend following", ...)
    BarSource source;             // the chart's bars: candles, Heikin-Ashi or Renko
    Config bt;
};

struct LabResult {
    std::string symbol, timeframe;
    Category category = Category::Linear;
    std::vector<Candle> candles;
    std::vector<LabEntry> entries;  // best first
    std::string aiNotes;
    std::vector<std::string> warnings;
    std::string error;
    double luckThreshold = 0;  // t-statistic shuffled prices reach
    bool fundingIncluded = false;
    BarSource source;          // bars the signals were read on
    size_t signalBars = 0;     // how many of them (Renko: bricks)
    double buyHoldPct = 0, buyHoldTrainPct = 0, buyHoldTestPct = 0;
    double aiCost = 0;
    long aiTokens = 0;
    int libraryCount = 0, aiCount = 0;
    double finishedAt = 0;
};

class Lab {
public:
    ~Lab();
    bool busy() const { return busy_.load(); }
    void start(LabRequest req);
    void cancel() { cancel_ = true; }
    float progress() const { return progress_.load(); }
    std::string status() const;
    std::optional<LabResult> take();

private:
    void runJob(LabRequest req);
    void setStatus(const std::string& s, float p);

    std::thread th_;
    std::atomic<bool> busy_{false}, cancel_{false};
    std::atomic<float> progress_{0};
    mutable std::mutex mu_;
    std::string status_;
    std::optional<LabResult> result_;
};

// A finished result as JSON and back, so an app can show it again after a
// restart: the candles and the best `maxEntries` strategies with their trades,
// equity curves and checks.
nlohmann::json labResultToJson(const LabResult& r, size_t maxEntries = 30);
std::optional<LabResult> labResultFromJson(const nlohmann::json& j, std::string* err = nullptr);

// Downloads up to `bars` closed candles, newest last (several REST pages).
std::vector<Candle> fetchHistory(const std::string& marketRest, Category cat, const std::string& symbol,
                                 const Timeframe& tf, int bars, const std::atomic<bool>* cancel, std::string* err);

// Description of the strategy JSON format for AI prompts.
std::string strategyFormatDoc();

// The prompt that asks the AI for strategies (exposed for tests).
std::string labSystemPrompt();

// How this market behaves in the development part (bars [0, devEnd)): trend
// or mean reversion, volatility, returns by UTC hour and weekday, funding.
// Used so the AI can tailor strategies to the market. Never looks past devEnd.
std::string marketProfile(const std::vector<Candle>& c, size_t devEnd, const Timeframe& tf,
                          const std::vector<std::pair<double, double>>& funding);

// A strategy's development results and checks in one line. Says nothing
// about the holdout, so it is safe to show to the AI.
std::string devSummary(const Result& r, const Config& cfg);

// Prompt asking the AI for `ideas` strategies tailored to one market, from
// development data only (used by the scanner).
std::string tailorPrompt(const std::string& symbol, const Timeframe& tf, const std::vector<Candle>& c, const Config& cfg,
                         const std::vector<Candidate>& ranked, int ideas, const BarSource& src = {});
std::string labPrompt(const LabRequest& req, const std::vector<Candle>& candles, const std::vector<LabEntry>& ranked,
                      const std::vector<LabEntry>& previousAi, int round);

// ---- Trading a strategy written in words ------------------------------------------

// Asks the AI to turn a strategy described in words (for example its own
// "suggest a strategy" answer) into exactly one strategy in the engine's JSON
// format, as faithfully as the format allows. Reply schema: proposalSchema().
std::string ideaToRulesSystemPrompt();
std::string ideaToRulesPrompt(const std::string& idea, const std::string& symbol, const Timeframe& tf);

// One given strategy backtested on fresh history of a USDT perpetual with the
// Lab's costs (fees, slippage, real funding) and checks: the luck bar of the
// built-in library on the same prices, nudged settings and the holdout.
struct StrategyTest {
    std::string error;              // empty when the backtest ran
    LabEntry entry;                 // the strategy and its checked result
    Instrument ins;
    std::vector<Candle> candles;
    double luckThreshold = 0;
    bool fundingIncluded = false;
    std::vector<std::string> warnings;
};
StrategyTest testStrategy(const std::string& marketRest, const std::string& symbol, const Timeframe& tf, int bars,
                          const Spec& spec, Config cfg, const std::atomic<bool>* cancel,
                          const std::function<void(const std::string&)>& status = {});

}  // namespace cw::bt
