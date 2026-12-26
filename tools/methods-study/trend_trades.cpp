// Every trade of the app's trend rules (bt::trendStrategies, what the Auto Trader's "Trend rules
// only" scan searches) through the app's own backtest, so each method can be tested as a filter.
//   trend_trades <panel dir> <hours per bar> <out prefix> [threads] [names file] [price factor]
//     ->  <out>.bin, <out>.names.txt; names file: strategies to run instead, one per line, a library
//     strategy's name or a whole strategy as JSON; price factor: every price times this, which changes
//     nothing but where price boxes and Renko bricks fall (grids.py)
#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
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
#include "nlohmann/json.hpp"
#include "backtest/engine.hpp"
#include "backtest/library.hpp"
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
// One row of nine float32 per trade: rule, coin, open hour of the signal bar, entry hour, exit hour,
// side, R after fees and slippage, distance to the stop as a share of the entry, units held.
int main(int argc, char** argv) {
    if (argc < 4) { fprintf(stderr, "usage: trend_trades <panel dir> <hours per bar> <out prefix> [threads] [names file] [price factor]\n"); return 1; }
    const std::string dir = argv[1];
    const int tfH = atoi(argv[2]);
    const std::string out = argv[3];
    const int threads = argc > 4 ? atoi(argv[4]) : 4;
    const double factor = argc > 6 ? atof(argv[6]) : 1.0;
    const float *O = mapNpy(dir + "/o.npy"), *H = mapNpy(dir + "/h.npy"), *L = mapNpy(dir + "/l.npy"), *Cc = mapNpy(dir + "/c.npy"), *Q = mapNpy(dir + "/qv.npy");
    std::vector<Spec> lib;
    if (argc > 5) {
        std::ifstream in(argv[5]);
        for (std::string line; std::getline(in, line);)
            if (std::string err; auto s = line[0] == '{' ? parseSpec(nlohmann::json::parse(line), &err) : libraryStrategy(line)) lib.push_back(std::move(*s));
            else if (!line.empty()) { fprintf(stderr, "no library strategy named %s\n", line.c_str()); return 1; }
    } else {
        lib = trendStrategies();
    }
    {
        FILE* f = fopen((out + ".names.txt").c_str(), "w");
        for (const auto& s : lib) fprintf(f, "%s\t%d\n", s.name.c_str(), s.pyramid.units);
        fclose(f);
    }
    std::vector<std::vector<float>> rows(N);
    std::atomic<size_t> next{0};
    auto work = [&]() {
        for (size_t j; (j = next++) < N;) {
            std::vector<char> liquid(T, 0);
            double sum = 0;
            bool any20 = false;
            for (size_t i = 0; i < T; ++i) {
                float q = Q[i * N + j]; if (std::isfinite(q)) sum += q;
                if (i >= 720) { float q0 = Q[(i - 720) * N + j]; if (std::isfinite(q0)) sum -= q0; }
                liquid[i] = sum >= 600e6; any20 |= liquid[i];
            }
            if (!any20) continue;
            std::vector<Candle> c;
            for (size_t b = 0; b + tfH <= T; b += tfH) {
                Candle k; bool any = false;
                for (size_t i = b; i < b + tfH; ++i) {
                    float o = O[i * N + j], h = H[i * N + j], l = L[i * N + j], cl = Cc[i * N + j], q = Q[i * N + j];
                    if (!std::isfinite(cl) || !(cl > 0)) continue;
                    if (!any) { k.t = T0 + 3600.0 * b; k.o = o; k.h = h; k.l = l; any = true; }
                    k.h = std::max(k.h, (double)h); k.l = std::min(k.l, (double)l); k.c = cl; k.turnover += q;
                }
                if (any) { k.v = k.turnover / k.c; k.o *= factor; k.h *= factor; k.l *= factor; k.c *= factor; c.push_back(k); }
            }
            if (c.size() < 300) continue;
            Evaluator ev(c);
            Config cfg;
            for (size_t s = 0; s < lib.size(); ++s)
                for (const auto& t : run(lib[s], ev, cfg).trades) {
                    const size_t hr = (size_t)((t.entryTime - T0) / 3600.0);
                    if (hr >= T || !liquid[hr]) continue;
                    for (double v : {(double)s, (double)j, (c[t.entrySignalBar].t - T0) / 3600.0, (double)hr, (t.exitTime - T0) / 3600.0,
                                     t.isLong ? 1.0 : -1.0, t.r, std::fabs(t.entry - t.initialStop) / t.entry, (double)t.units})
                        rows[j].push_back((float)v);
                }
        }
    };
    std::vector<std::thread> th;
    for (int k = 0; k < threads; ++k) th.emplace_back(work);
    for (auto& t : th) t.join();
    FILE* f = fopen((out + ".bin").c_str(), "wb");
    size_t n = 0;
    for (const auto& r : rows) { fwrite(r.data(), 4, r.size(), f); n += r.size() / 9; }
    fclose(f);
    fprintf(stderr, "%zu trades of %zu rules\n", n, lib.size());
}
