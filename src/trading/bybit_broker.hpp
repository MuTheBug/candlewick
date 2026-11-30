// Broker backed by a real Bybit account (live, testnet or demo trading).
// Uses the V5 REST API with one-way position mode on USDT perpetuals.
#pragma once

#include <map>
#include <mutex>

#include "bybit/rest.hpp"
#include "trading/broker.hpp"

namespace cw {

class BybitBroker : public Broker {
public:
    BybitBroker(TradeEnv env, bybit::ApiKeys keys);

    TradeEnv env() const override { return env_; }
    void refresh() override;

    Account account() const override;
    std::vector<Position> positions() const override;
    std::vector<Order> openOrders() const override;
    std::vector<Fill> fills() const override;

    ActionResult placeOrder(const OrderRequest& req, const Instrument& ins) override;
    ActionResult cancelOrder(const std::string& symbol, const std::string& orderId) override;
    ActionResult closePosition(const std::string& symbol, const Instrument& ins) override;
    ActionResult setStops(const std::string& symbol, double stopLoss, double takeProfit,
                          const Instrument& ins) override;

private:
    bool ensureLeverage(const std::string& symbol, int leverage, std::string* err);

    TradeEnv env_;
    bybit::Rest rest_;
    bool timeSynced_ = false;

    mutable std::mutex mu_;
    Account acct_;
    std::vector<Position> pos_;
    std::vector<Order> orders_;
    std::vector<Fill> fills_;
    std::map<std::string, int> leverageSet_;
};

}  // namespace cw
