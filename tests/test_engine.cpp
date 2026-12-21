// The app's engine end to end against the simulated exchange (android/tools/fake_bybit.py), on
// the paper account: an update from a version with the old strategies, then the new one's life.
// Run by tests/test_engine.sh, one process per app start: test_engine DIR before|update|resume
#include <chrono>
#include <cstdio>
#include <functional>
#include <thread>

#include <nlohmann/json.hpp>

#include "core/util.hpp"
#include "engine/engine.hpp"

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
        CHECK(s["settings"].value("rebalanceMinute", 0) == 60 && s["measured"].value("yearlyPct", 0.0) == 82);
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
    if (step == "resume") {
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
