// Runs signal lists written by check_engine.py through the app's own backtest engine (bt::run),
// so the study's fast simulator can be compared with it trade by trade.
//   engine_check <in.bin>  ->  "set mode signalBar side R exitBar reason" per trade
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>
#include "nlohmann/json.hpp"
#define private public
#include "backtest/engine.hpp"
#undef private
#include "backtest/spec.hpp"
#include "indicators/indicators.hpp"
using namespace cw;
using namespace cw::bt;
static Operand I(double set, int line) { Operand o; o.kind = Operand::Kind::Indicator; o.id = "study"; o.params = {set}; o.line = line; return o; }
static Operand V(double v) { Operand o; o.kind = Operand::Kind::Value; o.value = v; return o; }
int main(int, char** argv) {
    FILE* f = fopen(argv[1], "rb");
    double hd[3];
    if (!f || fread(hd, 8, 3, f) != 3) return 1;
    const size_t n = (size_t)hd[0], sets = (size_t)hd[1], nf = (size_t)hd[2];
    std::vector<double> b(n * 6);
    if (fread(b.data(), 8, b.size(), f) != b.size()) return 1;
    std::vector<Candle> c(n);
    for (size_t i = 0; i < n; ++i) { c[i].t = b[i]; c[i].o = b[n + i]; c[i].h = b[2 * n + i]; c[i].l = b[3 * n + i]; c[i].c = b[4 * n + i]; c[i].turnover = b[5 * n + i]; c[i].v = c[i].turnover / c[i].c; }
    std::vector<double> fu(nf * 2);
    if (fread(fu.data(), 8, fu.size(), f) != fu.size()) return 1;
    Config cfg;
    for (size_t k = 0; k < nf; ++k) cfg.funding.emplace_back(fu[k], fu[nf + k]);
    Evaluator ev(c);
    for (size_t s = 0; s < sets; ++s) {
        ind::Output o;
        o.lines.resize(4);
        for (int k = 0; k < 4; ++k) {
            o.lines[k].v.resize(n);
            if (fread(o.lines[k].v.data(), 8, n, f) != n) return 1;
        }
        std::string key = "study," + std::to_string((double)s);
        ev.cache_.emplace(key, std::move(o));
        for (int mode = 0; mode < 4; ++mode) {
            ev.resetShortcuts();
            Spec p;
            p.entryLong.conditions.push_back({I(s, 0), Op::Gt, V(0.5)});
            p.entryShort.conditions.push_back({I(s, 0), Op::Lt, V(-0.5)});
            p.stop = {StopRule::Type::Line, 0, 14}; p.stop.level = I(s, 1);
            p.target = {TargetRule::Type::None, 0, 14};
            if (mode == 0) { p.target.type = TargetRule::Type::Line; p.target.level = I(s, 2); }
            if (mode == 1) { p.target.type = TargetRule::Type::R; p.target.value = 2; }
            if (mode == 2) p.trail = {TrailRule::Type::Atr, 3, 14};
            if (mode == 3) {
                p.exitLong.conditions.push_back({I(s, 3), Op::Lt, V(0)});
                p.exitShort.conditions.push_back({I(s, 3), Op::Gt, V(0)});
            }
            for (const auto& t : run(p, ev, cfg).trades)
                printf("%zu %d %zu %d %.10g %zu %s\n", s, mode, t.entrySignalBar, t.isLong ? 1 : -1, t.r, t.exitBar, t.reason.c_str());
        }
    }
}
