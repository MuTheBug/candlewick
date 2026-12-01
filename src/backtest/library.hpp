// Built-in strategy families with small parameter grids. The Strategy Lab
// backtests all of them first, then shows the best ones to the AI as a
// baseline to beat.
#pragma once

#include <vector>

#include "backtest/spec.hpp"

namespace cw::bt {

std::vector<Spec> libraryStrategies();

}  // namespace cw::bt
