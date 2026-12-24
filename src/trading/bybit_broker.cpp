#include "trading/bybit_broker.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "core/log.hpp"
#include "core/util.hpp"

namespace cw {

using bybit::json;
using bybit::num;
using bybit::str;

namespace {

constexpr int kNoSuchOrder = 110001;   // "order not exists or too late to cancel"
constexpr int kTooManyVisits = 10006;  // over the rate limit: nothing was done
constexpr size_t kFillsKept = 2000;

std::string priceStr(double v, const Instrument& ins) {
    return formatStepRound(v, ins.tickSize, decimalsOf(ins.tickSizeStr));
}

std::string qtyStr(double v, const Instrument& ins) {
    return formatStepFloor(v, ins.qtyStep, decimalsOf(ins.qtyStepStr));
}

// A random (version 4) UUID: Bybit wants one per transfer.
std::string uuid4() {
    static std::mt19937_64 rng{std::random_device{}()};
    uint64_t a = rng(), b = rng();
    a = (a & 0xFFFFFFFFFFFF0FFFull) | 0x0000000000004000ull;  // version 4
    b = (b & 0x3FFFFFFFFFFFFFFFull) | 0x8000000000000000ull;  // RFC 4122 variant
    char out[40];
    std::snprintf(out, sizeof(out), "%08x-%04x-%04x-%04x-%012llx", static_cast<unsigned>(a >> 32),
                  static_cast<unsigned>((a >> 16) & 0xFFFF), static_cast<unsigned>(a & 0xFFFF),
                  static_cast<unsigned>(b >> 48), static_cast<unsigned long long>(b & 0xFFFFFFFFFFFFull));
    return out;
}

}  // namespace

namespace {

// Bybit sends these as JSON booleans; "true"/"false" strings are read too.
bool flag(const json& o, const char* key, bool dflt) {
    auto it = o.find(key);
    if (it == o.end() || it->is_null()) return dflt;
    if (it->is_boolean()) return it->get<bool>();
    if (it->is_string()) return it->get_ref<const std::string&>() != "false";
    if (it->is_number()) return it->get<double>() != 0;
    return dflt;
}

}  // namespace

Account parseWalletBalance(const json& result, const std::string& marginMode) {
    Account acct;
    auto list = result.value("list", json::array());
    if (list.empty()) return acct;
    const auto& a = list[0];
    acct.valid = true;
    acct.marginMode = marginMode;
    acct.equity = num(a, "totalEquity");
    acct.available = num(a, "totalAvailableBalance");
    acct.wallet = num(a, "totalWalletBalance");
    acct.upnl = num(a, "totalPerpUPL");
    if (!str(a, "totalInitialMargin").empty()) acct.initialMargin = num(a, "totalInitialMargin");
    // Isolated margin: only USDT is margin, and the account-wide totals are empty (or say nothing
    // useful), so the USDT coin decides.
    const bool isolated = marginMode == "ISOLATED_MARGIN" || str(a, "totalAvailableBalance").empty();
    std::vector<std::pair<double, std::string>> off;  // (USD, coin) that is not margin
    double allUsd = 0;
    for (const auto& c : a.value("coin", json::array())) {
        const std::string coin = str(c, "coin");
        const double usd = num(c, "usdValue"), eq = num(c, "equity");
        if (usd > 0) allUsd += usd;
        // The coin's price in USD from Bybit's own numbers (stablecoins: 1).
        const double px = eq > 0 && usd > 0 ? usd / eq : (coin == "USDT" || coin == "USDC") ? 1.0 : 0.0;
        acct.locked += num(c, "locked") * px;
        const bool margin = isolated ? coin == "USDT" : flag(c, "marginCollateral", true) && flag(c, "collateralSwitch", true);
        if (!margin && usd >= 0.01) off.push_back({usd, coin});
        if (isolated && coin == "USDT") {
            const double wallet = num(c, "walletBalance"), upl = num(c, "unrealisedPnl");
            const double im = num(c, "totalPositionIM") + num(c, "totalOrderIM");
            if (!(acct.equity > 0)) acct.equity = str(c, "equity").empty() ? wallet + upl : eq;
            if (!(acct.wallet > 0)) acct.wallet = wallet;
            if (str(a, "totalPerpUPL").empty() || acct.upnl == 0) acct.upnl = upl;
            acct.available = std::max(0.0, wallet - im - num(c, "locked") + std::min(0.0, upl));
            acct.initialMargin = im;
        }
    }
    // Isolated with no USDT at all: the other coins are what the account holds.
    if (isolated && !(acct.equity > 0)) acct.equity = allUsd;
    if (isolated && acct.marginMode.empty()) acct.marginMode = "ISOLATED_MARGIN";  // empty totals: that is what it is
    std::stable_sort(off.begin(), off.end(), [](const auto& x, const auto& y) { return x.first > y.first; });  // ties: Bybit's order
    for (size_t i = 0; i < off.size(); ++i) {
        acct.nonMargin += off[i].first;
        if (i < 3) acct.nonMarginCoins += (i ? ", " : "") + off[i].second;
    }
    if (off.size() > 3) acct.nonMarginCoins += " and " + std::to_string(off.size() - 3) + " more";
    return acct;
}

HeldReason heldReason(const Account& a, int open) {
    if (!a.valid || a.available >= 1 || a.equity < 1) return {};
    // The biggest of what Bybit holds back explains it.
    enum { None, Margin, Spot, Coins } cause = None;
    double most = 1;  // at least 1 USD
    if (a.initialMargin >= most) cause = Margin, most = a.initialMargin;
    if (a.locked >= most) cause = Spot, most = a.locked;
    if (a.nonMargin >= most) cause = Coins, most = a.nonMargin;
    const std::string usd = fmt(most, 2) + " USD";
    switch (cause) {
        case Margin:
            if (open > 0)
                return {"All your margin is in use", "Your open positions and orders hold " + usd +
                                                         " of margin. Close or cancel something, or use a smaller amount."};
            return {"Your margin is held elsewhere",
                    "Bybit holds " + usd + " as margin for positions or orders this app does not show: USDC or inverse "
                    "contracts, options, or orders made in the Bybit app. Close or cancel them there."};
        case Spot:
            return {"Spot orders hold your money", usd + " is locked by open spot orders. Cancel them in the Bybit app "
                                                         "(Orders, Spot) to trade with it."};
        case Coins:
            if (a.marginMode == "ISOLATED_MARGIN")
                return {"Isolated margin trades with USDT only",
                        usd + " is in " + a.nonMarginCoins + ". Convert it to USDT, or switch the account to cross "
                        "margin in the Bybit app."};
            return {"Your coins are not used as margin",
                    usd + " is in " + a.nonMarginCoins + ", which Bybit does not count as margin. Turn their Collateral "
                    "switch on in the Bybit app (Assets, Unified Trading, Collateral), or convert them to USDT."};
        case None:
            break;
    }
    if (open > 0)
        return {"All your margin is in use", "Your open positions and orders hold it. Close or cancel something, or use "
                                             "a smaller amount."};
    return {"Nothing is available to trade",
            "Bybit shows " + fmt(a.equity, 2) + " USD in the account and " + fmt(a.available, 2) +
                " available, with nothing open here. Coins other than USDT count only partly as margin, some not at all; "
                "the Bybit app shows what holds the rest."};
}

bool forcedExecution(const std::string& execType, const std::string& createType) {
    return execType == "AdlTrade" || execType == "BustTrade" || createType == "CreateByLiq" || createType == "CreateByAdl_PassThrough" ||
           createType == "CreateByTakeOver_PassThrough";
}

bool keyRefused(const bybit::Result& r) {
    if (r.ok) return false;
    // Invalid key, wrong signature, no permission, another IP address, expired.
    for (const int code : {10003, 10004, 10005, 10010, 33004})
        if (r.retCode == code) return true;
    return r.error.rfind("HTTP 401", 0) == 0 || r.error.rfind("API key/secret not set", 0) == 0;
}

Account::Key parseKeyInfo(const json& r) {
    Account::Key k;
    if (!r.is_object() || !r.contains("permissions")) return k;
    k.known = true;
    // "*" and "" stand for any address.
    for (const auto& ip : r.value("ips", json::array())) k.tied |= ip.is_string() && !ip.get<std::string>().empty() && ip.get<std::string>() != "*";
    // "2026-03-24T07:20:55Z"; in 1970 for one that does not end.
    std::tm t{};
    if (std::sscanf(str(r, "expiredAt").c_str(), "%d-%d-%dT%d:%d:%d", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min, &t.tm_sec) == 6 && t.tm_year > 1970) {
        t.tm_year -= 1900;
        t.tm_mon -= 1;
        k.expires = static_cast<double>(timegm(&t));
    }
    const auto may = [&](const char* group, const char* what) {
        const json p = r["permissions"].is_object() ? r["permissions"].value(group, json::array()) : json::array();
        return std::any_of(p.begin(), p.end(), [&](const json& x) { return x.is_string() && x.get<std::string>() == what; });
    };
    const bool writes = num(r, "readOnly") == 0;
    k.trades = writes && (may("ContractTrade", "Order") || may("Derivatives", "DerivativesTrade"));
    k.transfers = writes && may("Wallet", "AccountTransfer");
    return k;
}

double parseFundingUsdt(const json& result, std::string* amount) {
    auto bal = result.value("balance", json::array());
    if (bal.is_object()) bal = json::array({bal});  // the one-coin query answers with an object
    for (const auto& b : bal) {
        if (!b.is_object() || str(b, "coin") != "USDT") continue;
        std::string t = str(b, "transferBalance");
        if (t.empty()) t = str(b, "walletBalance");
        if (amount) *amount = t;
        return toDouble(t);
    }
    return -1;
}

BybitBroker::BybitBroker(TradeEnv env, bybit::ApiKeys keys, const std::string& tradeRest)
    : env_(env), rest_(tradeRest.empty() ? bybit::endpointsFor(env).tradeRest : tradeRest) {
    rest_.setKeys(std::move(keys));
}

std::string BybitBroker::linkId(const std::string& tag) {
    static std::mutex mu;
    static std::mt19937_64 rng{std::random_device{}()};
    std::lock_guard lock(mu);
    // "cw-flow-1766476800000-12345"; Bybit takes up to 36 letters, digits, - and _.
    return "cw-" + (tag.empty() ? std::string() : tag.substr(0, 13) + "-") + std::to_string(nowMillis()) + "-" + std::to_string(rng() % 100000);
}

std::string BybitBroker::tagOf(const std::string& link) {
    if (link.rfind("cw-", 0) != 0) return "";
    const std::string tag = link.substr(3, link.find('-', 3) - 3);
    return tag.empty() || std::isdigit(static_cast<unsigned char>(tag[0])) ? "" : tag;
}

bybit::Result BybitBroker::post(const std::string& path, const json& body) {
    bybit::Result r;
    for (int attempt = 0; attempt < 5; ++attempt) {
        double wait = 0;
        {
            std::lock_guard lock(paceMu_);
            double& next = nextPost_[path];
            const double now = monoSeconds(), slot = std::max(next, now + (attempt > 0 ? 0.5 : 0.0));
            next = slot + postEvery_;
            wait = slot - now;
        }
        if (wait > 0) std::this_thread::sleep_for(std::chrono::duration<double>(wait));
        r = rest_.privatePost(path, body);
        if (r.ok || r.retCode != kTooManyVisits) break;
    }
    return r;
}

void BybitBroker::refresh() {
    std::lock_guard one(refreshMu_);
    if (!timeSynced_) {
        rest_.syncTime();
        timeSynced_ = true;
    }
    Account acct;
    std::vector<Position> pos;
    std::vector<Order> orders;
    std::vector<Fill> fills;
    std::vector<std::string> fillIds;
    std::string error;

    // The margin mode decides which coins are margin (isolated: USDT only). Checked every few minutes.
    if (monoSeconds() - lastModeCheck_ > (marginMode_.empty() ? 60 : 300)) {
        lastModeCheck_ = monoSeconds();
        auto info = rest_.privateGet("/v5/account/info");
        if (info.ok) marginMode_ = str(info.result, "marginMode");
    }
    auto w = rest_.privateGet("/v5/account/wallet-balance", {{"accountType", "UNIFIED"}});
    if (w.ok) {
        acct = parseWalletBalance(w.result, marginMode_);
    } else {
        error = "wallet: " + w.describe();
        acct.refused = keyRefused(w);
    }
    // Is the key about to end, and what may it do? A failure says nothing and stops nothing: it is asked again.
    if (w.ok && monoSeconds() > nextKeyCheck_) {
        const auto k = rest_.privateGet("/v5/user/query-api");
        if (k.ok) key_ = parseKeyInfo(k.result);
        nextKeyCheck_ = monoSeconds() + (k.ok ? 4 * 3600 : 1800);
    }
    acct.key = key_;
    // An empty trading account: is the money in the Funding wallet? Bybit puts deposits there, and
    // it cannot trade. Demo trading has no Funding wallet. Checked at most once a minute.
    double fundingNow;
    {
        std::lock_guard lock(mu_);
        fundingNow = funding_;
    }
    if (acct.valid && acct.equity < 1 && env_ != TradeEnv::Demo && monoSeconds() - lastFundingCheck_ > 60) {
        lastFundingCheck_ = monoSeconds();
        std::string amount;
        fundingNow = queryFunding(&amount, nullptr);
        std::lock_guard lock(mu_);
        funding_ = fundingNow;
        fundingAmount_ = amount;
    }
    acct.funding = fundingNow;

    // Open orders, 50 a page. Before the positions: what an order that is gone has filled, they show.
    bool ordersOk = true;
    std::string cursor;
    for (int page = 0; page < 10; ++page) {
        bybit::Query q = {{"category", "linear"}, {"settleCoin", "USDT"}, {"limit", "50"}};
        if (!cursor.empty()) q.push_back({"cursor", cursor});
        auto o = rest_.privateGet("/v5/order/realtime", q);
        if (!o.ok) {
            ordersOk = false;
            if (error.empty()) error = "orders: " + o.describe(), acct.refused = keyRefused(o);
            break;
        }
        const json list = o.result.value("list", json::array());
        for (const auto& item : list) {
            Order x;
            x.id = str(item, "orderId");
            x.tag = tagOf(str(item, "orderLinkId"));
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
            if (std::none_of(orders.begin(), orders.end(), [&](const Order& y) { return y.id == x.id; })) orders.push_back(x);
        }
        cursor = str(o.result, "nextPageCursor");
        if (list.size() < 50 || cursor.empty()) break;
    }

    // Positions, 200 a page. All of them or none: one that is missing would look closed.
    bool positionsOk = true;
    const auto readPositions = [&](bybit::Query q, std::string* next) {
        auto p = rest_.privateGet("/v5/position/list", q);
        if (!p.ok) {
            positionsOk = false;
            if (error.empty()) error = "positions: " + p.describe(), acct.refused = keyRefused(p);
            return;
        }
        const json list = p.result.value("list", json::array());
        if (next) *next = list.size() < 200 ? std::string() : str(p.result, "nextPageCursor");
        for (const auto& item : list) {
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
            if (std::none_of(pos.begin(), pos.end(), [&](const Position& y) { return y.symbol == x.symbol; })) pos.push_back(x);
        }
    };
    cursor.clear();
    int pages = 0;
    do {
        bybit::Query q = {{"category", "linear"}, {"settleCoin", "USDT"}, {"limit", "200"}};
        if (!cursor.empty()) q.push_back({"cursor", cursor});
        readPositions(q, &cursor);
    } while (++pages < 10 && positionsOk && !cursor.empty());
    if (pages > 1) {
        // One that changed between two pages may have moved from the second to the first and be on neither: is it closed?
        for (const Position& was : positions())
            if (positionsOk && std::none_of(pos.begin(), pos.end(), [&](const Position& y) { return y.symbol == was.symbol; }))
                readPositions({{"category", "linear"}, {"symbol", was.symbol}}, nullptr);
    }

    // Fills, newest first, back to the last ones seen: none is missed when many come at once. The first time the last
    // 50, and further back only when the exchange closed something by force among them.
    bool fillsOk = true;
    cursor.clear();
    const bool first = !fillsRead_;
    for (int page = 0; page < 5; ++page) {
        bybit::Query q = {{"category", "linear"}, {"limit", first ? "50" : "100"}};
        if (!cursor.empty()) q.push_back({"cursor", cursor});
        auto e = rest_.privateGet("/v5/execution/list", q);
        if (!e.ok) {
            fillsOk = false;  // all of them again next time
            break;
        }
        const json list = e.result.value("list", json::array());
        bool known = false, forced = false;
        for (const auto& item : list) {
            const std::string id = str(item, "execId");
            if (std::find(seen_.begin(), seen_.end(), id) != seen_.end()) {
                known = true;
                continue;
            }
            if (std::find(fillIds.begin(), fillIds.end(), id) != fillIds.end()) continue;
            Fill f;
            f.id = id;
            f.time = num(item, "execTime") / 1000.0;
            f.order = str(item, "orderId");
            f.symbol = str(item, "symbol");
            f.side = str(item, "side") == "Sell" ? Side::Sell : Side::Buy;
            f.price = num(item, "execPrice");
            f.qty = num(item, "execQty");
            f.fee = num(item, "execFee");
            f.note = str(item, "execType");
            f.forced = forcedExecution(f.note, str(item, "createType"));
            forced |= f.forced;
            if (num(item, "closedSize") > 0) f.note += " (close)";
            fills.push_back(f);
            fillIds.push_back(id);
        }
        cursor = str(e.result, "nextPageCursor");
        if ((first && !forced) || known || list.empty() || cursor.empty()) break;
    }

    acct.error = error;
    std::lock_guard lock(mu_);
    acct_ = acct;
    refreshedAt_ = monoSeconds();
    if (positionsOk) pos_ = std::move(pos);
    if (ordersOk) orders_ = std::move(orders);
    if (fillsOk) {
        fillsRead_ = true;
        fills_.insert(fills_.begin(), fills.begin(), fills.end());
        seen_.insert(seen_.begin(), fillIds.begin(), fillIds.end());
        if (fills_.size() > kFillsKept) fills_.resize(kFillsKept);
        if (seen_.size() > kFillsKept) seen_.resize(kFillsKept);
    }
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
std::vector<Fill> BybitBroker::forcedFills() const {
    std::lock_guard lock(mu_);
    std::vector<Fill> out;
    std::copy_if(fills_.begin(), fills_.end(), std::back_inserter(out), [](const Fill& f) { return f.forced; });
    return out;
}
double BybitBroker::refreshedAt() const {
    std::lock_guard lock(mu_);
    return refreshedAt_;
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
    auto r = post("/v5/position/set-leverage", body);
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
                 {"orderLinkId", linkId(req.tag)}};
    if (req.type == OrderType::Limit) {
        body["price"] = priceStr(req.price, ins);
        body["timeInForce"] = req.postOnly ? "PostOnly" : "GTC";
    } else {
        body["timeInForce"] = "IOC";
    }
    if (req.reduceOnly) body["reduceOnly"] = true;
    if (req.stopLoss > 0 || req.takeProfit > 0) {
        body["tpslMode"] = "Full";
        if (req.stopLoss > 0) body["stopLoss"] = priceStr(req.stopLoss, ins);
        if (req.takeProfit > 0) body["takeProfit"] = priceStr(req.takeProfit, ins);
    }
    auto r = post("/v5/order/create", body);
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
    auto r = post("/v5/order/cancel", {{"category", "linear"}, {"symbol", symbol}, {"orderId", orderId}});
    if (!r.ok) return {false, orderId, r.describe(), r.retCode == kNoSuchOrder};
    logTrade("[" + std::string(envLabel(env_)) + "] cancelled order " + orderId);
    return {true, orderId, "cancelled"};
}

ActionResult BybitBroker::amendOrder(const std::string& symbol, const std::string& orderId, double price, const Instrument& ins) {
    auto r = post("/v5/order/amend", {{"category", "linear"}, {"symbol", symbol}, {"orderId", orderId}, {"price", priceStr(price, ins)}});
    // It rests at that price already: Bybit calls it an error ("order not modified", "the order remains unchanged ...").
    const bool same = r.retMsg.find("not modified") != std::string::npos || r.retMsg.find("unchanged") != std::string::npos;
    if (!r.ok && !same) return {false, orderId, r.describe(), r.retCode == kNoSuchOrder};
    return {true, orderId, "moved to " + priceStr(price, ins)};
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
                     {"orderLinkId", linkId("")}};
        auto r = post("/v5/order/create", body);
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
    auto r = post("/v5/position/trading-stop", body);
    if (!r.ok) return {false, "", r.describe()};
    logTrade("[" + std::string(envLabel(env_)) + "] " + symbol + " stops set: SL " +
             (stopLoss > 0 ? priceStr(stopLoss, ins) : "none") + ", TP " +
             (takeProfit > 0 ? priceStr(takeProfit, ins) : "none"));
    return {true, "", "stops updated"};
}

