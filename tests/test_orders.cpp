// The orders of a rebalance against a small stand-in for Bybit: limit orders that wait in the book, are moved
// along with the price, fill in parts or not at all, are turned away, lost on the way, or left behind by a crash.
// Run with `make test` (or build/candlewick_test_orders [NAME]).
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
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
            if (post) answerPost(path, json::parse(req.substr(req.find("\r\n\r\n") + 4)), out, lost);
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
    void fill(const Ord& o, double qty, double px, double rate) {
        auto& [size, entry] = held[o.symbol];
        const double was = size, d = o.buy ? qty : -qty;
        size += d;
        if (std::fabs(size) < 1e-9) size = entry = 0;
        else if (was * d >= 0) entry = (std::fabs(was) * entry + qty * px) / std::fabs(size);
        else if (was * size < 0) entry = px;
        cash -= d * px + qty * px * rate;
        fees += qty * px * rate;
        fills.insert(fills.begin(), json{{"execId", "e" + std::to_string(next++)}, {"orderId", o.id}, {"orderLinkId", o.link}, {"symbol", o.symbol}, {"side", o.buy ? "Buy" : "Sell"},
                                     {"execPrice", fmt(px, 2)}, {"execQty", fmt(qty, 3)}, {"execFee", fmt(qty * px * rate, 10)}, {"execTime", std::to_string(nowMillis())}, {"execType", "Trade"}});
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
        if (path == "/v5/account/wallet-balance") {
            double v = cash;
            for (const auto& [s, p] : held) v += p.first * last[s];
            r = {{"list", {{{"totalEquity", fmt(v, 6)}, {"totalAvailableBalance", fmt(v, 6)}, {"totalWalletBalance", fmt(cash, 6)}, {"totalPerpUPL", "0"}, {"totalInitialMargin", "0"}, {"coin", json::array()}}}}};
        }
        if (path == "/v5/position/list") {
            std::vector<json> all;
            for (const auto& [s, p] : held)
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
        if (path == "/v5/execution/list") r = page(fills, q);
    }
    void answerPost(const std::string& path, const json& b, json& out, bool& lost) {
        if (tooMany > 0) {
            --tooMany;
            return refuse(out, 10006, "Too many visits!");
        }
        posts.push_back({path, b});
        const std::string symbol = b.value("symbol", "");
        if (path == "/v5/position/set-leverage") return;
        if (path == "/v5/order/create") {
            Ord o{"o" + std::to_string(next++), b.value("orderLinkId", ""), symbol, b.value("side", "") == "Buy", b.value("reduceOnly", false), b.value("timeInForce", "") == "PostOnly", 0,
                  std::stod(b.value("qty", "0")), 0};
            const double px = last.at(symbol), size = held.count(symbol) ? held[symbol].first : 0;
            if (o.reduce && size * (o.buy ? 1 : -1) >= 0) return refuse(out, 110017, "reduce-only rule not satisfied");
            if (o.reduce) o.qty = std::min(o.qty, std::fabs(size));
            out["result"] = {{"orderId", o.id}, {"orderLinkId", o.link}};
            if (b.value("orderType", "") == "Market") {
                if (late > 0) later.push_back({monoSeconds() + late, o});
                else fill(o, o.qty, px, kTaker);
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
        b.times = [](const EchoSettings&) { return BookStrategy::Times{86400, 0}; };
        b.download = [this](const bybit::Rest&, const EchoSettings&, const std::atomic<bool>*, const BookStrategy::Progress&) { return data(); };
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
                                                                 {"stopped_and_started", stopped_and_started}, {"cut_off", cut_off}, {"by_hand", by_hand}, {"many_positions", many_positions}, {"isolated_margin", isolated_margin}, {"on_paper", on_paper}};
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
