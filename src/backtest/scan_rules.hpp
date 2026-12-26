// What the Auto Trader trades when it finds the pairs itself.
#pragma once

#include <string>

namespace cw::bt {

// EveryCoin: one rule, the Gann HiLo turn taken only with the Ichimoku cloud (kHiLoStrategy), on the
//   4h candles of every one of the most traded coins, with the same risk on each. Nothing is picked.
// Trend: the scan picks the pairs, each with the best of the 55 trend rules (see isTrendRule) on its
//   4h and daily candles.
// All: the scan picks the pairs out of every strategy, bar type and chart call, on 30m to 12h.
enum class ScanRules { EveryCoin, Trend, All };

inline const char* scanRulesId(ScanRules r) { return r == ScanRules::EveryCoin ? "every" : r == ScanRules::Trend ? "trend" : "all"; }

inline const char* scanRulesName(ScanRules r) {
    return r == ScanRules::EveryCoin ? "one rule on every big coin" : r == ScanRules::Trend ? "trend rules" : "every strategy";
}

// From its id ("every", "trend" or "all"); anything else gives `other`.
inline ScanRules scanRulesFrom(const std::string& id, ScanRules other) {
    for (ScanRules r : {ScanRules::EveryCoin, ScanRules::Trend, ScanRules::All})
        if (id == scanRulesId(r)) return r;
    return other;
}

// What each made on past prices, for the screens (docs/methods-study.md has the tests).
inline const char* scanRulesNote(ScanRules r) {
    switch (r) {
        case ScanRules::EveryCoin:
            return "In when the price closes through its 20-bar high or low average (the Gann HiLo) on the far side of the Ichimoku "
                   "cloud, out when it turns back, stop 2.5 ATR away. Replayed on past prices with this app's risk rules at 1% a trade "
                   "it made about 38% a year in 2020-23 and 26% a year in 2024-26, with a worst fall of 18%. About 1 trade in 3 wins.";
        case ScanRules::Trend:
            return "The scan keeps each pair's best trend rule, if it passes every check. Replayed month by month, the 3 pairs it "
                   "picked lost a little in 2024-26 (-0.05R a trade): the best of the past did not stay the best.";
        default:
            return "The scan keeps each pair's best strategy out of everything, if it passes every check. In tests this did not pay "
                   "in the months after: the more is searched, the more of what looks best is luck.";
    }
}

// How EveryCoin reads a coin: its 4h bars (the last 250 days) and how many of them it must have: two
// weeks, enough for the rule's indicators (the cloud needs 78). Newer coins were part of the tests.
constexpr int kEveryCoinTf = 7;  // 4h, in kTimeframes
constexpr int kEveryCoinBars = 1500;
constexpr int kEveryCoinMinBars = 84;

}  // namespace cw::bt