double BybitBroker::queryFunding(std::string* amount, std::string* err) {
    auto f = rest_.privateGet("/v5/asset/transfer/query-account-coins-balance", {{"accountType", "FUND"}, {"coin", "USDT"}});
    if (!f.ok) {
        if (err) *err = f.describe();
        return -1;
    }
    double v = parseFundingUsdt(f.result, amount);
    return v < 0 ? 0 : v;  // USDT not listed: none there
}

ActionResult BybitBroker::addDemoFunds(double usdt) {
    if (env_ != TradeEnv::Demo) return {false, "", "Demo money is only for Bybit Demo trading."};
    char amt[32];
    std::snprintf(amt, sizeof(amt), "%.0f", std::clamp(usdt, 1.0, 100000.0));
    json item = {{"coin", "USDT"}, {"amountStr", std::string(amt)}};
    json body = {{"adjustType", 0}, {"utaDemoApplyMoney", json::array({item})}};
    auto r = rest_.privatePost("/v5/account/demo-apply-money", body);
    if (!r.ok) return {false, "", "Bybit did not add demo money: " + r.describe()};
    logTrade("[DEMO] asked for " + std::string(amt) + " demo USDT");
    return {true, "", "Added " + std::string(amt) + " demo USDT"};
}

ActionResult BybitBroker::moveFundingToTrading() {
    if (env_ == TradeEnv::Demo) return {false, "", "Bybit Demo trading has no Funding wallet."};
    std::string err, amount;
    double have = queryFunding(&amount, &err);
    if (have < 0) return {false, "", "Could not read the Funding wallet: " + err};
    // Whole cents, never more than is there.
    double cents = std::floor(have * 100 + 1e-6) / 100;
    if (cents < 0.01) return {false, "", "There is no USDT in your Funding wallet."};
    char amt[32];
    std::snprintf(amt, sizeof(amt), "%.2f", cents);
    json body = {{"transferId", uuid4()}, {"coin", "USDT"}, {"amount", std::string(amt)},
                 {"fromAccountType", "FUND"}, {"toAccountType", "UNIFIED"}};
    auto r = rest_.privatePost("/v5/asset/transfer/inter-transfer", body);
    if (!r.ok) {
        std::string m = "The transfer failed (" + r.describe() + ").";
        if (r.retCode == 10005 || r.retCode == 10003 || r.retCode == 10004)
            m += " The API key needs the Account Transfer permission, or move it in the Bybit app: Assets, Transfer, "
                 "from Funding to Unified Trading.";
        return {false, "", m};
    }
    logTrade("[" + std::string(envLabel(env_)) + "] moved " + amt + " USDT from Funding to Unified Trading");
    lastFundingCheck_ = -1e9;  // look again on the next refresh
    return {true, str(r.result, "transferId"), "Moved " + std::string(amt) + " USDT to your trading account"};
}

