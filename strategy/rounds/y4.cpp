// The app's engine on markets written by strategy/rounds/y4.py: reads each file, decides, writes FILE.out.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>

#include "auto/learned.hpp"

using namespace cw;

int main(int argc, char** argv) {
    const learned::Engines engines = learned::Engines::builtin();
    if (!engines) return std::cerr << "the models cannot be read\n", 1;
    for (int a = 1; a < argc; ++a) {
        std::ifstream f(argv[a], std::ios::binary);
        auto get = [&](auto v) {
            f.read(reinterpret_cast<char*>(&v), sizeof v);
            return v;
        };
        auto column = [&]<class T>(std::vector<T>& x, size_t n) {
            x.resize(n);
            f.read(reinterpret_cast<char*>(x.data()), static_cast<std::streamsize>(n * sizeof(T)));
        };
        learned::Market m;
        m.at = get(0.0);
        const auto n = static_cast<size_t>(get(0)), days = static_cast<size_t>(get(0));
        for (size_t j = 0; j < n; ++j) {
            learned::Coin c;
            c.base.resize(static_cast<size_t>(get(0)));
            f.read(c.base.data(), static_cast<std::streamsize>(c.base.size()));
            c.listed = get(0.0);
            for (auto* x : {&c.close, &c.high, &c.low, &c.turnover, &c.funding, &c.interest, &c.accounts}) column(*x, learned::kHours);
            column(c.premium, learned::kHours / learned::kBar);
            column(c.member, days);
            column(c.wide, days);
            column(c.adv, days);
            m.coins.push_back(std::move(c));
        }
        std::vector<std::vector<double>> book(learned::kReplay + 1);
        for (auto& row : book) column(row, n);
        if (!f) return std::cerr << argv[a] << " is not whole\n", 1;
        const auto t = std::chrono::steady_clock::now();
        const learned::Decision d = learned::decide(m, book, engines, {});
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
        const auto p = learned::forecastsNow(m, engines);
        std::ofstream o(std::string(argv[a]) + ".out", std::ios::binary);
        auto put = [&](double v) { o.write(reinterpret_cast<const char*>(&v), sizeof v); };
        for (const double v : {d.engineScale, d.scale, took, static_cast<double>(d.forecasts), static_cast<double>(d.crowd.used), d.crowd.known, d.crowd.alike, static_cast<double>(d.crowd.odd)}) put(v);
        for (const auto* x : {&d.weights, &d.forecast, &d.vol, &p[0], &p[1], &p[2]})
            for (const double v : *x) put(v);
        for (const auto& x : learned::inputsNow(m, true))
            for (size_t i = 0; i < learned::kInputs2; ++i) put(x.empty() ? NAN : x[i]);
    }
}
