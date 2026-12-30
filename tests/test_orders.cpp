// The orders of a rebalance against a small stand-in for Bybit: limit orders that wait in the book, are moved
// along with the price, fill in parts or not at all, are turned away, lost on the way, or left behind by a crash.
// Run with `make test` (or build/candlewick_test_orders [NAME]).
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "auto/echo_trader.hpp"
#include "auto/flow_trader.hpp"
#include "core/util.hpp"
#include "notify/feed.hpp"
#include "trading/bybit_broker.hpp"
#include "trading/paper_broker.hpp"

using namespace cw;
using nlohmann::json;

static int g_failed = 0, g_checks = 0;
#define CHECK(x) (++g_checks, (x) ? void() : (++g_failed, void(std::printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #x))))

namespace {

constexpr double kTick = 0.01, kStep = 0.001, kMaker = 0.0002, kTaker = 0.00055;

// One Bybit account: its orders, positions and fills, on prices the test sets.
struct FakeBybit {
    struct Ord {
        std::string id, link, symbol;
        bool buy = true, reduce = false, post = false;
        double price = 0, qty = 0, filled = 0;
    };
    std::mutex mu;
    std::map<std::string, double> last;                     // prices
    std::map<std::string, std::pair<double, double>> held;  // size, entry
    std::vector<Ord> open;
    std::vector<json> fills;                                // newest first
    std::vector<std::pair<std::string, json>> posts;        // what was asked of it
    std::function<void(FakeBybit&)> onPrices;               // at every look at the prices; mu is held
    double cash = 10000, fees = 0, share = 1;               // share: of an order that fills when the price comes to it
    int next = 1, tooMany = 0, turnAway = 0, loseAnswer = 0, failed = 0;
    std::string marginMode = "REGULAR_MARGIN", hidden;      // hidden: a position that is on none of the pages
    int breakPage = 0;                                      // the n-th page of the positions does not come
    double late = 0;                                        // seconds a market order takes to show in the positions
    double part = 1;                                        // of a market order that fills; the rest is cancelled
    int refuseMarket = 0;                                   // so many market orders are turned down
    double least = 0;                                       // USDT an order that makes a position smaller must have
    bool oldPositions = false;                              // the positions are answered as they were when this was set
    std::map<std::string, std::pair<double, double>> was;
    size_t unlisted = 0;                                    // the newest fills that are not listed yet
    int refuseKey = 0, refuseOrders = 0, refuseTransfer = 0;  // the code with which it turns the key, orders or transfers down
    json keyInfo = json::object();
    double fund = 0;                                        // in the Funding wallet
    bool loseTransfer = false;                              // the answer about a transfer gets lost
    std::set<std::string> transfers;                        // their ids
    std::vector<std::pair<double, Ord>> later;
    std::atomic<bool> down{false};
    int fd = -1, port = 0;
    std::thread th;

    FakeBybit() {
        fd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        ::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a);
        socklen_t len = sizeof a;
        ::getsockname(fd, reinterpret_cast<sockaddr*>(&a), &len);
        port = ntohs(a.sin_port);
        ::listen(fd, 64);
        th = std::thread([this] {
            for (int c; (c = ::accept(fd, nullptr, nullptr)) >= 0; ::close(c)) serve(c);
        });
    }
    ~FakeBybit() {
        ::shutdown(fd, SHUT_RDWR);
        ::close(fd);
        th.join();
    }
    std::string url() const { return "http://127.0.0.1:" + std::to_string(port); }

    void serve(int c) {
        std::string req;
        char buf[8192];
        size_t want = std::string::npos;
        while (req.size() < want) {
            const ssize_t n = ::recv(c, buf, sizeof buf, 0);
            if (n <= 0) return;
            req.append(buf, static_cast<size_t>(n));
            const size_t h = req.find("\r\n\r\n");
            if (h != std::string::npos && want == std::string::npos) {
                const size_t cl = req.find("Content-Length: ");
                want = h + 4 + (cl != std::string::npos && cl < h ? std::stoul(req.substr(cl + 16)) : 0);
            }
        }
        const size_t sp = req.find(' '), end = req.find(' ', sp + 1);
        const std::string target = req.substr(sp + 1, end - sp - 1), path = target.substr(0, target.find('?'));
        std::map<std::string, std::string> q;
        for (size_t at = target.find('?'); at != std::string::npos;) {
            const size_t eq = target.find('=', at), to = target.find('&', at + 1);
            q[target.substr(at + 1, eq - at - 1)] = target.substr(eq + 1, to == std::string::npos ? to : to - eq - 1);
            at = to;
        }
        const bool post = req.rfind("POST", 0) == 0;
        std::string body, status = "200 OK";
        if (down) {
            status = "500 Down";
            body = "down";
        } else {
            std::lock_guard lock(mu);
            settle();
            json out = {{"retCode", 0}, {"retMsg", "OK"}, {"result", json::object()}};
            bool lost = false;
            if (refuseKey && path.rfind("/v5/market", 0) != 0) refuse(out, refuseKey, "Your api key has expired.");
            else if (post) answerPost(path, json::parse(req.substr(req.find("\r\n\r\n") + 4)), out, lost);
            else answerGet(path, q, out);
            if (lost) return;  // the connection breaks: whoever asked never learns that it worked
            body = out.dump();
        }
        const std::string all = "HTTP/1.1 " + status + "\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
        ::send(c, all.data(), all.size(), MSG_NOSIGNAL);
    }

    void refuse(json& out, int code, const char* why) {
        out["retCode"] = code;
        out["retMsg"] = why;
        ++failed;
    }

    // `qty` of the order at a price: the position, the cash and the list of fills.
    void fill(const Ord& o, double qty, double px, double rate, const char* type = "Trade", const char* cause = "CreateByUser") {
        auto& [size, entry] = held[o.symbol];
        const double was = size, d = o.buy ? qty : -qty;
        size += d;
        if (std::fabs(size) < 1e-9) size = entry = 0;
        else if (was * d >= 0) entry = (std::fabs(was) * entry + qty * px) / std::fabs(size);
        else if (was * size < 0) entry = px;
        cash -= d * px + qty * px * rate;
        fees += qty * px * rate;
        fills.insert(fills.begin(), json{{"execId", "e" + std::to_string(next++)}, {"orderId", o.id}, {"orderLinkId", o.link}, {"symbol", o.symbol}, {"side", o.buy ? "Buy" : "Sell"},
                                     {"execPrice", fmt(px, 2)}, {"execQty", fmt(qty, 3)}, {"execFee", fmt(qty * px * rate, 10)}, {"execTime", std::to_string(nowMillis())}, {"execType", type}, {"createType", cause}});
    }
    // The exchange closes a part of a position by itself, a little off the last price.
    void force(const std::string& symbol, double share, const char* type = "AdlTrade", const char* cause = "CreateByAdl_PassThrough") {
        const double size = held[symbol].first, qty = share >= 1 ? std::fabs(size) : std::round(std::fabs(size) * share / kStep) * kStep;
        if (qty > 0) fill({"x" + std::to_string(next++), "", symbol, size < 0, true, false, 0, 0, 0}, qty, std::round(last[symbol] * 1.01 / kTick) * kTick, kTaker, type, cause);
    }
    void settle() {
        for (size_t i = 0; i < later.size();)
            if (monoSeconds() >= later[i].first) {
                fill(later[i].second, later[i].second.qty, last[later[i].second.symbol], kTaker);
                later.erase(later.begin() + static_cast<long>(i));
            } else {
                ++i;
            }
    }
    // The price of a coin moves: limits it comes to fill, `share` of them at a time.
    void move(const std::string& symbol, double px) {
        last[symbol] = std::round(px / kTick) * kTick;
        for (size_t i = 0; i < open.size();) {
            Ord& o = open[i];
            const double now = last[symbol];
            if (o.symbol != symbol || (o.buy ? now > o.price + 1e-9 : now < o.price - 1e-9)) {
                ++i;
                continue;
            }
            double left = o.qty - o.filled, qty = std::min(left, std::max(kStep, std::round(o.qty * share / kStep) * kStep));
            if (o.reduce) qty = std::min(qty, std::fabs(held[symbol].first));
            if (qty > 1e-9) fill(o, qty, o.price, kMaker);
            o.filled += qty;
            if (o.qty - o.filled < 1e-9 || qty <= 1e-9) open.erase(open.begin() + static_cast<long>(i));
            else ++i;
        }
    }

