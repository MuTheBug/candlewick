// Research harness for docs/patterns-study.md: chart pattern breakouts through the app's
// own backtest (bt::run), on the 1h panel built by tools/echobot-backtest/panel.py,
// resampled to the bar length asked for.
//
//   patterns_backtest <panel dir> <hours per bar: 1, 4 or 24> [swing sizes, e.g. 3,5,8] [max coins] > results.tsv
//
// Every rule runs three times, with the same trend filter, stop and target:
//   real      the pattern breakouts;
//   CONTROL   the same number of signals, each moved to a random bar within 30 days of the
//             real one, same side: does the pattern beat trading at nearby random times?
//   BREAKOUT  each moved instead to a random plain breakout within 30 days, same side (a
//             close above the highest high of the 4 x swing bars before it, or below the
//             lowest low), at least 2 x swing bars away: does the pattern's shape beat a
//             breakout without one?
// The controls' signal lines are put into the evaluator's indicator cache under a 5th
// parameter (99 and 98), which is why the evaluator's private members are opened here:
// research code only, the app never does this.
// A trade counts only while its market traded 20M+ USDT a day over the last 30 days.
// Output: one row per rule, month (0 = 2020-01) and side (0 long, 1 short) with the trade
// count, the sum of R, of R squared, the wins, the sum of R capped to [-3, +10] and how many
// trades the cap touched.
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

struct PSet { std::vector<double> params; std::string name; };
struct Var { Spec s; std::string label; };
struct Agg { double n = 0, s = 0, s2 = 0, w = 0, cs = 0, nc = 0; };
static const int kMonths = 84;
int monthOf(double t) {
    long long d = (long long)std::floor(t / 86400.0);
    long long z = d + 719468; long long era = (z >= 0 ? z : z - 146096) / 146097; unsigned doe = z - era * 146097;
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365; unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153; unsigned m = mp < 10 ? mp + 3 : mp - 9; long long y = yoe + era * 400 + (m <= 2);
    return (int)((y - 2020) * 12 + (m - 1));
}
static const char* kFam[] = {"any", "wedge", "triangle", "double", "hs", "flag"};  // lines 2..7

