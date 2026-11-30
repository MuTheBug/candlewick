// "Suggest a strategy": Claude designs a rule-based strategy from the chart,
// order book and trade flow, and illustrates it with a few past trades that
// the app draws on the chart.
//
// Claude's examples are not taken on trust. verifyExamples() replays each one
// against the real candles: is the entry bar in the data, was the entry price
// actually traded in that bar, and which came first afterwards, the stop or
// the target. The UI shows Claude's claim next to the checked result.
#pragma once

#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <vector>

#include "core/types.hpp"

namespace cw {

struct StrategyExample {
    bool isLong = true;
    std::string entryTimeText, exitTimeText;
    double entryTime = 0, exitTime = 0;  // unix seconds (0 = unreadable / not given)
    double entry = 0, stopLoss = 0, takeProfit = 0, exitPrice = 0;
    std::string claimedOutcome;  // "win", "loss" or "open" as Claude reported it
    std::string note;

    // Filled in by verifyExamples().
    bool checked = false;
    bool entryFound = false;   // entry bar exists in the loaded candles
    bool entryTraded = false;  // entry price lies inside that bar's high-low range
    bool stopsValid = false;   // stop below / target above entry for a long (and vice versa)
    int result = 0;            // +1 target hit, -1 stop hit, 0 unresolved
    double resultTime = 0, resultPrice = 0;
    int barsHeld = 0;
    double rMultiple = 0;      // profit in units of the initial risk
    bool matchesClaim = true;
    std::string check;         // one-line human summary of the check
};

struct StrategyLevel {
    double price = 0;
    std::string label;
};

struct StrategySetup {
    std::string bias;  // "long", "short" or "none"
    std::string trigger;
    double entry = 0, stopLoss = 0, takeProfit = 0;
};

struct IndicatorSuggestion {
    std::string id;
    std::vector<double> params;
};

struct Strategy {
    std::string name, summary, marketRead;
    std::vector<std::string> rules, risks;
    std::vector<StrategyExample> examples;
    std::vector<StrategyLevel> levels;
    StrategySetup setup;
    std::vector<IndicatorSuggestion> indicators;
};

// JSON Schema for `claude --json-schema`; `indicatorIds` limits suggested
// indicators to ones the chart can draw.
std::string strategySchema(const std::vector<std::string>& indicatorIds);

std::optional<Strategy> parseStrategy(const nlohmann::json& obj, std::string* err);

// Parses "YYYY-MM-DD HH:MM" (also with 'T', seconds, or a trailing Z / UTC)
// as UTC. Returns 0 when the text is not a date.
double parseUtcTime(const std::string& text);

// Replays every example on `candles` (oldest first, bar length `tfSeconds`).
// A bar that touches both stop and target counts as a loss (conservative).
void verifyExamples(Strategy& s, const std::vector<Candle>& candles, double tfSeconds);

struct ExampleStats {
    int wins = 0, losses = 0, open = 0, invalid = 0;
    double totalR = 0;
};
ExampleStats exampleStats(const Strategy& s);

// Plain-text rules for the autopilot's "strategy notes".
std::string strategyAsNotes(const Strategy& s);

}  // namespace cw
