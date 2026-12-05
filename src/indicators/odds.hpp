// The Odds chart: calls that are very likely to come true, how often they did,
// and how often the same call would have come true by chance.
//
// A call is a promise made at a bar's close: "price touches the target before
// the stop". The target is close (0.3 of a typical day's move from the entry)
// and the stop far (1.5 day moves the other way), so most calls come true
// within hours. A call is answered when price touches one of them (both in one
// bar counts as the stop), or ends at the close after 7 days.
//
// The typical day move is the standard deviation of the bar-to-bar log moves
// over the last 7 days, scaled to a day. Each call's chance comes from seven
// readings of the market, all in noise units: the trend over 4 to 30 days,
// where price sits in its 7-day range, the move over the last bar, 4 bars and
// a day, the last bar's volume against its 7-day average, and the last day's
// noise against the 7-day noise. A side calls when its chance clears its bar.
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
//  * SHORT calls (chance 87% or more, the top tenth): kept 85-88% of the time
//    in each of 2024, 2025 and 2026. The same target and stop entered at every
//    bar came true 84% of the time: that much is chance, because the target is
//    five times closer than the stop. After fees they made about +0.1% to
//    +0.2% per call in each of those years, on 6 of the 8 coins. Half were
//    answered within 8 hours, 9 in 10 within 2 days.
//  * LONG calls of the same kind came true 79-82% of the time against 82% by
//    chance, and lost money after fees in each of those years: they start off.
//  * A record started from January 2024 on gave the same result whatever the
//    start. Started in late 2023, inside the fitting years, LONG calls looked
//    good there, switched on and then lost in 2024 (85% kept, +0.11% a call
//    instead of +0.17%).
//  * A kept call earns about a fifth of what a broken one costs: it takes being
//    right about 85% of the time just to break even.
// Nothing here promises that the next call comes true.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/types.hpp"

namespace cw::odds {

struct Settings {
    double targetMoves = 0.3;    // the target: this many typical day moves from the entry
    double stopMoves = 1.5;      // the stop: this many day moves the other way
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
    double chance = 0;           // the chance it was given of being kept, 0-1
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
    std::vector<float> move;          // typical day move at each bar, as a fraction of the price (NaN warming up)
    std::vector<float> chanceLong;    // per bar, the chance a LONG call made there is kept (NaN warming up)
    std::vector<float> chanceShort;   // the same for SHORT
    std::vector<Call> calls;          // every candidate call of both sides, by start bar
    Record record;                    // the chart's calls (shown) that are answered or ended
    Record longs, shorts;             // every candidate per side, on paper
    // The same target and stop entered at every bar here: how often the target came first.
    double chanceAllLong = -1, chanceAllShort = -1;  // 0-1, -1 if too few answered
    int racesLong = 0, racesShort = 0;
    bool longOn = false, shortOn = true;  // what the next call of each side would be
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

// The chance (0-1) that a call of `side` made with these readings is kept.
double chanceOf(int side, const Features& f);

// +1 / -1 at the bar a shown call was made, 0 elsewhere.
std::vector<double> callSeries(const Output& o);

// "SHORT 88%" for a side and a chance.
std::string callText(int side, double chance);

}  // namespace cw::odds
