// Research harness for docs/turtle-elliott-study.md: every Turtle and Elliott wave rule
// through the app's own backtest (bt::run), on the 1h panel built by
// tools/echobot-backtest/panel.py, resampled to the bar length asked for.
//
//   classic_backtest <panel dir> <hours per bar: 1, 4 or 24> <turtle | elliott | library> [max coins] > results.tsv
//
// Every rule runs twice: on the real signals, and as a CONTROL with each signal moved to a
// random later bar within 30 days of it, the same side (with its stop and target at the same
// distance from that bar's close): does the signal beat trading at later random times?
// "library" runs the app's own Turtle and Elliott library strategies (no control), to check
// they are the rules the study chose.
// The control's signal lines are put into the evaluator's indicator cache under one more
// parameter (99), which is why the evaluator's private members are opened here: research
// code only, the app never does this.
// A trade counts only while its market traded 20M+ USDT a day over the last 30 days.
// Output: one row per rule, month (0 = 2020-01) and side (0 long, 1 short) with the trade
// count, the sum of R, of R squared, the wins, the sum of R capped to [-3, +10], how many
// trades the cap touched, and the capped R divided by the units held (pyramiding).
#include <algorithm>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include "nlohmann/json.hpp"  // the standard headers go in before private is opened
#define private public
#include "backtest/engine.hpp"
#include "backtest/library.hpp"
#undef private
#include "backtest/spec.hpp"
#include "indicators/indicators.hpp"
using namespace cw;
using namespace cw::bt;

static const size_t T = 60624, N = 678;
static const double T0 = 1577836800;
static const float* mapNpy(const std::string& f) {
    int fd = open(f.c_str(), O_RDONLY);
    size_t sz = lseek(fd, 0, SEEK_END);
    const char* m = (const char*)mmap(nullptr, sz, PROT_READ, MAP_PRIVATE, fd, 0);
    uint16_t hl;
    memcpy(&hl, m + 8, 2);
    return (const float*)(m + 10 + hl);
}
Operand P(const char* field) { Operand o; o.kind = Operand::Kind::Price; o.field = field; return o; }
Operand I(const char* id, std::vector<double> params, int line = 0) { Operand o; o.kind = Operand::Kind::Indicator; o.id = id; o.params = std::move(params); o.line = line; return o; }
Operand V(double v) { Operand o; o.kind = Operand::Kind::Value; o.value = v; return o; }
Condition C(Operand l, Op op, Operand r) { return {std::move(l), op, std::move(r)}; }

static const int kMonths = 84;
int monthOf(double t) {
    long long d = (long long)std::floor(t / 86400.0);
    long long z = d + 719468; long long era = (z >= 0 ? z : z - 146096) / 146097; unsigned doe = z - era * 146097;
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365; unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153; unsigned m = mp < 10 ? mp + 3 : mp - 9; long long y = yoe + era * 400 + (m <= 2);
    return (int)((y - 2020) * 12 + (m - 1));
}

// One indicator setting and the signal lines its rules read, each with the stop and target
// lines that go with it (-1: none). The control moves a signal, and its stop and target at the
// same distance from the close, to a random later bar within 30 days on the same side. Only
// later bars: an earlier one would know the move that made the signal.
struct Var { Spec s; std::string label; };
struct Sig { int line, stop, target; };
struct PSet { const char* id; std::vector<double> params; std::string name; std::vector<Sig> sigs; };
struct Agg { double n = 0, s = 0, s2 = 0, w = 0, cs = 0, nc = 0, su = 0; };