    json page(const std::vector<json>& all, const std::map<std::string, std::string>& q) {
        // Bybit's cursors come with encoded characters, and are only known as they came.
        const std::string start = "p%3A", at = q.count("cursor") ? q.at("cursor") : start + "0";
        CHECK(at.rfind(start, 0) == 0);
        const size_t limit = q.count("limit") ? std::stoul(q.at("limit")) : 20, from = at.rfind(start, 0) == 0 ? std::stoul(at.substr(start.size())) : 0;
        json list = json::array();
        for (size_t i = from; i < all.size() && i < from + limit; ++i) list.push_back(all[i]);
        return {{"list", list}, {"nextPageCursor", from + limit < all.size() ? start + std::to_string(from + limit) : ""}};
    }
    void answerGet(const std::string& path, const std::map<std::string, std::string>& q, json& out) {
        json& r = out["result"];
        if (path == "/v5/market/time") r = {{"timeNano", std::to_string(nowMillis()) + "000000"}};
        if (path == "/v5/market/tickers") {
            if (onPrices) onPrices(*this);
            json list = json::array();
            for (const auto& [s, px] : last)
                list.push_back({{"symbol", s}, {"lastPrice", fmt(px, 2)}, {"markPrice", fmt(px, 2)}, {"bid1Price", fmt(px - kTick, 2)}, {"ask1Price", fmt(px + kTick, 2)}, {"fundingRate", "0"}});
            r = {{"list", list}};
        }
        if (path == "/v5/account/info") r = {{"marginMode", marginMode}};
        if (path == "/v5/user/query-api") r = keyInfo;
        if (path == "/v5/asset/transfer/query-inter-transfer-list") {
            r = {{"list", json::array()}};
            if (transfers.count(q.at("transferId"))) r["list"].push_back({{"transferId", q.at("transferId")}, {"status", "SUCCESS"}});
        }
        if (path == "/v5/account/wallet-balance") {
            double v = cash;
            for (const auto& [s, p] : held) v += p.first * last[s];
            r = {{"list", {{{"totalEquity", fmt(v, 6)}, {"totalAvailableBalance", fmt(v, 6)}, {"totalWalletBalance", fmt(cash, 6)}, {"totalPerpUPL", "0"}, {"totalInitialMargin", "0"}, {"coin", json::array()}}}}};
        }
        if (path == "/v5/position/list") {
            std::vector<json> all;
            for (const auto& [s, p] : oldPositions ? was : held)
                if (p.first != 0 && (q.count("symbol") ? q.at("symbol") == s : s != hidden))
                    all.push_back({{"symbol", s}, {"side", p.first > 0 ? "Buy" : "Sell"}, {"size", fmt(std::fabs(p.first), 3)}, {"avgPrice", fmt(p.second, 8)}, {"markPrice", fmt(last[s], 2)}, {"leverage", "5"}, {"unrealisedPnl", "0"}});
            if (breakPage > 0 && --breakPage == 0) return refuse(out, 10016, "Server error");
            r = page(all, q);
        }
        if (path == "/v5/order/realtime") {
            std::vector<json> all;
            for (const auto& o : open)
                all.push_back({{"orderId", o.id}, {"orderLinkId", o.link}, {"symbol", o.symbol}, {"side", o.buy ? "Buy" : "Sell"}, {"orderType", "Limit"}, {"price", fmt(o.price, 2)}, {"qty", fmt(o.qty, 3)},
                               {"cumExecQty", fmt(o.filled, 3)}, {"reduceOnly", o.reduce}, {"orderStatus", o.filled > 0 ? "PartiallyFilled" : "New"}, {"createdTime", std::to_string(nowMillis())}});
            r = page(all, q);
        }
        if (path == "/v5/execution/list") r = page({fills.begin() + static_cast<long>(std::min(unlisted, fills.size())), fills.end()}, q);
    }
    void answerPost(const std::string& path, const json& b, json& out, bool& lost) {
        if (tooMany > 0) {
            --tooMany;
            return refuse(out, 10006, "Too many visits!");
        }
        posts.push_back({path, b});
        const std::string symbol = b.value("symbol", "");
        if (path == "/v5/position/set-leverage") return;
        if (path == "/v5/asset/transfer/inter-transfer") {
            if (refuseTransfer) return refuse(out, refuseTransfer, "Permission denied, please check your API key permissions.");
            CHECK(b.value("fromAccountType", "") == "UNIFIED" && b.value("toAccountType", "") == "FUND" && b.value("coin", "") == "USDT");
            const double usdt = std::stod(b.value("amount", "0"));
            cash -= usdt;
            fund += usdt;
            transfers.insert(b.value("transferId", ""));
            lost = loseTransfer;
            return;
        }
        if (path == "/v5/order/create" && refuseOrders) return refuse(out, refuseOrders, "ab not enough for new order");
        if (path == "/v5/order/create") {
            Ord o{"o" + std::to_string(next++), b.value("orderLinkId", ""), symbol, b.value("side", "") == "Buy", b.value("reduceOnly", false), b.value("timeInForce", "") == "PostOnly", 0,
                  std::stod(b.value("qty", "0")), 0};
            const double px = last.at(symbol), size = held.count(symbol) ? held[symbol].first : 0;
            if (o.reduce && size * (o.buy ? 1 : -1) >= 0) return refuse(out, 110017, "reduce-only rule not satisfied");
            if (o.reduce) o.qty = std::min(o.qty, std::fabs(size));
            if (b.value("orderType", "") == "Market" && refuseMarket > 0) {
                --refuseMarket;
                return refuse(out, 10016, "Internal server error");
            }
            if (o.reduce && o.qty < std::fabs(size) && o.qty * px < least) return refuse(out, 110094, "Order does not meet minimum order value 5USDT");
            out["result"] = {{"orderId", o.id}, {"orderLinkId", o.link}};
            if (b.value("orderType", "") == "Market") {
                if (late > 0) later.push_back({monoSeconds() + late, o});
                else fill(o, part < 1 ? std::max(kStep, std::floor(o.qty * part / kStep) * kStep) : o.qty, px, kTaker);
            } else {
                o.price = std::stod(b.value("price", "0"));
                const bool meets = o.buy ? o.price >= px + kTick - 1e-9 : o.price <= px - kTick + 1e-9;
                if (o.post && (meets || turnAway > 0)) turnAway = std::max(0, turnAway - 1);  // accepted, then cancelled at once
                else open.push_back(o);
            }
            if (loseAnswer > 0) {
                --loseAnswer;
                lost = true;
            }
            return;
        }
        const auto it = std::find_if(open.begin(), open.end(), [&](const Ord& o) { return o.id == b.value("orderId", "") && o.symbol == symbol; });
        if (it == open.end()) return refuse(out, 110001, "order not exists or too late to cancel");
        if (path == "/v5/order/cancel") open.erase(it);
        if (path == "/v5/order/amend") {
            const double px = std::stod(b.value("price", "0"));
            if (std::fabs(px - it->price) < 1e-9) return refuse(out, 10001, "The order remains unchanged as the parameters entered match the existing ones");
            it->price = px;
        }
    }

    // For the tests, from outside.
    size_t openOf(const std::string& tag) {
        std::lock_guard lock(mu);
        return static_cast<size_t>(std::count_if(open.begin(), open.end(), [&](const Ord& o) { return BybitBroker::tagOf(o.link) == tag; }));
    }
    double size(const std::string& symbol) {
        std::lock_guard lock(mu);
        return held.count(symbol) ? held[symbol].first : 0.0;
    }
    double equity() {
        std::lock_guard lock(mu);
        double v = cash;
        for (const auto& [s, p] : held) v += p.first * last[s];
        return v;
    }
};

bool until(double seconds, const std::function<bool()>& f) {
    for (const double to = monoSeconds() + seconds; monoSeconds() < to; std::this_thread::sleep_for(std::chrono::milliseconds(5)))
        if (f()) return true;
    return f();
}

Instrument coin(const std::string& base) {
    Instrument ins;
    ins.base = base;
    ins.symbol = base + "USDT";
    ins.quote = "USDT";
    ins.status = "Trading";
    ins.contractType = "LinearPerpetual";
    ins.tickSize = kTick;
    ins.tickSizeStr = "0.01";
    ins.qtyStep = ins.minOrderQty = kStep;
    ins.qtyStepStr = "0.001";
    ins.minNotional = 5;
    ins.maxLeverage = 25;
    return ins;
}

// A book that is told what to hold, on the prices of the exchange.
struct Told {
    std::map<std::string, double> weights;  // base -> share of its money
    std::map<std::string, double> prices;   // symbol -> price
    double at = 0;                          // its decision; 0: each one new
    BookStrategy::Times times{86400, 0};    // when it trades
    std::atomic<int> slow{0};               // milliseconds its download takes
    std::atomic<bool> fails{false};
    EchoMarketData data() const {
        EchoMarketData d;
        for (const auto& [sym, px] : prices) {
            const Instrument ins = coin(sym.substr(0, sym.size() - 4));
            d.symbols[ins.base] = sym;
            d.instruments[sym] = ins;
            d.prices[sym] = px;
        }
        return d;
    }
    BookStrategy book(LimitRule limits) const {
        BookStrategy b = flow::book();
        b.limits = limits;
        b.times = [t = times](const EchoSettings&) { return t; };
        b.download = [this](const bybit::Rest&, const EchoSettings&, const std::atomic<bool>* cancel, const BookStrategy::Progress&) {
            for (int ms = 0; ms < slow && !*cancel; ms += 10) std::this_thread::sleep_for(std::chrono::milliseconds(10));
            EchoMarketData d = data();
            if (fails) d.error = "no data today";
            return d;
        };
        b.targets = [this](const EchoMarketData&, const EchoSettings&, std::set<std::string> skip, double) {
            echo::Targets t;
            for (const auto& [base, w] : weights) {
                if (skip.count(base)) {
                    t.skipped.push_back(base);
                    continue;
                }
                t.weights[base + "USDT"] = w;
                t.vol[base + "USDT"] = 0.05;
                (w > 0 ? t.longs : t.shorts)++;
            }
            t.asof = "test";
            return t;
        };
        return b;
    }
};

struct Setup {
    std::shared_ptr<FakeBybit> ex = std::make_shared<FakeBybit>();
    std::shared_ptr<BybitBroker> broker;
    Told told;
    Config cfg;
    std::string path = EchoTrader::statePath(TradeEnv::Demo, "flow");
    explicit Setup(int coins = 12) {
        std::remove(path.c_str());
        broker = std::make_shared<BybitBroker>(TradeEnv::Demo, bybit::ApiKeys{"k", "s"}, ex->url());
        broker->setPace(0.0005);
        for (int i = 0; i < coins; ++i) {
            const std::string base = "C" + std::to_string(10 + i);
            told.weights[base] = (i % 3 == 2 ? -1 : 1) * (0.05 + 0.005 * (i % 7));
            told.prices[base + "USDT"] = 10 + 3 * i;
        }
        ex->last = told.prices;
        cfg.flow.budget = 1000;
        cfg.flow.learned = false;
    }
    ~Setup() { std::remove(path.c_str()); }
    std::unique_ptr<EchoTrader> trader(LimitRule limits) { return std::make_unique<EchoTrader>(broker, ex->url(), cfg, cfg.flow, told.book(limits)); }
    // It holds what the exchange holds, and its money is what the account made of it.
    void agrees(const EchoTrader& tr, double start) {
        const EchoStatus st = tr.status();
        double worth = st.cash;
        std::lock_guard lock(ex->mu);
        size_t n = 0;
        for (const auto& [s, p] : ex->held) n += p.first != 0;
        CHECK(n == st.holdings.size());
        for (const auto& h : st.holdings) {
            CHECK(std::fabs(ex->held[h.symbol].first - h.qty) < 1e-9);
            worth += h.qty * ex->last[h.symbol];
        }
        double account = ex->cash;
        for (const auto& [s, p] : ex->held) account += p.first * ex->last[s];
        CHECK(std::fabs((worth - 1000) - (account - start)) < 1e-6);
        CHECK(std::fabs(st.feesPaid - ex->fees) < 1e-6);
        if (std::fabs((worth - 1000) - (account - start)) >= 1e-6) std::printf("    its money %+.6f, the account %+.6f\n", worth - 1000, account - start);
    }
    // Every target is held: to a step, or closer than what is worth an order.
    void holdsAll(double loose = 0) {
        for (const auto& [base, w] : told.weights) {
            const double want = w * 1000 / told.prices[base + "USDT"];
            CHECK(std::fabs(ex->size(base + "USDT") - want) < kStep + 1e-9 + loose * std::fabs(want));
        }
    }
};

const LimitRule kFast{6, 0.15, 0.03};  // 15 minutes, every minute, every 5 seconds: 150 times as fast

}  // namespace

