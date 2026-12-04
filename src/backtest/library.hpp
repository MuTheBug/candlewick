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
// calls, the Tide chart's strong turns and the Proof chart's strong signals.
inline constexpr const char* kCompassStrategy = "Compass calls (LONG, SHORT or out)";
inline constexpr const char* kTideStrategy = "Tide strong turns (evidence 2, out after 10 bars)";
inline constexpr const char* kProofStrategy = "Proof chart strong signals (evidence 2)";

// A library strategy by its name (nullopt if there is none).
std::optional<Spec> libraryStrategy(const std::string& name);

// The signal chart a strategy reads: "compass", "tide", "proof" (its
// indicator id) or "" when it reads none of them.
std::string chartSignalOf(const Spec& s);

}  // namespace cw::bt
