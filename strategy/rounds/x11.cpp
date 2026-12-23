// The app's own download and decision at past moments, against the exchange that x11.py replays.
// usage: x11 URL OUT AT...   writes OUT/AT.json (its targets, and the daily book's of the last days) and OUT/AT.bin (the hours it read); its
// cache stays in $XDG_DATA_HOME
// build: make build/x11
#include <cstdio>
#include <cstdlib>
#include <fstream>

#include <nlohmann/json.hpp>

#include "auto/flow_trader.hpp"
#include "auto/learned.hpp"
#include "bybit/rest.hpp"
#include "core/util.hpp"
#include "net/http.hpp"

using namespace cw;

// The clock stands a minute after the decision (linked with --wrap), and requests need no pause here.
static double gNow = 0;
extern "C" double __wrap__ZN2cw10nowSecondsEv() { return gNow; }
extern "C" double __real__ZN2cw11monoSecondsEv();
extern "C" double __wrap__ZN2cw11monoSecondsEv() { return __real__ZN2cw11monoSecondsEv() * 1000; }

template <class T>
static void put(std::ofstream& o, const std::vector<T>& v) { o.write(reinterpret_cast<const char*>(v.data()), static_cast<std::streamsize>(v.size() * sizeof(T))); }

int main(int argc, char** argv) {
    const std::string url = argv[1], out = argv[2];
    const bybit::Rest rest(url);
    for (int a = 3; a < argc; ++a) {
        gNow = std::atof(argv[a]) + 60;
        const double began = __real__ZN2cw11monoSecondsEv();
        if (httpRequest("GET", url + "/test/now?t=" + std::to_string(static_cast<long>(gNow))).status != 200) return 1;
        const auto d = flow::download(rest, {}, true, nullptr, nullptr);
        echo::Targets t;
        if (d.error.empty()) t = flow::mixTargets(d, {}, {});
        const flow::Book book = d.flow ? flow::targetWeights(*d.flow, {}) : flow::Book{};
        std::ofstream(out + "/" + argv[a] + ".json") << nlohmann::json{{"error", d.error + t.error}, {"failed", d.failed}, {"eligible", t.eligible}, {"scale", t.scale}, {"note", t.note}, {"weights", t.weights}, {"coins", d.flow ? d.flow->coins : std::vector<std::string>{}}, {"book", book.path}};
        std::ofstream o(out + "/" + argv[a] + ".bin", std::ios::binary);
        if (d.hours)
            for (const auto& c : d.hours->coins) {
                put(o, std::vector<double>{static_cast<double>(c.base.size()), c.listed, static_cast<double>(c.member.size())});
                o << c.base;
                for (const auto* x : {&c.close, &c.high, &c.low, &c.turnover, &c.funding, &c.interest, &c.accounts, &c.premium}) put(o, *x);
                put(o, c.member), put(o, c.wide), put(o, c.adv);
            }
        std::printf("%s: %zu targets, %d eligible, %d failed %s, %s, %.0f s\n", argv[a], t.weights.size(), t.eligible, d.failed, (d.error + t.error).c_str(), t.note.c_str(), (__real__ZN2cw11monoSecondsEv() - began));
        std::fflush(stdout);
    }
}
