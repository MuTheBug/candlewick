// The Odds watch: the Odds chart on many USDT perpetuals at once.
//
// At every bar close the Auto Trader reads each watched market's Odds chart
// (read() below). When one makes a call at that close, the call becomes a
// trade: in at market, the call's own target as the take-profit and its own
// stop as the stop-loss, closed at market if neither is touched within 7
// days, like the chart's calls. At most `maxTrades` are open at once; when
// more calls come at the same close than there is room for, the most likely
// ones go first. A market's call that came while no trade was free is not
// traded later: a call is made at a close, and entering it later would be a
// different trade.
//
// The same reading, without trading, is the Odds scan (Scanner below): a
// table of the markets, each with its call now, its chances and its record.
#pragma once

#include <atomic>
#include <mutex>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "core/types.hpp"
#include "indicators/gainers.hpp"
#include "indicators/odds.hpp"

namespace cw::oddswatch {

// Timeframes it watches: 15m to 4h (it was measured on 15m and 1h; on 4h it barely paid).
inline constexpr int kMinTf = 3, kMaxTf = 7;
bool timeframeAllowed(int tfIndex);

// Bars it reads per market: up to a year, like the Odds chart (3,000 to 12,000).
int historyBars(int tfIndex);

// A market's latest call: its open call, or else the last one it made.
struct CallInfo {
    int side = 0;          // +1 LONG, -1 SHORT, 0 none yet
    double chance = 0;     // 0-1
    double entry = 0, target = 0, stop = 0;
    double madeAt = 0;     // open time of the bar whose close made it
    double endedAt = 0;    // open time of the bar it was answered in (0 while open)
    int result = 0;        // +1 came true, -1 broken, 0 ran out of time or still open
    bool open = false;
    double pnlPct = 0;     // after costs; so far while open
};

// What a market's Odds chart says at the close of the last bar read.
struct Reading {
    std::string symbol;
    int tfIndex = 5;
    int bars = 0;
    double barTime = 0;        // open time of the last closed bar read
    double price = 0;          // its close
    double movePct = 0;        // a typical day's move, % of the price
    double chanceLong = -1, chanceShort = -1;  // at that close, 0-1 (-1 while warming up)
    std::string verdict;       // "SHORT 88%", "LONG 86%" or "NEUTRAL"
    std::string reason;
    CallInfo call;
    bool newCall = false;      // `call` was made at the close of the last bar read
    odds::Record record;       // the chart's calls on these bars
    double chanceAllLong = -1, chanceAllShort = -1;  // the same target and stop at every bar
    bool longOn = false, shortOn = true;
    double restUntil = 0;      // resting after a call that lost: no new call before this bar's close (0: not)
    std::string error;
    // A Gainers radar reading (readGainers): chanceLong is the chance of +10% within 24 h,
    // chanceShort of -10%, `reason` the pattern in words, `newCall` a setup at this close
    // (chanceLong at the trader's line) with `call` its buy and first stop.
    bool gainers = false;
    std::vector<std::string> parts;  // the parts of the pattern that raise the chance, most first
    double turnover24h = 0;
};

// Reads the Odds chart on closed bars (newest last) of timeframe `tfIndex`, with its calls
// ending as `os` says (stop and rest after a loss).
Reading read(const std::string& symbol, int tfIndex, const std::vector<Candle>& closed, const odds::Settings& os = {});

// The Gainers radar on closed 1h bars (newest last): a setup when the chance of +10% within
// 24 hours is at least `minChance`, bought at the close with a stop `stopMoves` day moves below.
Reading readGainers(const std::string& symbol, const std::vector<Candle>& closed, double minChance, double stopMoves);

// The Odds chart's settings for a stop (day moves) and a rest after a loss (hours).
odds::Settings exits(double stopMoves, double pauseHours);

nlohmann::json toJson(const Reading& r);

// Symbols in a comma or space separated list, upper case, without repeats.
std::vector<std::string> parseList(const std::string& list);

// The symbols to watch: the ones in `list` that are USDT perpetuals trading now (the
// others are named in `note`), or else the `count` most traded USDT perpetuals (24h
// turnover, crypto only, at least 5M USDT a day).
std::vector<std::string> pickSymbols(const std::vector<Ticker>& tickers, const std::vector<Instrument>& instruments,
                                     int count, const std::string& list, std::string* note = nullptr);

// A one-off reading of many markets without trading, on its own threads.
class Scanner {
public:
    struct Result {
        int tfIndex = 5;
        std::vector<Reading> rows;   // calls first (most likely first), then the rest by symbol
        std::string note, error;
        double finishedAt = 0;
    };
    ~Scanner();
    bool busy() const { return busy_.load(); }
    void start(std::string marketRest, int count, std::string list, int tfIndex, odds::Settings os = {});
    // The Gainers radar on 1h bars instead of the Odds chart.
    void startGainers(std::string marketRest, int count, std::string list, double minChance, double stopMoves);
    void cancel() { cancel_ = true; }
    float progress() const { return progress_.load(); }
    std::string status() const;
    std::optional<Result> result() const;

private:
    void run(std::string marketRest, int count, std::string list, int tfIndex, odds::Settings os, bool gainers, double minChance,
             double stopMoves);
    std::thread th_;
    std::atomic<bool> busy_{false}, cancel_{false};
    std::atomic<float> progress_{0};
    mutable std::mutex mu_;
    std::string status_;
    std::optional<Result> result_;
};

// Orders rows the way the scan shows them: open calls first (the most likely
// first), then the rest by symbol. Gainers readings: the most likely gainers first,
// markets without a reading last.
void sortRows(std::vector<Reading>& rows);

}  // namespace cw::oddswatch