static void broker_orders() {
    Setup s(60);
    BybitBroker& b = *s.broker;
    for (int i = 0; i < 60; ++i) {
        OrderRequest r;
        r.symbol = "C" + std::to_string(10 + i) + "USDT";
        r.type = OrderType::Limit;
        r.postOnly = true;
        r.price = s.told.prices[r.symbol] - kTick;
        r.qty = 1;
        r.tag = i < 57 ? "flow" : "";
        CHECK(b.placeOrder(r, coin("X")).ok);
    }
    CHECK(s.ex->posts.back().second.value("timeInForce", "") == "PostOnly");
    b.refresh();
    CHECK(b.account().error.empty() && b.openOrders().size() == 60);  // more than a page
    int mine = 0;
    for (const auto& o : b.openOrders()) mine += o.tag == "flow";
    CHECK(mine == 57);
    CHECK(BybitBroker::tagOf("cw-1766476800000-123") == "" && BybitBroker::tagOf("cw-flow-1766476800000-123") == "flow" && BybitBroker::tagOf("mine") == "" && BybitBroker::tagOf("") == "");
    CHECK(BybitBroker::linkId("a_longer_name").size() <= 36 && BybitBroker::tagOf(BybitBroker::linkId("a_longer_name")) == "a_longer_name");
    // Moved, moved to where it is, and one that is gone.
    const Order o = b.openOrders()[0];
    CHECK(b.amendOrder(o.symbol, o.id, o.price - 0.05, coin("X")).ok && std::fabs(s.ex->open[0].price - (o.price - 0.05)) < 1e-9);
    CHECK(b.amendOrder(o.symbol, o.id, o.price - 0.05, coin("X")).ok);
    CHECK(b.cancelOrder(o.symbol, o.id).ok && !b.cancelOrder(o.symbol, o.id).ok && b.cancelOrder(o.symbol, o.id).gone);
    const ActionResult gone = b.amendOrder(o.symbol, o.id, o.price, coin("X"));
    CHECK(!gone.ok && gone.gone);
    // Too many at once: sent again.
    s.ex->tooMany = 2;
    CHECK(b.cancelOrder(b.openOrders()[1].symbol, b.openOrders()[1].id).ok);
    // Many fills at once: all of them are seen, once, newest first.
    b.refresh();
    {
        std::lock_guard lock(s.ex->mu);
        for (int i = 0; i < 230; ++i) s.ex->fill({"many", "", "C10USDT", true, false, false, 0, 0, 0}, 1, 10, kMaker);
    }
    b.refresh();
    b.refresh();
    size_t many = 0;
    for (const auto& f : b.fills()) many += f.order == "many";
    CHECK(many == 230);
    {
        std::lock_guard lock(s.ex->mu);
        for (int i = 0; i < 230; ++i) s.ex->fill({"more", "", "C10USDT", true, false, false, 0, 0, 0}, 1, 10, kMaker);
    }
    b.refresh();
    many = 0;
    for (const auto& f : b.fills()) many += f.order == "more";
    CHECK(many == 230 && b.fills()[0].order == "more" && b.fills().back().order == "many" && std::fabs(b.fills()[0].fee - 10 * kMaker) < 1e-9);
    // Just started: the last 50 are enough.
    BybitBroker fresh(TradeEnv::Demo, bybit::ApiKeys{"k", "s"}, s.ex->url());
    fresh.refresh();
    CHECK(fresh.fills().size() == 50 && fresh.fills()[0].order == "more");
}

// Prices that go up and down by a few ticks at every look.
static std::function<void(FakeBybit&)> jitter(std::shared_ptr<std::mt19937> rng, std::set<std::string> except = {}) {
    return [rng, except](FakeBybit& x) {
        for (const auto& [sym, px] : std::map<std::string, double>(x.last))
            if (!except.count(sym)) x.move(sym, px + kTick * (static_cast<int>((*rng)() % 7) - 3));
    };
}

static void limits_fill() {
    Setup s(30);
    auto rng = std::make_shared<std::mt19937>(1);
    s.ex->share = 0.4;  // in parts
    // C10 runs away from its buyer, C12 from its seller: both end at market.
    s.ex->onPrices = [j = jitter(rng, {"C10USDT", "C12USDT"})](FakeBybit& x) {
        j(x);
        x.move("C10USDT", x.last["C10USDT"] + 2 * kTick);
        x.move("C12USDT", x.last["C12USDT"] - 2 * kTick);
    };
    // An order of the user's own stays where it is.
    s.ex->open.push_back({"own", "by-hand", "C11USDT", true, false, false, 1, 5, 0});
    auto tr = s.trader(kFast);
    tr->testLoad();
    CHECK(tr->testRebalance(s.told.data()));
    s.holdsAll();
    s.agrees(*tr, 10000);
    CHECK(s.ex->openOf("flow") == 0 && s.ex->open.size() == 1);
    EchoStatus st = tr->status();
    CHECK(st.lastFailed == 0 && st.lastOrders.size() == 30 && st.history.size() == 1 && tr->testLastSlot() > 0);
    int limits = 0, moved = 0;
    std::set<std::string> market;
    for (const auto& [path, b] : s.ex->posts) {
        if (path == "/v5/order/amend") ++moved;
        if (path != "/v5/order/create") continue;
        CHECK(b.value("orderLinkId", "").rfind("cw-flow-", 0) == 0);
        if (b.value("orderType", "") == "Market") market.insert(b.value("symbol", ""));
        else {
            ++limits;
            CHECK(b.value("timeInForce", "") == "PostOnly");
        }
    }
    CHECK(limits == 30 && moved > 10 && market == (std::set<std::string>{"C10USDT", "C12USDT"}));
    // The first one: a tick better than the last price.
    CHECK(st.log.size() > 20 && st.log.back().find("(") != std::string::npos);
    bool said = false;
    for (const auto& l : st.log) said |= l.find("% as limit orders)") != std::string::npos;
    CHECK(said);
    // Then a smaller book, some of it turned round: reductions, closes and flips, all of it as limit orders.
    s.ex->onPrices = jitter(rng);
    for (auto& [base, w] : s.told.weights) w = base == "C13" ? -w : base == "C14" ? 0 : base < "C20" ? w / 2 : w;
    std::erase_if(s.told.weights, [](const auto& x) { return x.second == 0; });
    s.told.prices = s.ex->last;
    s.ex->posts.clear();
    tr->testNextDay();
    const double value = tr->status().value;
    CHECK(tr->testRebalance(s.told.data()));
    CHECK(s.ex->size("C14USDT") == 0 && s.ex->size("C13USDT") * s.told.weights["C13"] > 0);
    CHECK(std::fabs(s.ex->size("C15USDT") - s.told.weights["C15"] * value / s.told.prices["C15USDT"]) < kStep + 1e-3);
    s.agrees(*tr, 10000);
    CHECK(tr->status().lastFailed == 0 && s.ex->openOf("flow") == 0);
}

// Orders that are turned away, refused, or whose answer is lost: none is traded twice, none forgotten.
static void limits_go_wrong() {
    Setup s(20);
    auto rng = std::make_shared<std::mt19937>(2);
    s.ex->onPrices = jitter(rng);
    s.ex->turnAway = 5;
    s.ex->tooMany = 3;
    s.ex->loseAnswer = 4;
    auto tr = s.trader(kFast);
    tr->testLoad();
    CHECK(tr->testRebalance(s.told.data()));
    s.holdsAll();
    s.agrees(*tr, 10000);
    CHECK(tr->status().lastFailed == 0 && s.ex->openOf("flow") == 0 && s.ex->turnAway == 0 && s.ex->loseAnswer == 0);
    // Market orders that take two seconds to show: waited for, and counted as its own.
    Setup t(6);
    t.ex->late = 2;
    auto now = t.trader({0, 0, 0});
    now->testLoad();
    CHECK(now->testRebalance(t.told.data()));
    t.holdsAll();
    t.agrees(*now, 10000);
    for (const auto& l : now->status().log) CHECK(l.find("changed outside") == std::string::npos);
}

static void stopped_and_started() {
    Setup s(16);
    auto rng = std::make_shared<std::mt19937>(3);
    s.ex->onPrices = jitter(rng, {"C10USDT", "C11USDT", "C12USDT", "C13USDT", "C14USDT", "C15USDT"});  // these do not move, so they do not fill
    auto tr = s.trader({60, 0.15, 0.03});
    tr->start();
    CHECK(until(10, [&] { return s.ex->openOf("flow") == 6 && tr->status().holdings.size() == 10; }));
    CHECK(until(3, [&] { return tr->status().phase.find("buying and selling: 10 of 16 orders filled") == 0; }));  // said a moment after the last fill is counted
    const EchoStatus st = tr->status();
    CHECK(st.lastRebalance == 0 && st.nextRebalance > nowSeconds() + 1);  // not "due" while it works on it
    const double from = monoSeconds();
    tr->stop(false);
    CHECK(monoSeconds() - from < 5);
    CHECK(s.ex->openOf("flow") == 0);  // its orders do not stay behind
    s.agrees(*tr, 10000);
    CHECK(tr->status().lastRebalance == 0);
    tr.reset();
    // Started again on the same day: it is not done yet, so it goes on.
    s.ex->onPrices = jitter(rng);
    tr = s.trader(kFast);
    tr->start();
    CHECK(until(12, [&] { return tr->status().lastRebalance > 0; }));
    s.holdsAll(0.01);  // its money and the prices are not quite the same any more
    tr->stop(false);
    s.agrees(*tr, 10000);
    CHECK(s.ex->openOf("flow") == 0);
    // Asked to close in the middle of the next one: the orders go first, then the positions.
    for (auto& [base, w] : s.told.weights) w *= 2;
    s.told.prices = s.ex->last;
    s.ex->onPrices = nullptr;
    tr->testNextDay();
    tr->testSave();
    tr = s.trader({60, 0.15, 0.03});
    tr->start();
    CHECK(until(10, [&] { return s.ex->openOf("flow") == 16; }));
    tr->closeAll();
    CHECK(until(15, [&] { return tr->finished(); }));
    CHECK(s.ex->openOf("flow") == 0 && tr->status().holdings.empty());
    for (const auto& [sym, px] : s.told.prices) CHECK(s.ex->size(sym) == 0);
    tr->stop(false);
    s.agrees(*tr, 10000);
}

// The app is killed, or the connection is gone, while orders wait: what they fill meanwhile is still its own.
static void cut_off() {
    Setup s(16);
    s.ex->share = 0.5;
    auto rng = std::make_shared<std::mt19937>(4);
    s.ex->onPrices = jitter(rng, {"C10USDT", "C11USDT", "C12USDT", "C13USDT", "C14USDT", "C15USDT"});
    auto tr = s.trader({60, 0.15, 0.03});
    tr->start();
    CHECK(until(10, [&] { return s.ex->openOf("flow") == 6 && tr->status().holdings.size() == 10; }));
    s.ex->down = true;
    tr->stop(false);  // it cannot take its orders back
    tr.reset();
    CHECK(s.ex->openOf("flow") == 6);
    {
        std::lock_guard lock(s.ex->mu);
        s.ex->move("C10USDT", s.ex->last["C10USDT"] - 5 * kTick);  // bought: half of the order
        s.ex->move("C12USDT", s.ex->last["C12USDT"] + 5 * kTick);  // sold short: all of it
        s.ex->move("C12USDT", s.ex->last["C12USDT"]);
    }
    CHECK(s.ex->size("C10USDT") > 0 && s.ex->size("C12USDT") < 0 && s.ex->openOf("flow") == 5);
    CHECK(EchoTrader::savedOpenSymbols(TradeEnv::Demo, "flow").size() == 16);
    s.ex->down = false;
    s.ex->onPrices = jitter(rng);
    s.told.prices = s.ex->last;
    tr = s.trader(kFast);
    tr->start();
    CHECK(until(12, [&] { return tr->status().lastRebalance > 0; }));
    tr->stop(false);
    s.agrees(*tr, 10000);
    CHECK(s.ex->openOf("flow") == 0 && tr->status().targets.skipped.empty() && tr->status().holdings.size() == 16);
    for (const auto& l : tr->status().log) CHECK(l.find("changed outside") == std::string::npos);
    // The connection goes in the middle and comes back: it carries on, and then finishes.
    for (auto& [base, w] : s.told.weights) w *= -1;
    s.told.prices = s.ex->last;
    tr->testNextDay();
    tr->testSave();
    tr = s.trader({4, 0.15, 0.03});
    s.ex->onPrices = nullptr;
    const double before = tr->status().lastRebalance;
    (void)before;
    tr->start();
    CHECK(until(10, [&] { return s.ex->openOf("flow") == 16; }));
    s.ex->down = true;
    std::this_thread::sleep_for(std::chrono::milliseconds(700));
    {
        std::lock_guard lock(s.ex->mu);
        for (const auto& [sym, px] : std::map<std::string, double>(s.ex->last)) s.ex->move(sym, px + (s.ex->held[sym].first > 0 ? 3 : -3) * kTick);
    }
    s.ex->onPrices = jitter(rng);
    s.ex->down = false;
    CHECK(until(15, [&] { return tr->status().log.back().find("  ") != std::string::npos && tr->testLastSlot() > 0 && s.ex->openOf("flow") == 0 && tr->status().phase.find("holding") == 0; }));
    tr->stop(false);
    s.agrees(*tr, 10000);
    for (const auto& [base, w] : s.told.weights) CHECK(s.ex->size(base + "USDT") * w > 0);
}

