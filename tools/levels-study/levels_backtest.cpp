// Research harness for docs/levels-study.md: Fibonacci clusters and MTF support /
// resistance through the app's own backtest (bt::run), on the 1h panel built by
// tools/echobot-backtest/panel.py, resampled to the bar length asked for.
//
//   levels_backtest <panel dir> <hours per bar: 1, 4 or 24> [max coins] > results.tsv
//
// Every rule runs twice: on the real levels, and on a placebo whose levels are each moved
// by a fixed random 1-3% (levels::FibParams::placebo). The placebo's lines are put into
// the evaluator's indicator cache under a 4th parameter (99), which is why the evaluator's
// private members are opened here: research code only, the app never does this.
// A trade counts only while its market traded 20M+ USDT a day over the last 30 days.
// Output: one row per rule, month (0 = 2020-01) and side (0 long, 1 short) with the trade
// count, the sum of R, of R squared, the wins, the sum of R capped to [-3, +10] and how many
// trades the cap touched.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#include <functional>
#include <optional>
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#include "nlohmann/json.hpp"
#define private public
#include "backtest/engine.hpp"
#undef private
#include "backtest/spec.hpp"
#include "indicators/indicators.hpp"
#include "indicators/levels.hpp"
using namespace cw;
using namespace cw::bt;

static const size_t T = 60624, N = 678;
static const double T0 = 1577836800;
struct Arr { const float* p; };
static const float* mapNpy(const std::string& f) {
  int fd = open(f.c_str(), O_RDONLY); size_t sz = lseek(fd, 0, SEEK_END);
  const char* m = (const char*)mmap(nullptr, sz, PROT_READ, MAP_PRIVATE, fd, 0);
  uint16_t hl; memcpy(&hl, m + 8, 2); return (const float*)(m + 10 + hl);
}
Operand P(const char* field, int shift = 0) { Operand o; o.kind = Operand::Kind::Price; o.field = field; o.shift = shift; return o; }
Operand I(const char* id, std::vector<double> params, int line = 0, int shift = 0) { Operand o; o.kind = Operand::Kind::Indicator; o.id = id; o.params = std::move(params); o.line = line; o.shift = shift; return o; }
Operand V(double v) { Operand o; o.kind = Operand::Kind::Value; o.value = v; return o; }
Condition C(Operand l, Op op, Operand r) { return {std::move(l), op, std::move(r)}; }

struct PSet { const char* id; std::vector<double> params; std::string name; };
struct Var { Spec s; int pset; bool placebo; std::string label; };

struct Agg { double n = 0, s = 0, s2 = 0, w = 0, nl = 0, sl = 0, cs = 0, nc = 0; };
static const int kMonths = 84;
int monthOf(double t) { long long d = (long long)std::floor(t / 86400.0); // civil
  long long z = d + 719468; long long era = (z >= 0 ? z : z - 146096) / 146097; unsigned doe = z - era * 146097;
  unsigned yoe = (doe - doe/1460 + doe/36524 - doe/146096) / 365; unsigned doy = doe - (365*yoe + yoe/4 - yoe/100);
  unsigned mp = (5*doy + 2)/153; unsigned m = mp < 10 ? mp + 3 : mp - 9; long long y = yoe + era*400 + (m <= 2);
  return (int)((y - 2020) * 12 + (m - 1)); }

