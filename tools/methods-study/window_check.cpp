// Does a rule say the same on the live trader's window as on the whole history? The Auto Trader
// evaluates its strategies on the last 1000 to 1500 closed bars, and that window's first bar moves; a
// rule that counts from the first bar it sees (boxes, bricks) could then trade something else than its
// backtest did. For every 5th bar of a coin, this compares the last bar's signal and state read from a
// window with the same bar's from the whole history.
//   window_check <panel dir> <hours per bar> <coins> <window bars>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "indicators/indicators.hpp"
#include "indicators/methods.hpp"
using namespace cw;

static const size_t T = 60624, N = 678;
static const float* mapNpy(const std::string& f) {
    const int fd = open(f.c_str(), O_RDONLY);
    const size_t sz = static_cast<size_t>(lseek(fd, 0, SEEK_END));
    const char* m = static_cast<const char*>(mmap(nullptr, sz, PROT_READ, MAP_PRIVATE, fd, 0));
    uint16_t hl;
    std::memcpy(&hl, m + 8, 2);
    return reinterpret_cast<const float*>(m + 10 + hl);
}

struct Read {
    std::vector<double> signal, state;
};
static std::vector<Read> rules(const std::vector<Candle>& c) {
    std::vector<Read> r;
    const auto t = ind::ichimoku(c, 9, 26, 52);
    std::vector<double> side(c.size());
    for (size_t i = 0; i < c.size(); ++i) side[i] = t.tenkan[i] > t.kijun[i] ? 1 : t.tenkan[i] < t.kijun[i] ? -1 : 0;
    r.push_back({methods::tkCross(c, 9, 26, 52, 25).signal, side});
    const auto p = methods::marketProfile(c);
    r.push_back({p.acceptance.signal, p.poc});
    const auto h = methods::hilo(c, 20);
    r.push_back({h.state, h.state});
    auto e = methods::effort(c, 1.5, 10);
    for (double& v : e.pressure) v = v > 0 ? 1 : -1;
    r.push_back({e.effort.signal, e.pressure});
    const auto f = methods::pointFigure(c, 0.5);
    r.push_back({f.doubleTop.signal, f.state});
    r.push_back({f.tripleTop.signal, f.state});
    const auto b = methods::bricks(c, 1.0);
    r.push_back({b.breakout.signal, b.state});
    const auto k = methods::pitchfork(c, 12, true);
    r.push_back({k.hagopian.signal, k.median});
    const auto s = methods::structure(c, 10);
    r.push_back({s.choch.signal, s.state});
    return r;
}

int main(int argc, char** argv) {
    if (argc < 5) return 1;
    const std::string dir = argv[1];
    const size_t tf = static_cast<size_t>(std::atoi(argv[2])), coins = static_cast<size_t>(std::atoi(argv[3])), window = static_cast<size_t>(std::atoi(argv[4]));
    const float *O = mapNpy(dir + "/o.npy"), *H = mapNpy(dir + "/h.npy"), *L = mapNpy(dir + "/l.npy"), *C = mapNpy(dir + "/c.npy"), *Q = mapNpy(dir + "/qv.npy");
    const char* names[] = {"Ichimoku TK cross", "Market profile acceptance", "Gann HiLo", "VSA effort", "P&F double top", "P&F triple top", "Renko breakout", "Hagopian", "CHoCH"};
    constexpr size_t K = std::size(names);
    long n = 0, sig[K] = {}, wrong[K] = {}, missed[K] = {}, state[K] = {};
    std::mutex mu;
    std::atomic<size_t> next{0};
    auto work = [&] {
        for (size_t q; (q = next++) < coins;) {
            const size_t j = q * (N / coins);
            std::vector<Candle> c;
            for (size_t i = 0; i + tf <= T; i += tf) {
                Candle k;
                k.t = 1577836800.0 + 3600.0 * static_cast<double>(i);
                bool ok = false;
                for (size_t h = i; h < i + tf; ++h) {
                    const size_t z = h * N + j;
                    if (!std::isfinite(C[z]) || !(C[z] > 0)) continue;
                    if (!ok) k.o = O[z], k.h = H[z], k.l = L[z], ok = true;
                    k.h = std::max<double>(k.h, H[z]), k.l = std::min<double>(k.l, L[z]), k.c = C[z];
                    k.turnover += Q[z];
                }
                if (!ok) continue;
                k.v = k.turnover / k.c;
                c.push_back(k);
            }
            if (c.size() < window + 1500) continue;
            const auto full = rules(c);
            long n1 = 0, s1[K] = {}, w1[K] = {}, m1[K] = {}, t1[K] = {};
            for (size_t i = window + 500; i < c.size(); i += 5) {
                const auto part = rules(std::vector<Candle>(c.begin() + static_cast<long>(i + 1 - window), c.begin() + static_cast<long>(i + 1)));
                ++n1;
                for (size_t r = 0; r < K; ++r) {
                    const double a = full[r].signal[i], b = part[r].signal.back(), x = full[r].state[i], y = part[r].state.back();
                    s1[r] += a != 0;
                    m1[r] += a != 0 && b != a;   // the history's signal is not in the window
                    w1[r] += b != 0 && b != a;   // the window's signal is not in the history
                    t1[r] += !(x == y || (std::isnan(x) && std::isnan(y)) || std::fabs(x - y) < 1e-9 * std::fabs(x));
                }
            }
            std::lock_guard lock(mu);
            n += n1;
            for (size_t r = 0; r < K; ++r) sig[r] += s1[r], wrong[r] += w1[r], missed[r] += m1[r], state[r] += t1[r];
        }
    };
    std::vector<std::thread> th;
    for (int k = 0; k < 4; ++k) th.emplace_back(work);
    for (auto& t : th) t.join();
    std::printf("%zuh bars, windows of %zu bars, %ld bars read\n", tf, window, n);
    for (size_t r = 0; r < K; ++r)
        std::printf("  %-26s %6ld signals: %5.1f%% missing from the window, %5.1f%% only in the window; another state on %5.2f%% of bars\n", names[r], sig[r],
                    100.0 * static_cast<double>(missed[r]) / std::max(1L, sig[r]), 100.0 * static_cast<double>(wrong[r]) / std::max(1L, sig[r]),
                    100.0 * static_cast<double>(state[r]) / std::max(1L, n));
}
