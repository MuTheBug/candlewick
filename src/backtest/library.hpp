// Built-in strategy families with small parameter grids. The Strategy Lab
// backtests all of them first, then shows the best ones to the AI as a
// baseline to beat.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "backtest/spec.hpp"

namespace cw::bt {

std::vector<Spec> libraryStrategies();

// The strategies that trade a signal chart's own calls: the Compass chart's
// calls, the Tide chart's strong turns, the Proof chart's strong signals and
// the Odds chart's calls and the Forecast chart's strong calls.
inline constexpr const char* kCompassStrategy = "Compass calls (LONG, SHORT or out)";
inline constexpr const char* kTideStrategy = "Tide strong turns (evidence 2, out after 10 bars)";
inline constexpr const char* kProofStrategy = "Proof chart strong signals (evidence 2)";
inline constexpr const char* kOddsStrategy = "Odds calls (the chart's target, stop 0.75 day moves)";
inline constexpr const char* kForecastStrategy = "Forecast strong calls (out after 4 bars)";
// Fibonacci clusters and support / resistance from higher timeframes (MTF): the
// settings chosen on 2020-2023 (see docs/levels-study.md).
inline constexpr const char* kFibBounceStrategy = "Fibonacci cluster bounce in EMA 200 trend (4 legs, stop 1.5xATR, 2.5R)";
inline constexpr const char* kFibBreakoutStrategy = "Fibonacci cluster breakout in EMA 200 trend (4 legs, stop 1.5xATR, 2.5R)";
inline constexpr const char* kMtfBounceStrategy = "MTF support bounce in EMA 200 trend (weight 3, stop 1.5xATR, 2.5R)";
inline constexpr const char* kMtfBreakoutStrategy = "MTF resistance breakout in EMA 200 trend (weight 3, swing stop, 2.5R)";
// Chart pattern breakouts, one family each: the settings chosen on 2020-2023 on 4h bars
// (see docs/patterns-study.md).
inline constexpr const char* kWedgeStrategy =
    "Wedge breakout in EMA 200 trend (swing 5, volume 1.5x, swing stop, 2.5R)";
inline constexpr const char* kTriangleStrategy =
    "Triangle breakout in EMA 200 trend (swing 8, volume 1.5x, stop 1.5xATR, 2.5R)";
inline constexpr const char* kDoubleStrategy =
    "Double top / bottom breakout in EMA 200 trend (swing 8, volume 1.5x, stop 1.5xATR, 2.5R)";
inline constexpr const char* kHeadShouldersStrategy =
    "Head and shoulders breakout in EMA 200 trend (swing 5, volume 1.5x, swing stop, 2.5R)";
inline constexpr const char* kFlagStrategy = "Flag breakout in EMA 200 trend (swing 8, volume 1.5x, swing stop, 1.5R)";
// The Turtle rules and the Turtle Soup, and trades on Elliott wave counts: the settings
// chosen on 2020-2023 over 1h, 4h and daily bars (see docs/turtle-elliott-study.md).
inline constexpr const char* kTurtleS1Strategy = "Turtle System 1 (20-bar breakout, out at the 10-bar channel, stop 2N)";
inline constexpr const char* kTurtleS1FilteredStrategy =
    "Turtle System 1 filtered (skip after a winner, 55-bar failsafe, stop 2N)";
inline constexpr const char* kTurtleS2Strategy = "Turtle System 2 (55-bar breakout, out at the 20-bar channel, stop 2N)";
inline constexpr const char* kTurtleUnitsStrategy =
    "Turtle System 1 filtered, 4 units in EMA 200 trend (add every N/2, stop 2N; backtest only)";
inline constexpr const char* kTurtleSoupStrategy = "Turtle Soup in EMA 200 trend (stop 1xATR, 3R, out after 20 bars)";
inline constexpr const char* kTurtleSoupPlusOneStrategy =
    "Turtle Soup Plus One in EMA 200 trend (stop under the 2-bar low, 2R, out after 20 bars)";
inline constexpr const char* kElliottWave3Strategy = "Elliott wave 3 in EMA 200 trend (swing 8, wave stop, 1.5R)";
inline constexpr const char* kElliottWave5Strategy = "Elliott wave 5 in EMA 200 trend (swing 8, stop 1.5xATR, 1.5R)";
inline constexpr const char* kElliottFiveWavesStrategy =
    "Elliott five waves done, fade in EMA 200 trend (swing 3, wave stop, 1.5R)";
inline constexpr const char* kElliottAbcStrategy = "Elliott ABC done in EMA 200 trend (swing 8, wave stop, wave target)";
inline constexpr const char* kElliottAnyStrategy = "Elliott waves, any setup (swing 8, wave stop, 2.5R)";

// Rules of the twelve-methods study (docs/methods-study.md).
inline constexpr const char* kTkCrossStrategy = "Ichimoku TK cross 9/26/52 with the cloud (out on the reverse cross)";
inline constexpr const char* kAcceptanceStrategy = "Market profile acceptance in EMA 200 trend (stop at the POC, 2R)";
// The one rule the Auto Trader trades on every big coin by default (ScanRules::EveryCoin).
inline constexpr const char* kHiLoStrategy = "Gann HiLo 20 turn with the Ichimoku cloud (stop 2.5xATR, out on the turn back)";
inline constexpr const char* kBrickBreakoutStrategy = "Renko 20-brick breakout in EMA 200 trend (brick 1xATR, 3R)";
inline constexpr const char* kHagopianStrategy = "Pitchfork Hagopian line in EMA 200 trend (Schiff, swing 12)";
inline constexpr const char* kTripleTopStrategy = "Point and figure triple top in EMA 200 trend (box 0.5xATR, out on a double bottom)";
inline constexpr const char* kEffortStrategy = "VSA effort with result (volume 1.5x, out when the pressure turns)";
inline constexpr const char* kChochStrategy = "Smart-money change of character in EMA 200 trend (swing 10, out on a break back)";

// The trend rules: entries that buy strength and sell weakness with no other filter (the
// EMA crosses, the Supertrend flips, the Donchian breakouts and the one-unit Turtle
// systems, 55 strategies). In a walk-forward test of the whole library on 2020-2026
// they were the only group that kept making money, on 4h and daily bars (see
// docs/tuning-study.md); the Auto Trader's scan searched only these by default in 0.20.0.
bool isTrendRule(const std::string& name);
std::vector<Spec> trendStrategies();

// A library strategy by its name (nullopt if there is none).
std::optional<Spec> libraryStrategy(const std::string& name);

// The signal chart a strategy reads: "compass", "tide", "proof", "odds", "forecast" (its
// indicator id) or "" when it reads none of them.
std::string chartSignalOf(const Spec& s);

}  // namespace cw::bt
