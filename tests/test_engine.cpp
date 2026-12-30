// The app's engine end to end against the simulated exchange (android/tools/fake_bybit.py), on
// the paper account: an update from a version with the old strategies, then the new one's life.
// Run by tests/test_engine.sh, one process per app start: test_engine DIR before|update|resume|stopped|early
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <thread>

#include <nlohmann/json.hpp>

#include "auto/flow_trader.hpp"
#include "auto/learned.hpp"
#include "bybit/rest.hpp"
#include "core/util.hpp"
#include "engine/engine.hpp"
#include "net/http.hpp"

using cw::Engine;
using nlohmann::json;

static int failed = 0, checks = 0;
#define CHECK(x) (++checks, (x) ? void() : (++failed, void(std::printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #x))))

static json call(json j) { return json::parse(Engine::get().call(j.dump())); }
static json op(const char* name, json j = json::object()) {
    j["op"] = name;
    return call(j);
}
static bool until(double seconds, const std::function<bool()>& f) {
    for (double t = 0; t < seconds; t += 0.1) {
        if (f()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return f();
}
static bool holds(const json& list, const std::string& symbol) {
    for (const auto& p : list)
        if (p.value("symbol", "") == symbol) return true;
    return false;
}

// A short of its own in a coin the user does not trade.
static std::string shortOf(const json& list) {
    for (const auto& p : list)
        if (p.value("qty", 0.0) < 0 && p.value("symbol", "") != "ETHUSDT") return p.value("symbol", "");
    return "";
}

// Prices arrive a moment after the start: tried again until the position is there.
static bool trade(const std::string& symbol, const char* side) {
    return until(20, [&] {
        const json r = op("order", {{"symbol", symbol}, {"side", side}, {"usdt", 250}});
        until(2, [&] { return !r.contains("ticket") || op("orderResult", {{"ticket", r["ticket"]}}).value("done", false); });
        return holds(op("state")["positions"], symbol);
    });
}

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    const std::string dir = argv[1], step = argv[2], data = dir + "/data/candlewick/";
    if (step == "update") {
        // What version 0.20.0 leaves behind: traders that were on, and trades they had open.
        cw::writeFile(data + "keep_running.json", R"({"env":0,"scanPairs":true})");
        cw::writeFile(data + "odds_keep_running.json", R"({"env":0})");
        cw::writeFile(data + "echo_keep_running.json", R"({"env":0})");
        cw::writeFile(data + "auto_state_paper.json", R"({"slots":[{"symbol":"DOGEUSDT","open":{"active":true}},{"symbol":"XRPUSDT","open":{"active":false}}]})");
        cw::writeFile(data + "compare_keep_running.json", R"({"since":1})");  // of the paper comparison, until 0.24.0
        cw::writeFile(data + "echo_state_paper.json", R"({"holdings":{"BTCUSDT":{"qty":0.002},"LINKUSDT":{"qty":3}}})");
        cw::writeFile(data + "gainers_state_paper.json", "broken");
        cw::writeFile(data + "ai_history.json", R"([{"time":1,"symbol":"BTCUSDT","text":"up"},{"time":2,"isStrategy":true,"raw":{}}])");
        std::remove((data + "old_positions.json").c_str());
    }
    Engine::get().init(dir, "test");
    CHECK(until(20, [] { return op("state").value("tradable", false) && op("state").value("last", 0.0) > 0; }));

    if (step == "before") {
        CHECK(op("state")["oldPositions"].empty());
        for (const char* s : {"BTCUSDT", "DOGEUSDT", "SOLUSDT"}) {
            CHECK(trade(s, s[0] == 'D' ? "sell" : "buy"));
        }
        CHECK(until(10, [] { return op("state")["positions"].size() == 3; }));
    }
    if (step == "update") {
        for (const char* f : {"keep_running", "odds_keep_running", "echo_keep_running", "compare_keep_running"}) CHECK(!cw::readFile(data + f + ".json"));
        json st = op("state");
        CHECK(!st["strategy"].value("running", true));
        CHECK(st["oldPositions"].size() == 2 && holds(st["oldPositions"], "BTCUSDT") && holds(st["oldPositions"], "DOGEUSDT"));
        CHECK(op("alerts")["items"].back().value("text", "").find("old strategies were removed") != std::string::npos);
        CHECK(op("analyses")["analyses"].size() == 1);
        // Nothing of the old strategies is left to call.
        for (const char* gone : {"autoStart", "oddsWatchStart", "gainersStart", "echoStart", "labStart", "runnerStart", "autoScan", "aiTradeStart",
                                 "chartTradePrepare", "labPin", "setRiskSetup", "compareStart", "compareStop"})
            CHECK(op(gone).value("error", "").find("unknown op") == 0);
        // Today's picks, without trading.
        CHECK(op("strategyPreview", {{"budget", 1000}}).value("ok", false));
        CHECK(until(60, [] { return op("strategyStatus")["preview"].contains("rows"); }));
        json s = op("strategyStatus");
        CHECK(s["preview"].value("error", "x").empty() && s["preview"]["rows"].size() >= 6);
        CHECK(op("state")["positions"].size() == 3);
        // Started: it leaves the user's and the old positions alone.
        CHECK(op("strategyStart", {{"budget", 1000}}).value("ok", false));
        CHECK(until(60, [] { return op("strategyStatus")["status"].value("lastRebalance", 0.0) > 0; }));
        s = op("strategyStatus");
        CHECK(s.value("running", false) && s["holdings"].size() >= 4 && s["status"].value("failed", -1) == 0);
        for (const char* own : {"BTCUSDT", "DOGEUSDT", "SOLUSDT"}) CHECK(!holds(s["holdings"], own));
        // It buys and sells with limit orders, and leaves none behind; the fills are its own, at the lower fee.
        double maker = 0, all = 0;
        const json now = op("state");
        for (const auto& f : now["fills"])
            if (f.value("note", "") != "close" && holds(s["holdings"], f.value("symbol", ""))) {
                const double worth = f.value("qty", 0.0) * f.value("price", 0.0);
                all += worth;
                if (f.value("fee", 1.0) < worth * 0.0003) maker += worth;
            }
        CHECK(all > 0 && maker > 0.3 * all && now["orders"].empty());
        // The learned engine trades every hour, on hours and forecasts it keeps.
        const double next = s["status"].value("nextRebalance", 0.0), wait = next - cw::nowSeconds();
        CHECK(s["settings"].value("learned", false) && s.value("learnedTo", 0.0) > 1.79e9 && s.value("learns", false) && std::fmod(next, 3600) == 3360 && wait > -5 && wait < 3605);
        CHECK(s["status"].value("asof", "").find(" UTC") != std::string::npos && s["status"].value("eligible", 0) >= 8);
        CHECK(s["status"].value("note", "").find("open interest ") == 0);
        CHECK(cw::readFile(data + "hours_cache.bin").value_or("").size() > 1000000 && cw::readFile(data + "forecasts.bin").value_or("").size() > 100000);
        CHECK(s["settings"].value("leverage", 0) == 10 && !s.contains("compare"));
        // Each coin comes with the day Bybit listed it: the engine asks how old it is.
        const std::string exchange = std::getenv("CANDLEWICK_BYBIT_REST");
        const auto load = [&] { return cw::flow::download(cw::bybit::Rest(exchange), {}, true, nullptr, nullptr); };
        auto d = load();
        CHECK(d.error.empty() && d.failed == 0 && d.stale.empty() && d.hours && d.hours->coins.size() >= 8);
        const double at = d.hours ? d.hours->at : 0;
        const size_t size = d.hours ? d.hours->hours() : 0;
        CHECK(d.forecasts && d.forecasts->made <= 1 && d.forecasts->full.size() == d.hours->coins.size() && size >= 5760);
        if (d.hours)
            for (const auto& c : d.hours->coins) {
                int n = 0;
                for (char x : d.symbols.at(c.base)) n += x;
                CHECK(c.listed == 1584230400.0 + 86400.0 * (n % 700));
                // Every number stands in its hour: the last row is the hour that closes at the decision.
                const auto bars = cw::bybit::Rest(exchange).klines(cw::Category::Linear, d.symbols.at(c.base), "60", static_cast<int64_t>(at) * 1000 - 1, 3, nullptr);
                CHECK(bars.size() == 3 && bars[2].t == at - 3600);
                for (size_t i = 0; i < bars.size(); ++i) CHECK(c.close[size - 3 + i] == static_cast<float>(bars[i].c) && c.high[size - 3 + i] == static_cast<float>(bars[i].h));
                const std::string& s = d.symbols.at(c.base);
                for (size_t back = 0; back < 40; ++back) {  // paid at 00:00, 08:00 and 16:00, in the hour that ends then
                    const double paid = at - 3600.0 * static_cast<double>(back), rate = 0.0002 * std::sin(paid / 28800 / 9 + static_cast<double>(s.size()) + s[0]);
                    CHECK(std::fabs(c.funding[size - 1 - back] - (std::fmod(paid, 28800) == 0 ? rate : 0)) < 1e-8);
                }
                // Open interest and accounts: stamped as their hour ends, and asked for up to the hour before the last.
                CHECK(std::isnan(c.interest.back()) && std::isnan(c.accounts.back()) && std::isnan(c.interest[size - 1 - cw::learned::kCrowdHours]) && !std::isnan(c.interest[size - cw::learned::kCrowdHours]));
                for (size_t back : {1, 2, 199, 200, 201, 499, 500, 501, 3000, cw::learned::kCrowdHours - 1}) {
                    const double hour = at / 3600 - static_cast<double>(back), k = static_cast<double>(s.size()) + s[0], r = 0.6 + 0.1 * std::sin(hour / 30 + k);
                    CHECK(std::fabs(c.interest[size - 1 - back] / (1e6 * k * std::exp(0.2 * std::sin(hour / 40 + k) + 0.05 * std::sin(hour / 3))) - 1) < 1e-6);
                    CHECK(std::fabs(c.accounts[size - 1 - back] - r / (1 - r)) < 1e-3);
                }
                for (const auto* x : {&c.interest, &c.accounts}) CHECK(std::isnan((*x)[size - 1 - 1600]) == (s == "LINKUSDT"));  // a month without any: what came before it is read all the same
                const double start = std::floor(at / 14400) * 14400 - 14400, mid = 0.0003 * std::sin(start / 14400 / 11 + static_cast<double>(s.size()) + s[0]);
                CHECK(std::fabs(c.premium.back() - (mid + 0.25e-5)) < 1e-7);
            }
        // The hours of one coin cannot be read: its position is left as it is. Of too many: it waits.
        const auto fail = [&](const char* symbols) {
            for (const char* f : {"hours_cache.bin", "hours_today.bin", "flow_cache.bin"}) std::remove((data + f).c_str());
            CHECK(cw::httpRequest("GET", exchange + "/test/fail?symbols=" + symbols).status == 200);
            const double from = cw::monoSeconds();
            d = load();
            return cw::monoSeconds() - from;
        };
        fail("SUIUSDT");
        CHECK(d.error.empty() && d.failed == 1 && d.stale == std::set<std::string>{"SUIUSDT"} && d.hours);
        fail("SUIUSDT,WIFUSDT,XRPUSDT");
        CHECK(d.error.find("the hourly candles of 3 of ") == 0 && !d.hours);
        // Refused altogether: it stops at once instead of asking on for every coin.
        for (const char* interval : {"60", "240"}) {
            const double took = fail((std::string("SUIUSDT,WIFUSDT,XRPUSDT,ADAUSDT&status=403&interval=") + interval).c_str());
            CHECK(d.error == "Bybit refuses this address for now (HTTP 403)" && !d.hours && !d.flow && took < 6);
            std::printf("    refused (%s): it took %.1f s\n", interval, took);
        }
        // Without an answer about open interest: it goes on without, and asks again next time.
        cw::httpRequest("GET", exchange + "/test/nocrowd?symbols=SUIUSDT,WIFUSDT,XRPUSDT");
        fail("");
        CHECK(d.error.empty() && d.failed == 0 && d.stale.empty() && d.hours);
        const auto without = [&] {
            int n = 0;
            if (d.hours)
                for (const auto& c : d.hours->coins) n += std::isnan(c.interest[size - 2]) || std::isnan(c.accounts[size - 2]);
            return n;
        };
        CHECK(without() == 3);
        cw::httpRequest("GET", exchange + "/test/nocrowd?symbols=");
        d = load();
        CHECK(d.error.empty() && d.hours && without() == 0);
        CHECK(s["status"]["months"].size() == 1 && !s["settings"].value("shortGuard", true));
        std::printf("%zu positions, gross %.2f, next at %s\n", s["holdings"].size(), s["status"].value("gross", 0.0),
                    cw::fmtTime(s["status"].value("nextRebalance", 0.0), true, true).c_str());
        CHECK(op("openTradeChart", {{"symbol", s["holdings"][0]["symbol"]}}).value("role", "") == "Strategy");
        // The old positions are closed when the user says so; the user's own stays.
        CHECK(op("closeOldPositions").value("ok", false));
        CHECK(until(10, [] { return op("state")["oldPositions"].empty(); }));
        CHECK(holds(op("state")["positions"], "SOLUSDT") && !holds(op("state")["positions"], "BTCUSDT"));
        CHECK(op("closeOldPositions").contains("error"));
        // Bitcoin bought by hand now is not an old position.
        CHECK(trade("BTCUSDT", "buy"));
        CHECK(op("state")["oldPositions"].empty());
        // The daily book alone, with its short guard, and one of its shorts jumps 60% while the app is down.
        CHECK(op("strategySettings", {{"learned", false}, {"shortGuard", true}}).value("ok", false) && op("strategyStatus")["settings"].value("shortGuard", false));
        const std::string jumped = shortOf(op("strategyStatus")["holdings"]);
        CHECK(!jumped.empty());
        cw::writeFile(dir + "/jumped", jumped);
        CHECK(cw::httpRequest("GET", std::string(std::getenv("CANDLEWICK_BYBIT_REST")) + "/test/move?by=1.6&symbol=" + jumped).status == 200);
    }
    if (step == "resume") {
        // The guard looks as soon as it is back: the short that jumped is closed.
        CHECK(op("strategyStatus")["settings"].value("shortGuard", false) && !op("strategyStatus")["settings"].value("learned", true));
        const std::string jumped = cw::readFile(dir + "/jumped").value_or("?");
        CHECK(until(30, [&] { return op("strategyStatus")["status"]["cut"].contains(jumped); }));
        CHECK(!holds(op("strategyStatus")["holdings"], jumped) && op("strategyStatus")["status"].value("cuts", 0) == 1);
        CHECK(op("alerts")["items"].dump().find("short guard: " + jumped) != std::string::npos);
        CHECK(until(20, [] { return op("state")["strategy"].value("running", false); }));
        json s = op("strategyStatus");
        const size_t held = s["holdings"].size();
        CHECK(held >= 4 && s["settings"].value("budget", 0.0) == 1000 && s["settings"].value("on", false));
        // The stake is still in; what its orders cost is counted; nothing is wrong.
        CHECK(s["settings"].value("stakeOut", false) && s["status"].value("stakeFrom", 0.0) == 1000 && s["status"].value("stake", -1.0) == 0 &&
              s["status"].value("stakeAt", -1.0) == 0);
        const json costs = s["status"]["costs"];
        CHECK(costs.value("value", 0.0) > 100 && std::fabs(costs.value("cost", 1e9)) < 0.01 * costs.value("value", 0.0) && costs.value("waited", -1.0) >= 0 &&
              costs.value("waited", 1e9) <= costs.value("value", 0.0) && costs.value("days", 0) == 30 && costs.value("tested", 0.0) > 0);
        std::printf("    its orders cost %.4f%% of %.0f USDT\n", 100 * costs.value("cost", 0.0) / costs.value("value", 0.0), costs.value("value", 0.0));
        CHECK(s["status"].value("trouble", std::string("?")).empty() && op("state")["strategy"].value("trouble", std::string("?")).empty());
        CHECK(!op("state")["account"]["key"].value("known", true));  // paper money has none
        CHECK(op("strategySettings", {{"stakeOut", false}}).value("ok", false) && !op("strategyStatus")["settings"].value("stakeOut", true));
        CHECK(op("strategySettings", {{"stakeOut", true}}).value("ok", false) && op("strategyStatus")["settings"].value("stakeOut", false));
        // The highest risk is the learned engine's alone: without it Max is the most.
        const auto set = [](const json& a) {
            CHECK(op("strategySettings", a).value("ok", false));
            return op("strategyStatus")["settings"];
        };
        const json was = op("strategyStatus")["settings"];
        json now = set({{"learned", true}, {"targetVol", 3.0}});
        CHECK(now.value("targetVol", 0.0) == 1.2 && now.value("mostVol", 0.0) == 1.2 && now.value("leverage", 0) == 20);
        now = set({{"learned", false}});
        CHECK(now.value("targetVol", 0.0) == 0.8 && now.value("mostVol", 0.0) == 0.8 && now.value("leverage", 0) == 20);
        CHECK(set({{"targetVol", 1.2}}).value("targetVol", 0.0) == 0.8 && set({{"learned", true}, {"targetVol", 1.2}}).value("targetVol", 0.0) == 1.2);
        now = set({{"learned", was.value("learned", false)}, {"targetVol", was.value("targetVol", 0.0)}});
        CHECK(now == was);
        // Handed over to a server and back.
        const json x = op("exportSetup");
        CHECK(x.value("trading", false) && x["files"].contains("data/candlewick/flow_keep_running.json") &&
              x["files"].contains("data/candlewick/flow_state_paper.json"));
        CHECK(!op("state")["strategy"].value("running", true));
        CHECK(op("resumeTrading", {{"env", 0}, {"strategy", true}}).value("ok", false));
        CHECK(op("state")["strategy"].value("running", false));
        // Paused: the positions stay. Stopped: they are closed.
        CHECK(op("strategyPause").value("ok", false));
        CHECK(!op("state")["strategy"].value("keepRunning", true) && op("strategyStatus")["holdings"].size() == held);
        CHECK(op("strategyStop").value("ok", false));
        CHECK(until(20, [] { return op("strategyStatus")["holdings"].empty() && !op("strategyStatus").value("running", true); }));
        CHECK(op("state")["positions"].size() == 2);
        // Started once more, with an emergency stop 10% below its high; then its longs fall by 40%.
        s = op("strategyStatus");
        CHECK(s["settings"].value("hedgeGuard", false) && s["settings"].value("stopAt", 0.0) == 0.4 && s["status"]["hedge"].value("times", -1) == 0);
        CHECK(op("strategySettings", {{"stopAt", 0.02}, {"hedgeGuard", false}}).value("ok", false));
        s = op("strategyStatus")["settings"];
        CHECK(s.value("stopAt", 0.0) == 0.1 && !s.value("hedgeGuard", true));  // closer than 10% it does not go
        const double asked = cw::nowSeconds();
        CHECK(op("strategyStart").value("ok", false) && op("strategyRebalance").value("ok", false));
        CHECK(until(60, [&] { return op("strategyStatus")["status"].value("lastRebalance", 0.0) >= asked; }));  // all of its orders are done
        s = op("strategyStatus");
        CHECK(s["holdings"].size() >= 4);
        const double money = s["status"].value("value", 0.0), line = s["status"].value("stopLine", 0.0);
        CHECK(std::fabs(line - 0.9 * s["status"].value("stopHigh", 0.0)) < 1e-6 && line < money && line > 0.85 * money && s["status"]["stopped"].value("at", 1.0) == 0);
        std::string longs;
        for (const auto& h : s["holdings"])
            if (h.value("qty", 0.0) > 0) longs += (longs.empty() ? "" : ",") + h.value("symbol", std::string());
        CHECK(cw::httpRequest("GET", std::string(std::getenv("CANDLEWICK_BYBIT_REST")) + "/test/move?by=0.6&symbol=" + longs).status == 200);
        CHECK(until(40, [] { return !op("state")["strategy"].value("running", true); }));
        s = op("strategyStatus");
        CHECK(s["holdings"].empty() && s["status"]["stopped"].value("at", 0.0) > 0 && s["status"]["stopped"].value("value", 0.0) < line && !s.value("keepRunning", true) &&
              !s["settings"].value("on", true));
        CHECK(op("state")["positions"].size() == 2);  // yours stay
        int rings = 0;
        const json alerts = op("alerts")["items"];
        for (const auto& a : alerts)
            if (a.value("text", std::string()).find("emergency stop: its money is") != std::string::npos) rings += a.value("loud", false) ? 1 : 100;
        CHECK(rings == 1);  // the phone rings for it, once
        std::printf("    emergency stop: %.2f, then %.2f (its line %.2f)\n", money, s["status"]["stopped"].value("value", 0.0), line);
        // As if the app had been cut off right after it closed the last position.
        Engine::get().shutdown();
        cw::writeFile(data + "flow_keep_running.json", R"({"env":0})");
        std::printf("%s: %d checks, %d failed\n", step.c_str(), checks, failed);
        return failed ? 1 : 0;
    }
    if (step == "stopped") {
        // It stays off, and still says why; started by hand it trades again, and measures from what it has now.
        json s = op("strategyStatus");
        CHECK(!s.value("running", true) && !s.value("keepRunning", true) && !s["settings"].value("on", true) && s["holdings"].empty());
        const double left = s["status"].value("value", 0.0);
        CHECK(s["status"]["stopped"].value("at", 0.0) > 0 && left < 950 && !cw::readFile(data + "flow_keep_running.json"));
        CHECK(op("strategyStart").value("ok", false) && op("strategyRebalance").value("ok", false));
        CHECK(until(60, [&] { return op("strategyStatus")["holdings"].size() >= 4; }));
        s = op("strategyStatus")["status"];
        CHECK(s["stopped"].value("at", 1.0) == 0 && std::fabs(s.value("stopHigh", 0.0) - left) < 0.02 * left);
    }
    if (step == "early") {
        // It decides for a full hour before that has come (here up to an hour before it, CANDLEWICK_EARLY_SECONDS).
        const std::string exchange = std::getenv("CANDLEWICK_BYBIT_REST");
        for (const char* f : {"hours_cache.bin", "hours_today.bin", "forecasts.bin"}) std::remove((data + f).c_str());
        const auto load = [&] { return cw::flow::download(cw::bybit::Rest(exchange), {}, true, nullptr, nullptr); };
        const double at = std::floor(cw::nowSeconds() / 3600) * 3600 + 3600;
        const bool barEnds = std::fmod(at, 14400) == 0, paid = std::fmod(at, 28800) == 0;
        const auto bars = [&](const std::string& s) { return cw::bybit::Rest(exchange).klines(cw::Category::Linear, s, "60", static_cast<int64_t>(at) * 1000 - 1, 3, nullptr); };
        const auto rate = [](const std::string& s, double t) { return 0.0002 * std::sin(t / 28800 / 9 + static_cast<double>(s.size()) + s[0]); };
        const auto a = load();
        CHECK(a.error.empty() && a.hours && a.hours->early && a.hours->at == at && a.forecasts && a.forecasts->made > 1000);
        std::map<std::string, cw::learned::Coin> before;
        if (a.hours)
            for (const auto& c : a.hours->coins) {
                before[c.base] = c;
                const std::string& s = a.symbols.at(c.base);
                const size_t n = a.hours->hours();
                const auto b = bars(s);
                // The hour that is running, as it stands; of the funding paid at its end what is announced (its history has another number).
                CHECK(b.size() == 3 && b[2].t == at - 3600 && c.close[n - 2] == static_cast<float>(b[1].c) && std::fabs(c.close[n - 1] / b[2].c - 1) < 0.02 && c.turnover[n - 1] > 0);
                CHECK(std::fabs(c.funding[n - 1] - (paid ? 1e-4 : 0)) < 1e-9);
                CHECK(std::isnan(c.interest[n - 1]) && !std::isnan(c.interest[n - 2]) && !std::isnan(c.accounts[n - 2]));
                CHECK(std::isnan(c.premium.back()) == barEnds);
            }
        // The whole strategy trades on it, and next for the hour after.
        CHECK(op("strategySettings", {{"learned", true}}).value("ok", false) && op("strategyStart").value("ok", false) && op("strategyRebalance").value("ok", false));
        CHECK(until(60, [&] { return op("strategyStatus")["status"].value("asof", std::string()) == cw::fmtTime(at, false, false) + " UTC" && op("strategyStatus")["holdings"].size() >= 4; }));
        CHECK(until(20, [&] { return op("strategyStatus")["status"].value("nextRebalance", 0.0) > at - 5; }));
        CHECK(op("strategyPause").value("ok", false));
        // That hour has come on the exchange: what was still running is read again, what was forecast stands.
        CHECK(cw::httpRequest("GET", exchange + "/test/clock?ahead=3600").status == 200);
        const auto b = load();
        CHECK(b.error.empty() && b.hours && !b.hours->early && b.hours->at == at && b.forecasts && b.forecasts->made == 0);
        int moved = 0;
        if (b.hours)
            for (const auto& c : b.hours->coins) {
                const std::string& s = b.symbols.at(c.base);
                const size_t n = b.hours->hours();
                const auto now = bars(s);
                CHECK(now.size() == 3 && now[2].t == at - 3600 && c.close[n - 1] == static_cast<float>(now[2].c) && c.high[n - 1] == static_cast<float>(now[2].h) &&
                      c.turnover[n - 1] == static_cast<float>(now[2].turnover));
                CHECK(std::fabs(c.funding[n - 1] - (paid ? rate(s, at) : 0)) < 1e-8 && !std::isnan(c.premium.back()));
                moved += before.count(c.base) && c.close[n - 1] != before[c.base].close[n - 1];
            }
        CHECK(moved > 4);
        // Decided early again, for the hour after: the one before is whole there too, and its funding the one that was paid.
        setenv("CANDLEWICK_EARLY_SECONDS", "7199.9", 1);
        const auto c = load();
        CHECK(c.error.empty() && c.hours && c.hours->early && c.hours->at == at + 3600 && c.forecasts && c.forecasts->made == 1);
        if (b.hours && c.hours && c.hours->coins.size() == b.hours->coins.size())
            for (size_t j = 0; j < b.hours->coins.size(); ++j) {
                const auto &x = b.hours->coins[j], &y = c.hours->coins[j];
                const size_t n = c.hours->hours();
                CHECK(x.base == y.base && x.close.back() == y.close[n - 2] && x.funding.back() == y.funding[n - 2] && y.funding[n - 1] == 0 && !std::isnan(y.interest[n - 2]));
            }
        std::printf("    decided %.0f s before its hour, %d prices moved until then\n", at - cw::nowSeconds(), moved);
    }
    Engine::get().shutdown();
    std::printf("%s: %d checks, %d failed\n", step.c_str(), checks, failed);
    return failed ? 1 : 0;
}