// More positions than a page holds, as the learned engine has them: all of them are seen, or none.
static void many_positions() {
    Setup s(250);
    auto tr = s.trader({0});  // at market at once
    tr->testLoad();
    CHECK(tr->testRebalance(s.told.data()));
    s.holdsAll();
    s.agrees(*tr, 10000);
    EchoStatus st = tr->status();
    CHECK(st.holdings.size() == 250 && s.broker->positions().size() == 250 && st.lastFailed == 0);
    CHECK(st.log.size() < 10);  // not a line for each of them
    CHECK(std::any_of(st.log.begin(), st.log.end(), [](const std::string& l) { return l.find(" and 210 more") != std::string::npos; }));
    const auto held = [&](const std::string& symbol) {
        const auto h = tr->status().holdings;
        return std::any_of(h.begin(), h.end(), [&](const EchoHolding& x) { return x.symbol == symbol; });
    };
    // One moved from the second page to the first between the two looks: asked for by itself, it is still there.
    s.ex->hidden = "C100USDT";
    tr->testSync();
    CHECK(held("C100USDT") && s.broker->positions().size() == 250);
    s.ex->hidden = "";
    // The second page does not come: what was known stands.
    for (const int page : {1, 2}) {
        s.ex->breakPage = page;
        tr->testSync();
        CHECK(tr->status().holdings.size() == 250 && s.broker->account().error.find("positions: ") == 0);
    }
    // One that is closed on Bybit is gone.
    {
        std::lock_guard lock(s.ex->mu);
        s.ex->fill({"hand", "", "C100USDT", false, false, false, 0, 0, 0}, s.ex->held["C100USDT"].first, s.ex->last["C100USDT"], 0);
    }
    tr->testSync();
    CHECK(!held("C100USDT") && s.broker->positions().size() == 249 && s.broker->account().error.empty());
    // Everything is closed.
    const size_t lines = tr->status().log.size();
    tr->testClose();
    CHECK(tr->status().holdings.empty() && tr->status().log.size() < lines + 10);
    std::lock_guard lock(s.ex->mu);
    for (const auto& [symbol, p] : s.ex->held) CHECK(p.first == 0);
}

// Where each position can be liquidated on its own it takes half the leverage, and says what to change.
static void isolated_margin() {
    for (const bool isolated : {false, true}) {
        Setup s(6);
        if (isolated) s.ex->marginMode = "ISOLATED_MARGIN";
        auto tr = s.trader({0});
        tr->testLoad();
        CHECK(tr->testRebalance(s.told.data()));
        s.holdsAll();
        int set = 0;
        for (const auto& [path, b] : s.ex->posts)
            if (path == "/v5/position/set-leverage") set += b.value("buyLeverage", "") == (isolated ? "5" : "10") && b.value("sellLeverage", "") == b.value("buyLeverage", "");
        CHECK(set == 6);
        const auto log = tr->status().log;
        CHECK(std::count_if(log.begin(), log.end(), [](const std::string& l) { return l.find("switch to it in the Bybit app") != std::string::npos; }) == (isolated ? 1 : 0));
    }
}

// The user trades the same coin by hand while an order waits.
static void by_hand() {
    Setup s(6);
    s.ex->onPrices = nullptr;
    auto tr = s.trader({60, 0.15, 0.03});
    std::thread run([&] {
        tr->testLoad();
        CHECK(!tr->testRebalance(s.told.data()));  // stopped before it was done
    });
    CHECK(until(10, [&] { return s.ex->openOf("flow") == 6; }));
    {
        std::lock_guard lock(s.ex->mu);
        s.ex->fill({"hand", "", "C10USDT", false, false, false, 0, 0, 0}, 3, s.ex->last["C10USDT"], 0);  // the user sells it short
        s.ex->open.erase(std::remove_if(s.ex->open.begin(), s.ex->open.end(), [](const FakeBybit::Ord& o) { return o.symbol == "C11USDT"; }), s.ex->open.end());  // and cancels another
    }
    CHECK(until(5, [&] { return s.ex->openOf("flow") == 6; }));  // that one is placed again
    tr->stop(false);
    run.join();
    CHECK(s.ex->openOf("flow") == 0 && tr->status().holdings.empty() && s.ex->size("C10USDT") == -3);
}

// ---------------------------------------------------------------------------
// The two safeguards
// ---------------------------------------------------------------------------

// The part of each side it still holds of what it held.
struct Sides {
    std::map<std::string, double> had;
    explicit Sides(Setup& s) {
        std::lock_guard lock(s.ex->mu);
        for (const auto& [sym, p] : s.ex->held)
            if (p.first != 0 && sym != "OWNUSDT") had[sym] = p.first;
    }
    double left(Setup& s, bool longs) const {
        std::lock_guard lock(s.ex->mu);
        double before = 0, now = 0;
        for (const auto& [sym, q] : had)
            if ((q > 0) == longs) before += std::fabs(q) * s.ex->last[sym], now += std::fabs(s.ex->held[sym].first) * s.ex->last[sym];
        return before > 0 ? now / before : 0;
    }
};

static bool said(const EchoTrader& tr, const std::string& what) {
    const auto log = tr.status().log;
    return std::any_of(log.begin(), log.end(), [&](const std::string& l) { return l.find(what) != std::string::npos; });
}

static void cut_evenly() {
    const auto pos = [](const std::string& s, double qty, double px, double step = 0.001, double least = 0) {
        EchoHolding h;
        h.symbol = s;
        h.qty = qty;
        h.mark = px;
        h.ins = coin(s);
        h.ins.qtyStep = step;
        h.ins.minOrderQty = least > 0 ? least : step;
        return h;
    };
    const auto worth = [](const std::vector<EchoHolding>& side) {
        double v = 0;
        for (const auto& h : side) v += std::fabs(h.qty) * h.mark;
        return v;
    };
    std::vector<EchoHolding> big = {pos("A", 10, 50), pos("B", -4, 100), pos("C", 0.5, 600), pos("D", 100, 2)};
    for (const double share : {0.05, 0.3, 0.77}) {
        const auto stays = cutEvenly(big, share, 5);
        double left = 0;
        for (const auto& h : big) {
            CHECK(std::fabs(stays.at(h.symbol) / std::fabs(h.qty) - (1 - share)) < 0.01);
            CHECK(std::fabs(std::round(stays.at(h.symbol) / 0.001) * 0.001 - stays.at(h.symbol)) < 1e-9);
            left += stays.at(h.symbol) * h.mark;
        }
        CHECK(std::fabs(left / worth(big) - (1 - share)) < 0.002);
    }
    for (const auto& [s, q] : cutEvenly(big, 1, 5)) CHECK(q == 0);
    for (const auto& h : big) CHECK(cutEvenly(big, 0, 5).at(h.symbol) == std::fabs(h.qty));
    // Forty positions of the smallest size: every tenth goes whole.
    std::vector<EchoHolding> small;
    for (int i = 0; i < 40; ++i) small.push_back(pos("S" + std::to_string(i), 6, 1));
    int closed = 0;
    for (const auto& [s, q] : cutEvenly(small, 0.1, 5)) {
        CHECK(q == 0 || q == 6);
        closed += q == 0;
    }
    CHECK(closed == 4);
    // One that trades in lots of 100 USDT gives a whole lot or none, and the others give the difference.
    std::vector<EchoHolding> lots = {pos("BTC", 0.003, 100000, 0.001), pos("E", 20, 10), pos("F", 20, 10)};
    for (const double share : {0.1, 0.25, 0.5}) {
        const auto stays = cutEvenly(lots, share, 5);
        double left = 0;
        for (const auto& h : lots) left += stays.at(h.symbol) * h.mark;
        CHECK(std::fabs(left / worth(lots) - (1 - share)) < 0.01);
        CHECK(std::fabs(std::round(stays.at("BTC") * 1000) - stays.at("BTC") * 1000) < 1e-6);
    }
    CHECK(cutEvenly({}, 0.5, 5).empty());
}

