#include "trading/paper_broker.hpp"

#include <algorithm>
#include <cmath>
#include <nlohmann/json.hpp>

#include "core/log.hpp"
#include "core/util.hpp"

namespace cw {

using json = nlohmann::json;

namespace {
constexpr double kEps = 1e-12;
constexpr double kDefaultLeverage = 5;
}  // namespace

PaperBroker::PaperBroker(std::string statePath, double startingBalance)
    : path_(std::move(statePath)), start_(startingBalance), wallet_(startingBalance) {
    if (!path_.empty()) load();
}

// ---- Accounting helpers (call with mu_ held) --------------------------------

double PaperBroker::upnlLocked(const std::string& symbol, const Pos& p) const {
    auto it = price_.find(symbol);
    double px = it != price_.end() ? it->second : p.entry;
    return p.size * (px - p.entry);
}

double PaperBroker::equityLocked() const {
    double e = wallet_;
    for (const auto& [sym, p] : pos_) e += upnlLocked(sym, p);
    return e;
}

double PaperBroker::usedMarginLocked() const {
    double m = 0;
    for (const auto& [sym, p] : pos_) m += std::fabs(p.size) * p.entry / std::max(1.0, p.leverage);
    for (const auto& o : orders_) {
        if (o.reduceOnly) continue;
        auto lev = leverage_.count(o.symbol) ? leverage_.at(o.symbol) : kDefaultLeverage;
        m += o.qty * o.price / std::max(1.0, lev);
    }
    return m;
}

double PaperBroker::availableLocked() const { return equityLocked() - usedMarginLocked(); }

double PaperBroker::liqPriceLocked(const std::string& symbol, const Pos& p) const {
    // Cross margin: the price at which total equity equals maintenance margin,
    // holding every other position at its current price.
    double others = wallet_;
    double otherMaint = 0;
    for (const auto& [sym, q] : pos_) {
        if (sym == symbol) continue;
        others += upnlLocked(sym, q);
        auto it = price_.find(sym);
        otherMaint += std::fabs(q.size) * (it != price_.end() ? it->second : q.entry) * kMaintMargin;
    }
    double s = p.size;
    if (std::fabs(s) < kEps) return 0;
    // others - otherMaint + s*(P - entry) = mmr*|s|*P
    double k = s > 0 ? s * (1 - kMaintMargin) : s * (1 + kMaintMargin);
    double P = (s * p.entry - (others - otherMaint)) / k;
    return P > 0 ? P : 0;
}

std::string PaperBroker::validateStopsLocked(double ref, bool isLong, double sl, double tp) const {
    if (sl > 0) {
        if (isLong && sl >= ref) return "stop-loss must be below the price for a long";
        if (!isLong && sl <= ref) return "stop-loss must be above the price for a short";
    }
    if (tp > 0) {
        if (isLong && tp <= ref) return "take-profit must be above the price for a long";
        if (!isLong && tp >= ref) return "take-profit must be below the price for a short";
    }
    return {};
}

double PaperBroker::fillLocked(const std::string& symbol, Side side, double qty, double price, double feeRate,
                               const std::string& note, const std::string& order) {
    double signedQty = side == Side::Buy ? qty : -qty;
    double fee = qty * price * feeRate;
    wallet_ -= fee;
    stats_.fees += fee;

    double realized = 0;
    auto it = pos_.find(symbol);
    if (it == pos_.end()) {
        Pos p;
        p.size = signedQty;
        p.entry = price;
        p.leverage = leverage_.count(symbol) ? leverage_[symbol] : kDefaultLeverage;
        pos_[symbol] = p;
    } else {
        Pos& p = it->second;
        bool sameDir = (p.size > 0) == (signedQty > 0);
        if (sameDir) {
            double newSize = p.size + signedQty;
            p.entry = (std::fabs(p.size) * p.entry + qty * price) / std::fabs(newSize);
            p.size = newSize;
        } else {
            double closeQty = std::min(qty, std::fabs(p.size));
            realized = closeQty * (price - p.entry) * (p.size > 0 ? 1 : -1);
            wallet_ += realized;
            double newSize = p.size + signedQty;
            if (std::fabs(newSize) < kEps) {
                pos_.erase(it);
            } else if ((newSize > 0) != (p.size > 0)) {
                // Flipped through zero: the remainder opens a fresh position.
                p.size = newSize;
                p.entry = price;
                p.sl = p.tp = 0;
            } else {
                p.size = newSize;
            }
        }
    }

    Fill f;
    f.time = nowSeconds();
    f.order = order;
    f.symbol = symbol;
    f.side = side;
    f.price = price;
    f.qty = qty;
    f.fee = fee;
    f.realizedPnl = realized;
    f.note = note;
    fills_.push_front(f);
    while (fills_.size() > 500) fills_.pop_back();

    if (realized != 0) {
        stats_.closedTrades++;
        if (realized > 0) stats_.wins++;
        stats_.realized += realized;
    }
    logTrade("[paper] " + note + " " + sideApi(side) + " " + fmt(qty, 6) + " " + symbol + " @ " + fmt(price, 6) +
             (realized != 0 ? "  realized PnL " + fmt(realized, 2) + " USDT" : ""));
    return realized;
}

void PaperBroker::checkLiquidationLocked() {
    if (pos_.empty()) return;
    double maint = 0;
    for (const auto& [sym, p] : pos_) {
        auto it = price_.find(sym);
        maint += std::fabs(p.size) * (it != price_.end() ? it->second : p.entry) * kMaintMargin;
    }
    if (equityLocked() > maint) return;
    logWarn("[paper] equity fell to maintenance margin - liquidating all positions");
    std::vector<std::string> syms;
    for (const auto& [sym, p] : pos_) syms.push_back(sym);
    for (const auto& sym : syms) {
        const Pos& p = pos_[sym];
        double px = price_.count(sym) ? price_[sym] : p.entry;
        fillLocked(sym, p.size > 0 ? Side::Sell : Side::Buy, std::fabs(p.size), px, kTakerFee, "liquidation");
    }
    orders_.clear();
    if (wallet_ < 0) wallet_ = 0;
}

// ---- Public API ----------------------------------------------------------------

Account PaperBroker::account() const {
    std::lock_guard lock(mu_);
    Account a;
    a.valid = true;
    a.wallet = wallet_;
    a.equity = equityLocked();
    a.upnl = a.equity - wallet_;
    a.available = std::max(0.0, availableLocked());
    return a;
}

std::vector<Position> PaperBroker::positions() const {
    std::lock_guard lock(mu_);
    std::vector<Position> out;
    for (const auto& [sym, p] : pos_) {
        Position x;
        x.symbol = sym;
        x.size = p.size;
        x.entry = p.entry;
        auto it = price_.find(sym);
        x.mark = it != price_.end() ? it->second : p.entry;
        x.leverage = p.leverage;
        x.upnl = upnlLocked(sym, p);
        x.liqPrice = liqPriceLocked(sym, p);
        x.stopLoss = p.sl;
        x.takeProfit = p.tp;
        x.margin = std::fabs(p.size) * p.entry / std::max(1.0, p.leverage);
        out.push_back(x);
    }
    return out;
}

std::vector<Order> PaperBroker::openOrders() const {
    std::lock_guard lock(mu_);
    return orders_;
}

std::vector<Fill> PaperBroker::fills() const {
    std::lock_guard lock(mu_);
    return {fills_.begin(), fills_.end()};
}

ActionResult PaperBroker::placeOrder(const OrderRequest& req, const Instrument& ins) {
    std::lock_guard lock(mu_);
    ActionResult res;
    double qty = floorToStep(req.qty, ins.qtyStep);
    if (qty <= 0 || qty + kEps < ins.minOrderQty) {
        res.message = "quantity below the minimum (" + ins.qtyStepStr + " step, min " + fmt(ins.minOrderQty, 8) + ")";
        return res;
    }
    auto pit = price_.find(req.symbol);
    if (pit == price_.end() || pit->second <= 0) {
        res.message = "no price for " + req.symbol + " yet - open its chart first";
        return res;
    }
    double last = pit->second;
    if (req.type == OrderType::Limit && !(req.price > 0)) {
        res.message = "limit orders need a price";
        return res;
    }

    if (req.leverage > 0) {
        double lev = std::clamp(static_cast<double>(req.leverage), 1.0, std::max(1.0, ins.maxLeverage));
        leverage_[req.symbol] = lev;
        if (auto it = pos_.find(req.symbol); it != pos_.end()) it->second.leverage = lev;
    }
    double lev = leverage_.count(req.symbol) ? leverage_[req.symbol] : kDefaultLeverage;

    auto posIt = pos_.find(req.symbol);
    double curSize = posIt != pos_.end() ? posIt->second.size : 0;
    double signedQty = req.side == Side::Buy ? qty : -qty;
    bool reducing = curSize != 0 && ((curSize > 0) != (signedQty > 0));

    if (req.reduceOnly) {
        if (!reducing) {
            res.message = "reduce-only order would not reduce a position";
            return res;
        }
        qty = std::min(qty, std::fabs(curSize));
    }

    double refPrice = req.type == OrderType::Limit && req.price > 0 ? req.price : last;
    // Margin needed for the part of the order that increases exposure.
    double increase = reducing ? std::max(0.0, qty - std::fabs(curSize)) : qty;
    if (increase > 0) {
        double need = increase * refPrice / lev + increase * refPrice * kTakerFee;
        if (need > availableLocked() + kEps) {
            res.message = "insufficient margin: need " + fmt(need, 2) + " USDT, available " +
                          fmt(std::max(0.0, availableLocked()), 2);
            return res;
        }
    }
    // Stops describe the position the order leaves behind.
    bool resultLong = (curSize + signedQty) > 0;
    if (!reducing || std::fabs(signedQty) > std::fabs(curSize)) {
        std::string err = validateStopsLocked(refPrice, resultLong, req.stopLoss, req.takeProfit);
        if (!err.empty()) {
            res.message = err;
            return res;
        }
    }
    double minNotional = ins.minNotional;
    if (!req.reduceOnly && minNotional > 0 && qty * refPrice < minNotional) {
        res.message = "order value below the minimum of " + fmt(minNotional, 2) + " USDT";
        return res;
    }

    bool marketable = req.type == OrderType::Market ||
                      (req.side == Side::Buy ? req.price >= last : req.price <= last);
    if (marketable && req.type == OrderType::Limit && req.postOnly) {
        res.message = "the price is there already, and a post-only order may not fill at once";
        return res;
    }
    std::string id = "P" + std::to_string(nextId_++);
    if (marketable) {
        fillLocked(req.symbol, req.side, qty, last, kTakerFee, req.tag.empty() ? "market" : req.tag, id);
        if (auto it = pos_.find(req.symbol); it != pos_.end() && !req.reduceOnly) {
            if (req.stopLoss > 0) it->second.sl = req.stopLoss;
            if (req.takeProfit > 0) it->second.tp = req.takeProfit;
        }
        checkLiquidationLocked();
        res.message = "filled " + fmt(qty, ins.qtyStep < 1 ? decimalsOf(ins.qtyStepStr) : 0) + " @ " +
                      fmt(last, decimalsOf(ins.tickSizeStr));
    } else {
        Order o;
        o.id = id;
        o.tag = req.tag;
        o.symbol = req.symbol;
        o.side = req.side;
        o.type = OrderType::Limit;
        o.price = roundToStep(req.price, ins.tickSize);
        o.qty = qty;
        o.reduceOnly = req.reduceOnly;
        o.stopLoss = req.stopLoss;
        o.takeProfit = req.takeProfit;
        o.created = nowSeconds();
        o.status = "New";
        orders_.push_back(o);
        logTrade("[paper] limit " + std::string(sideApi(req.side)) + " " + fmt(qty, 6) + " " + req.symbol + " @ " +
                 fmt(o.price, 6) + " placed");
        res.message = "limit order placed";
    }
    res.ok = true;
    res.id = id;
    saveLocked();
    return res;
}

ActionResult PaperBroker::cancelOrder(const std::string& symbol, const std::string& orderId) {
    std::lock_guard lock(mu_);
    auto it = std::find_if(orders_.begin(), orders_.end(),
                           [&](const Order& o) { return o.id == orderId && o.symbol == symbol; });
    if (it == orders_.end()) return {false, orderId, "order not found", true};
    orders_.erase(it);
    saveLocked();
    return {true, orderId, "cancelled"};
}

ActionResult PaperBroker::amendOrder(const std::string& symbol, const std::string& orderId, double price, const Instrument& ins) {
    std::lock_guard lock(mu_);
    auto it = std::find_if(orders_.begin(), orders_.end(), [&](const Order& o) { return o.id == orderId && o.symbol == symbol; });
    if (it == orders_.end()) return {false, orderId, "order not found", true};
    if (!(price > 0)) return {false, orderId, "limit orders need a price"};
    it->price = roundToStep(price, ins.tickSize);
    saveLocked();
    return {true, orderId, "moved"};  // at or past the last price it fills with the next one
}

ActionResult PaperBroker::closePosition(const std::string& symbol, const Instrument& ins) {
    (void)ins;
    std::lock_guard lock(mu_);
    auto it = pos_.find(symbol);
    if (it == pos_.end()) return {false, "", "no open position"};
    auto pit = price_.find(symbol);
    if (pit == price_.end()) return {false, "", "no price yet"};
    double size = it->second.size;
    double realized = fillLocked(symbol, size > 0 ? Side::Sell : Side::Buy, std::fabs(size), pit->second,
                                 kTakerFee, "close");
    // Drop reduce-only orders that no longer have anything to reduce.
    orders_.erase(std::remove_if(orders_.begin(), orders_.end(),
                                 [&](const Order& o) { return o.symbol == symbol && o.reduceOnly; }),
                  orders_.end());
    saveLocked();
    return {true, "", "closed, realized " + fmt(realized, 2) + " USDT"};
}

ActionResult PaperBroker::setStops(const std::string& symbol, double stopLoss, double takeProfit,
                                   const Instrument& ins) {
    (void)ins;
    std::lock_guard lock(mu_);
    auto it = pos_.find(symbol);
    if (it == pos_.end()) return {false, "", "no open position"};
    double ref = price_.count(symbol) ? price_[symbol] : it->second.entry;
    std::string err = validateStopsLocked(ref, it->second.size > 0, stopLoss, takeProfit);
    if (!err.empty()) return {false, "", err};
    it->second.sl = stopLoss;
    it->second.tp = takeProfit;
    saveLocked();
    logTrade("[paper] " + symbol + " stops set: SL " + (stopLoss > 0 ? fmt(stopLoss, 6) : "none") + ", TP " +
             (takeProfit > 0 ? fmt(takeProfit, 6) : "none"));
    return {true, "", "stops updated"};
}

void PaperBroker::onPrice(const std::string& symbol, double price) {
    if (!(price > 0)) return;
    std::lock_guard lock(mu_);
    price_[symbol] = price;
    bool changed = false;

    // Resting limit orders.
    for (size_t i = 0; i < orders_.size();) {
        Order o = orders_[i];
        bool hit = o.symbol == symbol && (o.side == Side::Buy ? price <= o.price : price >= o.price);
        if (!hit) {
            ++i;
            continue;
        }
        orders_.erase(orders_.begin() + static_cast<long>(i));
        double qty = o.qty;
        if (o.reduceOnly) {
            auto it = pos_.find(symbol);
            bool reduces = it != pos_.end() && ((it->second.size > 0) != (o.side == Side::Buy));
            if (!reduces) continue;  // nothing left to reduce: drop it
            qty = std::min(qty, std::fabs(it->second.size));
        }
        fillLocked(symbol, o.side, qty, o.price, kMakerFee, "limit fill", o.id);
        if (auto it = pos_.find(symbol); it != pos_.end() && !o.reduceOnly) {
            if (o.stopLoss > 0) it->second.sl = o.stopLoss;
            if (o.takeProfit > 0) it->second.tp = o.takeProfit;
        }
        changed = true;
    }

    // Stop-loss / take-profit.
    if (auto it = pos_.find(symbol); it != pos_.end()) {
        Pos p = it->second;
        bool isLong = p.size > 0;
        const char* why = nullptr;
        if (p.sl > 0 && (isLong ? price <= p.sl : price >= p.sl)) why = "stop loss";
        else if (p.tp > 0 && (isLong ? price >= p.tp : price <= p.tp)) why = "take profit";
        if (why) {
            fillLocked(symbol, isLong ? Side::Sell : Side::Buy, std::fabs(p.size), price, kTakerFee, why);
            orders_.erase(std::remove_if(orders_.begin(), orders_.end(),
                                         [&](const Order& o) { return o.symbol == symbol && o.reduceOnly; }),
                          orders_.end());
            changed = true;
        }
    }

    size_t before = pos_.size();
    checkLiquidationLocked();
    if (pos_.size() != before) changed = true;
    if (changed) saveLocked();
}

void PaperBroker::reset(double balance) {
    std::lock_guard lock(mu_);
    start_ = balance;
    wallet_ = balance;
    pos_.clear();
    orders_.clear();
    fills_.clear();
    stats_ = {};
    saveLocked();
    logTrade("[paper] account reset to " + fmt(balance, 2) + " USDT");
}

double PaperBroker::startingBalance() const {
    std::lock_guard lock(mu_);
    return start_;
}

PaperBroker::Stats PaperBroker::stats() const {
    std::lock_guard lock(mu_);
    return stats_;
}

// ---- Persistence -------------------------------------------------------------

void PaperBroker::saveLocked() const {
    if (path_.empty()) return;
    json j;
    j["version"] = 1;
    j["start"] = start_;
    j["wallet"] = wallet_;
    j["nextId"] = nextId_;
    j["stats"] = {{"closedTrades", stats_.closedTrades},
                  {"wins", stats_.wins},
                  {"realized", stats_.realized},
                  {"fees", stats_.fees}};
    j["leverage"] = json::object();
    for (const auto& [s, l] : leverage_) j["leverage"][s] = l;
    j["positions"] = json::array();
    for (const auto& [s, p] : pos_)
        j["positions"].push_back({{"symbol", s}, {"size", p.size}, {"entry", p.entry}, {"leverage", p.leverage},
                                  {"sl", p.sl}, {"tp", p.tp}});
    j["lastPrices"] = json::object();
    for (const auto& [s, px] : price_)
        if (pos_.count(s)) j["lastPrices"][s] = px;
    j["orders"] = json::array();
    for (const auto& o : orders_)
        j["orders"].push_back({{"id", o.id}, {"tag", o.tag}, {"symbol", o.symbol}, {"side", sideApi(o.side)}, {"price", o.price},
                               {"qty", o.qty}, {"reduceOnly", o.reduceOnly}, {"sl", o.stopLoss},
                               {"tp", o.takeProfit}, {"created", o.created}});
    j["fills"] = json::array();
    for (const auto& f : fills_)
        j["fills"].push_back({{"time", f.time}, {"order", f.order}, {"symbol", f.symbol}, {"side", sideApi(f.side)}, {"price", f.price},
                              {"qty", f.qty}, {"fee", f.fee}, {"pnl", f.realizedPnl}, {"note", f.note}});
    writeFile(path_, j.dump(1));
}

void PaperBroker::load() {
    auto text = readFile(path_);
    if (!text) return;
    try {
        json j = json::parse(*text);
        start_ = j.value("start", start_);
        wallet_ = j.value("wallet", wallet_);
        nextId_ = j.value("nextId", 1L);
        if (j.contains("stats")) {
            const auto& s = j["stats"];
            stats_.closedTrades = s.value("closedTrades", 0);
            stats_.wins = s.value("wins", 0);
            stats_.realized = s.value("realized", 0.0);
            stats_.fees = s.value("fees", 0.0);
        }
        const json levs = j.value("leverage", json::object());
        for (auto& [s, l] : levs.items()) leverage_[s] = l.get<double>();
        for (const auto& p : j.value("positions", json::array())) {
            Pos x;
            x.size = p.value("size", 0.0);
            x.entry = p.value("entry", 0.0);
            x.leverage = p.value("leverage", kDefaultLeverage);
            x.sl = p.value("sl", 0.0);
            x.tp = p.value("tp", 0.0);
            pos_[p.value("symbol", std::string())] = x;
        }
        const json prices = j.value("lastPrices", json::object());
        for (auto& [s, px] : prices.items()) price_[s] = px.get<double>();
        for (const auto& o : j.value("orders", json::array())) {
            Order x;
            x.id = o.value("id", std::string());
            x.tag = o.value("tag", std::string());
            x.symbol = o.value("symbol", std::string());
            x.side = o.value("side", std::string("Buy")) == "Buy" ? Side::Buy : Side::Sell;
            x.type = OrderType::Limit;
            x.price = o.value("price", 0.0);
            x.qty = o.value("qty", 0.0);
            x.reduceOnly = o.value("reduceOnly", false);
            x.stopLoss = o.value("sl", 0.0);
            x.takeProfit = o.value("tp", 0.0);
            x.created = o.value("created", 0.0);
            x.status = "New";
            orders_.push_back(x);
        }
        for (const auto& f : j.value("fills", json::array())) {
            Fill x;
            x.time = f.value("time", 0.0);
            x.order = f.value("order", std::string());
            x.symbol = f.value("symbol", std::string());
            x.side = f.value("side", std::string("Buy")) == "Buy" ? Side::Buy : Side::Sell;
            x.price = f.value("price", 0.0);
            x.qty = f.value("qty", 0.0);
            x.fee = f.value("fee", 0.0);
            x.realizedPnl = f.value("pnl", 0.0);
            x.note = f.value("note", std::string());
            fills_.push_back(x);
        }
    } catch (const std::exception& e) {
        logWarn(std::string("paper state could not be read, starting fresh: ") + e.what());
    }
}

}  // namespace cw
