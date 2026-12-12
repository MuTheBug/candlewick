// A trading strategy written as data, so it can be backtested and then run
// live by the same code. The AI proposes strategies in this JSON format and
// the built-in library is written in it too.
//
//   {"name": "...", "direction": "long" | "short" | "both",
//    "entry_long":  {"mode": "all" | "any", "conditions": [condition...]},
//    "entry_short": {...}, "exit_long": {...}, "exit_short": {...},
//    "stop":   {"type": "atr" | "percent" | "swing" | "move", "value": n, "period": n},
//    "target": {"type": "r" | "atr" | "percent" | "move" | "none", "value": n, "period": n},
//    "trail":  {"type": "none" | "atr" | "breakeven", "value": n, "period": n},
//    "max_bars": n, "risk_pct": n}
//
//   condition: {"left": operand, "op": ">" | "<" | ">=" | "<=" | "crosses_above" | "crosses_below",
//               "right": operand}
//   operand:   {"type": "price" | "indicator" | "value", "field": "close", "id": "ema",
//               (price fields: open high low close hl2 hlc3 volume, plus hour = UTC hour
//               of the bar 0-23 and weekday = 0 Monday .. 6 Sunday)
//               "params": [20], "line": 0, "shift": 0, "value": 0}
//
// Conditions are checked on CLOSED bars. "shift": 1 means the previous bar.
// Stops: atr = value x ATR(period) from entry; percent = value % from entry;
// swing = beyond the lowest low / highest high of the last `period` bars,
// plus a `value` % buffer; move = value x the typical day move (the standard
// deviation of the bar-to-bar log moves over the last 7 days, scaled to a day)
// from entry. Targets: r = value x the stop distance; move as for stops.
// Trailing: atr = after each closed bar, pull the stop to value x ATR(period)
// behind the close (never loosen it); breakeven = move the stop to the entry
// once price has gone `value` R in your favour.
#pragma once

#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <vector>

namespace cw::bt {

struct Operand {
    enum class Kind { Price, Indicator, Value };
    Kind kind = Kind::Value;
    std::string field = "close";  // price: open, high, low, close, hl2, hlc3, volume
    std::string id;               // indicator id from the registry
    std::vector<double> params;
    int line = 0;                 // which output line of the indicator
    int shift = 0;                // bars back
    double value = 0;
};

enum class Op { Gt, Lt, Ge, Le, CrossAbove, CrossBelow };

struct Condition {
    Operand left;
    Op op = Op::Gt;
    Operand right;
};

struct Group {
    bool any = false;  // false = all conditions must hold
    std::vector<Condition> conditions;
    bool empty() const { return conditions.empty(); }
};

struct StopRule {
    enum class Type { Atr, Percent, Swing, Move };
    Type type = Type::Atr;
    double value = 2.0;
    int period = 14;
};

struct TargetRule {
    enum class Type { None, R, Atr, Percent, Move };
    Type type = Type::R;
    double value = 2.0;
    int period = 14;
};

struct TrailRule {
    enum class Type { None, Atr, Breakeven };
    Type type = Type::None;
    double value = 0;
    int period = 14;
};

struct Spec {
    std::string name;
    std::string source = "library";  // "library" or the AI's name
    bool allowLong = true, allowShort = true;
    Group entryLong, entryShort, exitLong, exitShort;
    StopRule stop;
    TargetRule target;
    TrailRule trail;
    int maxBars = 0;       // 0 = no time exit
    double riskPct = 1.0;  // equity risked per trade at the stop
};

std::optional<Spec> parseSpec(const nlohmann::json& j, std::string* err);
nlohmann::json toJson(const Spec& s);

// Plain-language rules, e.g. "Buy when EMA 20 crosses above EMA 50 ...".
// `withRisk` adds the backtest's risk per trade.
std::string describe(const Spec& s, bool withRisk = true);

// JSON Schema for one strategy (and for a {"strategies": [...]} reply).
nlohmann::json specSchema(const std::vector<std::string>& indicatorIds);
std::string proposalSchema(const std::vector<std::string>& indicatorIds);

// Reference text for the AI: every indicator id, its parameters and the
// meaning of each output line.
std::string indicatorReference();

const char* opText(Op op);

}  // namespace cw::bt