int main(int argc, char** argv) {
  std::string dir = argv[1];
  int tfH = atoi(argv[2]);  // bar length in hours: 1, 4, 24
  int maxCoins = argc > 3 ? atoi(argv[3]) : 10000;
  const float *O = mapNpy(dir + "/o.npy"), *H = mapNpy(dir + "/h.npy"), *L = mapNpy(dir + "/l.npy"), *Cc = mapNpy(dir + "/c.npy"), *Q = mapNpy(dir + "/qv.npy");
  std::vector<PSet> ps = {
    {"fibcluster", {3, 0.25, 3}, "fib3"}, {"fibcluster", {4, 0.25, 3}, "fib4"},
    {"mtfsr", {2, 0.25, 8}, "mtf2"}, {"mtfsr", {3, 0.25, 8}, "mtf3"}, {"mtfsr", {4, 0.25, 8}, "mtf4"}};
  std::vector<Var> vars;
  for (int pi = 0; pi < (int)ps.size(); ++pi)
   for (int plc = 0; plc < 2; ++plc)
    for (int kind : {4, 5})
     for (int trend : {0, 1})
      for (int st = 0; st < 3; ++st)
       for (double tr : {1.5, 2.5}) {
         Spec s; std::vector<double> prm = ps[pi].params; if (plc) prm.push_back(99);
         Operand sig = I(ps[pi].id, prm, kind);
         s.entryLong.conditions.push_back(C(sig, Op::Gt, V(0.5)));
         s.entryShort.conditions.push_back(C(sig, Op::Lt, V(-0.5)));
         if (trend) { s.entryLong.conditions.push_back(C(P("close"), Op::Gt, I("ema", {200})));
                      s.entryShort.conditions.push_back(C(P("close"), Op::Lt, I("ema", {200}))); }
         if (st == 0) s.stop = {StopRule::Type::Atr, 1.0, 14};
         else if (st == 1) s.stop = {StopRule::Type::Atr, 1.5, 14};
         else s.stop = {StopRule::Type::Swing, 0.2, 3};
         s.target = {TargetRule::Type::R, tr, 14};
         char b[200]; snprintf(b, sizeof b, "%s %s %s %s %s %.1fR", ps[pi].name.c_str(), plc ? "PLACEBO" : "real", kind == 4 ? "bounce" : "break", trend ? "ema200" : "-", st == 0 ? "atr1" : st == 1 ? "atr1.5" : "swing3", tr);
         s.name = b;
         vars.push_back({s, pi, plc == 1, b});
       }
  const size_t V = vars.size();
  // aggregates: [var][month][side]
  std::vector<Agg> agg(V * kMonths * 2);
  std::mutex mu;
  std::atomic<int> next{0}; std::atomic<int> done{0};
  std::vector<int> coins;
  for (size_t j = 0; j < N; ++j) {
    double best = 0, sum = 0; size_t cnt = 0;
    for (size_t i = 0; i < T; ++i) { float q = Q[i*N+j]; if (std::isfinite(q)) { sum += q; ++cnt; } if (i >= 720) { float q0 = Q[(i-720)*N+j]; if (std::isfinite(q0)) sum -= q0; } best = std::max(best, sum); }
    if (best >= 600e6) coins.push_back(j);
  }
  if ((int)coins.size() > maxCoins) coins.resize(maxCoins);
  fprintf(stderr, "coins liquid at some point: %zu, vars %zu\n", coins.size(), V);
  auto work = [&]() {
    std::vector<Agg> mine(V * kMonths * 2);
    for (;;) {
      int ci = next++; if (ci >= (int)coins.size()) break;
      size_t j = coins[ci];
      // liquidity per hour: trailing 30-day turnover >= 600M
      std::vector<char> liquid(T, 0); double sum = 0;
      for (size_t i = 0; i < T; ++i) { float q = Q[i*N+j]; if (std::isfinite(q)) sum += q; if (i >= 720) { float q0 = Q[(i-720)*N+j]; if (std::isfinite(q0)) sum -= q0; } liquid[i] = sum >= 600e6; }
      std::vector<Candle> c;
      size_t step = tfH;
      for (size_t b = 0; b + step <= T; b += step) {
        Candle k; bool any = false;
        for (size_t i = b; i < b + step; ++i) {
          float o = O[i*N+j], h = H[i*N+j], l = L[i*N+j], cl = Cc[i*N+j], q = Q[i*N+j];
          if (!std::isfinite(cl) || !(cl > 0)) continue;
          if (!any) { k.t = T0 + 3600.0 * b; k.o = o; k.h = h; k.l = l; any = true; }
          k.h = std::max(k.h, (double)h); k.l = std::min(k.l, (double)l); k.c = cl; k.turnover += q;
        }
        if (any) { k.v = k.turnover / k.c; c.push_back(k); }
      }
      if (c.size() < 300) { ++done; continue; }
      Evaluator ev(c);
      // placebo outputs injected under the 4th param 99
      for (auto& p : ps) {
        std::vector<double> prm = p.params; prm.push_back(99);
        std::string key = p.id; for (double v : prm) key += "," + std::to_string(v);
        levels::Out lo;
        if (std::string(p.id) == "fibcluster") { levels::FibParams fp; fp.minHits = (int)p.params[0]; fp.zoneAtr = p.params[1]; fp.legs = (int)p.params[2]; fp.placebo = 7; lo = levels::fibClusters(c, fp); }
        else { levels::MtfParams mp; mp.minStrength = p.params[0]; mp.zoneAtr = p.params[1]; mp.pivots = (int)p.params[2]; mp.placebo = 7; lo = levels::mtfLevels(c, mp); }
        // same drawing as the registry: reuse the real one's layout
        ind::Output o = ind::find(p.id)->compute(c, p.params, 0);
        o.lines[0].v = lo.resHi; o.lines[1].v = lo.resLo; o.lines[2].v = lo.supHi; o.lines[3].v = lo.supLo;
        o.lines[4].v = lo.bounce; o.lines[5].v = lo.breakout; o.lines[6].v = lo.supStrength; o.lines[7].v = lo.resStrength;
        ev.cache_.emplace(key, std::move(o));
      }
      Config cfg;
      for (size_t v = 0; v < V; ++v) {
        Result r = run(vars[v].s, ev, cfg);
        for (const auto& t : r.trades) {
          size_t hr = (size_t)((t.entryTime - T0) / 3600.0);
          if (hr >= T || !liquid[hr]) continue;
          int m = monthOf(t.entryTime); if (m < 0 || m >= kMonths) continue;
          Agg& a = mine[(v * kMonths + m) * 2 + (t.isLong ? 0 : 1)];
          a.n += 1; a.s += t.r; a.s2 += t.r * t.r; a.w += t.r > 0; double rc = std::clamp(t.r, -3.0, 10.0); a.cs += rc; a.nc += rc != t.r;
        }
      }
      int d = ++done; if (d % 20 == 0) fprintf(stderr, "  %d/%zu coins\n", d, coins.size());
    }
    std::lock_guard g(mu);
    for (size_t i = 0; i < agg.size(); ++i) { agg[i].n += mine[i].n; agg[i].s += mine[i].s; agg[i].s2 += mine[i].s2; agg[i].w += mine[i].w; agg[i].cs += mine[i].cs; agg[i].nc += mine[i].nc; }
  };
  std::vector<std::thread> th; for (int k = 0; k < 4; ++k) th.emplace_back(work); for (auto& t : th) t.join();
  // output raw monthly aggregates as TSV: var label, month, side, n, sumR, sumR2, wins
  printf("label\tmonth\tside\tn\tsumR\tsumR2\twins\tclipR\tclipped\n");
  for (size_t v = 0; v < V; ++v) for (int m = 0; m < kMonths; ++m) for (int sd = 0; sd < 2; ++sd) {
    const Agg& a = agg[(v * kMonths + m) * 2 + sd]; if (a.n == 0) continue;
    printf("%s\t%d\t%d\t%.0f\t%.4f\t%.4f\t%.0f\t%.4f\t%.0f\n", vars[v].label.c_str(), m, sd, a.n, a.s, a.s2, a.w, a.cs, a.nc);
  }
}