// The exchange closes shorts by force: the same share of every long goes too, within seconds, and nothing is opened before the next full hour.
static void hedge_guard() {
    for (const double share : {0.35, 1.0}) {
        Setup s(30);
        // The user's own position and order in the same account.
        s.ex->last["OWNUSDT"] = 20;
        s.ex->held["OWNUSDT"] = {-50, 20};
        s.ex->open.push_back({"own", "by-hand", "C11USDT", true, false, false, 1, 5, 0});
        s.cfg.flow.hedgeGuard = true;
        s.ex->part = 0.6;  // a market order does not always fill whole
        s.ex->refuseMarket = 0;
        auto tr = s.trader({0, 0.15, 0.03});
        tr->start();
        CHECK(until(10, [&] { return tr->status().lastRebalance > 0; }));
        // What was closed by force before: news to nobody.
        CHECK(tr->status().hedge.times == 0 && !said(*tr, "by force"));
        const Sides before(s);
        s.ex->refuseMarket = 3;
        {
            std::lock_guard lock(s.ex->mu);
            s.ex->force("OWNUSDT", 0.5);
            for (const auto& [sym, q] : before.had)
                if (q < 0) s.ex->force(sym, share);
        }
        const double from = monoSeconds();
        CHECK(until(20, [&] { return before.left(s, true) < 1 - 0.5 * share; }));
        CHECK(monoSeconds() - from < 3);  // most of it at once, the rest as the exchange fills it
        CHECK(until(20, [&] { return tr->status().hedge.times == 1 && said(*tr, "the same share of its longs was closed too"); }));
        CHECK(monoSeconds() - from < 15);
        if (std::getenv("CW_SHOW"))
            for (const auto& l : tr->status().log) std::printf("    %s\n", l.c_str());
        const EchoStatus st = tr->status();
        CHECK(std::fabs(before.left(s, true) - (1 - share)) < 0.02 && std::fabs(before.left(s, false) - (1 - share)) < 0.01);
        CHECK(st.hedge.shorts && std::fabs(st.hedge.share - share) < 0.01 && std::fabs(st.hedge.cut - share * [&] {
                  double v = 0;
                  for (const auto& [sym, q] : before.had) v += q > 0 ? q * s.ex->last[sym] : 0;
                  return v;
              }()) < 10);
        CHECK(std::fabs(s.ex->size("OWNUSDT") + 25) < 1e-9 && s.ex->open.size() == 1);
        if (share < 1)
            for (const auto& [sym, q] : before.had) CHECK(std::fabs(s.ex->size(sym) / q - (1 - share)) < 0.12);  // all of them, not a few
        else CHECK(st.holdings.empty());
        CHECK(st.nextRebalance - nowSeconds() > 590);
        s.ex->held.erase("OWNUSDT");
        double account = 0, worth = st.cash;
        {
            std::lock_guard lock(s.ex->mu);
            for (const auto& h : st.holdings) {
                CHECK(std::fabs(s.ex->held[h.symbol].first - h.qty) < 1e-9 && h.cutTo == -1);
                worth += h.qty * s.ex->last[h.symbol];
            }
            account = st.feesPaid;
        }
        CHECK(account > 0 && worth > 900 && worth < 1000);
        // It stays like that, and is still like that after a restart: nothing is counted twice.
        tr->stop(false);
        tr = s.trader({0, 0.15, 0.03});
        const Sides after(s);
        tr->start();
        std::this_thread::sleep_for(std::chrono::milliseconds(2500));
        CHECK(tr->status().hedge.times == 1 && std::fabs(tr->status().cash - st.cash) < 1e-9);
        for (const auto& [sym, q] : after.had) CHECK(s.ex->size(sym) == q);
        CHECK(tr->status().nextRebalance == st.nextRebalance);
        // Asked for, it rebalances: then everything is as it should be, and the guard is ready again.
        s.ex->part = 1;
        tr->rebalanceNow();
        CHECK(until(10, [&] { return tr->status().lastRebalance > st.lastRebalance; }));
        CHECK(tr->status().holdings.size() == 30 && tr->status().nextRebalance > nowSeconds() + 60);
        const Sides again(s);
        {
            std::lock_guard lock(s.ex->mu);
            for (const auto& [sym, q] : again.had)
                if (q > 0) s.ex->force(sym, 0.5, "BustTrade", "CreateByTakeOver_PassThrough");  // this time the longs, by liquidation
        }
        CHECK(until(20, [&] { return tr->status().hedge.times == 2 && said(*tr, "the same share of its shorts was closed too"); }));
        CHECK(std::fabs(again.left(s, false) - 0.5) < 0.03 && !tr->status().hedge.shorts);
        tr->stop(false);
    }
}

// What is not a reason to act: a position closed by hand, a small part of a side, the guard switched off.
static void hedge_guard_stays_out() {
    Setup s(30);
    s.cfg.flow.hedgeGuard = true;
    auto tr = s.trader({0, 0.15, 0.03});
    tr->start();
    CHECK(until(10, [&] { return tr->status().lastRebalance > 0; }));
    const Sides before(s);
    std::vector<std::string> shorts;
    for (const auto& [sym, q] : before.had)
        if (q < 0) shorts.push_back(sym);
    {
        std::lock_guard lock(s.ex->mu);
        for (size_t i = 0; i < 4; ++i)
            s.ex->fill({"hand", "", shorts[i], true, false, false, 0, 0, 0}, -s.ex->held[shorts[i]].first, s.ex->last[shorts[i]], 0, "Trade", "CreateByClosing");
        s.ex->force(shorts[5], 0.2);  // about 3% of what is left
    }
    CHECK(until(20, [&] { return said(*tr, "the next rebalance evens it out") && said(*tr, "changed outside"); }));
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    CHECK(before.left(s, true) == 1 && tr->status().hedge.times == 0);
    // Another little one: together they are enough.
    {
        std::lock_guard lock(s.ex->mu);
        s.ex->force(shorts[6], 0.6);
    }
    CHECK(until(20, [&] { return tr->status().hedge.times == 1 && said(*tr, "the same share of its longs was closed too"); }));
    const double share = tr->status().hedge.share;
    CHECK(share > 0.05 && share < 0.2 && std::fabs(before.left(s, true) - (1 - share)) < 0.02);
    // Switched off.
    EchoSettings off = tr->status().settings;
    off.hedgeGuard = false;
    tr->setSettings(off);
    CHECK(until(5, [&] { return said(*tr, "hedge guard off"); }));
    const Sides now(s);
    {
        std::lock_guard lock(s.ex->mu);
        for (const auto& [sym, q] : now.had)
            if (q < 0) s.ex->force(sym, 0.5);
    }
    CHECK(until(20, [&] { return said(*tr, "the hedge guard is off"); }));
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    CHECK(now.left(s, true) == 1 && tr->status().hedge.times == 1);
    tr->stop(false);
    s.agrees(*tr, 10000);
}

// It strikes in the middle of a rebalance, whose limit orders still wait: they come off, and the book is even.
static void guardInARebalance(BookStrategy::Times times, double past) {
    Setup s(30);
    s.told.times = times;
    s.cfg.flow.hedgeGuard = true;
    auto rng = std::make_shared<std::mt19937>(6);
    s.ex->onPrices = jitter(rng, {"C10USDT", "C11USDT", "C12USDT", "C13USDT", "C14USDT", "C15USDT", "C16USDT", "C17USDT"});  // these do not fill
    auto tr = s.trader({60, 0.15, 0.03});
    tr->start();
    CHECK(until(15, [&] { return s.ex->openOf("flow") == 8 && tr->status().holdings.size() == 22; }));
    s.ex->onPrices = nullptr;
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const Sides before(s);
    {
        std::lock_guard lock(s.ex->mu);
        for (const auto& [sym, q] : before.had)
            if (q < 0) s.ex->force(sym, 0.5);
    }
    CHECK(until(20, [&] { return tr->status().hedge.times == 1 && said(*tr, "the same share of its longs was closed too"); }));
    CHECK(s.ex->openOf("flow") == 0 && std::fabs(before.left(s, true) - 0.5) < 0.03 && std::fabs(before.left(s, false) - 0.5) < 0.01);
    CHECK(said(*tr, "the hedge guard cut a rebalance short, 22 of 30 orders filled"));
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    const EchoStatus st = tr->status();
    CHECK(st.lastRebalance == 0 && st.holdings.size() == 22 && s.ex->openOf("flow") == 0 && st.phase.find("paused after the hedge guard acted; next rebalance in ") == 0);
    // It goes on in the next hour that is ten minutes away or more, at the time it would trade at.
    CHECK(st.nextRebalance > nowSeconds() + 580 && st.nextRebalance < nowSeconds() + 4300 && std::fmod(st.nextRebalance, 3600) == past);
    tr->stop(false);
    s.agrees(*tr, 10000);
    for (const auto& l : tr->status().log) CHECK(l.find("changed outside") == std::string::npos);
}

static void hedge_guard_in_a_rebalance() {
    guardInARebalance({86400, 0}, 60);
    guardInARebalance({3600, -240}, 3360);
}

