// Elliott waves counted by rule on confirmed swing highs and lows, and four ways
// to trade them.
//
// Swings come from levels::ZigZag (a swing is known `swing` bars after it, at the
// close that confirms it), so every count only uses what was known at its bar.
// An impulse up is five swings from a low: 0 (low), 1 (high), 2, 3, 4, 5. It
// keeps Elliott's three rules:
//   - wave 2 never retraces all of wave 1 (2 stays above 0);
//   - wave 3 is never the shortest of waves 1, 3 and 5;
//   - wave 4 never enters wave 1's territory (4 stays above 1).
// Wave 1 must be at least `minWave` x ATR(14) tall, wave 2 must retrace 38.2% to
// 78.6% of it, wave 3 must make a new high and wave 4 must retrace at most 61.8%
// of wave 3. An impulse down is the mirror. The four trades (long after an
// impulse up; the mirrors short):
//
//   Wave 3      after 0-1-2, buy the first close above 1. Stop: 2. Target: 2 plus
//               1.618 x wave 1.
//   Wave 5      after 0-1-2-3-4 with wave 3 longer than wave 1, buy at the close
//               that confirms 4. Stop: 4. Target: 4 plus wave 1.
//   Five waves  after a whole impulse up (0-5), sell the first close below 4:
//               the correction has begun. Stop: 5. Target: 61.8% of the impulse
//               back from 5.
//   ABC         after an impulse up and a correction A (low), B (high below 5),
//               C (low above 0, 0.618 to 1.618 x the length of A), buy the first
//               close above B: the trend resumes. Stop: C. Target: 5.
//
// A setup waiting for its close ends unused when a close goes past its stop or
// when it has waited as long as it took to form, and when one of its swings is
// replaced by a more extreme one.
#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

#include "core/types.hpp"

namespace cw::elliott {

using Series = std::vector<double>;

enum class Setup : int { Wave3 = 0, Wave5, FiveWaves, Abc };
constexpr int kSetups = 4;
const char* name(Setup s);

struct Params {
    int swing = 5;         // bars each side of a swing high or low
    double minWave = 2.0;  // wave 1 at least this many ATR(14)
};

// One count as drawn: its swings, their labels ("" for the start, "1".."5", "A".."C").
struct Count {
    int dir = 0;  // +1 impulse up, -1 down
    std::vector<size_t> bars;
    std::vector<double> prices;
    std::vector<std::string> labels;
    std::string text;      // what it is now: "Wave 3 (long)", "5 waves up", ...
    size_t signalBar = 0;  // the bar of its last trade signal (0: none)
};

struct Out {
    std::array<Series, kSetups> signal;  // +1 / -1 on the close that triggers each setup
    Series any;                          // +1 / -1 when any setup triggers (0 if they disagree)
    std::array<Series, kSetups> stop;    // each setup's stop level on its signal bar (NaN otherwise)
    std::array<Series, kSetups> target;  // and its target
    Series anyStop, anyTarget;           // the stop and target of the first setup behind `any`
    std::vector<Count> counts;           // counts that traded or completed five waves, oldest first
};

Out detect(const std::vector<Candle>& c, const Params& p);

}  // namespace cw::elliott
