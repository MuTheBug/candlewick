// The app's engine on real history, for z61.py.
// z61 live URL OUT AT...    the app's own download and decision at past moments, against the exchange z61.py replays: OUT/AT.json (its targets
//                           and its daily book) and OUT/AT.bin (the hours it read); its caches stay in $XDG_DATA_HOME. AT with an e behind it:
//                           three minutes before that full hour
// z61 window FILE OUT       the engine on a window packed by z61.py: OUT.x (readings of some hours), OUT.p (forecasts of all), OUT.c (correlations),
//                           OUT.w (positions from the forecasts in FILE), OUT.l (the same at Max and Extreme), OUT.o (from its own)
// build: make build/z61
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

#include <nlohmann/json.hpp>

#include "auto/flow_trader.hpp"
#include "auto/learned.hpp"
#include "auto/learned_parts.hpp"
#include "bybit/rest.hpp"
#include "core/util.hpp"
#include "net/http.hpp"

using namespace cw;
using namespace cw::learned;

// The clock stands a minute after the full hour or three before it (linked with --wrap), and requests need no pause here.
static double gNow = 0;
extern "C" double __wrap__ZN2cw10nowSecondsEv() { return gNow; }
extern "C" double __real__ZN2cw11monoSecondsEv();
extern "C" double __wrap__ZN2cw11monoSecondsEv() { return __real__ZN2cw11monoSecondsEv() * 1000; }
static double clock_() { return __real__ZN2cw11monoSecondsEv(); }

template <class T>
static void put(std::ofstream& o, const std::vector<T>& v) { o.write(reinterpret_cast<const char*>(v.data()), static_cast<std::streamsize>(v.size() * sizeof(T))); }
template <class T>
static void put(std::ofstream& o, const T& v) { o.write(reinterpret_cast<const char*>(&v), sizeof v); }

// The most memory it had in use so far, in MB. Not getrusage(): that also counts what the program that started it had.
static long most() {
    std::ifstream f("/proc/self/status");
    for (std::string l; std::getline(f, l);)
        if (l.rfind("VmHWM:", 0) == 0) return std::atol(l.c_str() + 6) / 1024;
    return 0;
}

static int live(int argc, char** argv) {
    const std::string url = argv[2], out = argv[3];
    const bybit::Rest rest(url);
    for (int a = 4; a < argc; ++a) {
        const bool early = std::string(argv[a]).back() == 'e';
        gNow = std::atof(std::string(argv[a], std::strlen(argv[a]) - early).c_str()) + (early ? -180 : 60);
        double began = clock_();
        if (httpRequest("GET", url + "/test/now?t=" + std::to_string(static_cast<long>(gNow))).status != 200) return 1;
        const auto d = flow::download(rest, {}, true, nullptr, nullptr);
        const double took = clock_() - began;
        began = clock_();
        echo::Targets t;
        if (d.error.empty()) t = flow::mixTargets(d, {}, {});
        const flow::Book book = d.flow ? flow::targetWeights(*d.flow, {}) : flow::Book{};
        std::ofstream(out + "/" + argv[a] + ".json") << nlohmann::json{{"error", d.error + t.error}, {"failed", d.failed}, {"eligible", t.eligible}, {"scale", t.scale}, {"note", t.note}, {"weights", t.weights}, {"coins", d.flow ? d.flow->coins : std::vector<std::string>{}}, {"book", book.path}, {"lastDay", d.flow ? d.flow->days.back() : 0.}};
        if (d.hours) {
            std::ofstream o(out + "/" + argv[a] + ".bin", std::ios::binary);
            o << (d.hours->early ? "CWPORT02" : "CWPORT01");
            put(o, static_cast<int64_t>(d.hours->at)), put(o, static_cast<uint32_t>(d.hours->coins.size())), put(o, static_cast<uint32_t>(d.hours->hours()));
            for (const auto& c : d.hours->coins) {
                put(o, static_cast<uint8_t>(c.base.size()));
                o << c.base;
                for (const auto* x : {&c.close, &c.high, &c.low, &c.turnover, &c.funding, &c.interest, &c.accounts, &c.premium}) put(o, *x);
                put(o, c.top), put(o, c.member), put(o, c.adv), put(o, c.listed);
            }
        }
        std::printf("%s: %zu targets, %d eligible, %d failed %s, %s, read in %.0f s with %zu new forecasts, decided in %.1f s, at most %ld MB of memory so far\n", argv[a], t.weights.size(), t.eligible, d.failed, (d.error + t.error).c_str(), t.note.c_str(), took,
                    d.forecasts ? d.forecasts->made : 0, clock_() - began, most());
        std::fflush(stdout);
    }
    return 0;
}

