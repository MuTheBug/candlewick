// Autopilot: periodically asks Claude for a trading decision on the charted
// symbol, passes it through the risk manager and executes approved actions.
//
// Safety properties:
//  * Off by default; it must be switched on explicitly (and, for real money,
//    armed by typing a confirmation in the UI).
//  * Claude never touches the exchange. It only returns a JSON decision; the
//    risk manager can shrink or reject it, and the daily loss limit halts it.
//  * Three Claude failures in a row switch it off.
//  * Every decision, verdict and execution result is appended to
//    ~/.local/share/candlewick/journal.jsonl.
#pragma once

#include <deque>
#include <memory>
#include <string>

#include "ai/async_claude.hpp"
#include "app/config.hpp"
#include "core/task_queue.hpp"
#include "market/market_data.hpp"
#include "trading/broker.hpp"
#include "trading/risk.hpp"

namespace cw {

struct AutopilotEvent {
    long seq = 0;
    double time = 0;
    std::string symbol;
    std::string timeframe;
    TradeEnv env = TradeEnv::Paper;
    bool hasDecision = false;
    AiDecision decision;
    std::string verdict;    // risk manager outcome
    std::string execution;  // exchange / simulator result
    std::string error;
    double costUsd = 0;
    double seconds = 0;
};

class Autopilot {
public:
    struct Inputs {
        MarketData& md;
        std::shared_ptr<Broker> broker;
        Worker& exec;
        const Config& cfg;
    };

    bool enabled() const { return enabled_; }
    bool busy() const { return claude_.busy(); }
    double busySeconds() const { return claude_.elapsed(); }
    const std::string& symbol() const { return symbol_; }
    int tfIndex() const { return tf_; }
    const std::string& status() const { return status_; }
    const std::string& haltReason() const { return haltReason_; }
    const std::deque<AutopilotEvent>& events() const { return events_; }
    double totalCost() const { return cost_; }
    int tradesToday() const { return tradesToday_; }
    double dayStartEquity() const { return dayStartEquity_; }

    void enable(const MarketData& md, double equity);
    void disable(const std::string& reason);
    void runNow() { runNow_ = true; }
    void cancelRequest() { claude_.cancel(); }

    // Call every frame on the UI thread.
    void tick(Inputs in);

    // Seconds until the next scheduled run (-1 when waiting for a candle close).
    double secondsUntilNext(const Config& cfg) const;

private:
    void launch(Inputs& in);
    void handleResult(Inputs& in, ClaudeResult res);
    double closedBar(const MarketData& md) const;
    void journal(const AutopilotEvent& e, const char* stage) const;
    AutopilotEvent* find(long seq);

    AsyncClaude claude_;
    bool enabled_ = false;
    bool runNow_ = false;
    std::string symbol_;
    Category cat_ = Category::Linear;
    int tf_ = 0;
    double lastBarHandled_ = 0;
    double lastRunAt_ = 0;
    long pendingSeq_ = 0;
    long nextSeq_ = 1;
    int consecutiveErrors_ = 0;
    std::deque<AutopilotEvent> events_;
    int tradesToday_ = 0;
    long day_ = -1;
    double dayStartEquity_ = 0;
    double cost_ = 0;
    std::string status_ = "off";
    std::string haltReason_;
};

}  // namespace cw
