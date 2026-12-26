// The app's 55 trend rules with one more condition to enter, one JSON strategy per line, for
// trend_trades: does a reading of the twelve methods improve them when the app trades it?
//   filtered_rules none | cloud <conversion> <base> <span B> <displacement> | poc <session> |
//                  value <session> | momentum <bars>
//     cloud: longs only above both lines of the Ichimoku cloud, shorts only below both
//     poc, value: longs only above the last session's point of control / value area (2 week, 3 month)
//     momentum: longs only above the close that many bars ago
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "nlohmann/json.hpp"
#include "backtest/library.hpp"
#include "backtest/spec.hpp"
using namespace cw::bt;

static Operand line(const char* id, std::vector<double> p, int k) {
    Operand o;
    o.kind = Operand::Kind::Indicator; o.id = id; o.params = std::move(p); o.line = k;
    return o;
}

int main(int argc, char** argv) {
    const std::string what = argc > 1 ? argv[1] : "";
    std::vector<double> p;
    for (int i = 2; i < argc; ++i) p.push_back(std::atof(argv[i]));
    std::vector<Operand> over, under;      // a long closes above all of `over`, a short below all of `under`
    if (what == "cloud" && p.size() == 4) over = under = {line("ichimoku", p, 2), line("ichimoku", p, 3)};
    else if (what == "poc" && p.size() == 1) over = under = {line("profile", p, 1)};
    else if (what == "value" && p.size() == 1) { over = {line("profile", p, 0)}; under = {line("profile", p, 2)}; }
    else if (what == "momentum" && p.size() == 1) { Operand o; o.kind = Operand::Kind::Price; o.field = "close"; o.shift = (int)p[0]; over = under = {o}; }
    else if (what != "none") { std::fprintf(stderr, "usage: see the top of filtered_rules.cpp\n"); return 1; }
    Operand close; close.kind = Operand::Kind::Price; close.field = "close";
    for (Spec& s : trendStrategies()) {
        for (const Operand& o : over) s.entryLong.conditions.push_back({close, Op::Gt, o});
        for (const Operand& o : under) s.entryShort.conditions.push_back({close, Op::Lt, o});
        if (what != "none") s.name += " + " + what;
        std::printf("%s\n", toJson(s).dump().c_str());
    }
}
