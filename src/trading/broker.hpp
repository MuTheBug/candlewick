// The Broker interface hides whether orders go to the local paper simulator
// or to Bybit. Trading is limited to USDT linear perpetuals, so every
// position can be long or short and uses leverage.
//
// Implementations are thread-safe: read methods return copies under a lock,
// and the (possibly slow) action methods are meant to run on a Worker thread.
#pragma once

#include <cmath>
#include <string>
#include <vector>

#include "core/types.hpp"

namespace cw {

struct Position {
    std::string symbol;
    double size = 0;      // signed: > 0 long, < 0 short (base currency)
    double entry = 0;
    double mark = 0;
    double leverage = 1;
    double upnl = 0;
    double liqPrice = 0;  // 0 when unknown
    double stopLoss = 0;  // 0 = none
    double takeProfit = 0;
    double margin = 0;
    bool isLong() const { return size > 0; }
    double notional() const { return std::abs(size) * (mark > 0 ? mark : entry); }
};

struct Order {
    std::string id;
    std::string tag;      // whose it is (OrderRequest::tag), where the account keeps it
    std::string symbol;
    Side side = Side::Buy;
    OrderType type = OrderType::Limit;
    double price = 0;
    double qty = 0;
    double filled = 0;
    bool reduceOnly = false;
    double stopLoss = 0, takeProfit = 0;
    double created = 0;  // unix seconds
    std::string status;
};

struct Fill {
    double time = 0;
    std::string symbol;
    Side side = Side::Buy;
    double price = 0, qty = 0, fee = 0;
    double realizedPnl = 0;
    std::string note;     // "open", "close", "stop loss", "take profit", ...
    std::string order{};  // the id of the order it filled ("" where the account does not say)
    std::string id{};     // its own id ("" where there is none)
    bool forced = false;  // the exchange closed (a part of) the position by itself: auto-deleveraged or liquidated
};

struct Account {
    bool valid = false;
    double equity = 0;     // wallet + unrealized PnL
    double available = 0;  // free margin for new positions
    double wallet = 0;
    double upnl = 0;
    double funding = -1;   // Bybit: USDT in the Funding wallet, which cannot trade (-1: not checked)
    // Bybit: what keeps the equity from being available (USD).
    double initialMargin = -1;   // held by the account's positions and orders, every contract (-1: not known)
    double locked = 0;           // held by spot orders
    double nonMargin = 0;        // in coins that do not count as margin
    std::string nonMarginCoins;  // those coins, largest first: "BTC, ETH"
    std::string marginMode;      // REGULAR_MARGIN, ISOLATED_MARGIN or PORTFOLIO_MARGIN ("": not known)
    std::string error;     // last refresh error, empty when fine
    bool refused = false;  // that error is about the API key: Bybit does not take it (any more)
    // Bybit: the API key itself, looked at a few times a day.
    struct Key {
        bool known = false;
        double expires = 0;     // unix seconds; 0: it does not (Bybit ends those that are not tied to an IP address)
        bool tied = false;      // to IP addresses
        bool trades = true, transfers = true;  // may trade; may move USDT to the Funding wallet
    } key;
};

struct OrderRequest {
    std::string symbol;
    Side side = Side::Buy;
    OrderType type = OrderType::Market;
    double qty = 0;
    double price = 0;       // limit price (ignored for market)
    double stopLoss = 0;    // 0 = none
    double takeProfit = 0;  // 0 = none
    bool reduceOnly = false;
    bool postOnly = false;  // a limit order that never fills at once: the exchange cancels it instead
    int leverage = 0;       // 0 = leave unchanged
    std::string tag;        // e.g. "manual", "autopilot"; at most 13 letters, digits and _
};

struct ActionResult {
    bool ok = false;
    std::string id;
    std::string message;
    bool gone = false;  // cancelling or moving an order that is not open any more (filled, or cancelled before)
};

class Broker {
public:
    virtual ~Broker() = default;

    virtual TradeEnv env() const = 0;
    // True only when real funds are at risk.
    bool isRealMoney() const { return env() == TradeEnv::Live; }

    // Pulls fresh state from the exchange. No-op for paper.
    virtual void refresh() = 0;

    virtual Account account() const = 0;
    virtual std::vector<Position> positions() const = 0;
    virtual std::vector<Order> openOrders() const = 0;
    virtual std::vector<Fill> fills() const = 0;
    // Those of them by which the exchange closed positions by itself, newest first. The simulator does no such thing.
    virtual std::vector<Fill> forcedFills() const { return {}; }
    // When refresh() was last done (monotonic seconds). The simulator is always up to date.
    virtual double refreshedAt() const { return 1e18; }

    virtual ActionResult placeOrder(const OrderRequest& req, const Instrument& ins) = 0;
    virtual ActionResult cancelOrder(const std::string& symbol, const std::string& orderId) = 0;
    // Moves an open limit order to another price; what it has filled stays filled.
    virtual ActionResult amendOrder(const std::string& symbol, const std::string& orderId, double price, const Instrument& ins) = 0;
    virtual ActionResult closePosition(const std::string& symbol, const Instrument& ins) = 0;
    virtual ActionResult setStops(const std::string& symbol, double stopLoss, double takeProfit,
                                  const Instrument& ins) = 0;

    // Moves USDT out of trading, to a wallet orders cannot use (Bybit's Funding wallet).
    // Accounts without one say so and move nothing.
    virtual ActionResult moveToFunding(double usdt) {
        (void)usdt;
        return {false, "", "this account has no Funding wallet"};
    }

    // Price feed used by the paper simulator to fill orders and trigger stops.
    virtual void onPrice(const std::string& symbol, double price) { (void)symbol; (void)price; }

    std::vector<Position> positionsFor(const std::string& symbol) const {
        std::vector<Position> out;
        for (auto& p : positions())
            if (p.symbol == symbol) out.push_back(p);
        return out;
    }
};

}  // namespace cw
