// Research harness for docs/tuning-study.md: every library strategy of the app (bt::libraryStrategies)
// through the app's own backtest (bt::run, with its fees and slippage) on every coin of the 1h
// panel built by tools/echobot-backtest/panel.py, resampled to the bar length asked for.
//
//   library_scan <panel dir> <hours per bar: 1, 4 or 24> <out prefix> [max coins] [threads]
//
// Writes <out>.npy, float32 of shape (strategies, coins, months, 6): per strategy, coin and month
// (0 = 2020-01) of entry the trades, sum of R, sum of R^2, long trades, long sum of R and wins,
// with R capped to [-3, +10]; and <out>.names.txt, the strategies in order. A trade counts only
// while its market traded 20M+ USDT a day over the last 30 days. Funding is not charged.
// The walk-forward analysis (walkforward.py) chooses strategies on past months only.
#include <algorithm>
#include <atomic>
#include <chrono>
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
static const int kMonths = 84;
static const float* mapNpy(const std::string& f) {
    int fd = open(f.c_str(), O_RDONLY);
    size_t sz = lseek(fd, 0, SEEK_END);
    const char* m = (const char*)mmap(nullptr, sz, PROT_READ, MAP_PRIVATE, fd, 0);
    uint16_t hl;
    memcpy(&hl, m + 8, 2);
    return (const float*)(m + 10 + hl);
}
int monthOf(double t) {
    long long d = (long long)std::floor(t / 86400.0);
    long long z = d + 719468; long long era = (z >= 0 ? z : z - 146096) / 146097; unsigned doe = z - era * 146097;
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365; unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153; unsigned m = mp < 10 ? mp + 3 : mp - 9; long long y = yoe + era * 400 + (m <= 2);
    return (int)((y - 2020) * 12 + (m - 1));
}

// Cells: strategy x coin x month x {trades, sum R, sum R^2, long trades, long sum R, wins}, R capped
// to [-3, +10] (data glitches).
static const int kF = 6;

int main(int argc, char** argv) {
    if (argc < 4) { fprintf(stderr, "usage: library_scan <panel dir> <hours per bar> <out prefix> [max coins] [threads]\n"); return 1; }
    std::string dir = argv[1];
    int tfH = atoi(argv[2]);
    std::string out = argv[3];
    int maxCoins = argc > 4 ? atoi(argv[4]) : 10000;
    int threads = argc > 5 ? atoi(argv[5]) : 4;
    const float *O = mapNpy(dir + "/o.npy"), *H = mapNpy(dir + "/h.npy"), *L = mapNpy(dir + "/l.npy"), *Cc = mapNpy(dir + "/c.npy"), *Q = mapNpy(dir + "/qv.npy");
    const std::vector<Spec> lib = libraryStrategies();
    const size_t S = lib.size();
    {
        FILE* f = fopen((out + ".names.txt").c_str(), "w");
        for (const auto& s : lib) fprintf(f, "%s\t%d\n", s.name.c_str(), s.pyramid.units);
        fclose(f);
    }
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
    fprintf(stderr, "coins %zu, strategies %zu, %dh bars\n", coins.size(), S, tfH);
    std::vector<float> cells(S * N * kMonths * kF, 0.0f);
    auto at = [&](size_t s, size_t j, int m) { return &cells[((s * N + j) * kMonths + m) * kF]; };
    std::atomic<int> next{0}, done{0};
    auto t0 = std::chrono::steady_clock::now();
    auto work = [&]() {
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
            if (c.size() >= 300) {
                Evaluator ev(c);
                Config cfg;
                for (size_t s = 0; s < S; ++s) {
                    Result r = run(lib[s], ev, cfg);
                    for (const auto& t : r.trades) {
                        size_t hr = (size_t)((t.entryTime - T0) / 3600.0);
                        if (hr >= T || !liquid[hr]) continue;
                        int m = monthOf(t.entryTime);
                        if (m < 0 || m >= kMonths) continue;
                        float* a = at(s, j, m);
                        const double rc = std::clamp(t.r, -3.0, 10.0);
                        a[0] += 1; a[1] += rc; a[2] += rc * rc;
                        if (t.isLong) { a[3] += 1; a[4] += rc; }
                        a[5] += t.r > 0;
                    }
                }
            }
            int d = ++done;
            if (d % 20 == 0) {
                double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
                fprintf(stderr, "  %d/%zu coins, %.0f s\n", d, coins.size(), sec);
            }
        }
    };
    std::vector<std::thread> th;
    for (int k = 0; k < threads; ++k) th.emplace_back(work);
    for (auto& t : th) t.join();
    // A plain .npy: float32, shape (strategies, coins, months, fields).
    std::string hdr = "{'descr': '<f4', 'fortran_order': False, 'shape': (" + std::to_string(S) + ", " + std::to_string(N) + ", " +
                      std::to_string(kMonths) + ", " + std::to_string(kF) + "), }";
    while ((10 + hdr.size() + 1) % 64) hdr += ' ';
    hdr += '\n';
    FILE* f = fopen((out + ".npy").c_str(), "wb");
    fwrite("\x93NUMPY\x01\x00", 1, 8, f);
    uint16_t hl = (uint16_t)hdr.size();
    fwrite(&hl, 2, 1, f);
    fwrite(hdr.data(), 1, hdr.size(), f);
    fwrite(cells.data(), sizeof(float), cells.size(), f);
    fclose(f);
    fprintf(stderr, "wrote %s.npy\n", out.c_str());
}
