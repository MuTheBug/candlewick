// Runs a backtested strategy for real: on every closed bar it checks the
// same rules the backtest used and trades the chart's symbol through the
// selected broker (paper, demo, testnet or live).
//
// Every entry is sent through the risk manager (evaluateDecision), so the
// autopilot's hard limits apply here too: max position, max leverage, loss
// per trade, trades per day and the daily loss limit that switches it off.
#pragma once

#include <deque>
#include <memory>
#include <string>

#include "app/config.hpp"
#include "backtest/bars.hpp"
#include "backtest/spec.hpp"
#include "core/task_queue.hpp"
#include "market/market_data.hpp"
#include "trading/broker.hpp"

namespace cw::bt {

class Runner {
public:
    struct Inputs {
        MarketData& md;
        std::shared_ptr<Broker> broker;
        Worker& exec;
        const cw::Config& cfg;  // the app settings (not bt::Config)
    };

    bool running() const { return running_; }
    const Spec& spec() const { return spec_; }
    const std::string& symbol() const { return symbol_; }
    int tfIndex() const { return tf_; }
    const std::string& status() const { return status_; }
    const std::deque<std::string>& log() const { return log_; }
    int tradesToday() const { return tradesToday_; }

    // `source`: the bars the strategy was backtested on (candles, Heikin-Ashi or
    // Renko); signals are read on the same bars, orders go out at market prices.
    void start(const Spec& spec, const MarketData& md, double equity, bool enterNowIfSignal, const BarSource& source = {});
    const BarSource& source() const { return source_; }
    void stop(const std::string& reason);
    void tick(Inputs in);

    // +1 / -1 when the last closed bar of the chart gives a long / short
    // entry signal for `spec`, 0 otherwise.
    static int signalNow(const Spec& spec, const MarketData& md, const BarSource& source = {});

private:
    void note(const std::string& text);
    double closedBar(const MarketData& md) const;

    bool running_ = false;
    bool checkNow_ = false;
    Spec spec_;
    BarSource source_;
    std::string symbol_;
    Category cat_ = Category::Linear;
    int tf_ = 0;
    double lastBar_ = 0;
    double entryBarTime_ = 0;  // bar the runner's position was opened on
    double entryPrice_ = 0, initialStop_ = 0;  // for trailing / break-even stops
    bool busy_ = false;        // an order is on its way
    std::string status_ = "off";
    std::deque<std::string> log_;
    int tradesToday_ = 0;
    long day_ = -1;
    double dayStartEquity_ = 0;
};

}  // namespace cw::bt
