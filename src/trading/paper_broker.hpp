// Local trading simulator ("paper trading") with a balance you choose.
//
// Model (USDT linear perpetuals, one-way mode, cross margin):
//  * Market orders fill at the latest trade price and pay the taker fee.
//  * Limit orders fill at their limit price once the market trades there
//    and pay the maker fee. Marketable limits fill immediately, or are
//    turned away when they are post-only.
//  * Stop-loss / take-profit close the whole position at the first price
//    that reaches them.
//  * If equity falls to the maintenance margin (0.5% of open notional) every
//    position is liquidated.
//  * Funding payments and slippage are not simulated.
// State is saved to disk so the balance survives restarts.
#pragma once

#include <deque>
#include <map>
#include <mutex>
#include <string>

#include "trading/broker.hpp"

namespace cw {

class PaperBroker : public Broker {
public:
    static constexpr double kTakerFee = 0.00055;
    static constexpr double kMakerFee = 0.0002;
    static constexpr double kMaintMargin = 0.005;

    struct Stats {
        int closedTrades = 0;
        int wins = 0;
        double realized = 0;
        double fees = 0;
    };

    // `statePath` empty = no persistence (used by tests).
    PaperBroker(std::string statePath, double startingBalance);

    TradeEnv env() const override { return TradeEnv::Paper; }
    void refresh() override {}

    Account account() const override;
    std::vector<Position> positions() const override;
    std::vector<Order> openOrders() const override;
    std::vector<Fill> fills() const override;

    ActionResult placeOrder(const OrderRequest& req, const Instrument& ins) override;
    ActionResult cancelOrder(const std::string& symbol, const std::string& orderId) override;
    ActionResult amendOrder(const std::string& symbol, const std::string& orderId, double price, const Instrument& ins) override;
    ActionResult closePosition(const std::string& symbol, const Instrument& ins) override;
    ActionResult setStops(const std::string& symbol, double stopLoss, double takeProfit,
                          const Instrument& ins) override;
    void onPrice(const std::string& symbol, double price) override;

    void reset(double balance);
    double startingBalance() const;
    Stats stats() const;

private:
    struct Pos {
        double size = 0, entry = 0, leverage = 1, sl = 0, tp = 0;
    };

    double fillLocked(const std::string& symbol, Side side, double qty, double price, double feeRate,
                      const std::string& note, const std::string& order = "");
    double equityLocked() const;
    double usedMarginLocked() const;
    double availableLocked() const;
    double upnlLocked(const std::string& symbol, const Pos& p) const;
    double liqPriceLocked(const std::string& symbol, const Pos& p) const;
    void checkLiquidationLocked();
    std::string validateStopsLocked(double ref, bool isLong, double sl, double tp) const;
    void saveLocked() const;
    void load();

    mutable std::mutex mu_;
    std::string path_;
    double start_ = 10000;
    double wallet_ = 10000;
    std::map<std::string, Pos> pos_;
    std::map<std::string, double> price_;
    std::map<std::string, double> leverage_;
    std::vector<Order> orders_;
    std::deque<Fill> fills_;
    long nextId_ = 1;
    Stats stats_;
};

}  // namespace cw