int main(int argc, char** argv) {
    std::string dir = argv[1];
    int tfH = atoi(argv[2]);
    std::vector<int> swings = {3, 5, 8};
    if (argc > 3) { swings.clear(); std::string a = argv[3]; size_t p = 0; while (p < a.size()) { size_t e = a.find(',', p); if (e == std::string::npos) e = a.size(); swings.push_back(std::stoi(a.substr(p, e - p))); p = e + 1; } }
    int maxCoins = argc > 4 ? atoi(argv[4]) : 10000;
    const float *O = mapNpy(dir + "/o.npy"), *H = mapNpy(dir + "/h.npy"), *L = mapNpy(dir + "/l.npy"), *Cc = mapNpy(dir + "/c.npy"), *Q = mapNpy(dir + "/qv.npy");
    std::vector<PSet> ps;
    for (int sw : swings)
        for (double vol : {0.0, 1.5}) {
            char b[64]; snprintf(b, sizeof b, "s%d%s", sw, vol > 0 ? "v" : "");
            ps.push_back({{(double)sw, 2, 0.5, vol}, b});
        }
    std::vector<Var> vars;
    for (size_t pi = 0; pi < ps.size(); ++pi)
        for (int plc = 0; plc < 3; ++plc)
            for (int fam = 0; fam < 6; ++fam)
                for (int trend : {0, 1})
                    for (int st = 0; st < 2; ++st)
                        for (double tr : {1.5, 2.5}) {
                            Spec s;
                            std::vector<double> prm = ps[pi].params;
                            if (plc) prm.push_back(plc == 1 ? 99 : 98);
                            Operand sig = I("patterns", prm, 2 + fam);
                            s.entryLong.conditions.push_back(C(sig, Op::Gt, V(0.5)));
                            s.entryShort.conditions.push_back(C(sig, Op::Lt, V(-0.5)));
                            if (trend) {
                                s.entryLong.conditions.push_back(C(P("close"), Op::Gt, I("ema", {200})));
                                s.entryShort.conditions.push_back(C(P("close"), Op::Lt, I("ema", {200})));
                            }
                            const int sw = (int)ps[pi].params[0];
                            if (st == 0) s.stop = {StopRule::Type::Atr, 1.5, 14};
                            else s.stop = {StopRule::Type::Swing, 0.2, 3 * sw};
                            s.target = {TargetRule::Type::R, tr, 14};
                            char b[200];
                            snprintf(b, sizeof b, "%s %s %s %s %s %.1fR", ps[pi].name.c_str(), plc == 1 ? "CONTROL" : plc == 2 ? "BREAKOUT" : "real", kFam[fam],
                                     trend ? "ema200" : "-", st == 0 ? "atr1.5" : "swing", tr);
                            s.name = b;
                            vars.push_back({s, b});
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
    const ind::IndicatorDef* def = ind::find("patterns");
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
            // Controls: each real signal moved to a random bar (99) or a random plain breakout
            // (98) within 30 days, same side.
            const long W = std::max<long>(5, 720 / tfH);
            for (auto& p : ps) {
                const int sw = (int)p.params[0];
                const size_t look = 4 * (size_t)sw;
                std::vector<signed char> plain(c.size(), 0);
                for (size_t i = look; i < c.size(); ++i) {
                    double hi = -INFINITY, lo = INFINITY;
                    for (size_t k = i - look; k < i; ++k) { hi = std::max(hi, c[k].h); lo = std::min(lo, c[k].l); }
                    plain[i] = c[i].c > hi ? 1 : c[i].c < lo ? -1 : 0;
                }
                const ind::Output real = def->compute(c, p.params, 0);
                for (int kind : {99, 98}) {
                    std::vector<double> prm = p.params; prm.push_back(kind);
                    std::string key = "patterns"; for (double v : prm) key += "," + std::to_string(v);
                    ind::Output o = real;
                    std::mt19937_64 rng(j * 1000003ull + (uint64_t)sw * 31 + (uint64_t)(p.params[3] * 10) + (uint64_t)kind * 7919);
                    for (int ln = 2; ln < 8; ++ln) {
                        const auto& rv = real.lines[ln].v;
                        std::vector<double> ctl(rv.size());
                        for (size_t i = 0; i < rv.size(); ++i) ctl[i] = std::isfinite(rv[i]) ? 0.0 : rv[i];
                        std::vector<long> cand;
                        for (size_t i = 0; i < rv.size(); ++i) {
                            if (!(rv[i] == 1 || rv[i] == -1)) continue;
                            cand.clear();
                            const long lo = std::max<long>(0, (long)i - W), hi = std::min<long>((long)rv.size() - 1, (long)i + W);
                            for (long k = lo; k <= hi; ++k) {
                                if (!std::isfinite(rv[k]) || ctl[k] != 0) continue;
                                if (kind == 98 && (plain[k] != (int)rv[i] || std::labs(k - (long)i) <= 2 * sw)) continue;
                                cand.push_back(k);
                            }
                            if (!cand.empty()) ctl[cand[rng() % cand.size()]] = rv[i];
                        }
                        o.lines[ln].v = std::move(ctl);
                    }
                    ev.cache_.emplace(key, std::move(o));
                }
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
                }
            }
            int d = ++done;
            if (d % 25 == 0) fprintf(stderr, "  %d/%zu coins\n", d, coins.size());
        }
        std::lock_guard g(mu);
        for (size_t i = 0; i < agg.size(); ++i) {
            agg[i].n += mine[i].n; agg[i].s += mine[i].s; agg[i].s2 += mine[i].s2; agg[i].w += mine[i].w; agg[i].cs += mine[i].cs; agg[i].nc += mine[i].nc;
        }
    };
    std::vector<std::thread> th;
    for (int k = 0; k < 4; ++k) th.emplace_back(work);
    for (auto& t : th) t.join();
    printf("label\tmonth\tside\tn\tsumR\tsumR2\twins\tclipR\tclipped\n");
    for (size_t v = 0; v < V; ++v)
        for (int m = 0; m < kMonths; ++m)
            for (int sd = 0; sd < 2; ++sd) {
                const Agg& a = agg[(v * kMonths + m) * 2 + sd];
                if (a.n == 0) continue;
                printf("%s\t%d\t%d\t%.0f\t%.4f\t%.4f\t%.0f\t%.4f\t%.0f\n", vars[v].label.c_str(), m, sd, a.n, a.s, a.s2, a.w, a.cs, a.nc);
            }
}
