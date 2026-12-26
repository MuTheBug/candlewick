// The Auto Trader's own scan (cw::bt::runScan with the app's default settings) run as of the first day
// of each past month, and what its choices made in that month. Prices come from scan_server.py.
//   scan_app <http://127.0.0.1:port> <first month> <last month> <every> <offset>      (month 0 is 2020-01)
// Three ways: "trend" (the app's scan of the 55 trend rules), "cloud" (the same scan over the Ichimoku
// TK cross and the Gann HiLo turn with the cloud) and "every" (the app's default: the HiLo turn on
// each of the 20 most traded coins, nothing picked).
// One JSON line per pair that passed the scan: whether it was among those picked, its risk a trade,
// and the trades its strategy opened in the month (entry time, R after fees, slippage and funding,
// long, exit time, entry price, stop).
#include <cstdio>
#include <cstdlib>
#include <string>

#include "app/config.hpp"
#include "auto/auto_trader.hpp"
#include "backtest/engine.hpp"
#include "backtest/lab.hpp"
#include "backtest/library.hpp"
#include "backtest/scanner.hpp"
#include "bybit/rest.hpp"
#include "nlohmann/json.hpp"
using namespace cw;

static long long monthStart(int m) {  // unix time of the first day of month m (0 = 2020-01)
    int y = 2020 + m / 12, mo = m % 12 + 1;
    y -= mo <= 2;
    const int era = y / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400), doy = (153u * static_cast<unsigned>(mo + (mo > 2 ? -3 : 9)) + 2) / 5, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (static_cast<long long>(era) * 146097 + static_cast<long long>(doe) - 719468) * 86400;
}

int main(int argc, char** argv) {
    if (argc < 6) return 1;
    const std::string base = argv[1];
    const int first = std::atoi(argv[2]), last = std::atoi(argv[3]), every = std::atoi(argv[4]), offset = std::atoi(argv[5]);
    const long long dataEnd = monthStart(83);
    for (int m = first; m <= last; ++m) {
        if ((m - first) % every != offset) continue;
        const long long t = monthStart(m), next = monthStart(m + 1), until = std::min(next + 92 * 86400, dataEnd);
        for (const std::string way : {"cloud", "trend", "every"}) {
            Config cfg;
            cfg.autoTrade.rules = way == "every" ? bt::ScanRules::EveryCoin : bt::ScanRules::Trend;
            bt::ScanSettings s = scanSettingsFrom(cfg);
            if (way == "cloud") {
                s.rules = bt::ScanRules::All;
                s.only = {bt::kTkCrossStrategy, bt::kHiLoStrategy};
            }
            s.useAi = s.useNews = false;
            s.threads = 1;
            const auto r = bt::runScan(base + "/asof/" + std::to_string(t), s, ClaudeRequest{}, "", nullptr, {});
            if (!r.error.empty()) std::fprintf(stderr, "month %d %s: %s\n", m, way.c_str(), r.error.c_str());
            int validated = 0;
            for (const auto& p : r.pairs) {
                if (r.everyCoin ? !p.picked : !p.best.result.validated) continue;
                ++validated;
                const Timeframe& tf = kTimeframes[static_cast<size_t>(p.tfIndex)];
                const std::string later = base + "/asof/" + std::to_string(until);
                std::string err;
                const auto c = bt::fetchHistory(later, Category::Linear, p.symbol, tf, 1500 + static_cast<int>((until - t) / tf.seconds), nullptr, &err);
                bt::Config bc = s.bt;
                if (p.ticker.turnover24h < 100e6) bc.slippagePct = std::max(bc.slippagePct, 0.05);
                bc.funding = bybit::Rest(later).fundingHistory(p.symbol, static_cast<int64_t>(c.front().t * 1000), until * 1000, nullptr);
                nlohmann::json trades = nlohmann::json::array();
                bt::Evaluator ev(c);
                for (const auto& x : bt::run(p.best.spec, ev, bc).trades)
                    if (x.entryTime >= static_cast<double>(t) && x.entryTime < static_cast<double>(next)) trades.push_back(nlohmann::json::array({static_cast<long long>(x.entryTime), x.r, x.isLong, static_cast<long long>(x.exitTime), x.entry, x.initialStop}));
                std::printf("%s\n", nlohmann::json{{"m", m}, {"rules", way}, {"symbol", p.symbol}, {"name", p.best.spec.name}, {"tf", tf.label}, {"picked", p.picked},
                                                   {"risk", p.riskPct}, {"skip", p.skipReason}, {"trades", trades}}.dump().c_str());
            }
            std::printf("%s\n", nlohmann::json{{"m", m}, {"rules", way}, {"scanned", r.pairs.size()}, {"passed", validated}}.dump().c_str());
            std::fflush(stdout);
        }
    }
}