// The list of fills is behind the positions, or the positions behind the fills; the exchange turns the orders down; the app is off or killed.
static void hedge_guard_cut_off() {
    Setup s(24);
    s.cfg.flow.hedgeGuard = true;
    auto tr = s.trader({0, 0.15, 0.03});
    tr->start();
    CHECK(until(10, [&] { return tr->status().lastRebalance > 0; }));
    const auto force = [&](const Sides& of, double share) {
        size_t n = 0;
        for (const auto& [sym, q] : of.had)
            if (q < 0) s.ex->force(sym, share), ++n;
        return n;
    };
    // The positions show it first: counted as made outside, then put right.
    {
        const Sides before(s);
        {
            std::lock_guard lock(s.ex->mu);
            s.ex->unlisted = force(before, 0.3);
        }
        tr->rebalanceNow();  // it looks at the account now; and the orders of a rebalance do not hide it
        CHECK(until(10, [&] { return said(*tr, "changed outside"); }));
        CHECK(tr->status().hedge.times == 0);
        s.ex->unlisted = 0;
        CHECK(until(20, [&] { return tr->status().hedge.times == 1 && said(*tr, "was closed too"); }));
        s.agrees(*tr, 10000);
    }
    // The fills come first: nothing is done until the positions show it.
    {
        const Sides before(s);
        {
            std::lock_guard lock(s.ex->mu);
            s.ex->was = s.ex->held;
            s.ex->oldPositions = true;
            force(before, 0.4);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        CHECK(before.left(s, true) == 1);
        s.ex->oldPositions = false;
        CHECK(until(20, [&] { return std::fabs(before.left(s, true) - 0.6) < 0.03; }));
        CHECK(until(10, [&] { return tr->status().log.back().find("was closed too") != std::string::npos; }));  // it has read its fills
        tr->stop(false);
        s.agrees(*tr, 10000);
    }
    // Every market order is turned down; it is stopped, and started again: it goes on until it is done.
    {
        tr = s.trader({0, 0.15, 0.03});
        tr->start();
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        const Sides before(s);
        s.ex->refuseMarket = 1000000;
        {
            std::lock_guard lock(s.ex->mu);
            force(before, 0.5);
        }
        CHECK(until(40, [&] { return said(*tr, "could not all be closed yet (C") && said(*tr, "Internal server error"); }));
        CHECK(before.left(s, true) == 1);
        tr->stop(false);
        s.ex->refuseMarket = 0;
        tr = s.trader({0, 0.15, 0.03});
        tr->start();
        CHECK(until(20, [&] { return std::fabs(before.left(s, true) - 0.5) < 0.03; }));
        CHECK(until(10, [&] { return tr->status().log.back().find("was closed too") != std::string::npos; }));
        tr->stop(false);
        s.agrees(*tr, 10000);
    }
    // It happens while the app is off.
    {
        const Sides before(s);
        {
            std::lock_guard lock(s.ex->mu);
            force(before, 0.5);
        }
        tr = s.trader({0, 0.15, 0.03});
        const int times = tr->status().hedge.times;
        (void)times;
        tr->start();
        CHECK(until(20, [&] { return std::fabs(before.left(s, true) - 0.5) < 0.04 && tr->status().log.back().find("was closed too") != std::string::npos; }));
        tr->stop(false);
        s.agrees(*tr, 10000);
    }
}

// It strikes while the next rebalance is being prepared; the exchange takes no small orders; the app is killed in the middle of the cuts;
// and what could not be cut stays asked for until a rebalance really works everything out anew.
static void hedge_guard_and_the_next_rebalance() {
    Setup s(30);
    s.cfg.flow.hedgeGuard = true;
    auto tr = s.trader({0, 0.15, 0.03});
    tr->start();
    CHECK(until(10, [&] { return tr->status().lastRebalance > 0; }));
    const double first = tr->status().lastRebalance;
    const auto force = [&](const Sides& of, double share) {
        std::lock_guard lock(s.ex->mu);
        for (const auto& [sym, q] : of.had)
            if (q < 0) s.ex->force(sym, share);
    };
    // While the data for the next one are read: it acts at once, and that rebalance is left out.
    {
        s.told.slow = 6000;
        s.ex->least = 5;
        s.ex->part = 0.6;
        tr->rebalanceNow();
        CHECK(until(5, [&] { return tr->status().phase.find("downloading") == 0; }));
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        const Sides before(s);
        force(before, 0.4);
        CHECK(until(5.4, [&] { return tr->status().hedge.times == 1 && before.left(s, true) < 0.75; }));
        CHECK(until(20, [&] { return said(*tr, "was closed too") && tr->status().phase.find("paused after") == 0; }));
        CHECK(tr->status().lastRebalance == first);
        CHECK(before.left(s, true) > 0.58 && before.left(s, true) < 0.72);  // but for what it takes no order for
        s.told.slow = 0;
        s.ex->least = 0;
        s.ex->part = 1;
    }
    // Killed in the middle: what is on the disk then asks for the rest.
    {
        const Sides before(s);
        s.ex->refuseMarket = 1000000;
        force(before, 0.5);
        std::string middle;
        CHECK(until(20, [&] {
            const auto text = readFile(s.path);
            const json j = text ? json::parse(*text, nullptr, false) : json();
            if (!j.is_object() || j.value("guard", true)) return false;
            for (const auto& [sym, h] : j["holdings"].items())
                if (h.value("cutTo", -1.0) >= 0) middle = *text;
            return !middle.empty();
        }));
        tr->stop(false);
        CHECK(before.left(s, true) == 1);
        s.ex->refuseMarket = 0;
        writeFile(s.path, middle);
        tr = s.trader({0, 0.15, 0.03});
        tr->start();
        CHECK(until(20, [&] { return std::fabs(before.left(s, true) - 0.5) < 0.03; }));
        CHECK(until(10, [&] { return tr->status().log.back().find("was closed too") != std::string::npos; }));
        s.agrees(*tr, 10000);
    }
    // Nothing can be sold, and the next rebalance finds no data: the cuts are still asked for. With data it takes over.
    {
        const Sides before(s);
        s.ex->refuseMarket = 1000000;
        s.told.fails = true;
        force(before, 0.5);
        CHECK(until(40, [&] { return tr->status().log.back().find("could not all be closed yet") != std::string::npos; }));
        tr->rebalanceNow();
        CHECK(until(40, [&] { return said(*tr, "rebalance put off: no data today"); }));
        CHECK(before.left(s, true) == 1);
        s.ex->refuseMarket = 0;
        CHECK(until(40, [&] { return std::fabs(before.left(s, true) - 0.5) < 0.03; }));
        s.ex->refuseMarket = 1000000;
        const Sides again(s);
        force(again, 0.5);
        CHECK(until(40, [&] { return tr->status().log.back().find("could not all be closed yet") != std::string::npos; }));
        s.told.fails = false;
        s.told.slow = 1500;
        const double was = tr->status().lastRebalance;
        tr->rebalanceNow();
        CHECK(until(40, [&] { return tr->status().phase.find("downloading") == 0; }));
        std::this_thread::sleep_for(std::chrono::milliseconds(700));
        s.ex->refuseMarket = 0;
        CHECK(until(40, [&] { return tr->status().lastRebalance > was; }));
        s.holdsAll(0.2);
        for (const auto& h : tr->status().holdings) CHECK(h.cutTo == -1);
        tr->stop(false);
        s.agrees(*tr, 10000);
    }
}

// Its money stays 40% below its high: everything is closed, and it stops. A moment there is not enough.
static void emergency_stop() {
    Setup s(12);
    for (auto& [base, w] : s.told.weights) w = 0.4;  // 4.8 times its money, long only
    s.cfg.flow.stopAt = 0.4;
    const auto fall = [&](double by) {
        std::lock_guard lock(s.ex->mu);
        for (const auto& [sym, px] : s.told.prices) s.ex->move(sym, px * (1 - by));
    };
    auto tr = s.trader({0, 0.15, 0.03});
    tr->testStopWait(3);
    tr->start();
    CHECK(until(10, [&] { return tr->status().lastRebalance > 0; }));
    const double high = tr->status().stopHigh;
    CHECK(std::fabs(high - 1000) < 3 && std::fabs(tr->status().stopLine - high * 0.6) < 1e-6);
    // A dip under the line that does not last, and a fall that stops short of it.
    fall(0.095);
    CHECK(until(5, [&] { return tr->status().value < 0.6 * high; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(700));
    fall(0.07);
    std::this_thread::sleep_for(std::chrono::milliseconds(4500));
    CHECK(tr->running() && tr->status().stopped.at == 0 && tr->status().holdings.size() == 12);
    // Up for a moment is no new high either; up for longer is.
    fall(-0.05);
    CHECK(until(5, [&] { return tr->status().value > 1.2 * high; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(700));
    fall(0);
    std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    CHECK(tr->status().stopHigh == high && tr->status().highValue > 1.2 * high);
    fall(-0.01);
    CHECK(until(10, [&] { return tr->status().stopHigh > 1.04 * high; }));
    CHECK(tr->status().stopHigh < 1.06 * high);
    const double top = tr->status().stopHigh;
    // Then it stays down. Some orders are turned down at first, some fill in part.
    s.ex->refuseMarket = 5;
    s.ex->part = 0.7;
    fall(0.09);
    CHECK(until(30, [&] { return tr->finished(); }));
    EchoStatus st = tr->status();
    CHECK(st.holdings.empty() && st.stopped.at > 0 && st.stopped.value < 0.6 * top && st.stopped.high == top && !st.closing);
    CHECK(said(*tr, "emergency stop: its money is ") && said(*tr, "until you start it again"));
    for (const auto& [sym, px] : s.told.prices) CHECK(s.ex->size(sym) == 0);
    tr->stop(false);
    s.agrees(*tr, 10000);
    // The screens know it from the saved state.
    const auto saved = EchoTrader::savedStatus(TradeEnv::Demo, s.cfg.flow, "flow");
    CHECK(saved && saved->stopped.at == st.stopped.at && saved->holdings.empty() && saved->value < 0.6 * high);
    // Started again it trades, and measures from what it has now.
    s.ex->part = 1;
    {
        std::lock_guard lock(s.ex->mu);
        s.told.prices = s.ex->last;
    }
    tr = s.trader({0, 0.15, 0.03});
    tr->testStopWait(1.5);
    tr->testLoad();
    tr->testNextDay();
    tr->testSave();
    tr = s.trader({0, 0.15, 0.03});
    tr->testStopWait(1.5);
    tr->start();
    CHECK(until(10, [&] { return tr->status().holdings.size() == 12; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(2500));
    CHECK(tr->running() && tr->status().stopped.at == 0 && tr->status().stopHigh < 0.65 * high && tr->status().highValue > 990);
    // Again, and this time the app is killed while Bybit turns everything down: it goes on closing when it is back.
    s.ex->refuseMarket = 1000000;
    fall(0.09);
    CHECK(until(20, [&] { return tr->status().closing; }));
    tr->stop(false);
    CHECK(!tr->finished() && tr->status().holdings.size() == 12);
    s.ex->refuseMarket = 0;
    tr = s.trader({0, 0.15, 0.03});
    tr->start();
    CHECK(until(20, [&] { return tr->finished(); }));
    CHECK(tr->status().holdings.empty() && tr->status().stopped.at > 0);
    tr->stop(false);
    s.agrees(*tr, 10000);
}

// Paused by hand while it closes everything: started again, it trades, and does not go on closing.
static void paused_while_closing() {
    Setup s(12);
    auto tr = s.trader({0, 0.15, 0.03});
    tr->start();
    CHECK(until(10, [&] { return tr->status().lastRebalance > 0; }));
    for (const bool byHand : {true, false}) {
        s.ex->part = 0.02;  // it takes a while
        tr->closeAll();
        CHECK(until(10, [&] { return tr->status().closing && s.ex->size("C10USDT") < 4.5; }));
        tr->stop(byHand);
        CHECK(!tr->finished() && tr->status().holdings.size() == 12);
        s.ex->part = 1;
        tr = s.trader({0, 0.15, 0.03});
        tr->start();
        if (byHand) {
            CHECK(until(10, [&] { return tr->status().phase.find("holding") == 0; }));
            CHECK(tr->running() && tr->status().holdings.size() == 12);
        } else {  // the app was closed: what you asked for goes on
            CHECK(until(10, [&] { return tr->finished(); }));
            CHECK(tr->status().holdings.empty());
        }
    }
    tr->stop(false);
    s.agrees(*tr, 10000);
}

// Where the emergency stop measures from when its settings, the budget or the version change.
static void emergency_stop_line() {
    Setup s(12);
    for (auto& [base, w] : s.told.weights) w = 0.25;  // 3 times its money
    s.cfg.flow.stopAt = 0.4;
    auto tr = s.trader({0, 0.15, 0.03});
    tr->testLoad();
    CHECK(tr->testRebalance(s.told.data()));
    {
        std::lock_guard lock(s.ex->mu);
        for (const auto& [sym, px] : s.told.prices) s.ex->move(sym, px * 0.9);  // 30% down
    }
    tr->testSync();
    const auto down = [](const EchoStatus& st) { return 1 - st.value / st.stopHigh; };
    CHECK(std::fabs(down(tr->status()) - 0.3) < 0.01);
    // More money, less money: as many percent below as before.
    EchoSettings set = s.cfg.flow;
    set.budget = 5000;
    tr->testApplySettings(set);
    CHECK(std::fabs(down(tr->status()) - 0.3) < 0.01 && tr->status().value > 4600);
    set.budget = 400;
    tr->testApplySettings(set);
    CHECK(std::fabs(down(tr->status()) - 0.3) < 0.01 && tr->status().value < 200);
    set.budget = 1000;
    tr->testApplySettings(set);
    // Set closer than it already is: from now on, so that a tap sells nothing. Then further away: from there.
    const double value = tr->status().value;
    set.stopAt = 0.3;
    set.stopAt = 0.25;
    tr->testApplySettings(set);
    CHECK(std::fabs(tr->status().stopHigh - value) < 1e-6 && std::fabs(tr->status().stopLine - 0.75 * value) < 1e-6);
    set.stopAt = 0;
    tr->testApplySettings(set);
    CHECK(tr->status().stopLine == 0 && said(*tr, "emergency stop off"));
    set.stopAt = 0.5;
    tr->testApplySettings(set);
    CHECK(std::fabs(tr->status().stopLine - 0.5 * value) < 1e-6 && said(*tr, "its money has been 50% below its high"));
    tr->testSave();
    // A state of 0.26.0 knows no such high: its money's own, unless it is far below that already.
    const std::string text = *readFile(s.path);
    for (const double at : {0.4, 0.2}) {
        json j = json::parse(text);
        for (const char* key : {"stopHigh", "stopped", "hedge", "closing", "emergency", "guard", "keep", "forced", "resumeAt", "syncedAt", "forcedSeen"}) j.erase(key);
        writeFile(s.path, j.dump());
        s.cfg.flow.stopAt = at;
        s.ex->held["C10USDT"].first = s.ex->held["C10USDT"].first;
        auto old = s.trader({0, 0.15, 0.03});
        old->start();
        CHECK(until(5, [&] { return old->status().phase.find("next rebalance") != std::string::npos; }));
        CHECK(std::fabs(old->status().stopHigh - (at == 0.4 ? old->status().highValue : old->status().value)) < 1);
        old->stop(false);
        CHECK(old->status().holdings.size() == 12);
    }
}

// What keeps it from its work is said aloud: when it has lasted, again while it lasts, and when it is over.
static void alarm() {
    Setup s(12);
    auto tr = s.trader({0, 0.15, 0.03});
    tr->testStopWait(1);     // it looks at the account ten times as often as it can
    tr->testMinute(0.05);    // ten minutes are half a second, 90 are 4.5
    int64_t seq = feed::lastSeq();
    const auto count = [&](const std::string& text, bool loud) {
        const auto all = feed::since(seq, 500);
        return std::count_if(all.begin(), all.end(), [&](const feed::Item& x) { return x.loud == loud && x.kind == 1 && x.text.find(text) != std::string::npos; });
    };
    const auto trouble = [&](const std::string& text) { return until(20, [&] { return tr->status().trouble.text.find(text) != std::string::npos; }); };
    const auto over = [&] {
        CHECK(until(20, [&] { return tr->status().trouble.text.empty() && count("it works again, after", false) == 1; }));
        CHECK(tr->status().trouble.since == 0);
        seq = feed::lastSeq();
    };
    tr->start();
    CHECK(until(10, [&] { return tr->status().lastRebalance > 0; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    CHECK(tr->status().trouble.text.empty() && count("", true) == 0);
    // The key has expired.
    s.ex->refuseKey = 33004;
    CHECK(trouble("Bybit does not accept its API key (wallet: retCode 33004"));
    EchoStatus st = tr->status();
    CHECK(st.trouble.text.find("its 12 positions stay as they are") != std::string::npos && nowSeconds() - st.trouble.since < 20 && st.holdings.size() == 12);
    CHECK(until(3, [&] { return count("does not accept its API key", true) == 1; }));
    CHECK(until(25, [&] { return count("does not accept its API key", true) == 2; }));  // again after three hours
    CHECK(count("", true) == 2 && tr->status().trouble.since == st.trouble.since);
    s.ex->refuseKey = 0;
    over();
    // Bybit cannot be reached.
    s.ex->down = true;
    CHECK(trouble("it cannot read its Bybit account"));
    CHECK(until(3, [&] { return count("it cannot read its Bybit account", true) == 1; }));
    s.ex->down = false;
    over();
    // The disk is full.
    const std::string block = s.path + ".tmp";
    ::mkdir(block.c_str(), 0700);
    tr->rebalanceNow();
    CHECK(trouble("it cannot save what it holds"));
    CHECK(until(3, [&] { return count("it cannot save what it holds", true) == 1; }));
    ::rmdir(block.c_str());
    tr->rebalanceNow();
    over();
    // All orders of two rebalances are turned down: once is nothing yet.
    s.ex->refuseOrders = 110007;
    const double was = tr->status().lastRebalance;
    {
        std::lock_guard lock(s.ex->mu);
        for (auto& [base, w] : s.told.weights) w *= 1.5;
    }
    tr->rebalanceNow();
    CHECK(until(20, [&] { return tr->status().lastRebalance > was; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    CHECK(tr->status().trouble.text.empty() && tr->status().lastFailed == 12);
    tr->rebalanceNow();
    CHECK(trouble("it cannot trade: none of its orders went through (retCode 110007"));
    s.ex->refuseOrders = 0;
    tr->rebalanceNow();
    over();
    s.holdsAll(0.01);
    // Nothing comes of a rebalance.
    s.told.fails = true;
    tr->testNextDay();
    CHECK(trouble("it could not rebalance: no data today; its 12 positions stay as they are"));
    CHECK(until(3, [&] { return count("it could not rebalance: no data today", true) == 1; }));
    s.told.fails = false;
    tr->rebalanceNow();
    over();
    tr->stop(false);
    s.agrees(*tr, 10000);
}

// The end of the API key is said in time, once for each step.
static void key_ends() {
    const auto in = [](double days) { return fmtTime(nowSeconds() + days * 86400, false, true).replace(10, 1, "T") + "Z"; };
    const auto info = [](const std::string& ends, const json& ips) {
        return json{{"id", "1"}, {"readOnly", 0}, {"permissions", {{"ContractTrade", {"Order", "Position"}}, {"Wallet", {"AccountTransfer"}}}}, {"ips", ips}, {"deadlineDay", 9}, {"expiredAt", ends}};
    };
    const Account::Key k = parseKeyInfo(info("2027-03-24T07:20:55Z", {"*"}));
    CHECK(k.known && k.trades && k.transfers && !k.tied && k.expires == 1805872855);
    const Account::Key tied = parseKeyInfo(info("1970-01-01T00:00:00Z", {"203.0.113.7"}));
    CHECK(tied.known && tied.tied && tied.expires == 0);
    json reads = info("1970-01-01T00:00:00Z", {"203.0.113.7"});
    reads["readOnly"] = 1;
    CHECK(!parseKeyInfo(reads).trades && !parseKeyInfo(reads).transfers && !parseKeyInfo(json::object()).known);
    Setup s(4);
    const auto said = [&](const std::string& ends, const json& ips, const std::string& when, bool loud) {
        s.ex->keyInfo = info(ends, ips);
        s.broker = std::make_shared<BybitBroker>(TradeEnv::Demo, bybit::ApiKeys{"k", "s"}, s.ex->url());  // looks at the key at once
        auto tr = s.trader({0, 0.15, 0.03});
        const int64_t seq = feed::lastSeq();
        tr->start();
        CHECK(until(10, [&] { return tr->status().lastRebalance > 0 && tr->status().account.key.known; }));
        std::this_thread::sleep_for(std::chrono::milliseconds(1300));
        tr->stop(false);
        int n = 0;
        for (const auto& x : feed::since(seq, 100)) {
            if (x.text.find("its API key ends") == std::string::npos) continue;
            CHECK(x.loud == loud && x.text.find(when) != std::string::npos);
            ++n;
        }
        return n;
    };
    const std::string soon = in(9.5);
    CHECK(said(in(20), json::array(), "", false) == 0);
    CHECK(said(soon, json::array(), ", in 9 days; then it can neither trade nor close anything", false) == 1);
    CHECK(said(soon, json::array(), "", false) == 0);  // it has said that
    CHECK(said(in(6.5), json::array(), ", in 6 days", false) == 1);
    CHECK(said(in(0.5), json::array(), "within a day", true) == 1);
    CHECK(said("1970-01-01T00:00:00Z", {"203.0.113.7"}, "", false) == 0);
}

// Its money has doubled: the stake goes to the Funding wallet, and it trades on with the rest.
static void stake_out() {
    enum How { Fine, LostAnswer, NotAllowed, ByHand };
    for (const How how : {Fine, LostAnswer, NotAllowed, ByHand}) {
        Setup s(12);
        s.path = EchoTrader::statePath(TradeEnv::Testnet, "flow");  // the demo account has no Funding wallet
        std::remove(s.path.c_str());
        s.broker = std::make_shared<BybitBroker>(TradeEnv::Testnet, bybit::ApiKeys{"k", "s"}, s.ex->url());
        s.broker->setPace(0.0005);
        s.ex->loseTransfer = how == LostAnswer;
        if (how == NotAllowed || how == ByHand) s.ex->refuseTransfer = 10005;
        for (auto& [base, w] : s.told.weights) w = 0.25;  // 3 times its money, long only
        s.cfg.flow.stakeOut = true;
        s.cfg.flow.stopAt = 0.4;
        auto tr = s.trader({0, 0.15, 0.03});
        const auto rise = [&](double by) {
            std::lock_guard lock(s.ex->mu);
            for (auto& [sym, px] : s.told.prices) s.ex->move(sym, px * (1 + by)), px = s.ex->last[sym];
        };
        const int64_t seq = feed::lastSeq();
        const auto told = [&](const std::string& text, int kind) {
            const auto all = feed::since(seq, 500);
            return std::count_if(all.begin(), all.end(), [&](const feed::Item& x) { return x.kind == kind && x.text.find(text) != std::string::npos; });
        };
        tr->testLoad();
        CHECK(tr->testRebalance(s.told.data()));
        rise(0.3);
        CHECK(tr->testRebalance(s.told.data()));
        EchoStatus st = tr->status();
        CHECK(st.value > 1850 && st.value < 1999 && st.locked == 0 && st.stakeFrom == 1000);
        rise(0.05);
        tr->testSync();
        st = tr->status();
        const double before = st.value, high = st.stopHigh;
        CHECK(before > 2050 && before < 2300);
        const size_t posts = s.ex->posts.size();
        CHECK(tr->testRebalance(s.told.data()));
        st = tr->status();
        const bool out = how == Fine || how == LostAnswer;
        CHECK(st.locked == 1000 && st.stake == 1000 && st.stakeAt > 0 && st.lockedOut == (out ? 1000 : 0) && s.ex->fund == (out ? 1000 : 0));
        CHECK(std::fabs(st.value - before) < 3 && std::fabs(st.trading - (before - 1000)) < 3);
        CHECK(std::fabs(st.stopHigh / (before - 1000) - high / before) < 1e-9 && std::fabs(st.stopLine - (1000 + 0.6 * st.stopHigh)) < 1e-9);
        double gross = 0;
        for (const auto& h : st.holdings) gross += h.qty * s.ex->last[h.symbol];
        CHECK(std::fabs(gross / st.trading - 3) < 0.05);
        CHECK(told("its trading money has doubled", 0) == 1 && told("your stake is out", 0) == (out ? 1 : 0) && told("could not move your stake", 1) == (out ? 0 : 1));
        CHECK(std::count_if(s.ex->posts.begin() + static_cast<long>(posts), s.ex->posts.end(), [](const auto& p) { return p.first == "/v5/asset/transfer/inter-transfer"; }) == 1);
        s.agrees(*tr, 10000);
        // Once is enough, on the same day and on the next.
        if (how == ByHand) {
            std::lock_guard lock(s.ex->mu);
            s.ex->cash -= 9000 + 1000;  // the account holds nothing but its money, and you move the stake yourself
        }
        CHECK(tr->testRebalance(s.told.data()));
        tr->testNextDay();
        CHECK(tr->testRebalance(s.told.data()));
        st = tr->status();
        CHECK(st.locked == 1000 && st.lockedOut == (how == NotAllowed ? 0 : 1000) && s.ex->fund == (out ? 1000 : 0));
        CHECK(told("could not move your stake", 1) == (out ? 0 : 1) && told("its trading money has doubled", 0) == 1);
        // Saved, and more money put in: it has to double what it trades with then.
        tr->testSave();
        const auto saved = EchoTrader::savedStatus(TradeEnv::Testnet, s.cfg.flow, "flow");
        CHECK(saved && saved->stake == 1000 && std::fabs(saved->stopLine - st.stopLine) < 1e-6 && std::fabs(saved->trading - st.trading) < 1e-6);
        EchoSettings more = s.cfg.flow;
        more.budget = 1500;
        tr->testApplySettings(more);
        CHECK(std::fabs(tr->status().stakeFrom - (st.trading + 500)) < 1e-6 && std::fabs(tr->status().trading - (st.trading + 500)) < 1e-6);
        CHECK(std::fabs(tr->status().trading / tr->status().stopHigh - st.trading / st.stopHigh) < 1e-9);
        const auto later = EchoTrader::savedStatus(TradeEnv::Testnet, more, "flow");  // changed while it was off
        CHECK(later && std::fabs(later->stakeFrom - tr->status().stakeFrom) < 1e-6 && std::fabs(later->stopLine - tr->status().stopLine) < 1e-6);
    }
    std::remove(EchoTrader::statePath(TradeEnv::Testnet, "flow").c_str());
}

// What its orders cost beside the price at which they went out.
static void costs() {
    for (const bool waited : {false, true}) {
        Setup s(12);
        for (auto& [base, w] : s.told.weights) w = 0.1;  // all of them bought
        auto tr = s.trader(kFast);
        tr->testLoad();
        if (waited)  // the price comes to the limit orders once they are there
            s.ex->onPrices = [](FakeBybit& x) {
                for (const auto& o : std::vector<FakeBybit::Ord>(x.open)) x.move(o.symbol, o.price - kTick);
            };
        CHECK(tr->testRebalance(s.told.data()));
        const EchoStatus st = tr->status();
        CHECK(st.costs.size() == 1 && st.holdings.size() == 12);
        const auto c = costsSince(st, nowSeconds());
        double value = 0, better = 0;
        for (const auto& f : s.ex->fills) {
            const double qty = std::stod(f.value("execQty", "0")), px = std::stod(f.value("execPrice", "0"));
            value += qty * px;
            better += qty * (s.told.prices[f.value("symbol", "")] - px);
        }
        CHECK(std::fabs(c.value - value) < 1e-6 && std::fabs(c.cost - (s.ex->fees - better)) < 1e-6 && std::fabs(c.waited - (waited ? value : 0)) < 1e-6);
        CHECK(waited ? better > 0 && c.cost < value * kMaker : std::fabs(c.cost - value * kTaker) < 1e-6);
        tr->testSave();
        const auto saved = EchoTrader::savedStatus(TradeEnv::Demo, s.cfg.flow, "flow");
        CHECK(saved && std::fabs(costsSince(*saved, 0).cost - c.cost) < 1e-9 && costsSince(*saved, nowSeconds() + 86400).value == 0);
        // Of old days nothing is kept.
        json j = json::parse(*readFile(s.path));
        const long today = j["costs"][0][0].get<long>();
        j["costs"] = {{today - 200, 5, 1, 0}, {today - 89, 7, 1, 0}, {today, 3, 1, 0}};
        writeFile(s.path, j.dump());
        tr = s.trader(kFast);
        tr->testLoad();
        tr->testRebalance(s.told.data());
        CHECK(tr->status().costs.size() == 2 && tr->status().costs.begin()->second.value == 7);
    }
}

// A small account at Max: what a side misses in parts of orders is traded by whole smallest ones, together with the rest.
static void fills_up() {
    for (const auto& [vol, budget] : {std::pair{0.6, 200.0}, std::pair{0.8, 200.0}, std::pair{1.2, 200.0}, std::pair{0.8, 600.0}}) {
        Setup s(6);  // C12 and C15 are sold short
        s.cfg.flow.budget = budget;
        s.cfg.flow.learned = true;
        s.cfg.flow.targetVol = vol;
        const auto want = [&, money = budget](double usdt) {
            for (auto& [base, w] : s.told.weights) w = std::copysign(usdt / money, w);
        };
        s.ex->onPrices = [](FakeBybit& x) {  // the price comes to every limit order
            for (const auto& o : std::vector<FakeBybit::Ord>(x.open)) x.move(o.symbol, o.price + (o.buy ? -kTick : kTick));
        };
        auto tr = s.trader(kFast);
        tr->testLoad();
        want(6);
        CHECK(tr->testRebalance(s.told.data()) && tr->status().holdings.size() == 6 && tr->status().lastOrders.size() == 6);
        // 3.50 more of each: for none of them a whole order. The longs miss 14, so three of them get one; the shorts 7, so one does.
        s.told.prices = s.ex->last;
        want(9.5);
        const auto before = [&] {
            std::map<std::string, double> m;
            for (const auto& [base, w] : s.told.weights) m[base] = s.ex->size(base + "USDT");
            return m;
        }();
        const size_t fills = s.ex->fills.size();
        CHECK(tr->testRebalance(s.told.data()));
        EchoStatus st = tr->status();
        int longs = 0, shorts = 0;
        for (const auto& [base, w] : s.told.weights) {
            const double more = (s.ex->size(base + "USDT") - before.at(base)) * (w > 0 ? 1 : -1), order = flow::smallestOrder(coin(base), s.told.prices[base + "USDT"]) / s.told.prices[base + "USDT"];
            CHECK(more == 0 || std::fabs(more - order) < 1e-9);
            (w > 0 ? longs : shorts) += more > 0;
        }
        if (vol < 0.7 || budget > 500) {  // under Max, and with more money, it waits for whole orders
            CHECK(st.lastOrders.empty() && longs + shorts == 0 && s.ex->fills.size() == fills);
            continue;
        }
        CHECK(longs == 3 && shorts == 1 && st.lastOrders.size() == 4 && st.lastFailed == 0);
        for (const auto& o : st.lastOrders) CHECK(o.reason == "fill up" && !o.reduceOnly && o.notional > 5);
        const auto number = [](const json& f, const char* k) { return std::stod(f.value(k, "0")); };
        for (size_t i = 0; i < s.ex->fills.size() - fills; ++i)  // the newest come first: all of them as limit orders
            CHECK(std::fabs(number(s.ex->fills[i], "execFee") / (number(s.ex->fills[i], "execQty") * number(s.ex->fills[i], "execPrice")) - kMaker) < 1e-9);
        CHECK(std::any_of(st.log.begin(), st.log.end(), [](const std::string& l) { return l.find("(fill up, 5.") != std::string::npos; }));
        // Each side has its share now: nothing more to do.
        s.told.prices = s.ex->last;
        CHECK(tr->testRebalance(s.told.data()) && tr->status().lastOrders.empty());
    }
}

static void on_paper() {
    const std::string path = EchoTrader::statePath(TradeEnv::Paper, "flow");
    {
        std::remove(path.c_str());
        Setup s(12);
        auto paper = std::make_shared<PaperBroker>("", 10000);
        EchoTrader tr(paper, "http://127.0.0.1:9", s.cfg, s.cfg.flow, s.told.book({3, 0.1, 0.02}));
        std::map<std::string, double> last = s.told.prices;
        std::mt19937 rng(5);
        tr.testPrices([&] {
            std::vector<Ticker> out;
            for (auto& [sym, px] : last) {
                px = std::round((px + (sym == "C10USDT" ? 2 : static_cast<int>(rng() % 7) - 3) * kTick) / kTick) * kTick;  // C10 runs away from its buyer
                Ticker t;
                t.symbol = sym;
                t.last = t.mark = px;
                out.push_back(t);
            }
            return out;
        });
        tr.testLoad();
        CHECK(tr.testRebalance(s.told.data()));
        const EchoStatus st = tr.status();
        CHECK(st.holdings.size() == 12 && st.lastFailed == 0 && paper->openOrders().empty());
        double worth = st.cash, atMarket = 0, fees = 0, account = paper->account().wallet;
        for (const auto& p : paper->positions()) {
            CHECK(std::fabs(p.size - s.told.weights[p.symbol.substr(0, 3)] * 1000 / s.told.prices[p.symbol]) < kStep + 1e-9);
            account += p.size * (last[p.symbol] - p.entry);
        }
        for (const auto& h : st.holdings) worth += h.qty * last[h.symbol];
        for (const auto& f : paper->fills()) {
            fees += f.fee;
            if (f.symbol == "C10USDT") atMarket += f.qty * f.price;
            CHECK(std::fabs(f.fee / (f.qty * f.price) - (f.symbol == "C10USDT" ? kTaker : kMaker)) < 1e-9);
        }
        CHECK(std::fabs(st.feesPaid - fees) < 1e-9 && atMarket > 0);
        CHECK(std::fabs((worth - 1000) - (account - 10000)) < 1e-6);
    }
    std::remove(path.c_str());
    // Kept over a restart, with whose it is.
    const std::string file = dataDir() + "/paper_orders_test.json";
    std::remove(file.c_str());
    {
        PaperBroker p(file, 1000);
        p.onPrice("C10USDT", 10);
        OrderRequest r;
        r.symbol = "C10USDT";
        r.type = OrderType::Limit;
        r.postOnly = true;
        r.price = 10;
        r.qty = 1;
        r.tag = "flow";
        CHECK(!p.placeOrder(r, coin("C10")).ok);  // it would fill at once
        r.price = 9.99;
        CHECK(p.placeOrder(r, coin("C10")).ok);
    }
    PaperBroker p(file, 1000);
    CHECK(p.openOrders().size() == 1 && p.openOrders()[0].tag == "flow");
    const std::string id = p.openOrders()[0].id;
    CHECK(p.amendOrder("C10USDT", id, 9.5, coin("C10")).ok && p.openOrders()[0].price == 9.5);
    p.onPrice("C10USDT", 9.6);
    CHECK(p.positions().empty());
    p.onPrice("C10USDT", 9.4);
    CHECK(p.positions().size() == 1 && p.fills()[0].order == id && std::fabs(p.fills()[0].fee - 9.5 * kMaker) < 1e-12);
    CHECK(p.cancelOrder("C10USDT", id).gone && p.amendOrder("C10USDT", id, 9, coin("C10")).gone);
    std::remove(file.c_str());
}

int main(int argc, char** argv) {
    char tmpl[] = "/tmp/cw_orders_XXXXXX";
    const std::string home = mkdtemp(tmpl);
    setenv("XDG_DATA_HOME", (home + "/data").c_str(), 1);
    setenv("XDG_CONFIG_HOME", (home + "/config").c_str(), 1);
    const std::vector<std::pair<std::string, void (*)()>> all = {{"broker_orders", broker_orders}, {"limits_fill", limits_fill}, {"limits_go_wrong", limits_go_wrong},
                                                                 {"stopped_and_started", stopped_and_started}, {"cut_off", cut_off}, {"by_hand", by_hand}, {"many_positions", many_positions}, {"cut_evenly", cut_evenly}, {"hedge_guard", hedge_guard},
                                                                 {"hedge_guard_stays_out", hedge_guard_stays_out}, {"hedge_guard_in_a_rebalance", hedge_guard_in_a_rebalance},
                                                                 {"hedge_guard_cut_off", hedge_guard_cut_off}, {"hedge_guard_and_the_next_rebalance", hedge_guard_and_the_next_rebalance},
                                                                 {"emergency_stop", emergency_stop}, {"emergency_stop_line", emergency_stop_line}, {"paused_while_closing", paused_while_closing}, {"isolated_margin", isolated_margin}, {"on_paper", on_paper},
                                                                 {"alarm", alarm}, {"key_ends", key_ends}, {"stake_out", stake_out}, {"costs", costs}, {"fills_up", fills_up}};
    for (const auto& [name, f] : all) {
        if (argc > 1 && name != argv[1]) continue;
        const int before = g_failed;
        const double from = monoSeconds();
        f();
        std::printf("%s %s (%.1f s)\n", g_failed == before ? "ok  " : "FAIL", name.c_str(), monoSeconds() - from);
        std::fflush(stdout);
    }
    std::printf("\n%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
