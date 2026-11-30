#include "trading/bybit_broker.hpp"

#include <cmath>
#include <random>

#include "core/log.hpp"
#include "core/util.hpp"

namespace cw {

using bybit::json;
using bybit::num;
using bybit::str;

namespace {

std::string linkId() {
    static std::mt19937_64 rng{std::random_device{}()};
    return "cw-" + std::to_string(nowMillis()) + "-" + std::to_string(rng() % 100000);
}

std::string priceStr(double v, const Instrument& ins) {
    return formatStepRound(v, ins.tickSize, decimalsOf(ins.tickSizeStr));
}

std::string qtyStr(double v, const Instrument& ins) {
    return formatStepFloor(v, ins.qtyStep, decimalsOf(ins.qtyStepStr));
}

}  // namespace

BybitBroker::BybitBroker(TradeEnv env, bybit::ApiKeys keys) : env_(env), rest_(bybit::endpointsFor(env).tradeRest) {
    rest_.setKeys(std::move(keys));
}

void BybitBroker::refresh() {
    if (!timeSynced_) {
        rest_.syncTime();
        timeSynced_ = true;
    }
    Account acct;
    std::vector<Position> pos;
    std::vector<Order> orders;
    std::vector<Fill> fills;
    std::string error;

    auto w = rest_.privateGet("/v5/account/wallet-balance", {{"accountType", "UNIFIED"}});
    if (w.ok) {
        auto list = w.result.value("list", json::array());
        if (!list.empty()) {
            const auto& a = list[0];
            acct.valid = true;
            acct.equity = num(a, "totalEquity");
            acct.available = num(a, "totalAvailableBalance");
            acct.wallet = num(a, "totalWalletBalance");
            acct.upnl = num(a, "totalPerpUPL");
        }
    } else {
        error = "wallet: " + w.describe();
    }

    auto p = rest_.privateGet("/v5/position/list", {{"category", "linear"}, {"settleCoin", "USDT"}, {"limit", "200"}});
    if (p.ok) {
        for (const auto& item : p.result.value("list", json::array())) {
            double size = num(item, "size");
            if (size <= 0) continue;
            Position x;
            x.symbol = str(item, "symbol");
            x.size = str(item, "side") == "Sell" ? -size : size;
            x.entry = num(item, "avgPrice");
            x.mark = num(item, "markPrice");
            x.leverage = num(item, "leverage");
            x.upnl = num(item, "unrealisedPnl");
            x.liqPrice = num(item, "liqPrice");
            x.stopLoss = num(item, "stopLoss");
            x.takeProfit = num(item, "takeProfit");
            x.margin = num(item, "positionIM");
            pos.push_back(x);
        }
    } else if (error.empty()) {
        error = "positions: " + p.describe();
    }

    auto o = rest_.privateGet("/v5/order/realtime", {{"category", "linear"}, {"settleCoin", "USDT"}, {"limit", "50"}});
    if (o.ok) {
        for (const auto& item : o.result.value("list", json::array())) {
            Order x;
            x.id = str(item, "orderId");
            x.symbol = str(item, "symbol");
            x.side = str(item, "side") == "Sell" ? Side::Sell : Side::Buy;
            x.type = str(item, "orderType") == "Market" ? OrderType::Market : OrderType::Limit;
            x.price = num(item, "price");
            if (x.price == 0) x.price = num(item, "triggerPrice");
            x.qty = num(item, "qty");
            x.filled = num(item, "cumExecQty");
            auto ro = item.find("reduceOnly");
            x.reduceOnly = ro != item.end() && ro->is_boolean() && ro->get<bool>();
            x.stopLoss = num(item, "stopLoss");
            x.takeProfit = num(item, "takeProfit");
            x.created = num(item, "createdTime") / 1000.0;
            x.status = str(item, "orderStatus");
            std::string stopType = str(item, "stopOrderType");
            if (!stopType.empty()) x.status += " (" + stopType + ")";
            orders.push_back(x);
        }
    } else if (error.empty()) {
        error = "orders: " + o.describe();
    }

    auto e = rest_.privateGet("/v5/execution/list", {{"category", "linear"}, {"limit", "50"}});
    if (e.ok) {
        for (const auto& item : e.result.value("list", json::array())) {
            Fill f;
            f.time = num(item, "execTime") / 1000.0;
            f.symbol = str(item, "symbol");
            f.side = str(item, "side") == "Sell" ? Side::Sell : Side::Buy;
            f.price = num(item, "execPrice");
            f.qty = num(item, "execQty");
            f.fee = num(item, "execFee");
            f.note = str(item, "execType");
            if (num(item, "closedSize") > 0) f.note += " (close)";
            fills.push_back(f);
        }
    }

    acct.error = error;
    std::lock_guard lock(mu_);
    acct_ = acct;
    if (p.ok) pos_ = std::move(pos);
    if (o.ok) orders_ = std::move(orders);
    if (e.ok) fills_ = std::move(fills);
}

Account BybitBroker::account() const {
    std::lock_guard lock(mu_);
    return acct_;
}
std::vector<Position> BybitBroker::positions() const {
    std::lock_guard lock(mu_);
    return pos_;
}
std::vector<Order> BybitBroker::openOrders() const {
    std::lock_guard lock(mu_);
    return orders_;
}
std::vector<Fill> BybitBroker::fills() const {
    std::lock_guard lock(mu_);
    return fills_;
}

bool BybitBroker::ensureLeverage(const std::string& symbol, int leverage, std::string* err) {
    {
        std::lock_guard lock(mu_);
        auto it = leverageSet_.find(symbol);
        if (it != leverageSet_.end() && it->second == leverage) return true;
    }
    json body = {{"category", "linear"},
                 {"symbol", symbol},
                 {"buyLeverage", std::to_string(leverage)},
                 {"sellLeverage", std::to_string(leverage)}};
    auto r = rest_.privatePost("/v5/position/set-leverage", body);
    // 110043 = "leverage not modified", which is fine.
    if (!r.ok && r.retCode != 110043) {
        if (err) *err = "set leverage: " + r.describe();
        return false;
    }
    std::lock_guard lock(mu_);
    leverageSet_[symbol] = leverage;
    return true;
}

ActionResult BybitBroker::placeOrder(const OrderRequest& req, const Instrument& ins) {
    ActionResult res;
    if (req.leverage > 0) {
        std::string err;
        if (!ensureLeverage(req.symbol, req.leverage, &err)) {
            res.message = err;
            return res;
        }
    }
    std::string qty = qtyStr(req.qty, ins);
    if (toDouble(qty) <= 0) {
        res.message = "quantity rounds to zero (step " + ins.qtyStepStr + ")";
        return res;
    }
    json body = {{"category", "linear"},
                 {"symbol", req.symbol},
                 {"side", sideApi(req.side)},
                 {"orderType", req.type == OrderType::Market ? "Market" : "Limit"},
                 {"qty", qty},
                 {"positionIdx", 0},
                 {"orderLinkId", linkId()}};
    if (req.type == OrderType::Limit) {
        body["price"] = priceStr(req.price, ins);
        body["timeInForce"] = "GTC";
    } else {
        body["timeInForce"] = "IOC";
    }
    if (req.reduceOnly) body["reduceOnly"] = true;
    if (req.stopLoss > 0 || req.takeProfit > 0) {
        body["tpslMode"] = "Full";
        if (req.stopLoss > 0) body["stopLoss"] = priceStr(req.stopLoss, ins);
        if (req.takeProfit > 0) body["takeProfit"] = priceStr(req.takeProfit, ins);
    }
    auto r = rest_.privatePost("/v5/order/create", body);
    if (!r.ok) {
        res.message = r.describe();
        logError("[" + std::string(envLabel(env_)) + "] order rejected: " + res.message);
        return res;
    }
    res.ok = true;
    res.id = str(r.result, "orderId");
    res.message = "order accepted (" + res.id + ")";
    logTrade("[" + std::string(envLabel(env_)) + "] " + sideApi(req.side) + " " + qty + " " + req.symbol + " " +
             (req.type == OrderType::Market ? "market" : "limit @ " + priceStr(req.price, ins)) + " accepted");
    return res;
}

ActionResult BybitBroker::cancelOrder(const std::string& symbol, const std::string& orderId) {
    auto r = rest_.privatePost("/v5/order/cancel", {{"category", "linear"}, {"symbol", symbol}, {"orderId", orderId}});
    if (!r.ok) return {false, orderId, r.describe()};
    logTrade("[" + std::string(envLabel(env_)) + "] cancelled order " + orderId);
    return {true, orderId, "cancelled"};
}

ActionResult BybitBroker::closePosition(const std::string& symbol, const Instrument& ins) {
    (void)ins;
    // Read the exact current size so the close matches it to the last digit.
    auto p = rest_.privateGet("/v5/position/list", {{"category", "linear"}, {"symbol", symbol}});
    if (!p.ok) return {false, "", "position lookup: " + p.describe()};
    for (const auto& item : p.result.value("list", json::array())) {
        std::string size = str(item, "size");
        if (toDouble(size) <= 0) continue;
        bool isLong = str(item, "side") == "Buy";
        json body = {{"category", "linear"},
                     {"symbol", symbol},
                     {"side", isLong ? "Sell" : "Buy"},
                     {"orderType", "Market"},
                     {"qty", size},
                     {"reduceOnly", true},
                     {"timeInForce", "IOC"},
                     {"positionIdx", 0},
                     {"orderLinkId", linkId()}};
        auto r = rest_.privatePost("/v5/order/create", body);
        if (!r.ok) return {false, "", "close: " + r.describe()};
        logTrade("[" + std::string(envLabel(env_)) + "] closing " + symbol + " position (" + size + ")");
        return {true, str(r.result, "orderId"), "close order sent"};
    }
    return {false, "", "no open position"};
}

ActionResult BybitBroker::setStops(const std::string& symbol, double stopLoss, double takeProfit,
                                   const Instrument& ins) {
    json body = {{"category", "linear"},
                 {"symbol", symbol},
                 {"tpslMode", "Full"},
                 {"positionIdx", 0},
                 // "0" removes a stop on Bybit.
                 {"stopLoss", stopLoss > 0 ? priceStr(stopLoss, ins) : "0"},
                 {"takeProfit", takeProfit > 0 ? priceStr(takeProfit, ins) : "0"}};
    auto r = rest_.privatePost("/v5/position/trading-stop", body);
    if (!r.ok) return {false, "", r.describe()};
    logTrade("[" + std::string(envLabel(env_)) + "] " + symbol + " stops set: SL " +
             (stopLoss > 0 ? priceStr(stopLoss, ins) : "none") + ", TP " +
             (takeProfit > 0 ? priceStr(takeProfit, ins) : "none"));
    return {true, "", "stops updated"};
}

}  // namespace cw
