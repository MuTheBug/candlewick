// The Odds chart: calls that are likely to come true, how often they did,
// and how often the same call would have come true by chance.
//
// A call is a promise made at a bar's close: "price touches the target before
// the stop". The target is 0.6 of a typical day's move from the entry on 1h
// bars and longer (0.3 before 0.13.0, and still on shorter bars), and the stop
// 0.75 day moves the other way (1.5 before 0.11.0), so most calls are answered
// within a day. A call is answered when price touches one of them (both in one
// bar counts as the stop), or ends at the close after 7 days. After a call that
// lost, the chart rests on that market: no new call for 48 hours (broken calls
// come in runs, when the market trends against them).
//
// The typical day move is the standard deviation of the bar-to-bar log moves
// over the last 7 days, scaled to a day. Each call's chance comes from seven
// readings of the market, all in noise units: the trend over 4 to 30 days,
// where price sits in its 7-day range, the move over the last bar, 4 bars and
// a day, the last bar's volume against its 7-day average, and the last day's
// noise against the 7-day noise. A side calls when its chance clears its bar.
// The model was fitted for the near target and the 1.5 stop; with a nearer stop
// or a farther target fewer calls come true, so the chance shown is
// recalibrated to the target and stop in use (fitted on 2020-2023, checked on
// 2024-2026: near target, 0.75 stop, SHORT calls given 73% came true 73% of the
// time on 1h and 15m alike; far target, SHORT calls given 58-60% came true
// 57-64% of the time on 1h).
//
// Strict: every candidate call of each side is traded on paper (in at the
// close, the target as a resting order, the stop as a market order with
// slippage, fees and funding charged). Once a side has 30 answered paper calls,
// it is on while their evidence (mean / standard error) is +1 or more and off
// at -1 or less; in between, and before that, it keeps its default: SHORT on,
// LONG off. One call is shown at a time.
//
// Why those settings and defaults, measured before it was built on 8 crypto
// perpetuals (BTC, ETH, SOL, BNB, XRP, DOGE, ADA, LINK; Binance futures 1h
// bars 2020-2026). The chances were fitted on 2020-2023 and judged on
// 2024-2026, which played no part in fitting them:
//  * SHORT calls with the 1.5 stop (chance 87% or more, the top tenth) were
//    kept 85-88% of the time in each of 2024, 2025 and 2026. The same target
//    and stop entered at every bar came true 84% of the time: that much is
//    chance, because the target is five times closer than the stop. A kept call
//    earned about a fifth of what a broken one cost, so one broken call wiped
//    out about 5.5 kept ones. At a fixed risk per trade (sized on the stop) the
//    chart's calls lost money in 2024-2026: -0.012 of the risk a call (6 of the
//    8 coins lost), with drawdowns of 80 times the risk across the 8 coins.
//  * The 0.75 stop with the 48-hour rest after a losing call: 75% kept, and one
//    broken call costs about 2.9 kept ones. It made +0.018 of the risk a call in
//    2020-2023 and +0.017 in 2024-2026 (positive in 2024, 2025 and 2026, on 5
//    of the 8 coins), with half the drawdown (38 times the risk). On 15m bars
//    (5 coins) +0.029 in 2024-2026 against +0.019 with the 1.5 stop. Nearby
//    settings (stop 0.75-0.9, rest 24-72 hours) did about as well. On Bybit the
//    take-profit fills as a market order: that halves it (+0.008 a call in each
//    period), still against -0.012 with the 1.5 stop.
//  * The far target (0.13.0), 0.6 day moves on 1h bars, with the same stop and
//    rest: 61% kept, and one broken call costs about 1.4 kept ones. Replayed as
//    the app runs (each month's calls from the year of bars before it) on the
//    8 coins: +0.039 of the risk a call in 2020-2023 and +0.063 in 2024-2026
//    (2,558 and 1,921 calls) against +0.014 and +0.016 with the near target,
//    ahead on 5 of the 8 coins, worst run 45 times the risk (47 near); 2025
//    about flat (-0.006), 2024 +0.049, 2026 +0.145. With a market-order
//    take-profit +0.055 in 2024-2026: fees eat less of a farther target. On
//    678 Binance USDT perpetuals (those that died included), as the Odds
//    trader runs (the 10 most traded at each hour, 3 open at once): +0.075 of
//    the risk a call in 2020-2023 and +0.057 in 2024-2026, about 26 times the
//    risk a year, against +0.008 and +0.021 (14 a year) near, ahead in every
//    year from 2020 to 2026, worst run 24 times the risk (33 near). It won at
//    every chance bar from 85% to 88% and on 2h and 4h bars too; targets of
//    0.9 and 1.2 made more in 2024-2026 but less in 2020-2023, where it was
//    chosen; 0.45 less in both. On 15m bars it did
//    worse (+0.004 a call in 2024-2026 against +0.019), so they keep the near
//    target; on 30m the two were even in 2020-2023.
//  * Cutting calls earlier instead (at a close against the entry, when the
//    chance falls, after 12-48 hours, or moving the stop to the entry) made each
//    loss smaller but turned too many calls that would have come true into
//    losses: none of them paid in 2024-2026.
//  * LONG calls came true less often than by chance and lost money after fees
//    in each of those years: they start off.
// Nothing here promises that the next call comes true.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/types.hpp"

