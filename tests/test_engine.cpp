// The app's engine end to end against the simulated exchange (android/tools/fake_bybit.py), on
// the paper account: an update from a version with the old strategies, then the new one's life.
// Run by tests/test_engine.sh, one process per app start: test_engine DIR before|update|resume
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
        for (const char* f : {"keep_running", "odds_keep_running", "echo_keep_running"}) CHECK(!cw::readFile(data + f + ".json"));
        json st = op("state");
        CHECK(!st["strategy"].value("running", true));
        CHECK(st["oldPositions"].size() == 2 && holds(st["oldPositions"], "BTCUSDT") && holds(st["oldPositions"], "DOGEUSDT"));
        CHECK(op("alerts")["items"].back().value("text", "").find("old strategies were removed") != std::string::npos);
        CHECK(op("analyses")["analyses"].size() == 1);
        // Nothing of the old strategies is left to call.
        for (const char* gone : {"autoStart", "oddsWatchStart", "gainersStart", "echoStart", "labStart", "runnerStart", "autoScan", "aiTradeStart",
                                 "chartTradePrepare", "labPin", "setRiskSetup"})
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
        // The learned engines trade every 4 hours, on hours they keep.
        const double next = s["status"].value("nextRebalance", 0.0), wait = next - cw::nowSeconds();
        CHECK(s["settings"].value("learned", false) && s.value("learnedTo", 0.0) > 1.79e9 && std::fmod(next, 14400) == 60 && wait > -5 && wait < 14465);
        CHECK(s["status"].value("asof", "").find(" UTC") != std::string::npos && s["status"].value("eligible", 0) >= 8);
        CHECK(s["status"].value("note", "").find("open interest ") == 0);
        CHECK(cw::readFile(data + "hours_cache.bin").value_or("").size() > 1000000);
        // Each coin comes with the day Bybit listed it: the engine asks how old it is.
        const std::string exchange = std::getenv("CANDLEWICK_BYBIT_REST");
        const auto load = [&] { return cw::flow::download(cw::bybit::Rest(exchange), {}, true, nullptr, nullptr); };
        auto d = load();
        CHECK(d.error.empty() && d.failed == 0 && d.stale.empty() && d.hours && d.hours->coins.size() >= 8);
        const double at = d.hours ? d.hours->at : 0;
        const size_t size = cw::learned::kHours;
        if (d.hours)
            for (const auto& c : d.hours->coins) {
                int n = 0;
                for (char x : d.symbols.at(c.base)) n += x;
                CHECK(c.listed == 1584230400.0 + 86400.0 * (n % 700));
                // Every number stands in its hour: the last row is the hour that closed at the decision.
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
                const double start = at - 14400, mid = 0.0003 * std::sin(start / 14400 / 11 + static_cast<double>(s.size()) + s[0]);
                CHECK(std::fabs(c.premium.back() - (mid + 0.25e-5)) < 1e-7);
            }
        // The hours of one coin cannot be read: its position is left as it is. Of too many: it waits.
        const auto fail = [&](const char* symbols) {
            for (const char* f : {"hours_cache.bin", "flow_cache.bin"}) std::remove((data + f).c_str());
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
            if (took >= 6) std::printf("    it took %.1f s\n", took);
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
    }
    if (step == "update") {
        // The paper comparison runs beside it on accounts of its own.
        CHECK(!op("state").value("comparing", true) && !op("strategyStatus")["compare"].contains("plain"));
        const json before = op("strategyStatus")["holdings"];
        const size_t positions = op("state")["positions"].size();
        CHECK(op("compareStart").value("ok", false) && op("state").value("comparing", false));
        CHECK(until(60, [] {
            const json c = op("strategyStatus")["compare"];
            return c["plain"].value("lastRebalance", 0.0) > 0 && c["guard"].value("lastRebalance", 0.0) > 0;
        }));
        const json c = op("strategyStatus")["compare"];
        CHECK(c["plain"].value("open", 0) >= 4 && c["plain"].value("open", 0) == c["guard"].value("open", 1));
        CHECK(std::fabs(c["plain"].value("value", 0.0) - 2000) < 40 && c["plain"]["months"].size() == 1);
        CHECK(op("strategyStatus")["holdings"].size() == before.size() && op("state")["positions"].size() == positions);
        // Its short guard on, and one of its shorts jumps 60% while the app is down.
        CHECK(op("strategySettings", {{"shortGuard", true}}).value("ok", false) && op("strategyStatus")["settings"].value("shortGuard", false));
        const std::string jumped = shortOf(before);
        CHECK(!jumped.empty());
        cw::writeFile(dir + "/jumped", jumped);
        CHECK(cw::httpRequest("GET", std::string(std::getenv("CANDLEWICK_BYBIT_REST")) + "/test/move?by=1.6&symbol=" + jumped).status == 200);
    }
    if (step == "resume") {
        // Still comparing after the restart, with the same books; moved along with the setup; stopped, its results stay.
        CHECK(op("state").value("comparing", false) && op("strategyStatus")["settings"].value("shortGuard", false));
        CHECK(op("strategyStatus")["compare"]["guard"].value("open", 0) >= 4);
        // The guard looks as soon as it is back: the short that jumped is closed, here and in the comparison's book with the guard.
        const std::string jumped = cw::readFile(dir + "/jumped").value_or("?");
        CHECK(until(30, [&] { return op("strategyStatus")["status"]["cut"].contains(jumped); }));
        CHECK(!holds(op("strategyStatus")["holdings"], jumped) && op("strategyStatus")["status"].value("cuts", 0) == 1);
        CHECK(op("alerts")["items"].dump().find("short guard: " + jumped) != std::string::npos);
        CHECK(until(30, [] { return op("strategyStatus")["compare"]["guard"].value("cuts", 0) == 1; }));
        const json both = op("strategyStatus")["compare"];
        CHECK(both["plain"].value("cuts", 1) == 0 && both["plain"].value("open", 0) == both["guard"].value("open", 0) + 1);
        const json moved = op("exportSetup");
        CHECK(moved.value("compare", false) && moved["files"].contains("data/candlewick/compare_keep_running.json") &&
              moved["files"].contains("data/candlewick/compare_guard_state_paper.json"));
        CHECK(!op("state").value("comparing", true));
        CHECK(op("resumeTrading", {{"env", 0}, {"strategy", true}, {"compare", true}}).value("ok", false) && op("state").value("comparing", false));
        CHECK(op("compareStop").value("ok", false) && !op("state").value("comparing", true));
        CHECK(!cw::readFile(data + "compare_keep_running.json") && op("strategyStatus")["compare"]["plain"].value("open", 0) >= 4);
        CHECK(op("compareReset").value("ok", false) && !op("strategyStatus")["compare"].contains("plain"));
        CHECK(until(20, [] { return op("state")["strategy"].value("running", false); }));
        json s = op("strategyStatus");
        const size_t held = s["holdings"].size();
        CHECK(held >= 4 && s["settings"].value("budget", 0.0) == 1000 && s["settings"].value("on", false));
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
    }
    Engine::get().shutdown();
    std::printf("%s: %d checks, %d failed\n", step.c_str(), checks, failed);
    return failed ? 1 : 0;
}