static std::string all;
static size_t at = 0;
template <class T>
static T get() {
    T v;
    std::memcpy(&v, all.data() + at, sizeof v);
    at += sizeof v;
    return v;
}
template <class T>
static std::vector<T> col(size_t n) {
    std::vector<T> v(n);
    std::memcpy(v.data(), all.data() + at, n * sizeof(T));
    at += n * sizeof(T);
    return v;
}

// `window FILE OUT [FULL PLAIN]`: with other models than the app's, from files of learn3.py.
static int window(int argc, char** argv) {
    {
        std::ifstream f(argv[2], std::ios::binary);
        all.assign(std::istreambuf_iterator<char>(f), {});
    }
    at = 8;
    Market m;
    m.early = all[7] == '2';
    m.at = static_cast<double>(get<int64_t>());
    const uint32_t N = get<uint32_t>(), n = get<uint32_t>();
    const size_t days = (n + 23) / 24, rows = decisions(m);
    for (uint32_t j = 0; j < N; ++j) {
        Coin k;
        const size_t l = get<uint8_t>();
        k.base = all.substr(at, l);
        at += l;
        for (auto* x : {&k.close, &k.high, &k.low, &k.turnover, &k.funding, &k.interest, &k.accounts}) *x = col<float>(n);
        k.premium = col<float>(n / 4);
        k.top = get<float>();
        k.member = col<char>(days);
        k.adv = col<double>(days);
        k.listed = get<double>();
        m.coins.push_back(std::move(k));
    }
    std::vector<std::vector<float>> given(N, std::vector<float>(rows));
    for (size_t t = 0; t < rows; ++t)
        for (size_t j = 0; j < N; ++j) given[j][t] = get<float>();
    std::vector<std::vector<double>> book;
    for (int d = 0; d <= kBack; ++d) book.push_back(col<double>(N));
    std::printf("%u coins, %u hours, they fit: %d, read %zu of %zu\n", N, n, parts::fits(m), at, all.size());
    const std::string out = argv[3];
    double t0 = clock_();
    const auto lap = [&] { return std::exchange(t0, clock_()) - clock_(); };
    {
        std::ofstream f(out + ".x", std::ios::binary);
        const parts::Tide tide(m);
        for (const size_t a : {static_cast<size_t>(n - 1440), static_cast<size_t>(n - 700), static_cast<size_t>(n - 3)}) {
            const auto t = parts::readings(m, tide, a, std::min<size_t>(a + 3, n));
            for (size_t h = 0; h < t.hours.size(); ++h)
                for (size_t q = 0; q < t.hours[h].coin.size(); ++q) {
                    put(f, static_cast<uint32_t>(a + h)), put(f, static_cast<uint32_t>(t.hours[h].coin[q]));
                    f.write(reinterpret_cast<const char*>(t.hours[h].row[q]), 4 * kReadings);
                }
        }
    }
    std::printf("readings of 9 hours: %.2f s\n", -lap());
    const auto models = [](const char* path) {
        std::ifstream f(path, std::ios::binary);
        return Models::parse(std::string(std::istreambuf_iterator<char>(f), {}));
    };
    const Engines e = argc > 5 ? Engines{models(argv[4]), models(argv[5])} : Engines::builtin();
    if (!e) return 1;
    std::remove((out + ".mem").c_str());
    {   // hour by hour, as it runs
        Memory memory;
        for (size_t back = 5; back-- > 0;) {
            Market then = m;
            then.at -= static_cast<double>(back) * 3600;
            if (then.first() != m.first()) continue;  // the day before: its window starts a day earlier
            for (Coin& k : then.coins) {
                for (auto* x : {&k.close, &k.high, &k.low, &k.turnover, &k.funding, &k.interest, &k.accounts}) x->resize(n - back);
                k.premium.resize((n - back) / kBar);
                k.member.resize((n - back + 23) / 24), k.adv.resize((n - back + 23) / 24);
            }
            lap();
            const auto f = forecasts(then, e, memory, "host");
            if (!f) return 1;
            std::printf("%zu hours before: %.2f s, %zu made, %u lessons of the networks\n", back, -lap(), f->made, f->steps);
        }
    }
    Memory memory(out + ".mem");
    const auto f = forecasts(m, e, memory, "host");
    std::printf("forecasts: %.2f s, %zu made, open interest used %d, known %.3f, alike %.3f, %d odd\n", -lap(), f->made, f->crowd.used, f->crowd.known, f->crowd.alike, f->crowd.odd);
    const auto again = forecasts(m, e, memory, "host");
    std::printf("again: %.3f s, %zu made\n", -lap(), again->made);
    {
        Memory other(out + ".mem");
        const auto g = forecasts(m, e, other, "host");
        size_t bad = 0;
        for (size_t j = 0; j < N; ++j)
            for (size_t t = 0; t < rows; ++t) bad += !(g->full[j][t] == f->full[j][t] || (std::isnan(g->full[j][t]) && std::isnan(f->full[j][t])));
        std::printf("from the file: %.3f s, %zu made, %zu different\n", -lap(), g->made, bad);
    }
    {
        std::ofstream o(out + ".p", std::ios::binary);
        for (const auto* x : {&f->full, &f->plain})
            for (size_t t = 0; t < rows; ++t)
                for (size_t j = 0; j < N; ++j) put(o, (*x)[j][t]);
        std::ofstream c(out + ".c", std::ios::binary);
        for (const auto& d : f->days) {
            put(c, static_cast<uint32_t>(d.coin.size()));
            for (const size_t j : d.coin) put(c, static_cast<uint32_t>(j));
            put(c, *d.c);
        }
    }
    Forecasts g = *f;
    g.full = given;
    g.crowd.used = true;
    lap();
    const Decision d = decide(m, g, book, Limits{});
    std::printf("decision: %.3f s, gross %.4f, risk %.4f, expected %.4f, %d forecasts\n", -lap(), d.gross.back(), d.risk, d.expected, d.forecasts);
    std::ofstream w(out + ".w", std::ios::binary), o(out + ".o", std::ios::binary);
    put(w, d.weights), put(w, d.gross);
    std::ofstream l(out + ".l", std::ios::binary);
    for (const double vol : {kMaxVol, kMostVol}) {
        lap();
        const Decision x = decide(m, g, book, limitsFor(vol));
        std::printf("at %.1f: %.3f s, gross %.4f, risk %.4f, price %.4f\n", vol, -lap(), x.gross.back(), x.risk, x.price);
        put(l, x.weights), put(l, x.gross), put(l, x.price);
    }
    Limits size = limitsFor(kMaxVol);
    size.pricePace = 0;
    const Decision own = decide(m, *f, book, Limits{}), twice = decide(m, *f, book, size);
    put(o, own.weights);
    double off = 0;
    for (size_t j = 0; j < N; ++j) off = std::max(off, std::fabs(twice.weights[j] - 2 * own.weights[j]));
    std::printf("from its own forecasts: gross %.3f, risk %.4f; at twice the risk off from twice the positions by %.1e\n", own.gross.back(), own.risk, off);
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 4 && std::strcmp(argv[1], "live") == 0) return live(argc, argv);
    if ((argc == 4 || argc == 6) && std::strcmp(argv[1], "window") == 0) return window(argc, argv);
    std::printf("usage: z61 live URL OUT AT... | window FILE OUT\n");
    return 2;
}