namespace cw::odds {

// The stops the chance is calibrated for (day moves): tight, medium and wide (the original).
inline constexpr double kStopTight = 0.75, kStopMedium = 1.0, kStopWide = 1.5;
// The targets it is calibrated for (day moves): near (the original) and far (1h bars and longer since 0.13.0).
inline constexpr double kTargetNear = 0.3, kTargetFar = 0.6;

// The target for a timeframe: far on 1h bars and longer, near on shorter ones (on 15m the far one did worse).
double targetFor(double barSeconds);

struct Settings {
    double targetMoves = 0;      // the target: this many typical day moves from the entry (0: targetFor the timeframe)
    double stopMoves = kStopTight;  // the stop: this many day moves the other way (0.75 to 1.5)
    double pauseHours = 48;      // after a call that lost, no new call on this market for this long (0: none)
    double callLong = 0.851;     // a LONG call needs at least this chance of being kept
    double callShort = 0.872;    // a SHORT call this much (both: the top tenth of 2020-2023)
    double takerPct = 0.055;     // per side, % of the price: the entry and the stop are market orders
    double makerPct = 0.02;      // the target rests as a limit order
    double slipPct = 0.05;       // a stop fills this much worse
    double fundingPct8h = 0.01;  // perpetuals: longs pay, shorts receive, per 8 hours (0 for spot)
    double maxDays = 7;          // a call still unanswered after this long ends at the close
    int minCalls = 30;           // answered paper calls of a side before its own record can switch it (small wins and
                                 // rare big losses: a short streak of wins proves nothing)
    double proveT = 1.0;         // its evidence switches it on at +proveT, off at -proveT
    bool longPrior = false;      // until then: LONG off,
    bool shortPrior = true;      // SHORT on
};

// The seven readings a call's chance comes from, at one bar.
struct Features {
    double trend = 0, pos7d = 0, z4 = 0, zDay = 0, volRel = 0, noiseRatio = 0, z1 = 0;
};

struct Call {
    int side = 0;                // +1 LONG, -1 SHORT
    size_t start = 0;            // made at the close of this bar
    size_t end = 0;              // answered (or ended) in this bar; the last bar while still open
    double entry = 0, target = 0, stop = 0;
    double chance = 0;           // the chance it was given of being kept with this stop, 0-1
    double model = 0;            // the model's chance for the 1.5 stop (what the call bar is set on)
    int result = 0;              // +1 kept (target first), -1 broken (stop first), 0 ended unanswered or open
    bool open = false;
    bool shown = false;          // its side was on and no other call was open: one of the chart's calls
    double exit = 0;             // the price it was answered at (the last close while open)
    double pnlPct = 0;           // after fees and funding; so far while open
};

struct Record {
    int calls = 0;               // answered or ended
    int kept = 0, broken = 0, ended = 0;
    double avgPct = 0, sumPct = 0;
    double t = 0;                // evidence: mean / standard error of the results
    double avgChance = 0;        // the chance those calls were given, on average (0-1)
};

struct Output {
    size_t warmBars = 0;              // bars before the first chance
    double targetMoves = 0;           // the target in use (day moves)
    std::vector<float> move;          // typical day move at each bar, as a fraction of the price (NaN warming up)
    std::vector<float> chanceLong;    // per bar, the chance a LONG call made there is kept with this stop (NaN warming up)
    std::vector<float> chanceShort;   // the same for SHORT
    std::vector<Call> calls;          // every candidate call of both sides, by start bar
    Record record;                    // the chart's calls (shown) that are answered or ended
    Record longs, shorts;             // every candidate per side, on paper
    // The same target and stop entered at every bar here: how often the target came first.
    double chanceAllLong = -1, chanceAllShort = -1;  // 0-1, -1 if too few answered
    int racesLong = 0, racesShort = 0;
    bool longOn = false, shortOn = true;  // what the next call of each side would be
    double callLong = 0, callShort = 0;  // the chance a call needs, with this stop (0-1)
    double restUntil = 0;             // resting after a call that lost: open time of the first bar that may call again (0: not)
    int now = 0;                      // the side of the shown call open now (0: none)
    int nowCall = -1;                 // its index in calls
    std::string verdict;              // "SHORT 88%", "LONG 86%" or "NEUTRAL"
    std::string reason;               // why NEUTRAL, or what the open call waits for
};

// `barSeconds` is the timeframe (0: guessed from the bar times). When
// `lastForming`, the last bar is still open: no call starts on it, though one
// can be answered on it (a touch is a touch).
Output compute(const std::vector<Candle>& c, double barSeconds = 0, const Settings& s = {}, bool lastForming = false);

// The typical day move at each bar as a fraction of the price (NaN warming up).
std::vector<double> dayMoves(const std::vector<Candle>& c, double barSeconds = 0);

// The readings at bar i (false while warming up).
bool features(const std::vector<Candle>& c, size_t i, double barSeconds, Features* out);

// The chance (0-1) that a call of `side` made with these readings is kept (the model, for the 1.5 stop).
double chanceOf(int side, const Features& f);

// The model's chance recalibrated to a stop of `stopMoves` and a target of `targetMoves` day moves (identity at
// the near target with the wide stop, which the model was fitted for).
double keptChance(int side, double model, double stopMoves, double targetMoves);

// "tight", "medium" or "wide" for a stop, and a sentence on what a broken call costs.
std::string stopName(double stopMoves);

// +1 / -1 at the bar a shown call was made, 0 elsewhere.
std::vector<double> callSeries(const Output& o);

// "SHORT 88%" for a side and a chance.
std::string callText(int side, double chance);

}  // namespace cw::odds
