#include "backtest/spec.hpp"

#include <cmath>
#include <map>
#include <mutex>

#include "core/util.hpp"
#include "indicators/indicators.hpp"

namespace cw::bt {

using json = nlohmann::json;

namespace {

const std::vector<std::string> kPriceFields = {"open", "high", "low", "close", "hl2", "hlc3", "volume", "hour", "weekday"};

// Output line names of each registered indicator, found by running it once.
const std::vector<std::string>& lineNames(const std::string& id) {
    static std::mutex mu;
    static std::map<std::string, std::vector<std::string>> cache;
    std::lock_guard lock(mu);
    auto it = cache.find(id);
    if (it != cache.end()) return it->second;
    std::vector<std::string> names;
    if (const auto* def = ind::find(id)) {
        std::vector<Candle> c;
        for (int i = 0; i < 80; ++i) {
            double p = 100 + std::sin(i * 0.3) * 5;
            c.push_back({i * 60.0, p, p + 1, p - 1, p + 0.5, 10, 0});
        }
        auto inst = ind::makeInstance(*def, 0, 0);
        for (const auto& l : def->compute(c, inst.params, 0).lines) names.push_back(l.name);
    }
    return cache[id] = names;
}

Operand parseOperand(const json& j, std::string* err) {
    Operand o;
    std::string type = j.value("type", std::string("value"));
    if (type == "price") {
        o.kind = Operand::Kind::Price;
        o.field = j.value("field", std::string("close"));
        if (std::find(kPriceFields.begin(), kPriceFields.end(), o.field) == kPriceFields.end()) {
            if (err) *err = "unknown price field '" + o.field + "'";
            o.field = "close";
        }
    } else if (type == "indicator") {
        o.kind = Operand::Kind::Indicator;
        o.id = j.value("id", std::string());
        const ind::IndicatorDef* def = ind::find(o.id);
        if (!def) {
            if (err) *err = "unknown indicator '" + o.id + "'";
        } else {
            auto inst = ind::makeInstance(*def, 0, 0);
            o.params = inst.params;
            auto p = j.value("params", std::vector<double>());
            for (size_t i = 0; i < p.size() && i < o.params.size(); ++i)
                o.params[i] = std::clamp(p[i], def->params[i].min, def->params[i].max);
        }
        o.line = std::max(0, j.value("line", 0));
        if (def && o.line >= static_cast<int>(lineNames(o.id).size())) {
            if (err) *err = o.id + " has no line " + std::to_string(o.line);
            o.line = 0;
        }
    } else {
        o.kind = Operand::Kind::Value;
        o.value = j.value("value", 0.0);
    }
    o.shift = std::clamp(j.value("shift", 0), 0, 500);
    return o;
}

json operandJson(const Operand& o) {
    json j = {{"type", o.kind == Operand::Kind::Price ? "price" : o.kind == Operand::Kind::Indicator ? "indicator" : "value"},
              {"field", o.kind == Operand::Kind::Price ? o.field : "close"},
              {"id", o.kind == Operand::Kind::Indicator ? o.id : ""},
              {"params", o.kind == Operand::Kind::Indicator ? o.params : std::vector<double>{}},
              {"line", o.line},
              {"shift", o.shift},
              {"value", o.value}};
    return j;
}

bool parseOp(const std::string& s, Op* op) {
    static const std::pair<const char*, Op> ops[] = {{">", Op::Gt}, {"<", Op::Lt}, {">=", Op::Ge}, {"<=", Op::Le},
                                                     {"crosses_above", Op::CrossAbove}, {"crosses_below", Op::CrossBelow}};
    for (const auto& [name, o] : ops)
        if (s == name) {
            *op = o;
            return true;
        }
    return false;
}

Group parseGroup(const json& j, std::string* err) {
    Group g;
    if (!j.is_object()) return g;
    g.any = j.value("mode", std::string("all")) == "any";
    for (const auto& c : j.value("conditions", json::array())) {
        if (!c.is_object()) continue;
        Condition cond;
        std::string e;
        cond.left = parseOperand(c.value("left", json::object()), &e);
        cond.right = parseOperand(c.value("right", json::object()), &e);
        if (!parseOp(c.value("op", std::string()), &cond.op)) e = "unknown operator '" + c.value("op", std::string()) + "'";
        if (!e.empty()) {
            if (err && err->empty()) *err = e;
            continue;  // drop unusable conditions instead of failing the whole strategy
        }
        g.conditions.push_back(cond);
    }
    return g;
}

json groupJson(const Group& g) {
    json conds = json::array();
    for (const auto& c : g.conditions)
        conds.push_back({{"left", operandJson(c.left)}, {"op", opText(c.op)}, {"right", operandJson(c.right)}});
    return {{"mode", g.any ? "any" : "all"}, {"conditions", conds}};
}

std::string num(double v) {
    if (std::fabs(v - std::round(v)) < 1e-9) return std::to_string(static_cast<long>(std::llround(v)));
    return fmt(v, std::fabs(v) < 1 ? 3 : 2);
}

// Like num, without trailing zeros: 1.5, 0.3.
std::string numShort(double v) {
    std::string s = num(v);
    if (s.find('.') == std::string::npos) return s;
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s;
}

std::string operandText(const Operand& o) {
    std::string base;
    switch (o.kind) {
        case Operand::Kind::Value: return num(o.value);
        case Operand::Kind::Price:
            base = o.field == "hour" ? "UTC hour of the bar" : o.field == "weekday" ? "weekday (0 Mon .. 6 Sun)" : o.field;
            break;
        case Operand::Kind::Indicator: {
            ind::Instance inst;
            inst.id = o.id;
            inst.params = o.params;
            base = ind::label(inst);
            const auto& names = lineNames(o.id);
            if (names.size() > 1 && o.line < static_cast<int>(names.size())) base += " " + names[static_cast<size_t>(o.line)];
            break;
        }
    }
    if (o.shift == 1) return "previous " + base;
    if (o.shift > 1) return base + " " + std::to_string(o.shift) + " bars ago";
    return base;
}

// The operator in plain words, for describe().
static const char* opWords(Op op) {
    switch (op) {
        case Op::CrossAbove: return "crosses above";
        case Op::CrossBelow: return "crosses below";
        default: return opText(op);
    }
}

std::string groupText(const Group& g) {
    std::string s;
    for (size_t i = 0; i < g.conditions.size(); ++i) {
        const auto& c = g.conditions[i];
        if (i) s += g.any ? ", or " : ", and ";
        s += operandText(c.left) + " " + opWords(c.op) + " " + operandText(c.right);
    }
    return s;
}

}  // namespace

const char* opText(Op op) {
    switch (op) {
        case Op::Gt: return ">";
        case Op::Lt: return "<";
        case Op::Ge: return ">=";
        case Op::Le: return "<=";
        case Op::CrossAbove: return "crosses_above";
        case Op::CrossBelow: return "crosses_below";
    }
    return "?";
}

std::optional<Spec> parseSpec(const json& j, std::string* err) {
    if (!j.is_object()) {
        if (err) *err = "strategy is not an object";
        return std::nullopt;
    }
    Spec s;
    std::string e;
    s.name = j.value("name", std::string("Unnamed"));
    std::string dir = j.value("direction", std::string("both"));
    s.allowLong = dir != "short";
    s.allowShort = dir != "long";
    s.entryLong = parseGroup(j.value("entry_long", json::object()), &e);
    s.entryShort = parseGroup(j.value("entry_short", json::object()), &e);
    s.exitLong = parseGroup(j.value("exit_long", json::object()), &e);
    s.exitShort = parseGroup(j.value("exit_short", json::object()), &e);
    if (j.contains("stop") && j["stop"].is_object()) {
        const auto& st = j["stop"];
        std::string t = st.value("type", std::string("atr"));
        s.stop.type = t == "percent" ? StopRule::Type::Percent
                      : t == "swing" ? StopRule::Type::Swing
                      : t == "move"  ? StopRule::Type::Move
                      : t == "line"  ? StopRule::Type::Line
                                     : StopRule::Type::Atr;
        s.stop.value = std::max(0.0, st.value("value", 2.0));
        s.stop.period = std::clamp(st.value("period", 14), 1, 500);
        if (s.stop.type == StopRule::Type::Line) {
            s.stop.level = parseOperand(st.value("level", json::object()), &e);
            if (s.stop.level.kind != Operand::Kind::Indicator) {
                e = "a line stop needs an indicator level";
                s.stop = StopRule{};
            }
        }
    }
    if (j.contains("target") && j["target"].is_object()) {
        const auto& tg = j["target"];
        std::string t = tg.value("type", std::string("r"));
        s.target.type = t == "none"      ? TargetRule::Type::None
                        : t == "atr"     ? TargetRule::Type::Atr
                        : t == "percent" ? TargetRule::Type::Percent
                        : t == "move"    ? TargetRule::Type::Move
                        : t == "line"    ? TargetRule::Type::Line
                                         : TargetRule::Type::R;
        s.target.value = std::max(0.0, tg.value("value", 2.0));
        s.target.period = std::clamp(tg.value("period", 14), 1, 500);
        if (s.target.type == TargetRule::Type::Line) {
            s.target.level = parseOperand(tg.value("level", json::object()), &e);
            if (s.target.level.kind != Operand::Kind::Indicator) {
                e = "a line target needs an indicator level";
                s.target = TargetRule{};
            }
        }
    }
    if (j.contains("pyramid") && j["pyramid"].is_object()) {
        const auto& py = j["pyramid"];
        s.pyramid.units = std::clamp(py.value("units", 1), 1, 10);
        s.pyramid.step = std::clamp(py.value("step", 0.5), 0.05, 10.0);
        s.pyramid.period = std::clamp(py.value("period", 20), 1, 500);
    }
    if (j.contains("trail") && j["trail"].is_object()) {
        const auto& tr = j["trail"];
        std::string t = tr.value("type", std::string("none"));
        s.trail.type = t == "atr" ? TrailRule::Type::Atr : t == "breakeven" ? TrailRule::Type::Breakeven : TrailRule::Type::None;
        s.trail.value = std::max(0.0, tr.value("value", 0.0));
        s.trail.period = std::clamp(tr.value("period", 14), 1, 500);
        if (s.trail.value <= 0) s.trail.type = TrailRule::Type::None;
    }
    s.maxBars = std::clamp(j.value("max_bars", 0), 0, 100000);
    s.riskPct = std::clamp(j.value("risk_pct", 1.0), 0.05, 5.0);
    if (s.stop.value <= 0 && s.stop.type != StopRule::Type::Swing && s.stop.type != StopRule::Type::Line) s.stop.value = 2.0;
    bool hasLong = s.allowLong && !s.entryLong.empty();
    bool hasShort = s.allowShort && !s.entryShort.empty();
    if (!hasLong && !hasShort) {
        if (err) *err = "strategy has no usable entry conditions" + (e.empty() ? std::string() : " (" + e + ")");
        return std::nullopt;
    }
    if (err) *err = e;  // non-fatal problems (dropped conditions)
    return s;
}

json toJson(const Spec& s) {
    auto stopType = s.stop.type == StopRule::Type::Percent ? "percent"
                    : s.stop.type == StopRule::Type::Swing ? "swing"
                    : s.stop.type == StopRule::Type::Move  ? "move"
                    : s.stop.type == StopRule::Type::Line  ? "line"
                                                           : "atr";
    auto tgType = s.target.type == TargetRule::Type::None      ? "none"
                  : s.target.type == TargetRule::Type::Atr     ? "atr"
                  : s.target.type == TargetRule::Type::Percent ? "percent"
                  : s.target.type == TargetRule::Type::Move    ? "move"
                  : s.target.type == TargetRule::Type::Line    ? "line"
                                                               : "r";
    json stop = {{"type", stopType}, {"value", s.stop.value}, {"period", s.stop.period}};
    if (s.stop.type == StopRule::Type::Line) stop["level"] = operandJson(s.stop.level);
    json target = {{"type", tgType}, {"value", s.target.value}, {"period", s.target.period}};
    if (s.target.type == TargetRule::Type::Line) target["level"] = operandJson(s.target.level);
    json out = {{"name", s.name},
            {"direction", s.allowLong && s.allowShort ? "both" : s.allowLong ? "long" : "short"},
            {"entry_long", groupJson(s.entryLong)},
            {"entry_short", groupJson(s.entryShort)},
            {"exit_long", groupJson(s.exitLong)},
            {"exit_short", groupJson(s.exitShort)},
            {"stop", stop},
            {"target", target},
            {"trail",
             {{"type", s.trail.type == TrailRule::Type::Atr ? "atr" : s.trail.type == TrailRule::Type::Breakeven ? "breakeven" : "none"},
              {"value", s.trail.value},
              {"period", s.trail.period}}},
            {"max_bars", s.maxBars},
            {"risk_pct", s.riskPct}};
    if (s.pyramid.units > 1)
        out["pyramid"] = {{"units", s.pyramid.units}, {"step", s.pyramid.step}, {"period", s.pyramid.period}};
    return out;
}

std::string describe(const Spec& s, bool withRisk) {
    std::string out;
    if (s.allowLong && !s.entryLong.empty()) out += "Buy (long) when " + groupText(s.entryLong) + ".\n";
    if (s.allowShort && !s.entryShort.empty()) out += "Sell short when " + groupText(s.entryShort) + ".\n";
    out += "Stop-loss: ";
    switch (s.stop.type) {
        case StopRule::Type::Atr: out += num(s.stop.value) + " x ATR(" + std::to_string(s.stop.period) + ") from the entry"; break;
        case StopRule::Type::Percent: out += num(s.stop.value) + "% from the entry"; break;
        case StopRule::Type::Swing:
            out += "beyond the lowest low (long) / highest high (short) of the last " + std::to_string(s.stop.period) +
                   " bars" + (s.stop.value > 0 ? ", plus " + num(s.stop.value) + "%" : "");
            break;
        case StopRule::Type::Move: out += numShort(s.stop.value) + " typical day moves from the entry"; break;
        case StopRule::Type::Line:
            out += "at " + operandText(s.stop.level) + " on the signal bar" +
                   (s.stop.value > 0 ? ", plus " + num(s.stop.value) + "%" : "");
            break;
    }
    out += ".\nTake-profit: ";
    switch (s.target.type) {
        case TargetRule::Type::None: out += "none"; break;
        case TargetRule::Type::R: out += num(s.target.value) + " times the stop distance"; break;
        case TargetRule::Type::Atr: out += num(s.target.value) + " x ATR(" + std::to_string(s.target.period) + ")"; break;
        case TargetRule::Type::Percent: out += num(s.target.value) + "% from the entry"; break;
        case TargetRule::Type::Move:
            out += s.target.value > 0 ? numShort(s.target.value) + " typical day moves from the entry"
                                      : std::string("the Odds chart's target (0.6 typical day moves from the entry on 1h bars and "
                                                    "longer, 0.3 on shorter ones)");
            break;
        case TargetRule::Type::Line: out += "at " + operandText(s.target.level) + " on the signal bar"; break;
    }
    out += ".\n";
    if (!s.exitLong.empty()) out += "Close a long early when " + groupText(s.exitLong) + ".\n";
    if (!s.exitShort.empty()) out += "Close a short early when " + groupText(s.exitShort) + ".\n";
    if (s.trail.type == TrailRule::Type::Atr)
        out += "Trailing stop: after each bar, pull the stop to " + num(s.trail.value) + " x ATR(" +
               std::to_string(s.trail.period) + ") behind the close (it only moves in your favour).\n";
    if (s.trail.type == TrailRule::Type::Breakeven)
        out += "Move the stop to the entry price once the trade is " + num(s.trail.value) + "R in profit.\n";
    if (s.pyramid.units > 1)
        out += "Add a unit of the same size each time the close moves " + num(s.pyramid.step) + " x ATR(" +
               std::to_string(s.pyramid.period) + ") further your way from the last unit, up to " +
               std::to_string(s.pyramid.units) + " units; each add moves the stop to the first stop's distance from the newest unit.\n";
    if (s.maxBars > 0) out += "Close any trade after " + std::to_string(s.maxBars) + " bars.\n";
    if (withRisk) out += "Risk " + num(s.riskPct) + "% of the account per trade (size = risk / stop distance). ";
    out += "Signals are read on closed bars; orders go in at the next bar's open.";
    return out;
}

json specSchema(const std::vector<std::string>& indicatorIds) {
    std::vector<std::string> ids = indicatorIds;
    ids.push_back("");
    json operand = {
        {"type", "object"},
        {"properties",
         {{"type", {{"type", "string"}, {"enum", {"price", "indicator", "value"}}}},
          {"field", {{"type", "string"}, {"enum", kPriceFields}}},
          {"id", {{"type", "string"}, {"enum", ids}}},
          {"params", {{"type", "array"}, {"items", {{"type", "number"}}}}},
          {"line", {{"type", "integer"}, {"minimum", 0}}},
          {"shift", {{"type", "integer"}, {"minimum", 0}}},
          {"value", {{"type", "number"}}}}},
        {"required", {"type", "field", "id", "params", "line", "shift", "value"}},
        {"additionalProperties", false}};
    json condition = {
        {"type", "object"},
        {"properties",
         {{"left", operand},
          {"op", {{"type", "string"}, {"enum", {">", "<", ">=", "<=", "crosses_above", "crosses_below"}}}},
          {"right", operand}}},
        {"required", {"left", "op", "right"}},
        {"additionalProperties", false}};
    json group = {{"type", "object"},
                  {"properties",
                   {{"mode", {{"type", "string"}, {"enum", {"all", "any"}}}},
                    {"conditions", {{"type", "array"}, {"items", condition}}}}},
                  {"required", {"mode", "conditions"}},
                  {"additionalProperties", false}};
    json stop = {{"type", "object"},
                 {"properties",
                  {{"type", {{"type", "string"}, {"enum", {"atr", "percent", "swing"}}}},
                   {"value", {{"type", "number"}}},
                   {"period", {{"type", "integer"}}}}},
                 {"required", {"type", "value", "period"}},
                 {"additionalProperties", false}};
    json target = {{"type", "object"},
                   {"properties",
                    {{"type", {{"type", "string"}, {"enum", {"r", "atr", "percent", "none"}}}},
                     {"value", {{"type", "number"}}},
                     {"period", {{"type", "integer"}}}}},
                   {"required", {"type", "value", "period"}},
                   {"additionalProperties", false}};
    json trail = {{"type", "object"},
                  {"properties",
                   {{"type", {{"type", "string"}, {"enum", {"none", "atr", "breakeven"}}}},
                    {"value", {{"type", "number"}}},
                    {"period", {{"type", "integer"}}}}},
                  {"required", {"type", "value", "period"}},
                  {"additionalProperties", false}};
    return {{"type", "object"},
            {"properties",
             {{"name", {{"type", "string"}}},
              {"direction", {{"type", "string"}, {"enum", {"long", "short", "both"}}}},
              {"entry_long", group},
              {"entry_short", group},
              {"exit_long", group},
              {"exit_short", group},
              {"stop", stop},
              {"target", target},
              {"trail", trail},
              {"max_bars", {{"type", "integer"}, {"minimum", 0}}},
              {"risk_pct", {{"type", "number"}}}}},
            {"required",
             {"name", "direction", "entry_long", "entry_short", "exit_long", "exit_short", "stop", "target", "trail",
              "max_bars", "risk_pct"}},
            {"additionalProperties", false}};
}

std::string proposalSchema(const std::vector<std::string>& indicatorIds) {
    json schema = {{"type", "object"},
                   {"properties",
                    {{"notes", {{"type", "string"}}},
                     {"strategies", {{"type", "array"}, {"items", specSchema(indicatorIds)}}}}},
                   {"required", {"notes", "strategies"}},
                   {"additionalProperties", false}};
    return schema.dump();
}

std::string indicatorReference() {
    std::string out;
    for (const auto& def : ind::registry()) {
        out += "- " + std::string(def.id) + " (" + def.name + "): params [";
        for (size_t i = 0; i < def.params.size(); ++i)
            out += (i ? ", " : "") + std::string(def.params[i].name) + " default " + num(def.params[i].def);
        out += "]; lines";
        const std::string id = def.id;
        const auto& names = lineNames(id);
        for (size_t i = 0; i < names.size(); ++i) out += " " + std::to_string(i) + "=" + names[i];
        out += "\n";
    }
    return out;
}

}  // namespace cw::bt
