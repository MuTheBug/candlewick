#include "ai/strategy.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

#include "core/util.hpp"

namespace cw {

using json = nlohmann::json;

std::string strategySchema(const std::vector<std::string>& indicatorIds) {
    json str = {{"type", "string"}};
    json num = {{"type", "number"}};
    json example = {
        {"type", "object"},
        {"properties",
         {{"side", {{"type", "string"}, {"enum", {"long", "short"}}}},
          {"entry_time", {{"type", "string"}, {"description", "Exact `time` of the entry bar from the candle table."}}},
          {"entry_price", num},
          {"stop_loss", num},
          {"take_profit", num},
          {"exit_time", {{"type", "string"}, {"description", "Exact `time` of the exit bar, or \"\" if unresolved."}}},
          {"exit_price", num},
          {"outcome", {{"type", "string"}, {"enum", {"win", "loss", "open"}}}},
          {"note", {{"type", "string"}, {"description", "Why the rules triggered here (1-2 sentences)."}}}}},
        {"required",
         {"side", "entry_time", "entry_price", "stop_loss", "take_profit", "exit_time", "exit_price", "outcome", "note"}},
        {"additionalProperties", false}};
    json level = {{"type", "object"},
                  {"properties", {{"price", num}, {"label", str}}},
                  {"required", {"price", "label"}},
                  {"additionalProperties", false}};
    json setup = {{"type", "object"},
                  {"properties",
                   {{"bias", {{"type", "string"}, {"enum", {"long", "short", "none"}}}},
                    {"trigger", str},
                    {"entry", num},
                    {"stop_loss", num},
                    {"take_profit", num}}},
                  {"required", {"bias", "trigger", "entry", "stop_loss", "take_profit"}},
                  {"additionalProperties", false}};
    json indicator = {{"type", "object"},
                      {"properties",
                       {{"id", {{"type", "string"}, {"enum", indicatorIds}}},
                        {"params", {{"type", "array"}, {"items", num}}}}},
                      {"required", {"id", "params"}},
                      {"additionalProperties", false}};
    json schema = {
        {"type", "object"},
        {"properties",
         {{"name", str},
          {"summary", str},
          {"market_read", str},
          {"rules", {{"type", "array"}, {"items", str}}},
          {"examples", {{"type", "array"}, {"items", example}}},
          {"levels", {{"type", "array"}, {"items", level}}},
          {"current_setup", setup},
          {"indicators", {{"type", "array"}, {"items", indicator}}},
          {"risks", {{"type", "array"}, {"items", str}}}}},
        {"required",
         {"name", "summary", "market_read", "rules", "examples", "levels", "current_setup", "indicators", "risks"}},
        {"additionalProperties", false}};
    return schema.dump();
}

static double jnum(const json& o, const char* k) {
    auto it = o.find(k);
    if (it == o.end() || it->is_null()) return 0;
    if (it->is_number()) return it->get<double>();
    if (it->is_string()) return toDouble(it->get<std::string>());
    return 0;
}

static std::string jstr(const json& o, const char* k) {
    auto it = o.find(k);
    return it != o.end() && it->is_string() ? it->get<std::string>() : std::string();
}

static std::vector<std::string> jstrings(const json& o, const char* k) {
    std::vector<std::string> out;
    auto it = o.find(k);
    if (it == o.end() || !it->is_array()) return out;
    for (const auto& v : *it)
        if (v.is_string()) out.push_back(v.get<std::string>());
    return out;
}

double parseUtcTime(const std::string& text) {
    std::string t = trim(text);
    if (t.size() < 16) return 0;
    int y, mo, d, h, mi, s = 0;
    char sep;
    int n = std::sscanf(t.c_str(), "%4d-%2d-%2d%c%2d:%2d:%2d", &y, &mo, &d, &sep, &h, &mi, &s);
    if (n < 6 || (sep != ' ' && sep != 'T')) return 0;
    if (mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 || mi < 0 || mi > 59 || s < 0 || s > 60) return 0;
    std::tm tm{};
    tm.tm_year = y - 1900;
    tm.tm_mon = mo - 1;
    tm.tm_mday = d;
    tm.tm_hour = h;
    tm.tm_min = mi;
    tm.tm_sec = s;
    return static_cast<double>(timegm(&tm));
}

std::optional<Strategy> parseStrategy(const json& obj, std::string* err) {
    if (!obj.is_object()) {
        if (err) *err = "strategy is not a JSON object";
        return std::nullopt;
    }
    Strategy s;
    s.name = jstr(obj, "name");
    s.summary = jstr(obj, "summary");
    s.marketRead = jstr(obj, "market_read");
    s.rules = jstrings(obj, "rules");
    s.risks = jstrings(obj, "risks");
    if (s.name.empty() || s.rules.empty()) {
        if (err) *err = "strategy has no name or no rules";
        return std::nullopt;
    }
    for (const auto& e : obj.value("examples", json::array())) {
        if (!e.is_object()) continue;
        StrategyExample x;
        x.isLong = jstr(e, "side") != "short";
        x.entryTimeText = jstr(e, "entry_time");
        x.exitTimeText = jstr(e, "exit_time");
        x.entryTime = parseUtcTime(x.entryTimeText);
        x.exitTime = parseUtcTime(x.exitTimeText);
        x.entry = jnum(e, "entry_price");
        x.stopLoss = jnum(e, "stop_loss");
        x.takeProfit = jnum(e, "take_profit");
        x.exitPrice = jnum(e, "exit_price");
        x.claimedOutcome = jstr(e, "outcome");
        x.note = jstr(e, "note");
        s.examples.push_back(x);
    }
    for (const auto& l : obj.value("levels", json::array())) {
        if (!l.is_object()) continue;
        double p = jnum(l, "price");
        if (p > 0) s.levels.push_back({p, jstr(l, "label")});
    }
    if (obj.contains("current_setup") && obj["current_setup"].is_object()) {
        const auto& c = obj["current_setup"];
        s.setup.bias = jstr(c, "bias");
        s.setup.trigger = jstr(c, "trigger");
        s.setup.entry = jnum(c, "entry");
        s.setup.stopLoss = jnum(c, "stop_loss");
        s.setup.takeProfit = jnum(c, "take_profit");
    }
    for (const auto& i : obj.value("indicators", json::array())) {
        if (!i.is_object()) continue;
        IndicatorSuggestion sug;
        sug.id = jstr(i, "id");
        for (const auto& p : i.value("params", json::array()))
            if (p.is_number()) sug.params.push_back(p.get<double>());
        if (!sug.id.empty()) s.indicators.push_back(sug);
    }
    return s;
}

void verifyExamples(Strategy& s, const std::vector<Candle>& c, double tf) {
    for (auto& e : s.examples) {
        e.checked = true;
        e.result = 0;
        e.rMultiple = 0;
        e.barsHeld = 0;
        e.resultTime = e.resultPrice = 0;
        e.entryFound = e.entryTraded = false;
        e.stopsValid = e.isLong ? (e.stopLoss < e.entry && e.takeProfit > e.entry)
                                : (e.stopLoss > e.entry && e.takeProfit < e.entry);
        if (e.entryTime <= 0) {
            e.check = "entry time \"" + e.entryTimeText + "\" is not a date";
            e.matchesClaim = false;
            continue;
        }
        auto it = std::upper_bound(c.begin(), c.end(), e.entryTime, [](double t, const Candle& k) { return t < k.t; });
        if (it == c.begin() || e.entryTime >= (it - 1)->t + tf) {
            e.check = "entry bar " + e.entryTimeText + " is not in the loaded candles";
            e.matchesClaim = false;
            continue;
        }
        size_t k = static_cast<size_t>(it - c.begin()) - 1;
        e.entryFound = true;
        const Candle& bar = c[k];
        double tol = std::max(bar.c * 0.0005, 1e-12);
        e.entryTraded = e.entry >= bar.l - tol && e.entry <= bar.h + tol;
        if (!e.stopsValid) {
            e.check = "stop/target are on the wrong side of the entry";
            e.matchesClaim = false;
            continue;
        }
        double risk = std::fabs(e.entry - e.stopLoss);
        // Walk forward from the bar after the entry.
        for (size_t j = k + 1; j < c.size(); ++j) {
            bool hitStop = e.isLong ? c[j].l <= e.stopLoss : c[j].h >= e.stopLoss;
            bool hitTarget = e.isLong ? c[j].h >= e.takeProfit : c[j].l <= e.takeProfit;
            if (hitStop || hitTarget) {
                e.result = hitStop ? -1 : 1;  // both in one bar: assume the stop came first
                e.resultTime = c[j].t;
                e.resultPrice = hitStop ? e.stopLoss : e.takeProfit;
                e.barsHeld = static_cast<int>(j - k);
                break;
            }
        }
        double exitPx = e.result != 0 ? e.resultPrice : c.back().c;
        if (risk > 0) e.rMultiple = (e.isLong ? exitPx - e.entry : e.entry - exitPx) / risk;
        if (e.result == 0) e.barsHeld = static_cast<int>(c.size() - 1 - k);

        std::string what;
        if (e.result > 0) what = "target hit after " + std::to_string(e.barsHeld) + " bars";
        else if (e.result < 0) what = "stop hit after " + std::to_string(e.barsHeld) + " bars";
        else what = "not resolved yet (" + std::to_string(e.barsHeld) + " bars)";
        char r[32];
        std::snprintf(r, sizeof(r), " (%+.2fR)", e.rMultiple);
        e.check = what + r;
        if (!e.entryTraded)
            e.check += "; entry price was NOT traded in that bar (" + fmt(bar.l, 6) + " - " + fmt(bar.h, 6) + ")";
        std::string actual = e.result > 0 ? "win" : e.result < 0 ? "loss" : "open";
        e.matchesClaim = e.entryTraded && actual == e.claimedOutcome;
        if (actual != e.claimedOutcome) e.check += "; Claude said " + e.claimedOutcome;
    }
}

ExampleStats exampleStats(const Strategy& s) {
    ExampleStats st;
    for (const auto& e : s.examples) {
        if (!e.checked || !e.entryFound || !e.stopsValid || !e.entryTraded) {
            ++st.invalid;
            continue;
        }
        if (e.result > 0) ++st.wins;
        else if (e.result < 0) ++st.losses;
        else ++st.open;
        if (e.result != 0) st.totalR += e.rMultiple;
    }
    return st;
}

std::string strategyAsNotes(const Strategy& s) {
    std::string out = "Follow this strategy (\"" + s.name + "\"):\n";
    for (const auto& r : s.rules) out += "- " + r + "\n";
    if (!s.levels.empty()) {
        out += "Key levels:";
        for (const auto& l : s.levels)
            out += " " + l.label + " " + fmt(l.price, l.price >= 1000 ? 2 : l.price >= 1 ? 4 : 8) + ";";
        out += "\n";
    }
    out += "Only trade when these rules trigger on a closed bar; otherwise hold.";
    return out;
}

}  // namespace cw
