// Writes what the app's own detectors (indicators/methods.hpp and the Ichimoku lines) say about a bar
// series, so check_rules.py can compare them with the study's Python.
//   rules_check <in.bin> <out.bin>
//   in: n, then t, o, h, l, c, turnover (n doubles each); out: 4 arrays of n doubles per rule.
#include <cstdio>
#include <string>
#include <vector>

#include "indicators/indicators.hpp"
#include "indicators/methods.hpp"
using namespace cw;

int main(int argc, char** argv) {
    if (argc < 3) return 1;
    FILE* f = fopen(argv[1], "rb");
    double nn = 0;
    if (!f || fread(&nn, 8, 1, f) != 1) return 1;
    const size_t n = static_cast<size_t>(nn);
    std::vector<double> b(n * 6);
    if (fread(b.data(), 8, b.size(), f) != b.size()) return 1;
    fclose(f);
    std::vector<Candle> c(n);
    for (size_t i = 0; i < n; ++i) c[i] = {b[i], b[n + i], b[2 * n + i], b[3 * n + i], b[4 * n + i], b[5 * n + i] / b[4 * n + i], b[5 * n + i]};
    f = fopen(argv[2], "wb");
    auto put = [&](const std::vector<double>& v) { fwrite(v.data(), 8, n, f); };
    auto rule = [&](const methods::Rule& r, const std::vector<double>& state) {
        put(r.signal);
        put(r.stop);
        put(r.target);
        put(state);
    };
    const auto p = methods::marketProfile(c, methods::Session::Week);
    rule(p.acceptance, p.poc);
    const auto h = methods::hilo(c, 20);
    put(h.state);
    put(h.line);
    put(h.state);
    put(h.state);
    const auto pf = methods::pointFigure(c, 0.5);
    rule(pf.doubleTop, pf.state);
    rule(pf.tripleTop, pf.state);
    for (double box : {0.5, 1.0}) {
        const auto r = methods::bricks(c, box);
        rule(r.breakout, r.state);
    }
    for (bool schiff : {false, true}) {
        const auto k = methods::pitchfork(c, 12, schiff);
        rule(k.hagopian, k.median);
    }
    for (int s : {3, 10}) {
        const auto t = methods::structure(c, s);
        rule(t.choch, t.state);
        rule(t.bos, t.state);
    }
    const auto e = methods::effort(c, 1.5, 10);
    rule(e.effort, e.pressure);
    const auto t = ind::ichimoku(c, 9, 26, 52);
    std::vector<double> side(n);
    for (size_t i = 0; i < n; ++i) side[i] = t.tenkan[i] - t.kijun[i];
    rule(methods::tkCross(c, 9, 26, 52, 26), side);
    fclose(f);
}
