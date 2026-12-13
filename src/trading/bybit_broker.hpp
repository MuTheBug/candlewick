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

    // Bybit Demo trading only: asks Bybit for free demo USDT (at most 100,000 a time).
    ActionResult addDemoFunds(double usdt);
    // Moves the USDT in the Funding wallet (where Bybit puts deposits) to the
    // Unified Trading account, which is the one that trades. Needs the key's
    // Account Transfer permission.
    ActionResult moveFundingToTrading();
    // Moves `usdt` (whole cents) from Unified Trading to the Funding wallet, where orders
    // cannot use it. Needs the key's Account Transfer permission; not on Bybit Demo.
    ActionResult moveToFunding(double usdt) override;

private:
    bool ensureLeverage(const std::string& symbol, int leverage, std::string* err);
    // USDT that can move out of the Funding wallet (-1 if Bybit did not say).
    double queryFunding(std::string* amount, std::string* err);

    TradeEnv env_;
    bybit::Rest rest_;
    bool timeSynced_ = false;

    mutable std::mutex mu_;
    Account acct_;
    std::vector<Position> pos_;
    std::vector<Order> orders_;
    std::vector<Fill> fills_;
    std::map<std::string, int> leverageSet_;
    double funding_ = -1;            // last Funding wallet check (USDT), -1 not checked
    std::string fundingAmount_;      // the same, as Bybit wrote it
    double lastFundingCheck_ = -1e9; // monotonic seconds
    std::string marginMode_;         // from /v5/account/info ("" until known)
    double lastModeCheck_ = -1e9;    // monotonic seconds
};

// /v5/account/wallet-balance result -> the account. `marginMode` is Bybit's
// (/v5/account/info). In isolated margin mode only USDT is margin, and Bybit
// leaves the account-wide totals empty: then they come from the USDT coin.
Account parseWalletBalance(const bybit::json& result, const std::string& marginMode = "");

// Why an account with money has less than 1 USD available to trade, in plain
// words; empty when it does not (or when the account is empty: that has its own
// help). `open`: the positions and orders (not reduce-only) the app shows.
struct HeldReason {
    std::string title, text;
};
HeldReason heldReason(const Account& a, int open);
// /v5/asset/transfer/query-account-coins-balance result -> the USDT that can
// move out of that wallet (`amount` gets Bybit's own text); -1 if it is not listed.
double parseFundingUsdt(const bybit::json& result, std::string* amount = nullptr);

}  // namespace cw
