// The app's Echo + order-flow targets (src/auto/echo.cpp) against live.py's, on real days.
//   live_check <file written by live.py>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

#include "auto/echo.hpp"
#include "core/util.hpp"
using namespace cw;

int main(int, char** argv) {
    std::ifstream in(argv[1]);
    std::string word;
    int runs = 0, coins = 0, held = 0;
    double worst = 0, gross = 0;
    auto num = [&] {
        in >> word;
        return word == "nan" ? kNaN : std::strtod(word.c_str(), nullptr);
    };
    while (in >> word) {
        size_t n = 0, T = 0;
        int lag = 0;
        double t0 = 0;
        in >> n >> T >> lag >> t0;
        echo::Panel p;
        std::vector<double> want;
        for (size_t t = 0; t < T; ++t) p.days.push_back(t0 + static_cast<double>(t) * 86400);
        for (size_t j = 0; j < n; ++j) {
            in >> word;
            p.coins.push_back(word);
            want.push_back(num());
            for (auto* m : {&p.close, &p.qvol, &p.share}) {
                std::vector<double> x(T);
                for (auto& v : x) v = num();
                m->push_back(std::move(x));
            }
        }
        // Volumes that arrive `lag` days late: the newest days are not known yet.
        for (auto& s : p.share)
            for (int i = 0; i < lag; ++i) s[T - 1 - static_cast<size_t>(i)] = kNaN;
        p.shareLag = lag;
        echo::Params prm;
        prm.flow.on = true;
        const echo::Book b = echo::targetWeights(p, prm);
        for (size_t j = 0; j < n; ++j) {
            const double e = std::fabs(b.weights[j] - want[j]);
            if (e > 1e-6 && e > worst) std::printf("  run %d %s: %.6f, live.py %.6f\n", runs, p.coins[j].c_str(), b.weights[j], want[j]);
            worst = std::max(worst, e);
            gross += std::fabs(b.weights[j]);
            held += b.weights[j] != 0;
            if (std::fabs(b.trendPart[j] + b.flowPart[j] - b.weights[j]) > 1e-9) std::printf("  parts of %s do not add up\n", p.coins[j].c_str());
        }
        coins += static_cast<int>(n);
        ++runs;
    }
    std::printf("%d live runs, %d coins each: the largest difference of a target is %.1e (held %d, gross %.2f on average)\n", runs, coins / runs, worst, held / runs,
                gross / runs);
    return worst < 1e-6 ? 0 : 1;
}
