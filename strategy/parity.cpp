// Reads candles and funding (see parity.py) and prints the weights the app would hold.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>

#include "auto/flow.hpp"

int main(int n_, char** a) {
    std::ifstream in(a[1]);
    const long today = std::stol(a[2]) / 86400;
    std::map<std::string, cw::flow::Days> coins;
    std::string tag, name;
    for (size_t n; in >> tag >> name >> n;) {
        cw::flow::Days d;
        std::vector<cw::Candle> bars(n);
        for (auto& c : bars) in >> c.t >> c.h >> c.l >> c.c >> c.turnover;
        // In two pieces, as the app adds to what it kept from the day before.
        const size_t cut = n > 40 ? n - 9 : n;
        cw::flow::addCandles(d, {bars.begin(), bars.begin() + static_cast<long>(cut)}, today);
        size_t from = cut;  // the last day again, whole
        while (from > 0 && from < n && static_cast<long>(bars[from - 1].t) / 86400 == static_cast<long>(bars[from].t) / 86400) --from;
        cw::flow::addCandles(d, {bars.begin() + static_cast<long>(from), bars.end()}, today);
        d.rows.erase(d.rows.begin(), d.rows.lower_bound(today - cw::flow::kDays));
        in >> tag >> n;
        if (n) d.fundFrom = 0;
        for (double t, r; n--;) {
            in >> t >> r;
            d.fund[static_cast<long>(t) / 86400] += r;
        }
        coins[name] = d;
    }
    const auto p = cw::flow::makePanel(coins, today);
    const auto t0 = std::chrono::steady_clock::now();
    cw::flow::Params prm;  // the caps as the app sets them (paramsFrom in src/auto/flow_trader.cpp)
    const double vol = n_ > 3 ? std::atof(a[3]) : prm.targetVol, grow = std::max(1.0, vol / prm.targetVol);
    prm.targetVol = vol, prm.maxGross *= grow, prm.maxWeight *= grow, prm.maxShort *= grow;
    const auto b = cw::flow::targetWeights(p, prm);
    std::printf("# C++ %.1f s, scale %.3f, %d eligible\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), b.scale, b.eligible);
    for (size_t j = 0; j < p.coins.size(); ++j) std::printf("%s %.17g\n", p.coins[j].c_str(), b.weights[j]);
}