ActionResult BybitBroker::moveToFunding(double usdt) {
    if (env_ == TradeEnv::Demo) return {false, "", "Bybit Demo trading has no Funding wallet"};
    const double cents = std::floor(usdt * 100 + 1e-6) / 100;
    if (!(cents >= 0.01)) return {false, "", "nothing to move"};
    char amt[32];
    std::snprintf(amt, sizeof(amt), "%.2f", cents);
    const std::string id = uuid4();
    json body = {{"transferId", id}, {"coin", "USDT"}, {"amount", std::string(amt)},
                 {"fromAccountType", "UNIFIED"}, {"toAccountType", "FUND"}};
    auto r = rest_.privatePost("/v5/asset/transfer/inter-transfer", body);
    // No answer: was it done? The same money must not go twice.
    for (int i = 0; i < 5 && !r.ok && r.retCode == -1; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(300 * (i + 1)));
        const auto q = rest_.privateGet("/v5/asset/transfer/query-inter-transfer-list", {{"transferId", id}});
        if (!q.ok || !q.result.contains("list")) continue;
        const json list = q.result["list"];
        r.ok = list.is_array() && !list.empty() && str(list[0], "status") != "FAILED";
        break;
    }
    if (!r.ok) {
        std::string m = "the transfer failed (" + r.describe() + ")";
        if (r.retCode == 10005 || r.retCode == 10003 || r.retCode == 10004)
            m += "; the API key needs the Account Transfer permission";
        return {false, "", m};
    }
    logTrade("[" + std::string(envLabel(env_)) + "] moved " + amt + " USDT from Unified Trading to Funding");
    lastFundingCheck_ = -1e9;
    refresh();
    return {true, id, "Moved " + std::string(amt) + " USDT to your Funding wallet"};
}

}  // namespace cw