int main(int argc, char** argv) {
    std::string dir = argv[1];
    int tfH = atoi(argv[2]);
    std::string mode = argv[3];  // turtle | elliott | library
    int maxCoins = argc > 4 ? atoi(argv[4]) : 10000;
    const float *O = mapNpy(dir + "/o.npy"), *H = mapNpy(dir + "/h.npy"), *L = mapNpy(dir + "/l.npy"), *Cc = mapNpy(dir + "/c.npy"), *Q = mapNpy(dir + "/qv.npy");
    std::vector<PSet> ps;
    std::vector<Var> vars;
    auto addTrend = [](Spec& s, bool trend) {
        if (!trend) return;
        s.entryLong.conditions.push_back(C(P("close"), Op::Gt, I("ema", {200})));
        s.entryShort.conditions.push_back(C(P("close"), Op::Lt, I("ema", {200})));
    };
    if (mode == "library") {
        // The app's own Turtle and Elliott library strategies, to check they are the rules chosen.
        for (auto& s : libraryStrategies())
            if (s.name.rfind("Turtle", 0) == 0 || s.name.rfind("Elliott", 0) == 0) vars.push_back({s, s.name});
    } else if (mode == "turtle") {
        // System 1 (20 / 10) and System 2 (55 / 20); the Soups read the 20-bar channel.
        ps.push_back({"turtle", {20, 10, 55, 20}, "t20", {{5, -1, -1}, {6, -1, -1}, {7, -1, -1}, {8, -1, -1}}});
        ps.push_back({"turtle", {55, 20, 55, 20}, "t55", {{5, -1, -1}}});
        for (int ctl = 0; ctl < 2; ++ctl) {
            auto prm = [&](size_t k) { auto p = ps[k].params; if (ctl) p.push_back(99); return p; };
            const char* tag = ctl ? "CONTROL" : "real";
            struct Sys { const char* name; size_t ps; int line; };
            for (Sys sy : {Sys{"S1", 0, 5}, Sys{"S1filtered", 0, 6}, Sys{"S2", 1, 5}})
                for (int pyr : {1, 4})
                    for (int trend : {0, 1})
                        for (double stopN : {2.0, 0.5}) {
                            Spec s;
                            Operand sig = I("turtle", prm(sy.ps), sy.line);
                            s.entryLong.conditions.push_back(C(sig, Op::Gt, V(0.5)));
                            s.entryShort.conditions.push_back(C(sig, Op::Lt, V(-0.5)));
                            addTrend(s, trend);
                            s.exitLong.conditions.push_back(C(P("close"), Op::Lt, I("turtle", prm(sy.ps), 3)));
                            s.exitShort.conditions.push_back(C(P("close"), Op::Gt, I("turtle", prm(sy.ps), 2)));
                            s.stop = {StopRule::Type::Atr, stopN, 20};
                            s.target = {TargetRule::Type::None, 0, 14};
                            s.pyramid = {pyr, 0.5, 20};
                            char b[200];
                            snprintf(b, sizeof b, "%s %s %s units%d stop%.1fN", sy.name, tag, trend ? "ema200" : "-", pyr, stopN);
                            s.name = b;
                            vars.push_back({s, b});
                        }
            for (int line : {7, 8})
                for (int trend : {0, 1})
                    for (int st = 0; st < 2; ++st)
                        for (double tr : {1.0, 2.0, 3.0}) {
                            Spec s;
                            Operand sig = I("turtle", prm(0), line);
                            s.entryLong.conditions.push_back(C(sig, Op::Gt, V(0.5)));
                            s.entryShort.conditions.push_back(C(sig, Op::Lt, V(-0.5)));
                            addTrend(s, trend);
                            if (st == 0) s.stop = {StopRule::Type::Swing, 0.1, 2};
                            else s.stop = {StopRule::Type::Atr, 1.0, 14};
                            s.target = {TargetRule::Type::R, tr, 14};
                            s.maxBars = 20;
                            char b[200];
                            snprintf(b, sizeof b, "%s %s %s %s %.0fR", line == 7 ? "Soup" : "SoupPlus1", tag, trend ? "ema200" : "-",
                                     st == 0 ? "lowstop" : "atr1", tr);
                            s.name = b;
                            vars.push_back({s, b});
                        }
        }
    } else {
        // Elliott: lines 0-3 one setup each, 4 any; their stops and targets 5..12, any's 13 / 14.
        std::vector<Sig> sigs = {{0, 5, 6}, {1, 7, 8}, {2, 9, 10}, {3, 11, 12}, {4, 13, 14}};
        for (int sw : {3, 5, 8}) {
            char b[32]; snprintf(b, sizeof b, "s%d", sw);
            ps.push_back({"elliott", {(double)sw, 2}, b, sigs});
        }
        static const char* kSet[] = {"wave3", "wave5", "fivedone", "abc", "any"};
        for (size_t pi = 0; pi < ps.size(); ++pi)
            for (int ctl = 0; ctl < 2; ++ctl)
                for (int k = 0; k < 5; ++k)
                    for (int trend : {0, 1})
                        for (int st = 0; st < 2; ++st)
                            for (int tg = 0; tg < 3; ++tg) {
                                auto prm = ps[pi].params;
                                if (ctl) prm.push_back(99);
                                Spec s;
                                Operand sig = I("elliott", prm, sigs[k].line);
                                s.entryLong.conditions.push_back(C(sig, Op::Gt, V(0.5)));
                                s.entryShort.conditions.push_back(C(sig, Op::Lt, V(-0.5)));
                                addTrend(s, trend);
                                if (st == 0) {
                                    s.stop = {StopRule::Type::Line, 0.2, 14};
                                    s.stop.level = I("elliott", prm, sigs[k].stop);
                                } else {
                                    s.stop = {StopRule::Type::Atr, 1.5, 14};
                                }
                                if (tg == 0) {
                                    s.target = {TargetRule::Type::Line, 0, 14};
                                    s.target.level = I("elliott", prm, sigs[k].target);
                                } else {
                                    s.target = {TargetRule::Type::R, tg == 1 ? 1.5 : 2.5, 14};
                                }
                                char b[200];
                                snprintf(b, sizeof b, "%s %s %s %s %s %s", ps[pi].name.c_str(), ctl ? "CONTROL" : "real", kSet[k],
                                         trend ? "ema200" : "-", st == 0 ? "wavestop" : "atr1.5",
                                         tg == 0 ? "wavetarget" : tg == 1 ? "1.5R" : "2.5R");
                                s.name = b;
                                vars.push_back({s, b});
                            }
    }
    const size_t V = vars.size();
    std::vector<Agg> agg(V * kMonths * 2);
    std::mutex mu;
    std::atomic<int> next{0}, done{0};
    std::vector<int> coins;
    for (size_t j = 0; j < N; ++j) {
        double best = 0, sum = 0;
        for (size_t i = 0; i < T; ++i) {
            float q = Q[i * N + j]; if (std::isfinite(q)) sum += q;
            if (i >= 720) { float q0 = Q[(i - 720) * N + j]; if (std::isfinite(q0)) sum -= q0; }
            best = std::max(best, sum);
        }
        if (best >= 600e6) coins.push_back((int)j);
    }
    if ((int)coins.size() > maxCoins) coins.resize(maxCoins);
    fprintf(stderr, "coins liquid at some point: %zu, rules %zu\n", coins.size(), V);
    auto work = [&]() {
        std::vector<Agg> mine(V * kMonths * 2);
        for (;;) {
            int ci = next++;
            if (ci >= (int)coins.size()) break;
            size_t j = coins[ci];
            std::vector<char> liquid(T, 0);
            double sum = 0;
            for (size_t i = 0; i < T; ++i) {
                float q = Q[i * N + j]; if (std::isfinite(q)) sum += q;
                if (i >= 720) { float q0 = Q[(i - 720) * N + j]; if (std::isfinite(q0)) sum -= q0; }
                liquid[i] = sum >= 600e6;
            }
            std::vector<Candle> c;
            for (size_t b = 0; b + tfH <= T; b += tfH) {
                Candle k; bool any = false;
                for (size_t i = b; i < b + tfH; ++i) {
                    float o = O[i * N + j], h = H[i * N + j], l = L[i * N + j], cl = Cc[i * N + j], q = Q[i * N + j];
                    if (!std::isfinite(cl) || !(cl > 0)) continue;
                    if (!any) { k.t = T0 + 3600.0 * b; k.o = o; k.h = h; k.l = l; any = true; }
                    k.h = std::max(k.h, (double)h); k.l = std::min(k.l, (double)l); k.c = cl; k.turnover += q;
                }
                if (any) { k.v = k.turnover / k.c; c.push_back(k); }
            }
            if (c.size() < 300) { ++done; continue; }
            Evaluator ev(c);
            const long W = std::max<long>(5, 720 / tfH);
            for (auto& p : ps) {
                const ind::IndicatorDef* def = ind::find(p.id);
                const ind::Output real = def->compute(c, p.params, 0);
                std::vector<double> prm = p.params; prm.push_back(99);
                std::string key = p.id; for (double v : prm) key += "," + std::to_string(v);
                ind::Output o = real;
                std::mt19937_64 rng(j * 1000003ull + (uint64_t)(p.params[0] * 31 + p.params[1] * 7));
                std::vector<long> cand;
                for (const Sig& sg : p.sigs) {
                    const auto& rv = real.lines[sg.line].v;
                    std::vector<double> ctl(rv.size()), cs(rv.size(), NAN), ct(rv.size(), NAN);
                    for (size_t i = 0; i < rv.size(); ++i) ctl[i] = std::isfinite(rv[i]) ? 0.0 : rv[i];
                    for (size_t i = 0; i < rv.size(); ++i) {
                        if (!(rv[i] == 1 || rv[i] == -1)) continue;
                        cand.clear();
                        const long lo = (long)i + 1, hi = std::min<long>((long)rv.size() - 1, (long)i + W);
                        for (long k = lo; k <= hi; ++k)
                            if (std::isfinite(rv[k]) && ctl[k] == 0) cand.push_back(k);
                        if (cand.empty()) continue;
                        const long k = cand[rng() % cand.size()];
                        ctl[k] = rv[i];
                        if (sg.stop >= 0) cs[k] = c[k].c * real.lines[sg.stop].v[i] / c[i].c;
                        if (sg.target >= 0) ct[k] = c[k].c * real.lines[sg.target].v[i] / c[i].c;
                    }
                    o.lines[sg.line].v = std::move(ctl);
                    if (sg.stop >= 0) o.lines[sg.stop].v = std::move(cs);
                    if (sg.target >= 0) o.lines[sg.target].v = std::move(ct);
                }
                ev.cache_.emplace(key, std::move(o));
            }
            Config cfg;
            for (size_t v = 0; v < V; ++v) {
                Result r = run(vars[v].s, ev, cfg);
                for (const auto& t : r.trades) {
                    size_t hr = (size_t)((t.entryTime - T0) / 3600.0);
                    if (hr >= T || !liquid[hr]) continue;
                    int m = monthOf(t.entryTime);
                    if (m < 0 || m >= kMonths) continue;
                    Agg& a = mine[(v * kMonths + m) * 2 + (t.isLong ? 0 : 1)];
                    a.n += 1; a.s += t.r; a.s2 += t.r * t.r; a.w += t.r > 0;
                    double rc = std::clamp(t.r, -3.0, 10.0); a.cs += rc; a.nc += rc != t.r;
                    a.su += rc / std::max(1, t.units);
                }
            }
            int d = ++done;
            if (d % 50 == 0) fprintf(stderr, "  %d/%zu coins\n", d, coins.size());
        }
        std::lock_guard g(mu);
        for (size_t i = 0; i < agg.size(); ++i) {
            agg[i].n += mine[i].n; agg[i].s += mine[i].s; agg[i].s2 += mine[i].s2; agg[i].w += mine[i].w; agg[i].cs += mine[i].cs; agg[i].nc += mine[i].nc; agg[i].su += mine[i].su;
        }
    };
    std::vector<std::thread> th;
    for (int k = 0; k < 4; ++k) th.emplace_back(work);
    for (auto& t : th) t.join();
    printf("label\tmonth\tside\tn\tsumR\tsumR2\twins\tclipR\tclipped\tclipRperUnit\n");
    for (size_t v = 0; v < V; ++v)
        for (int m = 0; m < kMonths; ++m)
            for (int sd = 0; sd < 2; ++sd) {
                const Agg& a = agg[(v * kMonths + m) * 2 + sd];
                if (a.n == 0) continue;
                printf("%s\t%d\t%d\t%.0f\t%.4f\t%.4f\t%.0f\t%.4f\t%.0f\t%.4f\n", vars[v].label.c_str(), m, sd, a.n, a.s, a.s2, a.w, a.cs, a.nc, a.su);
            }
}
