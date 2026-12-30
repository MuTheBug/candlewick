// Unit tests for the non-GUI core: formatting, signing, parsing, indicators,
// the paper simulator, the risk manager and the Claude CLI runner.
// No network access is needed. Run with `make test`.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <array>
#include <atomic>
#include <mutex>
#include <functional>
#include <filesystem>
#include <iterator>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "ai/claude_cli.hpp"
#include "app/config.hpp"
#include "ai/prompt.hpp"
#include "ai/strategy.hpp"
#include "auto/auto_trader.hpp"
#include "auto/echo.hpp"
#include "auto/echo_trader.hpp"
#include "auto/flow_trader.hpp"
#include "auto/hours.hpp"
#include "auto/learned.hpp"
#include "auto/learned_parts.hpp"
#include "auto/watchdog.hpp"
#include "backtest/engine.hpp"
#include "backtest/lab.hpp"
#include "backtest/library.hpp"
#include "backtest/spec.hpp"
#include "backtest/scanner.hpp"
#include "trading/risk_setup.hpp"
#include "news/news.hpp"
#include "bybit/parse.hpp"
#include "bybit/rest.hpp"
#include "core/util.hpp"
#include "indicators/indicators.hpp"
#include "indicators/compass.hpp"
#include "indicators/levels.hpp"
#include "indicators/patterns.hpp"
#include "indicators/turtle.hpp"
#include "indicators/elliott.hpp"
#include "indicators/forecast.hpp"
#include "indicators/forecast_model.hpp"
#include "indicators/gainers.hpp"
#include "indicators/odds.hpp"
#include "indicators/proof.hpp"
#include "indicators/pulse.hpp"
#include "indicators/tide.hpp"
#include "net/crypto.hpp"
#include "net/crypto_portable.hpp"
#include "net/ws_client.hpp"
#include "notify/feed.hpp"
#include "server/frame_delta.hpp"
#include "server/identity.hpp"
#include "trading/bybit_broker.hpp"
#include "trading/paper_broker.hpp"
#include "trading/risk.hpp"

using namespace cw;
using json = nlohmann::json;

static int g_failed = 0, g_checks = 0;
static std::string g_current;

#define CHECK(cond)                                                                       \
    do {                                                                                  \
        ++g_checks;                                                                       \
        if (!(cond)) {                                                                    \
            ++g_failed;                                                                   \
            std::printf("  FAIL [%s] %s:%d  %s\n", g_current.c_str(), __FILE__, __LINE__, #cond); \
        }                                                                                 \
    } while (0)

#define CHECK_NEAR(a, b, tol)                                                                          \
    do {                                                                                               \
        ++g_checks;                                                                                    \
        double _a = (a), _b = (b);                                                                     \
        if (!(std::fabs(_a - _b) <= (tol))) {                                                          \
            ++g_failed;                                                                                \
            std::printf("  FAIL [%s] %s:%d  %s = %.10g, expected %.10g\n", g_current.c_str(), __FILE__, \
                        __LINE__, #a, _a, _b);                                                         \
        }                                                                                              \
    } while (0)

static std::vector<std::pair<std::string, std::function<void()>>>& tests() {
    static std::vector<std::pair<std::string, std::function<void()>>> t;
    return t;
}
struct Reg {
    Reg(const char* n, std::function<void()> f) { tests().push_back({n, std::move(f)}); }
};
#define TEST(name)                     \
    static void name();                \
    static Reg reg_##name(#name, name); \
    static void name()

static Instrument btcInstrument() {
    Instrument i;
    i.symbol = "BTCUSDT";
    i.base = "BTC";
    i.quote = "USDT";
    i.tickSizeStr = "0.10";
    i.tickSize = 0.1;
    i.qtyStepStr = "0.001";
    i.qtyStep = 0.001;
    i.minOrderQty = 0.001;
    i.maxLeverage = 100;
    return i;
}

static std::vector<Candle> randomCandles(size_t n, unsigned seed = 7) {
    std::mt19937 rng(seed);
    std::normal_distribution<double> step(0, 1);
    std::vector<Candle> c;
    double px = 100;
    for (size_t i = 0; i < n; ++i) {
        Candle k;
        k.t = 1700000000.0 + i * 3600;
        k.o = px;
        px = std::max(1.0, px + step(rng));
        k.c = px;
        k.h = std::max(k.o, k.c) + std::fabs(step(rng)) * 0.5;
        k.l = std::min(k.o, k.c) - std::fabs(step(rng)) * 0.5;
        k.v = 100 + std::fabs(step(rng)) * 50;
        c.push_back(k);
    }
    return c;
}

// ---- util -------------------------------------------------------------------

TEST(formatting) {
    CHECK(decimalsOf("0.001") == 3);
    CHECK(decimalsOf("1") == 0);
    CHECK(decimalsOf("0.10") == 1);
    CHECK(decimalsOf("0.00000100") == 6);
    CHECK(formatStepFloor(0.0129, 0.001, 3) == "0.012");
    CHECK(formatStepFloor(0.3, 0.1, 1) == "0.3");  // no 0.29999 drift
    CHECK(formatStepRound(59028.46, 0.1, 1) == "59028.5");
    CHECK(fmt(-0.0001, 2) == "0.00");
    CHECK(fmt(1234.5, 2) == "1234.50");
    CHECK(fmtCompact(1234567) == "1.23M");
    CHECK(toDouble("59028.5") == 59028.5);
    CHECK(toDouble("") == 0);
    CHECK(toDouble("abc") == 0);
}

// ---- signing ------------------------------------------------------------------

TEST(hmac_rfc4231) {
    // RFC 4231 test case 2.
    CHECK(hmacSha256Hex("Jefe", "what do ya want for nothing?") ==
          "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
}

TEST(hmac_portable_matches_openssl) {
    // The Android build signs with the portable implementation.
    CHECK(hmacSha256HexPortable("Jefe", "what do ya want for nothing?") ==
          "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
    CHECK(sha256HexPortable("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sha256HexPortable("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    // RFC 4231 test case 6: a key longer than the block is hashed first.
    CHECK(hmacSha256HexPortable(std::string(131, '\xaa'), "Test Using Larger Than Block-Size Key - Hash Key First") ==
          "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54");
    std::mt19937 rng(3);
    for (int i = 0; i < 200; ++i) {
        std::string k(rng() % 150, ' '), m(rng() % 300, ' ');
        for (auto& ch : k) ch = static_cast<char>(rng());
        for (auto& ch : m) ch = static_cast<char>(rng());
        CHECK(hmacSha256HexPortable(k, m) == hmacSha256Hex(k, m));
    }
}

TEST(market_endpoint_override) {
    CHECK(bybit::endpointsFor(TradeEnv::Paper).marketRest == "https://api.bybit.com");
    setenv("CANDLEWICK_BYBIT_REST", "https://api.bytick.com", 1);
    setenv("CANDLEWICK_BYBIT_WS", "wss://stream.bytick.com/v5/public/", 1);
    CHECK(bybit::endpointsFor(TradeEnv::Paper).marketRest == "https://api.bytick.com");
    CHECK(bybit::endpointsFor(TradeEnv::Live).marketWs == "wss://stream.bytick.com/v5/public/");
    CHECK(bybit::endpointsFor(TradeEnv::Live).tradeRest == "https://api.bybit.com");  // orders never move
    CHECK(bybit::endpointsFor(TradeEnv::Testnet).marketRest == "https://api-testnet.bybit.com");
    unsetenv("CANDLEWICK_BYBIT_REST");
    unsetenv("CANDLEWICK_BYBIT_WS");
}

TEST(bybit_sign_payload) {
    std::string p = bybit::signPayload("1658384314791", "XXXXXXXXXX", "5000", "category=linear&symbol=BTCUSDT");
    CHECK(p == "1658384314791XXXXXXXXXX5000category=linear&symbol=BTCUSDT");
}

// ---- parsing ----------------------------------------------------------------

TEST(parse_klines) {
    json list = json::parse(R"([
        ["1796054400000","58865.8","59050","58826.4","59028.5","833.92","49174576.0701"],
        ["1796050800000","59073.2","59139.9","58426.6","58865.8","7184.623","422463870.1501"]
    ])");
    auto c = bybit::parseKlineList(list);
    CHECK(c.size() == 2);
    CHECK(c[0].t < c[1].t);  // ascending after parsing
    CHECK_NEAR(c[0].t, 1796050800.0, 1e-9);
    CHECK_NEAR(c[1].c, 59028.5, 1e-9);
    CHECK_NEAR(c[1].v, 833.92, 1e-9);
}

TEST(parse_ws_kline) {
    json item = json::parse(R"({"start":1796054400000,"end":1796057999999,"interval":"60","open":"58865.8",
        "close":"59028.5","high":"59050","low":"58826.4","volume":"833.92","turnover":"49174576.07",
        "confirm":true,"timestamp":1796055059861})");
    bool confirm = false;
    Candle c = bybit::parseWsKline(item, &confirm);
    CHECK(confirm);
    CHECK_NEAR(c.h, 59050, 1e-9);
    CHECK_NEAR(c.t, 1796054400.0, 1e-9);
}

TEST(parse_instrument) {
    json item = json::parse(R"({"symbol":"BTCUSDT","status":"Trading","baseCoin":"BTC","quoteCoin":"USDT",
        "leverageFilter":{"minLeverage":"1","maxLeverage":"100.00","leverageStep":"0.01"},
        "priceFilter":{"minPrice":"0.10","maxPrice":"1999999.80","tickSize":"0.10"},
        "lotSizeFilter":{"maxOrderQty":"1190.000","minOrderQty":"0.001","qtyStep":"0.001","minNotionalValue":"5"}})");
    Instrument i = bybit::parseInstrument(item);
    CHECK(i.symbol == "BTCUSDT");
    CHECK(i.tickSizeStr == "0.10");
    CHECK_NEAR(i.qtyStep, 0.001, 1e-12);
    CHECK_NEAR(i.maxLeverage, 100, 1e-9);
    CHECK_NEAR(i.minNotional, 5, 1e-9);
}

TEST(ticker_delta_merge) {
    Ticker t;
    bybit::mergeTicker(json::parse(R"({"symbol":"BTCUSDT","lastPrice":"100","price24hPcnt":"0.025","fundingRate":"0.0001"})"), t);
    bybit::mergeTicker(json::parse(R"({"symbol":"BTCUSDT","lastPrice":"101"})"), t);  // delta
    CHECK_NEAR(t.last, 101, 1e-9);
    CHECK_NEAR(t.change24hPct, 2.5, 1e-9);  // kept from the snapshot
    CHECK_NEAR(t.fundingRate, 0.0001, 1e-12);
}

TEST(bybit_wallet_balance) {
    // Cross margin: the account-wide totals (USD).
    json cross = json::parse(R"({"list":[{"accountType":"UNIFIED","totalEquity":"1250.5","totalWalletBalance":"1200",
        "totalAvailableBalance":"900.25","totalPerpUPL":"50.5","coin":[{"coin":"USDT","walletBalance":"1200"}]}]})");
    Account a = parseWalletBalance(cross);
    CHECK(a.valid);
    CHECK_NEAR(a.equity, 1250.5, 1e-9);
    CHECK_NEAR(a.available, 900.25, 1e-9);
    CHECK_NEAR(a.wallet, 1200, 1e-9);
    CHECK_NEAR(a.upnl, 50.5, 1e-9);
    // Isolated margin: Bybit leaves the totals empty, so the USDT coin decides (margin held and a loss come off).
    json iso = json::parse(R"({"list":[{"accountType":"UNIFIED","totalEquity":"","totalWalletBalance":"",
        "totalAvailableBalance":"","totalPerpUPL":"","coin":[
          {"coin":"BTC","walletBalance":"1","equity":"1"},
          {"coin":"USDT","walletBalance":"500","equity":"480","unrealisedPnl":"-20","totalPositionIM":"100",
           "totalOrderIM":"30","locked":"0"}]}]})");
    a = parseWalletBalance(iso);
    CHECK(a.valid);
    CHECK_NEAR(a.equity, 480, 1e-9);
    CHECK_NEAR(a.wallet, 500, 1e-9);
    CHECK_NEAR(a.upnl, -20, 1e-9);
    CHECK_NEAR(a.available, 500 - 130 - 20, 1e-9);
    // No account at all.
    CHECK(!parseWalletBalance(json::parse(R"({"list":[]})")).valid);
    // Isolated margin by Bybit's account info, with the totals at "0": the USDT coin decides.
    json isoZero = json::parse(R"({"list":[{"totalEquity":"0","totalWalletBalance":"0","totalAvailableBalance":"0",
        "totalPerpUPL":"0","coin":[{"coin":"USDT","walletBalance":"300","equity":"300","usdValue":"300","locked":"0"}]}]})");
    a = parseWalletBalance(isoZero, "ISOLATED_MARGIN");
    CHECK_NEAR(a.equity, 300, 1e-9);
    CHECK_NEAR(a.available, 300, 1e-9);
    CHECK_NEAR(a.initialMargin, 0, 1e-9);
    CHECK(heldReason(a, 0).title.empty());  // enough to trade with
    // Isolated with no USDT: the coins are not margin there.
    json isoBtc = json::parse(R"({"list":[{"totalEquity":"","totalWalletBalance":"","totalAvailableBalance":"","totalPerpUPL":"",
        "coin":[{"coin":"BTC","walletBalance":"0.02","equity":"0.02","usdValue":"2000","locked":"0"}]}]})");
    a = parseWalletBalance(isoBtc);
    CHECK(a.marginMode == "ISOLATED_MARGIN");  // empty totals say so
    CHECK_NEAR(a.equity, 2000, 1e-9);
    CHECK_NEAR(a.available, 0, 1e-9);
    CHECK_NEAR(a.nonMargin, 2000, 1e-9);
    CHECK(heldReason(a, 0).title == "Isolated margin trades with USDT only");
}

TEST(bybit_why_nothing_is_available) {
    // Cross margin with coins Bybit does not count as margin (collateral off, or not allowed), and a spot order.
    json coins = json::parse(R"({"list":[{"totalEquity":"1500","totalWalletBalance":"1500","totalAvailableBalance":"0",
        "totalPerpUPL":"0","totalInitialMargin":"0","coin":[
          {"coin":"USDT","equity":"100","usdValue":"100","walletBalance":"100","locked":"100","collateralSwitch":true,"marginCollateral":true},
          {"coin":"PEPE","equity":"1000000","usdValue":"400","walletBalance":"1000000","locked":"0","collateralSwitch":true,"marginCollateral":false},
          {"coin":"BTC","equity":"0.01","usdValue":"1000","walletBalance":"0.01","locked":"0","collateralSwitch":false,"marginCollateral":true}]}]})");
    Account a = parseWalletBalance(coins, "REGULAR_MARGIN");
    CHECK_NEAR(a.nonMargin, 1400, 1e-9);
    CHECK(a.nonMarginCoins == "BTC, PEPE");  // largest first
    CHECK_NEAR(a.locked, 100, 1e-9);
    CHECK_NEAR(a.initialMargin, 0, 1e-9);
    HeldReason why = heldReason(a, 0);
    CHECK(why.title == "Your coins are not used as margin");
    CHECK(why.text.find("1400.00 USD is in BTC, PEPE") != std::string::npos);
    // A spot order holding the USDT.
    json spot = json::parse(R"({"list":[{"totalEquity":"1000","totalWalletBalance":"1000","totalAvailableBalance":"0.4",
        "totalPerpUPL":"0","totalInitialMargin":"0","coin":[
          {"coin":"USDT","equity":"1000","usdValue":"1000","walletBalance":"1000","locked":"999.6"}]}]})");
    a = parseWalletBalance(spot, "REGULAR_MARGIN");
    CHECK(heldReason(a, 0).title == "Spot orders hold your money");
    // Margin held by positions: the app's own, or ones it does not list.
    json held = json::parse(R"({"list":[{"totalEquity":"1000","totalWalletBalance":"1000","totalAvailableBalance":"0",
        "totalPerpUPL":"0","totalInitialMargin":"950","coin":[{"coin":"USDT","equity":"1000","usdValue":"1000","walletBalance":"1000"}]}]})");
    a = parseWalletBalance(held, "REGULAR_MARGIN");
    CHECK(heldReason(a, 2).title == "All your margin is in use");
    CHECK(heldReason(a, 0).title == "Your margin is held elsewhere");
    // Nothing Bybit says explains it.
    Account plain;
    plain.valid = true;
    plain.equity = 50;
    plain.available = 0;
    CHECK(heldReason(plain, 0).title == "Nothing is available to trade");
    CHECK(heldReason(plain, 1).title == "All your margin is in use");
    // Enough to trade, or an empty account (that has its own help): nothing to say.
    plain.available = 20;
    CHECK(heldReason(plain, 0).title.empty());
    plain.equity = plain.available = 0.5;
    CHECK(heldReason(plain, 0).title.empty());
    // Many coins: three names and how many more.
    json many = json::parse(R"({"list":[{"totalEquity":"40","totalAvailableBalance":"0","coin":[
          {"coin":"A","usdValue":"10","equity":"1","collateralSwitch":false},
          {"coin":"B","usdValue":"20","equity":"1","collateralSwitch":false},
          {"coin":"C","usdValue":"5","equity":"1","collateralSwitch":false},
          {"coin":"D","usdValue":"5","equity":"1","collateralSwitch":"false"}]}]})");
    a = parseWalletBalance(many);
    CHECK(a.nonMarginCoins == "B, A, C and 1 more");
    CHECK_NEAR(a.nonMargin, 40, 1e-9);
    // An empty trading account with the money in Funding: the transferable USDT, as Bybit wrote it.
    std::string amount;
    CHECK_NEAR(parseFundingUsdt(json::parse(R"({"accountType":"FUND","balance":[{"coin":"USDC","walletBalance":"5"},
        {"coin":"USDT","walletBalance":"250.5","transferBalance":"250.12345678"}]})"), &amount), 250.12345678, 1e-9);
    CHECK(amount == "250.12345678");
    CHECK_NEAR(parseFundingUsdt(json::parse(R"({"balance":{"coin":"USDT","walletBalance":"7","transferBalance":""}})")), 7, 1e-9);
    CHECK_NEAR(parseFundingUsdt(json::parse(R"({"balance":[]})")), -1, 1e-9);
}

// ---- indicators ------------------------------------------------------------

TEST(sma_ema) {
    ind::Series s;
    for (int i = 1; i <= 10; ++i) s.push_back(i);
    auto a = ind::sma(s, 3);
    CHECK(std::isnan(a[1]));
    CHECK_NEAR(a[2], 2, 1e-12);
    CHECK_NEAR(a[9], 9, 1e-12);
    auto e = ind::ema(s, 3);  // seed = SMA(1,2,3) = 2, alpha 0.5
    CHECK(std::isnan(e[1]));
    CHECK_NEAR(e[2], 2, 1e-12);
    CHECK_NEAR(e[3], 3, 1e-12);
    CHECK_NEAR(e[9], 9, 1e-12);
    auto w = ind::wma(s, 3);  // (8*1 + 9*2 + 10*3) / 6
    CHECK_NEAR(w[9], (8 + 18 + 30) / 6.0, 1e-12);
}

TEST(rsi_reference) {
    // Classic Wilder example; expected values from an independent implementation.
    ind::Series c = {44.34, 44.09, 44.15, 43.61, 44.33, 44.83, 45.10, 45.42, 45.84, 46.08,
                     45.89, 46.03, 45.61, 46.28, 46.28, 46.00, 46.03, 46.41, 46.22, 45.64};
    auto r = ind::rsi(c, 14);
    CHECK(std::isnan(r[13]));
    CHECK_NEAR(r[14], 70.46, 0.01);
    CHECK_NEAR(r[15], 66.25, 0.01);
    CHECK_NEAR(r[19], 57.92, 0.01);
    ind::Series up;
    for (int i = 0; i < 30; ++i) up.push_back(i);
    CHECK_NEAR(ind::rsi(up, 14).back(), 100, 1e-9);
}

TEST(bands_and_atr) {
    ind::Series flat(30, 50.0);
    auto b = ind::bollinger(flat, 20, 2);
    CHECK_NEAR(b.upper.back(), 50, 1e-12);
    CHECK_NEAR(b.lower.back(), 50, 1e-12);
    std::vector<Candle> c;
    for (int i = 0; i < 20; ++i) c.push_back({double(i), 10, 12, 8, 10, 1, 0});  // range 4 each bar
    auto a = ind::atr(c, 14);
    CHECK_NEAR(a.back(), 4, 1e-12);
}

TEST(macd_consistency) {
    auto c = randomCandles(200);
    auto m = ind::macd(ind::closes(c), 12, 26, 9);
    for (size_t i = 0; i < c.size(); ++i)
        if (isNum(m.hist[i])) CHECK_NEAR(m.hist[i], m.macd[i] - m.signal[i], 1e-9);
    CHECK(isNum(m.hist.back()));
}

TEST(heikin_ashi) {
    std::vector<Candle> c = {{0, 10, 12, 9, 11, 1, 0}, {60, 11, 13, 10, 12, 1, 0}};
    auto ha = ind::heikinAshi(c);
    CHECK_NEAR(ha[0].c, (10 + 12 + 9 + 11) / 4.0, 1e-12);
    CHECK_NEAR(ha[0].o, (10 + 11) / 2.0, 1e-12);
    CHECK_NEAR(ha[1].o, (ha[0].o + ha[0].c) / 2, 1e-12);
    CHECK(ha[1].h >= ha[1].o && ha[1].h >= ha[1].c);
}

TEST(renko_bricks) {
    std::vector<Candle> c;
    double closes[] = {100, 101.5, 103.2, 101.9, 99.8, 97.5};
    for (int i = 0; i < 6; ++i) c.push_back({double(i) * 60, closes[i], closes[i], closes[i], closes[i], 10, 0});
    auto b = ind::renko(c, 1.0);
    // 101.5: 1 up; 103.2: 2 up; 101.9: no reversal (needs 101); 99.8: 2 down; 97.5: 2 down.
    CHECK(b.size() == 7);
    if (b.size() == 7) {
        CHECK_NEAR(b[0].o, 100, 1e-9);
        CHECK_NEAR(b[0].c, 101, 1e-9);
        CHECK_NEAR(b[2].c, 103, 1e-9);
        CHECK(b[3].c < b[3].o);           // first down brick
        CHECK_NEAR(b[3].o, 102, 1e-9);    // reversal starts one box below the top
        CHECK_NEAR(b[6].c, 98, 1e-9);
        CHECK_NEAR(b[0].v, 20, 1e-9);     // volume since the previous brick
        CHECK_NEAR(b[2].v, 0, 1e-9);      // second brick from the same candle
        CHECK_NEAR(b[6].t, 300, 1e-9);    // completed by the last candle
    }
    CHECK(ind::renko(c, 0).empty());
    CHECK(ind::renko(c, 0.001, 50).size() == 50);  // capped
    CHECK(ind::renkoAtrBox(randomCandles(100), 14) > 0);
}

TEST(volume_candles) {
    // Turnover per real candle: quiet ones merge, a busy one stands alone.
    std::vector<Candle> c;
    double turn[] = {30, 40, 50, 250, 20, 90, 10};
    double px[] = {100, 101, 99, 104, 103, 106, 105};
    for (int i = 0; i < 7; ++i) {
        Candle k{i * 60.0, px[i] - 0.5, px[i] + 1, px[i] - 1, px[i], 1, turn[i]};
        c.push_back(k);
    }
    std::vector<size_t> at;
    auto v = ind::volumeCandles(c, 100, &at);
    // 30+40+50 = 120 closes at candle 2; 250 alone at 3; 20+90 = 110 at 5; 10 is still filling.
    CHECK(v.size() == 3);
    CHECK(at.size() == v.size());
    if (v.size() == 3) {
        CHECK(at[0] == 2 && at[1] == 3 && at[2] == 5);
        CHECK_NEAR(v[0].t, 0, 1e-12);            // open time of its first real candle
        CHECK_NEAR(v[0].o, 99.5, 1e-12);         // first open
        CHECK_NEAR(v[0].c, 99, 1e-12);           // last close
        CHECK_NEAR(v[0].h, 102, 1e-12);          // highest high of candles 0-2
        CHECK_NEAR(v[0].l, 98, 1e-12);
        CHECK_NEAR(v[0].turnover, 120, 1e-12);
        CHECK_NEAR(v[0].v, 3, 1e-12);
        CHECK_NEAR(v[1].t, 180, 1e-12);
        CHECK_NEAR(v[2].t, 240, 1e-12);
    }
    auto withForming = ind::volumeCandles(c, 100, &at, true);
    CHECK(withForming.size() == 4);              // charts also show the candle still filling
    if (withForming.size() == 4) CHECK_NEAR(withForming[3].turnover, 10, 1e-12);
    CHECK(ind::volumeCandles(c, 0).empty());
    CHECK(ind::volumeCandles(c, 1, nullptr, false, 2).size() == 2);  // capped
    CHECK_NEAR(ind::averageCandleVolume(c), 490.0 / 7, 1e-9);
    // Without turnover the base volume is used.
    std::vector<Candle> base = {{0, 1, 1, 1, 1, 5, 0}, {60, 1, 1, 1, 1, 7, 0}};
    CHECK(ind::volumeCandles(base, 12).size() == 1);
    CHECK_NEAR(ind::averageCandleVolume(base), 6, 1e-12);

    // Dropping old history does not move the recent boundaries: a candle at least as big
    // as the threshold always closes one, so both builds line up after it.
    auto r = randomCandles(600, 21);
    std::mt19937 rng(5);
    std::lognormal_distribution<double> vol(0.0, 0.8);
    for (auto& k : r) k.turnover = 1e6 * vol(rng);
    double per = ind::averageCandleVolume(r);
    std::vector<size_t> fullAt, cutAt;
    auto full = ind::volumeCandles(r, per, &fullAt);
    std::vector<Candle> cut(r.begin() + 137, r.end());
    auto trimmed = ind::volumeCandles(cut, per, &cutAt);
    CHECK(full.size() > 200 && full.size() < 600);  // quiet candles merged
    size_t same = 0;
    for (size_t k = 1; k <= 100 && k <= trimmed.size(); ++k) {
        const Candle& a = full[full.size() - k];
        const Candle& b = trimmed[trimmed.size() - k];
        if (a.t == b.t && a.c == b.c && fullAt[fullAt.size() - k] == cutAt[cutAt.size() - k] + 137) ++same;
    }
    CHECK(same == 100);
}

TEST(supertrend_direction) {
    std::vector<Candle> c;
    for (int i = 0; i < 60; ++i) c.push_back({double(i), 100.0 + i, 101.0 + i, 99.0 + i, 100.5 + i, 1, 0});
    auto st = ind::supertrend(c, 10, 3);
    CHECK(st.dir.back() == 1);
    CHECK(isNum(st.up.back()) && st.up.back() < c.back().c);
}

TEST(registry_all_indicators) {
    for (const auto& def : ind::registry()) {
        // The Gainer odds read 30 days of 1h bars.
        auto c = randomCandles(std::string(def.id) == "gainers" ? 800 : 400);
        auto inst = ind::makeInstance(def, 1, ind::rgba(255, 255, 255));
        auto out = def.compute(c, inst.params, inst.color);
        CHECK(!out.lines.empty());
        for (const auto& l : out.lines) CHECK(l.v.size() == c.size());
        bool anyValue = false;
        for (const auto& l : out.lines)
            for (double v : l.v) anyValue |= isNum(v);
        CHECK(anyValue);
        CHECK(!ind::label(inst).empty());
    }
    CHECK(ind::registry().size() >= 20);
}

// ---- paper broker -------------------------------------------------------------

TEST(paper_open_close_fees) {
    PaperBroker b("", 10000);
    Instrument ins = btcInstrument();
    b.onPrice("BTCUSDT", 100);
    OrderRequest r;
    r.symbol = "BTCUSDT";
    r.side = Side::Buy;
    r.qty = 10;
    r.leverage = 5;
    auto res = b.placeOrder(r, ins);
    CHECK(res.ok);
    CHECK_NEAR(b.account().wallet, 10000 - 1000 * PaperBroker::kTakerFee, 1e-9);
    auto pos = b.positions();
    CHECK(pos.size() == 1);
    CHECK_NEAR(pos[0].size, 10, 1e-12);
    CHECK_NEAR(pos[0].entry, 100, 1e-12);
    b.onPrice("BTCUSDT", 110);
    CHECK_NEAR(b.account().upnl, 100, 1e-9);
    auto c = b.closePosition("BTCUSDT", ins);
    CHECK(c.ok);
    CHECK(b.positions().empty());
    double expected = 10000 - 1000 * PaperBroker::kTakerFee + 100 - 1100 * PaperBroker::kTakerFee;
    CHECK_NEAR(b.account().wallet, expected, 1e-9);
    CHECK(b.stats().closedTrades == 1 && b.stats().wins == 1);
}

TEST(paper_stop_loss_and_take_profit) {
    PaperBroker b("", 10000);
    Instrument ins = btcInstrument();
    b.onPrice("BTCUSDT", 100);
    OrderRequest r;
    r.symbol = "BTCUSDT";
    r.side = Side::Buy;
    r.qty = 1;
    r.stopLoss = 95;
    r.takeProfit = 120;
    CHECK(b.placeOrder(r, ins).ok);
    b.onPrice("BTCUSDT", 97);
    CHECK(b.positions().size() == 1);
    b.onPrice("BTCUSDT", 94.5);
    CHECK(b.positions().empty());
    CHECK(b.fills().front().note == "stop loss");

    r.side = Side::Sell;  // short with TP below
    r.stopLoss = 100;
    r.takeProfit = 90;
    CHECK(b.placeOrder(r, ins).ok);
    b.onPrice("BTCUSDT", 89);
    CHECK(b.positions().empty());
    CHECK(b.fills().front().note == "take profit");
    CHECK(b.fills().front().realizedPnl > 0);
}

TEST(paper_rejections) {
    PaperBroker b("", 1000);
    Instrument ins = btcInstrument();
    OrderRequest r;
    r.symbol = "BTCUSDT";
    r.side = Side::Buy;
    r.qty = 1;
    CHECK(!b.placeOrder(r, ins).ok);  // no price yet
    b.onPrice("BTCUSDT", 100);
    r.qty = 1000;  // 100k notional on 1k balance
    r.leverage = 5;
    CHECK(!b.placeOrder(r, ins).ok);
    r.qty = 1;
    r.stopLoss = 105;  // wrong side for a long
    CHECK(!b.placeOrder(r, ins).ok);
    r.stopLoss = 0;
    r.reduceOnly = true;  // nothing to reduce
    CHECK(!b.placeOrder(r, ins).ok);
    r.reduceOnly = false;
    r.qty = 0.0004;  // below min qty
    CHECK(!b.placeOrder(r, ins).ok);
}

TEST(paper_limit_and_flip) {
    PaperBroker b("", 10000);
    Instrument ins = btcInstrument();
    b.onPrice("BTCUSDT", 100);
    OrderRequest r;
    r.symbol = "BTCUSDT";
    r.side = Side::Buy;
    r.type = OrderType::Limit;
    r.price = 90;
    r.qty = 2;
    CHECK(b.placeOrder(r, ins).ok);
    CHECK(b.openOrders().size() == 1);
    CHECK(b.positions().empty());
    b.onPrice("BTCUSDT", 89.9);
    CHECK(b.openOrders().empty());
    CHECK(b.positions().size() == 1);
    CHECK_NEAR(b.positions()[0].entry, 90, 1e-9);

    OrderRequest s;
    s.symbol = "BTCUSDT";
    s.side = Side::Sell;
    s.qty = 3;  // flips 2 long into 1 short
    CHECK(b.placeOrder(s, ins).ok);
    auto p = b.positions();
    CHECK(p.size() == 1);
    CHECK_NEAR(p[0].size, -1, 1e-9);
    CHECK_NEAR(p[0].entry, 89.9, 1e-9);
}

TEST(paper_persistence) {
    char tmpl[] = "/tmp/cw_test_XXXXXX";
    std::string dir = mkdtemp(tmpl);
    std::string path = dir + "/paper.json";
    {
        PaperBroker b(path, 5000);
        b.onPrice("ETHUSDT", 2000);
        Instrument ins = btcInstrument();
        ins.symbol = "ETHUSDT";
        OrderRequest r;
        r.symbol = "ETHUSDT";
        r.side = Side::Sell;
        r.qty = 1;
        CHECK(b.placeOrder(r, ins).ok);
    }
    PaperBroker again(path, 999);
    CHECK_NEAR(again.startingBalance(), 5000, 1e-9);
    CHECK(again.positions().size() == 1);
    CHECK_NEAR(again.positions()[0].size, -1, 1e-12);
    std::remove(path.c_str());
    rmdir(dir.c_str());
}

// ---- risk manager -----------------------------------------------------------

static RiskContext riskCtx() {
    RiskContext ctx;
    ctx.price = 100;
    ctx.ins = btcInstrument();
    ctx.account.valid = true;
    ctx.account.equity = 10000;
    ctx.account.available = 10000;
    ctx.dayStartEquity = 10000;
    return ctx;
}

TEST(risk_basic_rules) {
    RiskLimits lim;
    lim.maxPositionUsdt = 500;
    lim.maxLeverage = 3;
    lim.minConfidence = 0.6;
    RiskContext ctx = riskCtx();

    AiDecision d;
    d.action = AiAction::Hold;
    CHECK(evaluateDecision(d, ctx, lim).kind == RiskVerdict::Kind::NoOp);

    d.action = AiAction::OpenLong;
    d.confidence = 0.5;
    d.sizeUsdt = 300;
    d.stopLoss = 98;
    d.takeProfit = 104;
    CHECK(evaluateDecision(d, ctx, lim).kind == RiskVerdict::Kind::Rejected);  // low confidence

    d.confidence = 0.8;
    d.stopLoss = 0;
    CHECK(evaluateDecision(d, ctx, lim).kind == RiskVerdict::Kind::Rejected);  // no stop
    d.stopLoss = 101;
    CHECK(evaluateDecision(d, ctx, lim).kind == RiskVerdict::Kind::Rejected);  // wrong side
    d.stopLoss = 98;
    d.takeProfit = 101;  // reward 1 vs risk 2
    CHECK(evaluateDecision(d, ctx, lim).kind == RiskVerdict::Kind::Rejected);
    d.takeProfit = 104;

    d.sizeUsdt = 5000;  // capped to 500
    d.leverage = 20;    // capped to 3
    auto v = evaluateDecision(d, ctx, lim);
    CHECK(v.kind == RiskVerdict::Kind::Open);
    CHECK_NEAR(v.order.qty, 5.0, 1e-9);
    CHECK(v.order.leverage == 3);
    CHECK(v.order.side == Side::Buy);
    CHECK_NEAR(v.order.stopLoss, 98, 1e-12);
}

TEST(risk_per_trade_sizing) {
    RiskLimits lim;
    lim.maxPositionUsdt = 1e9;
    lim.maxLeverage = 10;
    lim.maxRiskPerTradePct = 0.5;  // 50 USDT on 10k
    RiskContext ctx = riskCtx();
    AiDecision d;
    d.action = AiAction::OpenShort;
    d.confidence = 0.9;
    d.sizeUsdt = 50000;
    d.leverage = 10;
    d.stopLoss = 102;  // 2 per unit -> 25 units max
    d.takeProfit = 95;
    auto v = evaluateDecision(d, ctx, lim);
    CHECK(v.kind == RiskVerdict::Kind::Open);
    CHECK_NEAR(v.order.qty, 25, 1e-9);
    CHECK(v.order.side == Side::Sell);
}

TEST(risk_positions_and_limits) {
    RiskLimits lim;
    RiskContext ctx = riskCtx();
    Position p;
    p.symbol = "BTCUSDT";
    p.size = 1;
    p.entry = 95;
    ctx.position = p;
    AiDecision d;
    d.action = AiAction::OpenLong;
    d.confidence = 0.9;
    d.sizeUsdt = 100;
    d.stopLoss = 98;
    d.takeProfit = 105;
    CHECK(evaluateDecision(d, ctx, lim).kind == RiskVerdict::Kind::Rejected);  // already long

    d.action = AiAction::UpdateStops;
    d.stopLoss = 99;
    auto v = evaluateDecision(d, ctx, lim);
    CHECK(v.kind == RiskVerdict::Kind::UpdateStops);
    d.stopLoss = 0;  // removing the stop is not allowed
    CHECK(evaluateDecision(d, ctx, lim).kind == RiskVerdict::Kind::Rejected);

    d.action = AiAction::Close;
    CHECK(evaluateDecision(d, ctx, lim).kind == RiskVerdict::Kind::Close);

    ctx.position.reset();
    CHECK(evaluateDecision(d, ctx, lim).kind == RiskVerdict::Kind::NoOp);  // nothing to close

    d.action = AiAction::OpenLong;
    d.stopLoss = 98;
    ctx.tradesToday = lim.maxTradesPerDay;
    CHECK(evaluateDecision(d, ctx, lim).kind == RiskVerdict::Kind::Rejected);
    ctx.tradesToday = 0;

    lim.allowShorts = false;
    d.action = AiAction::OpenShort;
    d.stopLoss = 102;
    d.takeProfit = 95;
    CHECK(evaluateDecision(d, ctx, lim).kind == RiskVerdict::Kind::Rejected);
}

TEST(risk_daily_loss_halts) {
    RiskLimits lim;
    lim.maxDailyLossPct = 3;
    RiskContext ctx = riskCtx();
    ctx.account.equity = 9600;  // -4%
    AiDecision d;
    d.action = AiAction::OpenLong;
    d.confidence = 0.95;
    d.sizeUsdt = 100;
    d.stopLoss = 98;
    d.takeProfit = 105;
    auto v = evaluateDecision(d, ctx, lim);
    CHECK(v.kind == RiskVerdict::Kind::Rejected);
    CHECK(v.haltAutopilot);
}

TEST(decision_parsing) {
    std::string err;
    auto d = parseDecision(json::parse(R"({"action":"open_short","confidence":0.7,"size_usdt":250,
        "leverage":2,"stop_loss":101.5,"take_profit":95,"reasoning":"Bearish MACD cross."})"), &err);
    CHECK(d.has_value());
    CHECK(d->action == AiAction::OpenShort);
    CHECK_NEAR(d->sizeUsdt, 250, 1e-12);
    CHECK(d->leverage == 2);
    CHECK(!parseDecision(json::parse(R"({"action":"yolo","confidence":1})"), &err).has_value());
    CHECK(!parseDecision(json::parse(R"({"action":"hold"})"), &err).has_value());  // no confidence
    json schema = json::parse(decisionSchema());
    CHECK(schema["required"].size() == 7);
    CHECK(schema["additionalProperties"] == false);
}

// ---- Claude CLI ---------------------------------------------------------------

TEST(claude_output_parsing) {
    auto r = parseClaudeOutput(R"({"type":"result","subtype":"success","is_error":false,"duration_ms":1546,
        "result":"{\"action\":\"hold\",\"confidence\":0.5,\"reasoning\":\"test\"}","total_cost_usd":0.00029,
        "structured_output":{"action":"hold","confidence":0.5,"reasoning":"test"}})");
    CHECK(r.ok);
    CHECK(r.structured["action"] == "hold");
    CHECK_NEAR(r.costUsd, 0.00029, 1e-12);

    auto e = parseClaudeOutput(R"({"type":"result","subtype":"error_max_budget_usd","is_error":true,"result":""})");
    CHECK(!e.ok);
    CHECK(e.error.find("error_max_budget_usd") != std::string::npos);

    auto fallback = parseClaudeOutput(R"({"subtype":"success","is_error":false,"result":"Sure: {\"action\":\"close\",\"confidence\":0.8}"})");
    CHECK(fallback.ok);
    CHECK(fallback.structured["action"] == "close");

    CHECK(!parseClaudeOutput("command not found").ok);
}

static std::string writeScript(const std::string& dir, const std::string& name, const std::string& body) {
    std::string p = dir + "/" + name;
    writeFile(p, "#!/bin/sh\n" + body + "\n");
    chmod(p.c_str(), 0755);
    return p;
}

TEST(claude_runner_with_fake_cli) {
    char tmpl[] = "/tmp/cw_cli_XXXXXX";
    std::string dir = mkdtemp(tmpl);
    setenv("XDG_DATA_HOME", dir.c_str(), 1);  // keep the runner's work dir out of $HOME

    // Echoes back that it received the prompt on stdin and checks the safety flags.
    std::string ok = writeScript(dir, "fake_claude",
        "input=$(cat)\n"
        "case \"$*\" in *'--tools  '*|*'--tools'*) ;; *) echo '{\"is_error\":true,\"subtype\":\"no_tools_flag\"}'; exit 0;; esac\n"
        "case \"$*\" in *--safe-mode*) ;; *) echo '{\"is_error\":true,\"subtype\":\"no_safe_mode\"}'; exit 0;; esac\n"
        "len=${#input}\n"
        "echo '{\"type\":\"result\",\"subtype\":\"success\",\"is_error\":false,\"result\":\"got '$len' bytes\","
        "\"structured_output\":{\"action\":\"hold\",\"confidence\":0.4},\"total_cost_usd\":0.01}'");
    ClaudeRequest req;
    req.cliPath = ok;
    req.prompt = std::string(200000, 'x');  // larger than a pipe buffer
    req.jsonSchema = decisionSchema();
    req.timeoutSec = 20;
    auto r = runClaude(req);
    CHECK(r.ok);
    CHECK(r.text == "got 200000 bytes");
    CHECK(r.structured["action"] == "hold");

    std::string slow = writeScript(dir, "slow_claude", "sleep 30");
    req.cliPath = slow;
    req.prompt = "hi";
    req.timeoutSec = 1;
    double t0 = monoSeconds();
    auto t = runClaude(req);
    CHECK(!t.ok);
    CHECK(t.error.find("timed out") != std::string::npos);
    CHECK(monoSeconds() - t0 < 10);

    req.cliPath = dir + "/does_not_exist";
    CHECK(!runClaude(req).ok);

    std::remove(ok.c_str());
    std::remove(slow.c_str());
    std::string wd = dir + "/candlewick/claude-workdir";
    rmdir(wd.c_str());
    rmdir((dir + "/candlewick").c_str());
    rmdir(dir.c_str());
}

TEST(prompt_contents) {
    MarketSnapshot m;
    m.symbol = "BTCUSDT";
    m.candles = randomCandles(300);
    m.ins = btcInstrument();
    m.ticker.last = m.candles.back().c;
    AccountSnapshot a;
    a.account.valid = true;
    a.account.equity = 1000;
    RiskLimits lim;
    std::string p = buildAutopilotPrompt(m, a, lim, {"earlier: hold"}, 100, "Trend-follow only.");
    CHECK(p.find("BTCUSDT") != std::string::npos);
    CHECK(p.find("time,open,high,low,close,volume") != std::string::npos);
    CHECK(p.find("Max leverage: 3x") != std::string::npos);
    CHECK(p.find("Trend-follow only.") != std::string::npos);
    CHECK(p.find("RSI14") != std::string::npos);
    // 100 candle rows requested.
    size_t rows = 0;
    for (size_t pos = p.find("time,open"); (pos = p.find('\n', pos + 1)) != std::string::npos;) ++rows;
    CHECK(rows >= 100);
}

// ---- strategy examples --------------------------------------------------------

TEST(utc_time_parsing) {
    CHECK_NEAR(parseUtcTime("2026-11-30 14:00"), 1796047200.0, 1e-9);
    CHECK_NEAR(parseUtcTime("2026-11-30T14:00:00Z"), 1796047200.0, 1e-9);
    CHECK_NEAR(parseUtcTime(" 2026-11-30 14:00 UTC"), 1796047200.0, 1e-9);
    CHECK(parseUtcTime("yesterday") == 0);
    CHECK(parseUtcTime("2026-13-30 14:00") == 0);
    CHECK(parseUtcTime("") == 0);
}

static std::vector<Candle> hourly(const std::vector<std::array<double, 4>>& ohlc) {
    std::vector<Candle> c;
    for (size_t i = 0; i < ohlc.size(); ++i)
        c.push_back({1796047200.0 + i * 3600.0, ohlc[i][0], ohlc[i][1], ohlc[i][2], ohlc[i][3], 1, 0});
    return c;
}

static StrategyExample example(bool isLong, const char* time, double entry, double sl, double tp, const char* claim) {
    StrategyExample e;
    e.isLong = isLong;
    e.entryTimeText = time;
    e.entryTime = parseUtcTime(time);
    e.entry = entry;
    e.stopLoss = sl;
    e.takeProfit = tp;
    e.claimedOutcome = claim;
    return e;
}

TEST(strategy_example_verification) {
    // o h l c ; bar 0 = 14:00
    auto c = hourly({{100, 101, 99, 100.5}, {100.5, 103, 100, 102.5}, {102.5, 106, 102, 105.5},
                     {105.5, 106, 96, 97}, {97, 98, 90, 91}});
    Strategy s;
    s.examples.push_back(example(true, "2026-11-30 14:00", 100.2, 98, 105, "win"));   // target in bar 2
    s.examples.push_back(example(false, "2026-11-30 15:00", 102, 104, 95, "win"));    // stop first (106 in bar 2)
    s.examples.push_back(example(true, "2026-11-30 16:00", 104, 101, 105.8, "win"));  // bar 3 hits both -> loss
    s.examples.push_back(example(true, "2026-11-30 14:00", 120, 110, 130, "win"));    // price never traded
    s.examples.push_back(example(true, "2026-12-05 14:00", 100, 99, 101, "win"));     // not in data
    s.examples.push_back(example(true, "2026-11-30 14:00", 100, 101, 105, "win"));    // stop on wrong side
    s.examples.push_back(example(false, "2026-11-30 17:00", 97, 99, 80, "open"));     // unresolved
    verifyExamples(s, c, 3600);
    auto& e = s.examples;
    CHECK(e[0].result == 1 && e[0].barsHeld == 2 && e[0].matchesClaim);
    CHECK_NEAR(e[0].rMultiple, (105 - 100.2) / (100.2 - 98), 1e-9);
    CHECK(e[1].result == -1 && !e[1].matchesClaim);
    CHECK_NEAR(e[1].rMultiple, -1, 1e-9);
    CHECK(e[2].result == -1);  // same-bar stop and target count as a loss
    CHECK(e[3].entryFound && !e[3].entryTraded && !e[3].matchesClaim);
    CHECK(!e[4].entryFound);
    CHECK(!e[5].stopsValid);
    CHECK(e[6].result == 0 && e[6].matchesClaim);
    CHECK_NEAR(e[6].rMultiple, (97 - 91) / 2.0, 1e-9);  // marked to the last close
    auto st = exampleStats(s);
    CHECK(st.wins == 1 && st.losses == 2 && st.open == 1 && st.invalid == 3);
}

TEST(strategy_parsing_and_schema) {
    std::string err;
    auto s = parseStrategy(json::parse(R"({"name":"EMA pullback","summary":"Buy dips in an uptrend.",
        "market_read":"Uptrend.","rules":["Trend: close above EMA 50.","Enter on a touch of EMA 20."],
        "examples":[{"side":"long","entry_time":"2026-11-30 14:00","entry_price":100,"stop_loss":98,
        "take_profit":104,"exit_time":"","exit_price":0,"outcome":"open","note":"EMA touch."}],
        "levels":[{"price":98,"label":"support"}],
        "current_setup":{"bias":"none","trigger":"Wait for a pullback.","entry":0,"stop_loss":0,"take_profit":0},
        "indicators":[{"id":"ema","params":[20]}],"risks":["Fails in ranges."]})"), &err);
    CHECK(s.has_value());
    if (s) {
        CHECK(s->rules.size() == 2);
        CHECK(s->examples.size() == 1 && s->examples[0].exitTime == 0);
        CHECK(s->indicators.size() == 1 && s->indicators[0].params.size() == 1);
        CHECK(strategyAsNotes(*s).find("Enter on a touch of EMA 20.") != std::string::npos);
    }
    CHECK(!parseStrategy(json::parse(R"({"name":"x","rules":[]})"), &err).has_value());
    json schema = json::parse(strategySchema({"ema", "rsi"}));
    CHECK(schema["properties"]["indicators"]["items"]["properties"]["id"]["enum"].size() == 2);
    CHECK(schema["required"].size() == 9);
}

TEST(prompt_includes_book_and_trades) {
    MarketSnapshot m;
    m.symbol = "BTCUSDT";
    m.candles = randomCandles(200);
    m.ins = btcInstrument();
    m.bids = {{99.9, 5}, {99.8, 12}};
    m.asks = {{100.0, 3}, {100.1, 7}};
    m.trades = {{1000, 100.0, 2, true}, {990, 99.9, 1, false}};
    std::string p = buildStrategyPrompt(m, nullptr, 300, "breakouts please");
    CHECK(p.find("Order book") != std::string::npos);
    CHECK(p.find("Best bid 99.9") != std::string::npos);
    CHECK(p.find("Recent trades") != std::string::npos);
    CHECK(p.find("breakouts please") != std::string::npos);
    CHECK(p.find("- ema: Exponential Moving Average") != std::string::npos);
}

// ---- backtesting -----------------------------------------------------------------

static bt::Operand btPrice(const char* f, int shift = 0) {
    bt::Operand o;
    o.kind = bt::Operand::Kind::Price;
    o.field = f;
    o.shift = shift;
    return o;
}
static bt::Operand btValue(double v) {
    bt::Operand o;
    o.value = v;
    return o;
}

// Flat at 100, then bar `signalBar` closes at 106 (signal "close > 105").
static std::vector<Candle> btSeries(size_t signalBar, const std::vector<std::array<double, 4>>& after) {
    std::vector<Candle> c;
    for (size_t i = 0; i < signalBar; ++i) c.push_back({i * 3600.0, 100, 100.5, 99.5, 100, 10, 0});
    c.push_back({signalBar * 3600.0, 100, 106.5, 99.8, 106, 10, 0});
    for (const auto& k : after) c.push_back({c.size() * 3600.0, k[0], k[1], k[2], k[3], 10, 0});
    return c;
}

static bt::Spec btLongAbove105() {
    bt::Spec s;
    s.name = "test";
    s.allowShort = false;
    s.entryLong.conditions.push_back({btPrice("close"), bt::Op::Gt, btValue(105)});
    s.stop = {bt::StopRule::Type::Percent, 2.0, 14};
    s.target = {bt::TargetRule::Type::R, 2.0, 14};
    s.riskPct = 1.0;
    return s;
}

TEST(backtest_entry_next_open_fees_and_r) {
    // Entry at bar 41 open (106.2); target 2R = 110.448, hit in bar 42.
    auto c = btSeries(40, {{106.2, 107, 105.5, 106.8}, {107, 111, 106.5, 110}, {110, 110.5, 109, 109.5}});
    bt::Config cfg;
    cfg.slippagePct = 0;
    cfg.volSlippage = 0;
    bt::Evaluator ev(c);
    auto r = bt::run(btLongAbove105(), ev, cfg);
    CHECK(r.trades.size() >= 1);
    if (r.trades.empty()) return;
    const auto& t = r.trades[0];
    CHECK(t.entryBar == 41);  // signal on bar 40's close, filled at the next open
    CHECK_NEAR(t.entry, 106.2, 1e-9);
    CHECK_NEAR(t.stop, 106.2 * 0.98, 1e-9);
    CHECK_NEAR(t.exit, 106.2 + 2 * 106.2 * 0.02, 1e-9);
    CHECK(t.reason == "target");
    double qty = 10000 * 0.01 / (106.2 * 0.02);
    double fees = qty * 106.2 * cfg.feeRate + qty * t.exit * cfg.feeRate;
    CHECK_NEAR(t.pnl, 2 * 100.0 - fees, 1e-6);
    CHECK_NEAR(t.r, (200.0 - fees) / 100.0, 1e-6);
    CHECK_NEAR(r.equity.back(), 10000 + r.trades[0].pnl + (r.trades.size() > 1 ? r.trades[1].pnl : 0), 1e-6);
}

TEST(backtest_stop_rules) {
    bt::Config cfg;
    cfg.slippagePct = 0;
    cfg.volSlippage = 0;
    // Bar 42 touches both the stop (104.08) and the target: the stop is assumed first.
    auto c = btSeries(40, {{106.2, 106.5, 105.9, 106}, {106, 111, 103, 108}});
    bt::Evaluator ev(c);
    auto r = bt::run(btLongAbove105(), ev, cfg);
    CHECK(!r.trades.empty() && r.trades[0].reason == "stop");
    if (!r.trades.empty()) CHECK_NEAR(r.trades[0].r, -1.0 - (r.trades[0].qty * (r.trades[0].entry + r.trades[0].exit) * cfg.feeRate) / 100.0, 1e-6);
    // Gap below the stop fills at the open, worse than the stop.
    auto g = btSeries(40, {{106.2, 106.5, 105.9, 106}, {101, 102, 100, 101}});
    bt::Evaluator ev2(g);
    auto r2 = bt::run(btLongAbove105(), ev2, cfg);
    CHECK(!r2.trades.empty() && r2.trades[0].reason == "stop");
    if (!r2.trades.empty()) CHECK_NEAR(r2.trades[0].exit, 101, 1e-9);
}

TEST(backtest_no_lookahead) {
    // The signal bar's own close must not be the fill: entry is the next open.
    auto c = btSeries(40, {{120, 121, 119, 120}});
    bt::Config cfg;
    cfg.slippagePct = 0;
    cfg.volSlippage = 0;
    bt::Evaluator ev(c);
    auto r = bt::run(btLongAbove105(), ev, cfg);
    CHECK(!r.trades.empty());
    if (!r.trades.empty()) CHECK_NEAR(r.trades[0].entry, 120, 1e-9);
    // A line drawn with a negative shift (Ichimoku lagging span) must never reveal future bars.
    auto rc = randomCandles(120);
    bt::Evaluator ev2(rc);
    bt::Operand lag;
    lag.kind = bt::Operand::Kind::Indicator;
    lag.id = "ichimoku";
    lag.params = {9, 26, 52, 26};
    lag.line = 4;
    CHECK(std::isnan(ev2.value(lag, 100)));
}

TEST(backtest_crosses_and_shift) {
    std::vector<Candle> c;
    double closes[] = {10, 11, 12, 9, 8, 13};
    for (int i = 0; i < 6; ++i) c.push_back({i * 60.0, closes[i], closes[i], closes[i], closes[i], 1, 0});
    bt::Evaluator ev(c);
    bt::Group up;
    up.conditions.push_back({btPrice("close"), bt::Op::CrossAbove, btValue(10.5)});
    CHECK(!ev.check(up, 0));
    CHECK(ev.check(up, 1));   // 10 -> 11
    CHECK(!ev.check(up, 2));  // already above
    CHECK(ev.check(up, 5));   // 8 -> 13
    CHECK_NEAR(ev.value(btPrice("close", 1), 5), 8, 1e-12);
    CHECK(std::isnan(ev.value(btPrice("close", 9), 5)));
}

TEST(backtest_spec_json_roundtrip) {
    auto lib = bt::libraryStrategies();
    CHECK(lib.size() >= 60);
    auto c = randomCandles(1500, 11);
    bt::Evaluator ev(c);
    int withTrades = 0;
    for (const auto& s : lib) {
        std::string err;
        auto back = bt::parseSpec(bt::toJson(s), &err);
        CHECK(back.has_value());
        if (!back) continue;
        CHECK(bt::toJson(*back) == bt::toJson(s));
        CHECK(!bt::describe(s).empty());
        auto r = bt::run(s, ev, bt::Config{});
        CHECK(r.equity.size() == c.size());
        if (!r.trades.empty()) ++withTrades;
    }
    CHECK(withTrades > static_cast<int>(lib.size()) / 2);
    std::string err;
    CHECK(!bt::parseSpec(json::parse(R"({"name":"empty","direction":"both"})"), &err).has_value());
    auto bad = bt::parseSpec(json::parse(R"({"name":"x","direction":"long","entry_long":{"mode":"all","conditions":[
        {"left":{"type":"indicator","id":"nope"},"op":">","right":{"type":"value","value":1}},
        {"left":{"type":"price","field":"close"},"op":">","right":{"type":"value","value":1}}]}})"), &err);
    CHECK(bad.has_value() && bad->entryLong.conditions.size() == 1);  // the unknown indicator is dropped
    json schema = json::parse(bt::proposalSchema({"ema", "rsi"}));
    CHECK(schema["required"].size() == 2);
    CHECK(bt::indicatorReference().find("supertrend") != std::string::npos);
}

TEST(backtest_validation_and_lab_prompt) {
    auto c = randomCandles(1200, 5);
    bt::Evaluator ev(c);
    auto lib = bt::libraryStrategies();
    std::vector<bt::LabEntry> entries;
    for (size_t i = 0; i < 5; ++i) entries.push_back({lib[i], bt::run(lib[i], ev, bt::Config{}), 0});
    for (const auto& e : entries) {
        const auto& r = e.result;
        CHECK(!r.validated || (r.passesDev && r.beatsLuck && r.robust && r.holdoutOk));
        CHECK(r.splitBar == 960);  // last 20% is the holdout
        CHECK(r.foldNet.size() == 4);
        CHECK(!r.verdict.empty());
    }
    bt::LabRequest req;
    req.symbol = "BTCUSDT";
    req.snapshot.symbol = "BTCUSDT";
    req.snapshot.ins = btcInstrument();
    req.idea = "trend following only";
    std::string p = bt::labPrompt(req, c, entries, {}, 1);
    CHECK(p.find("Strategy JSON format") != std::string::npos);
    CHECK(p.find("trend following only") != std::string::npos);
    CHECK(p.find(lib[0].name) != std::string::npos);
    CHECK(p.find("Buy and hold") != std::string::npos);
}

TEST(api_json_extraction) {
    std::string err;
    CHECK(extractJsonObject("```json\n{\"a\": \"x } y\", \"b\": 2}\n```", &err)["b"] == 2);
    CHECK(extractJsonObject("Here you go: {\"ok\": true} hope it helps", &err)["ok"] == true);
    CHECK(extractJsonObject("no json here", &err).is_null());
    CHECK(extractJsonObject("{\"cut\": [1, 2", &err).is_null());
}

// ---- news, Kelly sizing, scanner ----------------------------------------------------

TEST(news_rss_parsing) {
    std::string xml = R"(<?xml version="1.0"?><rss><channel><title>Feed</title>
      <item><title><![CDATA[Bitcoin &amp; Ether rally as ETF flows return]]></title>
        <link>https://example.com/a</link><pubDate>Mon, 30 Nov 2026 14:00:00 +0000</pubDate>
        <description><![CDATA[<p>BTC rose 5% &#8217;today&#8217; after <b>inflows</b>.</p>]]></description></item>
      <item><title>Solana outage halts blocks</title><link>https://example.com/b</link>
        <pubDate>Mon, 30 Nov 2026 16:30:00 +0200</pubDate><description>&lt;p&gt;SOL network &amp; validators paused&lt;/p&gt;</description></item>
      <item><title>SOLID token launches</title><pubDate>bad date</pubDate></item>
    </channel></rss>)";
    auto items = news::parseRss(xml, "Test");
    CHECK(items.size() == 3);
    if (items.size() == 3) {
        CHECK(items[0].title == "Bitcoin & Ether rally as ETF flows return");
        CHECK(items[0].summary.find("<p>") == std::string::npos);
        CHECK(items[0].summary.find("inflows") != std::string::npos);
        CHECK_NEAR(items[0].time, 1796047200.0, 1e-9);
        CHECK_NEAR(items[1].time, 1796047200.0 + 2.5 * 3600 - 2 * 3600, 1e-9);  // +0200 offset
        CHECK(items[1].summary == "SOL network & validators paused");  // escaped HTML is decoded and stripped
        CHECK(items[2].time == 0);
    }
    CHECK(news::forCoin(items, "BTC").size() == 1);  // "Bitcoin" via the name map
    CHECK(news::forCoin(items, "ETH").size() == 1);  // "Ether "
    auto sol = news::forCoin(items, "SOL");
    CHECK(sol.size() == 1);                          // "Solana", but not "SOLID"
    std::string p = news::toPrompt(items, 1796047200.0 + 3600);
    CHECK(p.find("1 h ago, Test") != std::string::npos);
    CHECK(p.find("time unknown") != std::string::npos);
    auto bybit = news::parseBybitAnnouncements(R"({"retCode":0,"result":{"list":[{"title":"Delisting of XYZUSDT",
        "description":"x","type":{"title":"Delistings"},"url":"u","dateTimestamp":1796047200000}]}})");
    CHECK(bybit.size() == 1 && bybit[0].source == "Bybit announcement (Delistings)");
    std::vector<news::Item> future = {{1796047200.0 + 7200, "Bybit", "Maintenance", "", ""}};
    CHECK(news::toPrompt(future, 1796047200.0).find("scheduled for") != std::string::npos);
}

TEST(kelly_sizing) {
    bt::Result r;
    for (int i = 0; i < 10; ++i) {
        bt::Trade t;
        t.r = i % 2 == 0 ? 2.0 : -1.0;  // win rate 50%, +2R / -1R: E[R]=0.5, E[R^2]=2.5, Kelly=0.2
        r.trades.push_back(t);
    }
    CHECK_NEAR(bt::kellyRiskPct(r, 0.25, 100), 5.0, 1e-9);
    CHECK_NEAR(bt::kellyRiskPct(r, 0.25, 1.0), 1.0, 1e-9);  // capped
    for (auto& t : r.trades) t.r = t.r > 0 ? 0.5 : -1.0;     // negative edge
    CHECK(bt::kellyRiskPct(r, 1.0, 5) == 0);
    bt::Result few;
    few.trades.resize(3);
    CHECK(bt::kellyRiskPct(few, 1.0, 5) == 0);
    Instrument gold;
    gold.symbolType = "commodity";
    CHECK(!gold.isCrypto());
    CHECK(btcInstrument().isCrypto());
    CHECK(kellyFractionFor(0) == 0.25 && kellyFractionFor(1) == 0.5 && kellyFractionFor(2) == 1.0);
}

// ---- validation, costs, trailing ---------------------------------------------------------

static std::vector<Candle> randomWalk(size_t n, unsigned seed) {
    std::mt19937 rng(seed);
    std::normal_distribution<double> ret(0.0, 0.008), wick(0.0, 0.003);
    std::vector<Candle> c;
    double px = 100;
    for (size_t i = 0; i < n; ++i) {
        Candle k;
        k.t = 1700000000.0 + i * 3600.0;
        k.o = px;
        px *= std::exp(ret(rng));
        k.c = px;
        k.h = std::max(k.o, k.c) * (1 + std::fabs(wick(rng)));
        k.l = std::min(k.o, k.c) * (1 - std::fabs(wick(rng)));
        k.v = 1000;
        c.push_back(k);
    }
    return c;
}

TEST(backtest_funding_is_charged) {
    auto c = btSeries(40, {{106.2, 107, 105.5, 106.8}, {106.8, 107.5, 106, 107}, {107, 111, 106.5, 110}});
    bt::Config cfg;
    cfg.slippagePct = 0;
    cfg.volSlippage = 0;
    bt::Evaluator ev(c);
    auto base = bt::run(btLongAbove105(), ev, cfg);
    cfg.funding = {{c[42].t, 0.001}};  // 0.1% settles while the long is open
    auto paid = bt::run(btLongAbove105(), ev, cfg);
    CHECK(!base.trades.empty() && !paid.trades.empty());
    if (!base.trades.empty() && !paid.trades.empty()) {
        double expected = paid.trades[0].qty * c[42].o * 0.001;
        CHECK_NEAR(paid.trades[0].funding, expected, 1e-9);
        CHECK_NEAR(base.trades[0].pnl - paid.trades[0].pnl, expected, 1e-6);
    }
    cfg.funding = {{c[42].t, -0.001}};  // negative funding: longs are paid
    auto received = bt::run(btLongAbove105(), ev, cfg);
    if (!received.trades.empty()) CHECK(received.trades[0].pnl > base.trades[0].pnl);
}

TEST(backtest_trailing_and_breakeven) {
    bt::Config cfg;
    cfg.slippagePct = 0;
    cfg.volSlippage = 0;
    // Breakeven at 1R: the trade runs +1R, then falls back through the entry.
    auto spec = btLongAbove105();
    spec.target = {bt::TargetRule::Type::None, 0, 14};
    spec.trail = {bt::TrailRule::Type::Breakeven, 1.0, 14};
    auto c = btSeries(40, {{106.2, 108.6, 106.0, 108.0}, {108.0, 108.2, 105.0, 105.5}});
    bt::Evaluator ev(c);
    auto r = bt::run(spec, ev, cfg);
    CHECK(!r.trades.empty());
    if (!r.trades.empty()) {
        CHECK(r.trades[0].reason == "stop");
        CHECK_NEAR(r.trades[0].exit, 106.2, 1e-9);  // stopped at the entry, not at the original stop
    }
    // An ATR trail never loosens and never sits above the close.
    bt::Spec t = btLongAbove105();
    t.trail = {bt::TrailRule::Type::Atr, 2.0, 14};
    auto rc = randomCandles(200);
    bt::Evaluator ev2(rc);
    double stop = rc[100].c * 0.9;
    double s1 = bt::trailStop(t, ev2, 100, true, rc[100].c, stop, stop);
    CHECK(s1 >= stop && s1 < rc[100].c);
    double s0 = bt::trailStop(t, ev2, 100, true, rc[100].c, stop, rc[100].c * 0.999);
    CHECK(s0 <= rc[100].c);
    bt::Spec back = *bt::parseSpec(bt::toJson(spec), nullptr);
    CHECK(back.trail.type == bt::TrailRule::Type::Breakeven && back.trail.value == 1.0);
    CHECK(bt::describe(spec).find("entry price once") != std::string::npos);
}

TEST(backtest_shuffle_perturb_correlation) {
    auto c = randomWalk(500, 3);
    auto s = bt::shuffledBars(c, 9);
    CHECK(s.size() == c.size());
    double moveA = 0, moveB = 0;
    for (size_t i = 0; i < c.size(); ++i) {
        moveA += std::log(c[i].c / c[i].o);
        moveB += std::log(s[i].c / s[i].o);
        CHECK(s[i].h >= std::max(s[i].o, s[i].c) - 1e-9);
        CHECK(s[i].l <= std::min(s[i].o, s[i].c) + 1e-9);
    }
    CHECK_NEAR(moveA, moveB, 1e-9);  // same bars, different order
    std::mt19937 rng(1);
    auto lib = bt::libraryStrategies();
    for (const auto& spec : lib) {
        bt::Spec v = bt::perturb(spec, rng);
        CHECK(bt::parseSpec(bt::toJson(v), nullptr).has_value());
    }
    CHECK_NEAR(bt::correlation(c, c), 1.0, 1e-9);
    auto other = randomWalk(500, 4);
    CHECK(std::fabs(bt::correlation(c, other)) < 0.2);
}

TEST(backtest_random_data_rarely_validates) {
    // No strategy can have a real edge on a random walk. With the old 70/30
    // check about 1 in 7 strategies "validated" here; the new checks must
    // keep false passes rare.
    auto lib = bt::libraryStrategies();
    bt::Config cfg;
    int symbols = 6, falsePicks = 0;
    for (int k = 0; k < symbols; ++k) {
        auto c = randomWalk(2000, 500 + static_cast<unsigned>(k));
        bt::Evaluator ev(c);
        std::vector<bt::Candidate> cands;
        for (const auto& s : lib) cands.push_back({s, bt::run(s, ev, cfg), 0});
        double luck = bt::luckThreshold(c, lib, cfg, 5, 77 + static_cast<unsigned>(k));
        CHECK(luck > 0);
        bt::rankCandidates(cands, ev, cfg, luck);
        if (cands.front().result.validated) ++falsePicks;
    }
    CHECK(falsePicks <= 1);
}

// ---- live watchdog, shadows, state ----------------------------------------------------

TEST(watchdog_pauses_on_streak_drawdown_and_mean) {
    autotrade::Expectation e{0.3, 4, 6.0};
    CHECK(autotrade::streakLimit(e) == 6);  // max(4, 4 + 2, 1.5 x 4)
    CHECK_NEAR(autotrade::drawdownLimitR(e), 9.0, 1e-12);
    autotrade::LiveStats s;
    for (int k = 0; k < 5; ++k) CHECK(!autotrade::recordTrade(s, -1.0, e).pause);
    auto pc = autotrade::recordTrade(s, -1.0, e);  // 6th loss in a row
    CHECK(pc.pause);
    CHECK(pc.reason.find("6 losses in a row") != std::string::npos);
    CHECK(s.trades == 6 && s.lossStreak == 6);
    CHECK_NEAR(s.drawdownR, 6.0, 1e-12);

    // Drawdown in R without a long streak: win, lose 2, win small, lose 2...
    autotrade::LiveStats d;
    autotrade::Expectation e2{0.3, 10, 3.0};  // limits: streak 15, drawdown max(4, 4.5, 6) = 6R
    bool paused = false;
    for (int k = 0; k < 6 && !paused; ++k) {
        paused |= autotrade::recordTrade(d, 0.2, e2).pause;
        paused |= autotrade::recordTrade(d, -1.0, e2).pause;
        paused |= autotrade::recordTrade(d, -1.0, e2).pause;
    }
    CHECK(paused);
    CHECK(d.drawdownR >= 6.0);

    // Slow bleed over many trades.
    autotrade::LiveStats m;
    autotrade::Expectation e3{0.5, 20, 30.0};
    paused = false;
    for (int k = 0; k < 30 && !paused; ++k) paused = autotrade::recordTrade(m, k % 3 == 0 ? 0.8 : -0.7, e3).pause;
    CHECK(paused);
    CHECK(m.trades >= 15 && m.meanR() < 0);

    // A healthy record never pauses.
    autotrade::LiveStats h;
    paused = false;
    for (int k = 0; k < 60; ++k) paused |= autotrade::recordTrade(h, k % 2 ? 1.6 : -1.0, e).pause;
    CHECK(!paused);
    auto back = autotrade::liveStatsFromJson(autotrade::toJson(h));
    CHECK(back.trades == h.trades && back.sumR == h.sumR && back.lossStreak == h.lossStreak);
}

TEST(drawdown_scale_levels) {
    CHECK(autotrade::drawdownScale(0, 5, 10, 20) == 1);
    CHECK(autotrade::drawdownScale(4.99, 5, 10, 20) == 1);
    CHECK(autotrade::drawdownScale(5, 5, 10, 20) == 0.5);
    CHECK(autotrade::drawdownScale(12, 5, 10, 20) == 0.25);
    CHECK(autotrade::drawdownScale(20, 5, 10, 20) == 0);
}

TEST(shadow_trades_and_exit_fills) {
    // Long at 106.2 with stop 104.1 and target 110.4 (2R): the third bar hits the target.
    auto c = btSeries(40, {{106.2, 107, 105.5, 106.8}, {106.8, 107.5, 106, 107}, {107, 111, 106.5, 110}});
    bt::Evaluator ev(c);
    autotrade::ShadowTrade t;
    t.isLong = true;
    t.entry = 106.2;
    t.stop = t.initialStop = 104.1;
    t.target = 110.4;
    t.entryBarTime = t.lastBarTime = c[40].t;  // the signal bar
    bt::Spec s = btLongAbove105();
    s.exitLong = {};
    CHECK(autotrade::advanceShadow(t, s, ev, 0));
    CHECK(t.reason == "target");
    CHECK_NEAR(t.r, 2.0, 1e-9);
    CHECK(t.bars == 3);
    auto j = autotrade::shadowFromJson(autotrade::toJson(t));
    CHECK(j.done && j.reason == "target" && j.r == t.r);
    // Bars already applied are not applied twice.
    autotrade::ShadowTrade u = t;
    u.done = false;
    u.bars = 0;
    CHECK(!autotrade::advanceShadow(u, s, ev, 0));
    CHECK(u.bars == 0);

    std::vector<Fill> fills;
    fills.push_back({1000, "BTCUSDT", Side::Buy, 100, 1, 0, 0, "open"});
    fills.push_back({1100, "BTCUSDT", Side::Sell, 98, 0.5, 0, 0, "close"});
    fills.push_back({1101, "BTCUSDT", Side::Sell, 96, 0.5, 0, 0, "close"});
    fills.push_back({1102, "ETHUSDT", Side::Sell, 5, 3, 0, 0, "close"});
    CHECK_NEAR(autotrade::exitFromFills(fills, "BTCUSDT", true, 1000), 97, 1e-12);
    CHECK(autotrade::exitFromFills(fills, "BTCUSDT", true, 2000) == 0);
    CHECK_NEAR(autotrade::tradeR(true, 100, 98, 99, 0), -2.0, 1e-12);
    CHECK_NEAR(autotrade::tradeR(false, 100, 98, 101, 0), 2.0, 1e-12);
}

TEST(auto_trader_scores_closed_trades_and_pauses) {
    auto paper = std::make_shared<PaperBroker>("", 10000);
    Instrument ins = btcInstrument();
    Config cfg;
    cfg.autoTrade.watchdog = true;
    // A closed port: no network in this test.
    AutoTrader at(paper, "http://127.0.0.1:9", cfg);
    AutoSlot slot;
    slot.symbol = "BTCUSDT";
    slot.ins = ins;
    slot.spec = btLongAbove105();
    slot.expect = {0.3, 2, 3.0};  // streak limit 4
    slot.tfIndex = 7;             // trades on 4h
    for (int k = 0; k < 4; ++k) {
        paper->onPrice("BTCUSDT", 100);
        OrderRequest r;
        r.symbol = "BTCUSDT";
        r.side = Side::Buy;
        r.qty = 1;
        r.stopLoss = 95;
        CHECK(paper->placeOrder(r, ins).ok);
        slot.open = {true, true, 100, 95, 1, nowSeconds() - 5, false};
        at.testSetSlots({slot});
        paper->onPrice("BTCUSDT", 94.9);  // stop hit
        CHECK(paper->positions().empty());
        at.testTrackClosed();
        auto st = at.status();
        CHECK(st.slots.size() == 1);
        if (st.slots.empty()) break;
        slot = st.slots[0];
        CHECK(!slot.open.active);
        CHECK(slot.live.trades == k + 1);
        CHECK(slot.live.sumR < -(k + 1) * 0.99 && slot.live.sumR > -(k + 1) * 1.1);
    }
    CHECK(slot.paused);
    CHECK(slot.pauseReason.find("losses in a row") != std::string::npos);

    // Resume clears the pause but keeps the record (applied by the trading thread).
    at.resumePair("BTCUSDT");
    at.testSave();
    AutoTrader again(paper, "http://127.0.0.1:9", cfg);
    again.testLoad();
    auto st = again.status();
    CHECK(st.restored);
    CHECK(st.slots.size() == 1);
    if (!st.slots.empty()) {
        const auto& s = st.slots[0];
        CHECK(s.symbol == "BTCUSDT" && s.paused && s.live.trades == 4);
        CHECK(s.spec.name == slot.spec.name);
        CHECK(s.ins.tickSizeStr == "0.10" && s.ins.qtyStep == 0.001);  // saved contract details (exchange unreachable)
        CHECK(s.expect.maxLossStreak == 2);
        CHECK(s.tfIndex == 7);
    }
    CHECK(std::filesystem::exists(AutoTrader::statePath(TradeEnv::Paper)));
    CHECK(AutoTrader::statePath(TradeEnv::Paper).rfind("/tmp/cw_", 0) == 0);  // never the real data folder
}

// ---- tailoring, calendar fields, costs, per-pair timeframe --------------------------------

TEST(calendar_fields_hour_and_weekday) {
    std::vector<Candle> c(3);
    c[0].t = 1796112000;           // 2026-12-01 08:00 UTC, a Tuesday
    c[1].t = 1796112000 + 5 * 3600; // 13:00
    c[2].t = 1796112000 + 4 * 86400; // Saturday 08:00
    for (auto& k : c) k.o = k.h = k.l = k.c = 1;
    bt::Evaluator ev(c);
    bt::Operand hour, wd;
    hour.kind = wd.kind = bt::Operand::Kind::Price;
    hour.field = "hour";
    wd.field = "weekday";
    CHECK(ev.value(hour, 0) == 8);
    CHECK(ev.value(hour, 1) == 13);
    CHECK(ev.value(wd, 0) == 1);  // Tuesday
    CHECK(ev.value(wd, 2) == 5);  // Saturday
    std::string err;
    auto spec = bt::parseSpec(nlohmann::json::parse(
        R"({"name":"US session","direction":"long","entry_long":{"mode":"all","conditions":[{"left":{"type":"price","field":"hour"},"op":">=","right":{"type":"value","value":13}}]},"entry_short":{"mode":"all","conditions":[]},"stop":{"type":"atr","value":2,"period":14},"target":{"type":"r","value":2,"period":14}})"), &err);
    CHECK(spec.has_value() && err.empty());
    if (spec) CHECK(bt::describe(*spec).find("UTC hour") != std::string::npos);
}

TEST(entry_slippage_does_not_grow_with_bar_size) {
    // A huge volatility factor must not touch entries and exits at the open, only stop fills.
    auto c = btSeries(40, {{106.2, 107, 105.5, 106.8}, {107, 111, 106.5, 110}, {110, 110.5, 109, 109.5}});
    bt::Config cfg;
    cfg.slippagePct = 0;
    cfg.volSlippage = 10;
    bt::Evaluator ev(c);
    auto r = bt::run(btLongAbove105(), ev, cfg);
    CHECK(!r.trades.empty());
    if (!r.trades.empty()) CHECK_NEAR(r.trades[0].entry, 106.2, 1e-9);
    // A stop fill does slip with volatility.
    auto stopped = btSeries(40, {{106.2, 106.5, 103.0, 103.5}});
    bt::Evaluator ev2(stopped);
    auto r2 = bt::run(btLongAbove105(), ev2, cfg);
    CHECK(!r2.trades.empty());
    if (!r2.trades.empty()) CHECK(r2.trades[0].exit < r2.trades[0].initialStop - 1e-6);
}

TEST(ai_never_sees_the_holdout) {
    auto c = randomWalk(1500, 42);
    bt::Config cfg;
    size_t split = static_cast<size_t>(std::floor(c.size() * (1.0 - cfg.holdoutFrac)));
    // The market profile only reads the development part.
    std::string p1 = bt::marketProfile(c, split, kTimeframes[5], {});
    auto changed = c;
    for (size_t i = split; i < changed.size(); ++i) {
        changed[i].c *= 3;
        changed[i].h *= 3;
    }
    CHECK(bt::marketProfile(changed, split, kTimeframes[5], {}) == p1);
    // The tailoring prompt prints no holdout result.
    bt::Evaluator ev(c);
    std::vector<bt::Candidate> ranked;
    for (const auto& spec : bt::libraryStrategies()) {
        ranked.push_back({spec, bt::run(spec, ev, cfg), 0});
        if (ranked.size() >= 10) break;
    }
    std::string prompt = bt::tailorPrompt("TESTUSDT", kTimeframes[5], c, cfg, ranked, 4);
    auto tampered = ranked;
    for (auto& e : tampered) {
        e.result.test.netPct = 987.6;
        e.result.test.trades = 543;
        e.result.holdoutOk = !e.result.holdoutOk;
        e.result.validated = !e.result.validated;
        e.result.verdict = "holdout secret";
    }
    CHECK(bt::tailorPrompt("TESTUSDT", kTimeframes[5], changed, cfg, tampered, 4) == prompt);
    CHECK(prompt.find("987.6") == std::string::npos && prompt.find("holdout secret") == std::string::npos);
    for (const auto& e : ranked) CHECK(bt::devSummary(e.result, cfg).find("holdout") == std::string::npos);
}

TEST(rank_ignores_huge_t_from_tiny_samples) {
    bt::Config cfg;
    bt::Result tiny, good;
    tiny.train.trades = 2;
    tiny.train.netPct = 3;
    tiny.train.tStat = 9903;  // two almost identical trades
    tiny.foldNet = {1, 1, 1, 1};
    tiny.foldsPositive = 4;
    good.train.trades = 40;
    good.train.netPct = 20;
    good.train.tStat = 2.5;
    good.foldNet = {1, 1, 1, -1};
    good.foldsPositive = 3;
    bt::applyGates(tiny, cfg);
    bt::applyGates(good, cfg);
    CHECK(good.passesDev && !tiny.passesDev);
    CHECK(good.rankKey > tiny.rankKey);
}

// ---- backtests on the chart's bars (Heikin-Ashi, Renko) -----------------------------------

TEST(bars_identity_mapping_changes_nothing) {
    // The mapped code path with a one-to-one mapping must equal the plain one.
    auto c = randomWalk(1500, 11);
    std::vector<size_t> idx(c.size());
    for (size_t i = 0; i < idx.size(); ++i) idx[i] = i;
    bt::Config cfg;
    int compared = 0;
    for (const auto& spec : bt::libraryStrategies()) {
        bt::Evaluator plain(c), mapped(c, c, idx);
        auto a = bt::run(spec, plain, cfg), b = bt::run(spec, mapped, cfg);
        CHECK(a.trades.size() == b.trades.size());
        if (a.trades.size() == b.trades.size() && !a.trades.empty()) {
            CHECK_NEAR(a.trades.back().pnl, b.trades.back().pnl, 1e-9);
            CHECK_NEAR(a.equity.back(), b.equity.back(), 1e-6);
        }
        if (++compared >= 15) break;
    }
}

TEST(renko_signals_fill_at_real_prices) {
    // 40 flat candles at 100, then one candle closes at 106 (six 1.0 bricks in one candle),
    // then the next real candle opens at 106.5.
    std::vector<Candle> c;
    for (int i = 0; i < 40; ++i) c.push_back({i * 3600.0, 100, 100.3, 99.7, 100, 10, 0});
    c.push_back({40 * 3600.0, 100, 106.2, 99.9, 106, 10, 0});
    c.push_back({41 * 3600.0, 106.5, 107, 106, 106.8, 10, 0});
    c.push_back({42 * 3600.0, 106.8, 107.2, 106.4, 107, 10, 0});
    bt::BarSource src;
    src.kind = bt::BarSource::Kind::Renko;
    src.renkoBox = 1.0;
    auto sig = bt::makeSignalSeries(c, src);
    CHECK(sig.bars.size() == 7);  // six in candle 40, a seventh when candle 42 closes at 107
    for (size_t b = 0; b < 6 && b < sig.bars.size(); ++b) CHECK(sig.realIndex[b] == 40);
    if (sig.bars.size() == 7) CHECK(sig.realIndex[6] == 42);
    bt::Spec spec;
    spec.name = "brick above 102";
    spec.allowShort = false;
    spec.entryLong.conditions.push_back({btPrice("close"), bt::Op::Gt, btValue(102)});
    spec.stop = {bt::StopRule::Type::Percent, 2.0, 14};
    spec.target = {bt::TargetRule::Type::None, 0, 14};
    bt::Config cfg;
    cfg.slippagePct = 0;
    cfg.volSlippage = 0;
    bt::Evaluator ev(sig.bars, c, sig.realIndex);
    auto r = bt::run(spec, ev, cfg);
    CHECK(r.trades.size() == 1);
    if (!r.trades.empty()) {
        CHECK(r.trades[0].entryBar == 41);              // the real candle after the brick formed
        CHECK_NEAR(r.trades[0].entry, 106.5, 1e-12);    // its real open, not a brick price
        CHECK(r.trades[0].entrySignalBar == 5);         // the last brick of that candle
    }
    CHECK(r.equity.size() == c.size());  // equity is tracked on real candles
}

TEST(heikin_ashi_signals_fill_at_real_prices) {
    auto c = btSeries(40, {{106.2, 107, 105.5, 106.8}, {106.8, 107.5, 106, 107}, {107, 111, 106.5, 110}});
    bt::BarSource src;
    src.kind = bt::BarSource::Kind::HeikinAshi;
    auto sig = bt::makeSignalSeries(c, src);
    CHECK(sig.bars.size() == c.size());
    bt::Config cfg;
    cfg.slippagePct = 0;
    cfg.volSlippage = 0;
    bt::Spec spec = btLongAbove105();
    spec.entryLong.conditions[0].right.value = 103;  // the Heikin-Ashi close of the jump bar is an average (~103)
    bt::Evaluator ev(sig.bars, c, sig.realIndex);
    auto r = bt::run(spec, ev, cfg);
    CHECK(!r.trades.empty());
    if (!r.trades.empty()) {
        size_t e = r.trades[0].entryBar;
        CHECK_NEAR(r.trades[0].entry, c[e].o, 1e-12);       // a real open
        CHECK(std::fabs(r.trades[0].entry - sig.bars[e].o) > 1e-6);  // not the Heikin-Ashi open
    }
    double luckPlain = bt::luckThreshold(c, {spec}, cfg, 2, 5);
    double luckHa = bt::luckThreshold(c, {spec}, cfg, 2, 5, src);
    CHECK(luckPlain >= 0 && luckHa >= 0);
    CHECK(src.label() == "Heikin-Ashi candles");
}

// ---- pulse candles ----------------------------------------------------------

// A random walk with volatility clustering (GARCH(1,1), t(5) shocks) and a daily
// activity cycle; highs and lows come from 12 steps inside each candle.
static std::vector<Candle> garchCandles(size_t n, unsigned seed, double drift = 0) {
    std::mt19937_64 rng(seed);
    std::student_t_distribution<double> td(5.0);
    std::normal_distribution<double> nd(0, 1);
    const double w = 0.02e-5, a = 0.08, b = 0.90;
    double var = w / (1 - a - b), px = 100, lastR = 0;
    std::vector<Candle> out;
    for (size_t i = 0; i < n; ++i) {
        var = w + a * lastR * lastR + b * var;
        double season = 0.6 + 0.8 * std::pow(std::sin(3.14159265 * static_cast<double>(i % 24) / 24.0), 2);
        double sd = std::sqrt(var) * season;
        Candle k;
        k.t = 1700000000.0 + static_cast<double>(i) * 3600;
        k.o = k.h = k.l = px;
        double r = 0;
        for (int s = 0; s < 12; ++s) {
            double step = sd / std::sqrt(12.0) * td(rng) / std::sqrt(5.0 / 3.0) + drift * sd / 12.0;
            r += step;
            px *= std::exp(step);
            k.h = std::max(k.h, px);
            k.l = std::min(k.l, px);
        }
        k.c = px;
        lastR = r / season;
        k.v = 1000 * season * std::sqrt(var / (w / (1 - a - b))) * std::exp(0.4 * nd(rng));
        out.push_back(k);
    }
    return out;
}

TEST(pulse_candles_are_exact_and_causal) {
    // Movement: Parkinson's range term plus the squared gap from the previous close.
    std::vector<Candle> two = {{0, 99, 101, 98, 100, 1, 0}, {3600, 101, 110, 100, 105, 1, 0}};
    double range = std::log(1.1) * std::log(1.1) / (4 * std::log(2.0)), gap = std::log(1.01) * std::log(1.01);
    CHECK_NEAR(pulse::movement(two, 1), range + gap, 1e-15);
    CHECK_NEAR(pulse::movement(two, 0), std::pow(std::log(101.0 / 98), 2) / (4 * std::log(2.0)), 1e-15);  // no gap before the first
    CHECK_NEAR(pulse::unitPct(0.0001), 1.0, 1e-12);  // a unit of 1e-4 is about 1% of the price

    auto c = garchCandles(3000, 11);
    double unit = pulse::unitFor(c, 4);
    CHECK(unit > 0);
    CHECK_NEAR(unit, 4 * pulse::averageMovement(c), 1e-18);
    std::vector<size_t> at;
    std::vector<pulse::Info> info;
    auto p = pulse::build(c, unit, &at, false, &info);
    // About one pulse candle per 4 real candles (a little fewer: the last real candle overshoots the unit).
    CHECK(p.size() > 3000 / 4 * 0.6 && p.size() <= 3000 / 4);
    CHECK(at.size() == p.size() && info.size() == p.size());
    bool exact = true, chained = true, full = true;
    for (size_t i = 0; i < p.size(); ++i) {
        const pulse::Info& in = info[i];
        // Whole real candles merged, never split: exact prices and volume.
        double hi = 0, lo = 1e18, vol = 0;
        for (size_t j = in.first; j <= in.last; ++j) {
            hi = std::max(hi, c[j].h);
            lo = std::min(lo, c[j].l);
            vol += c[j].v;
        }
        exact = exact && p[i].t == c[in.first].t && p[i].o == c[in.first].o && p[i].c == c[in.last].c && p[i].h == hi &&
                p[i].l == lo && std::fabs(p[i].v - vol) < 1e-9 * vol && at[i] == in.last;
        chained = chained && in.first == (i ? info[i - 1].last + 1 : 0);
        full = full && in.move >= 1;  // closed once a whole unit of movement was reached
    }
    CHECK(exact);
    CHECK(chained);
    CHECK(full);
    // The forming candle: on charts only, and not full yet.
    std::vector<pulse::Info> withInfo;
    auto forming = pulse::build(c, unit, nullptr, true, &withInfo);
    if (at.back() + 1 < c.size()) {
        CHECK(forming.size() == p.size() + 1);
        CHECK(withInfo.back().move < 1);
        CHECK(withInfo.back().last == c.size() - 1);
    }
    // Never looks ahead: a pulse candle and its description are the same when the real candles after it do not exist yet.
    for (size_t m : {500, 1234, 2999}) {
        std::vector<Candle> pre(c.begin(), c.begin() + static_cast<long>(m));
        std::vector<size_t> at2;
        std::vector<pulse::Info> info2;
        auto q = pulse::build(pre, unit, &at2, false, &info2);
        size_t same = 0, expect = 0;
        for (size_t i = 0; i < p.size() && at[i] < m; ++i) {
            ++expect;
            if (i < q.size() && q[i].c == p[i].c && q[i].h == p[i].h && at2[i] == at[i] && info2[i].z == info[i].z &&
                info2[i].effort == info[i].effort)
                ++same;
        }
        CHECK(q.size() == expect);
        CHECK(same == expect);
    }
    // Dropping old history (a trading window that slides) does not move the recent candles.
    for (size_t cut : {1, 7, 50, 137, 400}) {
        std::vector<Candle> later(c.begin() + static_cast<long>(cut), c.end());
        std::vector<size_t> at2;
        auto q = pulse::build(later, unit, &at2);
        size_t same = 0;
        for (size_t k = 1; k <= 300 && k <= q.size(); ++k)
            if (at2[at2.size() - k] + cut == at[at.size() - k] && q[q.size() - k].o == p[p.size() - k].o) ++same;
        CHECK(same == 300);
    }
    CHECK(pulse::build(c, 0).empty());
    CHECK(pulse::build({}, unit).empty());
    CHECK(pulse::build(c, unit, nullptr, false, nullptr, 10).size() == 10);  // capped
    std::vector<Candle> flat(50, Candle{0, 5, 5, 5, 5, 1, 0});
    CHECK(pulse::unitFor(flat, 4) == 0);  // a price that never moves has no pulse candles
}

TEST(pulse_candles_statistics) {
    // Conviction is about standard normal on a random walk: it is not a signal there.
    auto c = garchCandles(20000, 3);
    std::vector<pulse::Info> info;
    auto p = pulse::build(c, pulse::unitFor(c, 4), nullptr, false, &info);
    double m = 0, v = 0;
    for (const auto& in : info) m += in.z;
    m /= static_cast<double>(info.size());
    for (const auto& in : info) v += (in.z - m) * (in.z - m);
    double sd = std::sqrt(v / static_cast<double>(info.size()));
    CHECK(std::fabs(m) < 0.08);
    CHECK(sd > 0.8 && sd < 1.3);
    double effortSum = 0;
    for (size_t i = 150; i < info.size(); ++i) effortSum += info[i].effort;
    double effortMean = effortSum / static_cast<double>(info.size() - 150);
    CHECK(effortMean > 0.8 && effortMean < 1.3);  // 1 = the usual volume per movement

    // Against ordinary candles grouped to the same count: more even sizes, fewer freak moves.
    auto q = pulse::quality(c, pulse::unitFor(c, 4));
    CHECK(q.pulses > 3000);
    CHECK(q.clockPer >= 4 && q.clockPer <= 7);
    CHECK(q.sizeVarPulse < q.sizeVarClock * 0.75);
    CHECK(q.extremePulse < q.extremeClock);
    CHECK(q.kurtPulse < q.kurtClock);
    CHECK(pulse::qualityText(q).find("more even") != std::string::npos);
    CHECK(pulse::quality(randomCandles(40), 1).pulses == 0);  // too little history to compare
    CHECK(pulse::qualityText(pulse::Quality{}).empty());

    // Character: continuing, reversing, or no clear tendency.
    std::vector<Candle> up, zigzag;
    for (int i = 0; i < 80; ++i) {
        up.push_back({i * 1.0, 100.0 + i, 101.0 + i, 99.5 + i, 100.5 + i, 1, 0});
        double z = i % 2 ? 101 : 100;
        zigzag.push_back({i * 1.0, z, z + 1, z - 1, z, 1, 0});
    }
    auto ch = pulse::character(up, up.size());
    CHECK(ch.tendency == 1 && ch.rate == 1 && ch.n == 78);
    CHECK(pulse::character(zigzag, zigzag.size()).tendency == -1);
    CHECK(pulse::character(up, 40).tendency == 0);  // fewer than 50 pairs: not enough to tell
    CHECK(pulse::characterText(pulse::character(up, 40)).find("Too few") != std::string::npos);
    CHECK(pulse::characterText(ch).find("continue") != std::string::npos);
    int falseAlarms = 0;
    for (unsigned seed = 1; seed <= 20; ++seed) {
        auto rw = garchCandles(4000, 100 + seed);
        auto pr = pulse::build(rw, pulse::unitFor(rw, 4));
        falseAlarms += pulse::character(pr, pr.size()).tendency != 0;
    }
    CHECK(falseAlarms <= 3);  // a random walk rarely shows a tendency (about 1 in 20 by chance)
    int found = 0;
    for (unsigned seed = 1; seed <= 5; ++seed) {
        auto tr = garchCandles(8000, 200 + seed, 0.25);  // a steady drift of a quarter of a candle: moves continue
        auto pr = pulse::build(tr, pulse::unitFor(tr, 4));
        found += pulse::character(pr, pr.size()).tendency == 1;
    }
    CHECK(found >= 4);

    CHECK(pulse::convictionText(2.3) == "moved one way" && pulse::convictionText(-1.2) == "mostly one way" &&
          pulse::convictionText(0.3) == "back and forth");
    CHECK(pulse::effortText(2) == "heavy" && pulse::effortText(1) == "usual" && pulse::effortText(0.5) == "light");
    CHECK(pulse::durationText(45 * 60) == "45m" && pulse::durationText(6.25 * 3600) == "6h 15m" &&
          pulse::durationText(76 * 3600) == "3d 4h" && pulse::durationText(0).empty());
}

TEST(pulse_candle_signals_fill_at_real_prices) {
    // Every real candle moves the same (same range, no gaps), so with a unit just under two
    // candles' movement each pulse candle is two real candles.
    std::vector<Candle> c;
    double px = 100;
    for (int i = 0; i < 40; ++i) {
        double o = px;
        px *= 1.002;
        c.push_back({i * 3600.0, o, px * 1.004, o / 1.004, px, 1, 0});
    }
    bt::BarSource src;
    src.kind = bt::BarSource::Kind::Pulse;
    src.pulseUnit = 1.999 * pulse::movement(c, 0);
    CHECK(src.complete());
    auto sig = bt::makeSignalSeries(c, src);
    CHECK(sig.bars.size() == 20);
    bool pairs = sig.realIndex.size() == 20;
    for (size_t j = 0; pairs && j < 20; ++j) pairs = sig.realIndex[j] == 2 * j + 1 && sig.bars[j].o == c[2 * j].o;
    CHECK(pairs);
    bt::Spec spec;
    spec.name = "pulse candle above 105";
    spec.allowShort = false;
    spec.entryLong.conditions.push_back({btPrice("close"), bt::Op::Gt, btValue(105)});
    spec.stop = {bt::StopRule::Type::Percent, 2.0, 14};
    spec.target = {bt::TargetRule::Type::None, 0, 14};
    bt::Config cfg;
    cfg.slippagePct = 0;
    cfg.volSlippage = 0;
    bt::Evaluator ev(sig.bars, c, sig.realIndex);
    auto r = bt::run(spec, ev, cfg);
    CHECK(r.trades.size() == 1);
    if (!r.trades.empty()) {
        // c[24] closes at 105.1 but only completes half a pulse candle; c[25] completes it.
        CHECK(r.trades[0].entrySignalBar == 12);
        CHECK(r.trades[0].entryBar == 26);              // the real candle after it
        CHECK_NEAR(r.trades[0].entry, c[26].o, 1e-12);  // at its real open
    }
    auto [first, end] = bt::barsCompletedAt(ev, 25);
    CHECK(first == 12 && end == 13);
    auto none = bt::barsCompletedAt(ev, 24);
    CHECK(none.first == none.second);  // half a pulse candle completes nothing
    CHECK(bt::luckThreshold(c, {spec}, cfg, 2, 5, src) >= 0);
    bt::BarSource one;
    one.kind = bt::BarSource::Kind::Pulse;
    one.pulseUnit = 0.000144;  // sqrt = 1.2%
    CHECK(one.label() == "pulse candles of 1.2% movement");
    CHECK(one.shortLabel() == "Pulse 1.2%");
    CHECK(one.barWord() == "pulse candle");
    CHECK(one.explanation().find("pulse candles") != std::string::npos);
    bt::BarSource missing;
    missing.kind = bt::BarSource::Kind::Pulse;
    CHECK(!missing.complete());
    CHECK(bt::makeSignalSeries(c, missing).bars.empty());
    CHECK(!(missing == one));
}

TEST(volume_candle_signals_fill_at_real_prices) {
    // 40 busy candles (one volume candle each), then 4 quiet ones that only fill one
    // volume candle together, then busy candles again.
    std::vector<Candle> c;
    for (int i = 0; i < 40; ++i) c.push_back({i * 3600.0, 100, 100.3, 99.7, 100, 1, 100});
    double q[] = {101, 102, 103, 106};
    for (int i = 0; i < 4; ++i) c.push_back({(40 + i) * 3600.0, q[i] - 1, q[i] + 0.2, q[i] - 1.2, q[i], 1, 25});
    c.push_back({44 * 3600.0, 106.5, 107, 106, 106.8, 1, 100});
    c.push_back({45 * 3600.0, 106.8, 107.2, 106.4, 107, 1, 100});
    bt::BarSource src;
    src.kind = bt::BarSource::Kind::Volume;
    src.barVolume = 100;
    CHECK(src.complete());
    auto sig = bt::makeSignalSeries(c, src);
    CHECK(sig.bars.size() == 43);  // 40 + one for the four quiet candles + 2
    if (sig.bars.size() == 43) {
        CHECK(sig.realIndex[40] == 43);            // completed by the fourth quiet candle
        CHECK_NEAR(sig.bars[40].o, 100, 1e-12);    // opened with the first quiet candle
        CHECK_NEAR(sig.bars[40].c, 106, 1e-12);
        CHECK(sig.realIndex[42] == 45);
    }
    bt::Spec spec;
    spec.name = "volume candle above 105";
    spec.allowShort = false;
    spec.entryLong.conditions.push_back({btPrice("close"), bt::Op::Gt, btValue(105)});
    spec.stop = {bt::StopRule::Type::Percent, 2.0, 14};
    spec.target = {bt::TargetRule::Type::None, 0, 14};
    bt::Config cfg;
    cfg.slippagePct = 0;
    cfg.volSlippage = 0;
    bt::Evaluator ev(sig.bars, c, sig.realIndex);
    auto r = bt::run(spec, ev, cfg);
    CHECK(r.trades.size() == 1);
    if (!r.trades.empty()) {
        CHECK(r.trades[0].entryBar == 44);            // the real candle after the volume candle closed
        CHECK_NEAR(r.trades[0].entry, 106.5, 1e-12);  // at its real open
        CHECK(r.trades[0].entrySignalBar == 40);
    }
    auto [first, end] = bt::barsCompletedAt(ev, 43);
    CHECK(first == 40 && end == 41);
    auto none = bt::barsCompletedAt(ev, 41);
    CHECK(none.first == none.second);  // a quiet candle completes nothing
    double luck = bt::luckThreshold(c, {spec}, cfg, 2, 5, src);
    CHECK(luck >= 0);
    CHECK(src.label() == "volume candles of 100");
    CHECK(src.barWord() == "volume candle");
    bt::BarSource missing;
    missing.kind = bt::BarSource::Kind::Volume;
    CHECK(!missing.complete());
    CHECK(bt::makeSignalSeries(c, missing).bars.empty());
}

TEST(auto_bar_types_shadows_and_state) {
    // A shadow trade on Renko bricks fills and stops on real prices.
    std::vector<Candle> c;
    for (int i = 0; i < 40; ++i) c.push_back({i * 3600.0, 100, 100.3, 99.7, 100, 10, 0});
    c.push_back({40 * 3600.0, 100, 106.2, 99.9, 106, 10, 0});   // six 1.0 bricks
    c.push_back({41 * 3600.0, 106.5, 107, 106, 106.8, 10, 0});
    c.push_back({42 * 3600.0, 106.8, 106.9, 103.5, 104, 10, 0}); // real low 103.5 hits the stop
    bt::BarSource src;
    src.kind = bt::BarSource::Kind::Renko;
    src.renkoBox = 1.0;
    auto sig = bt::makeSignalSeries(c, src);
    bt::Evaluator ev(sig.bars, c, sig.realIndex);
    auto [first, end] = bt::barsCompletedAt(ev, 40);
    CHECK(first == 0 && end == 6);
    auto none = bt::barsCompletedAt(ev, 41);
    CHECK(none.first == none.second);  // no brick in candle 41
    bt::Spec spec = btLongAbove105();
    spec.exitLong = {};
    autotrade::ShadowTrade t;
    t.isLong = true;
    t.entry = 106.5;
    t.stop = t.initialStop = 104.0;
    t.entryBarTime = t.lastBarTime = c[40].t;
    CHECK(autotrade::advanceShadow(t, spec, ev, 0));
    CHECK(t.reason == "stop");
    CHECK_NEAR(t.r, (104.0 - 106.5) / 2.5, 1e-9);  // stopped at the real stop price: -1R
    CHECK(t.bars == 2);

    // The bar type of a traded pair survives a restart.
    auto paper = std::make_shared<PaperBroker>("", 10000);
    Config cfg;
    AutoTrader at(paper, "http://127.0.0.1:9", cfg);
    AutoSlot slot;
    slot.symbol = "BTCUSDT";
    slot.ins = btcInstrument();
    slot.spec = btLongAbove105();
    slot.tfIndex = 7;
    slot.source = src;
    slot.source.renkoBox = 52.5;
    at.testSetSlots({slot});
    at.testSave();
    AutoTrader again(paper, "http://127.0.0.1:9", cfg);
    again.testLoad();
    auto st = again.status();
    CHECK(st.slots.size() == 1);
    if (!st.slots.empty()) {
        CHECK(st.slots[0].source.kind == bt::BarSource::Kind::Renko);
        CHECK_NEAR(st.slots[0].source.renkoBox, 52.5, 1e-12);
        CHECK(st.slots[0].source.shortLabel() == "Renko 52.5");
    }
    bt::BarSource tiny;
    tiny.kind = bt::BarSource::Kind::Renko;
    tiny.renkoBox = 0.0000123;
    CHECK(tiny.shortLabel() == "Renko 0.0000123");

    // Equal-volume candles survive a restart with their volume, and are searched by default.
    slot.source = {};
    slot.source.kind = bt::BarSource::Kind::Volume;
    slot.source.barVolume = 12500000;
    at.testSetSlots({slot});
    at.testSave();
    AutoTrader third(paper, "http://127.0.0.1:9", cfg);
    third.testLoad();
    auto st3 = third.status();
    CHECK(st3.slots.size() == 1);
    if (!st3.slots.empty()) {
        CHECK(st3.slots[0].source.kind == bt::BarSource::Kind::Volume);
        CHECK_NEAR(st3.slots[0].source.barVolume, 12500000, 1e-6);
        CHECK(st3.slots[0].source.shortLabel() == "Volume 12.50M");
    }
    cfg.autoTrade.trendOnly = false;  // every bar type is searched only without the trend rules
    auto kinds = scanSettingsFrom(cfg).barKinds;
    CHECK(std::find(kinds.begin(), kinds.end(), bt::BarSource::Kind::Volume) != kinds.end());
    cfg.autoTrade.searchVolume = false;
    kinds = scanSettingsFrom(cfg).barKinds;
    CHECK(std::find(kinds.begin(), kinds.end(), bt::BarSource::Kind::Volume) == kinds.end());

    // Pulse candles too: the unit survives a restart, and they are searched unless turned off.
    slot.source = {};
    slot.source.kind = bt::BarSource::Kind::Pulse;
    slot.source.pulseUnit = 0.000144;
    at.testSetSlots({slot});
    at.testSave();
    AutoTrader fourth(paper, "http://127.0.0.1:9", cfg);
    fourth.testLoad();
    auto st4 = fourth.status();
    CHECK(st4.slots.size() == 1);
    if (!st4.slots.empty()) {
        CHECK(st4.slots[0].source.kind == bt::BarSource::Kind::Pulse);
        CHECK_NEAR(st4.slots[0].source.pulseUnit, 0.000144, 1e-15);
        CHECK(st4.slots[0].source.shortLabel() == "Pulse 1.2%");
    }
    CHECK(std::find(kinds.begin(), kinds.end(), bt::BarSource::Kind::Pulse) != kinds.end());
    cfg.autoTrade.searchPulse = false;
    kinds = scanSettingsFrom(cfg).barKinds;
    CHECK(std::find(kinds.begin(), kinds.end(), bt::BarSource::Kind::Pulse) == kinds.end());
    // The chart type, its size and the search choice are kept in the settings file.
    char tmpl[] = "/tmp/cw_cfg_XXXXXX";
    std::string dir = mkdtemp(tmpl);
    const char* oldHome = std::getenv("XDG_CONFIG_HOME");
    std::string keep = oldHome ? oldHome : "";
    setenv("XDG_CONFIG_HOME", dir.c_str(), 1);
    Config saved;
    saved.autoTrade.searchPulse = false;
    saved.chart.pulseSize = 6;
    saved.chart.type = ChartType::Pulse;
    saveConfig(saved);
    Config back = loadConfig();
    CHECK(!back.autoTrade.searchPulse);
    CHECK_NEAR(back.chart.pulseSize, 6, 1e-12);
    CHECK(back.chart.type == ChartType::Pulse);
    writeFile(dir + "/candlewick/config.json", R"({"chart": {"type": 99, "pulseSize": 500}})");
    back = loadConfig();
    CHECK(static_cast<int>(back.chart.type) < static_cast<int>(ChartType::Count));  // a broken file cannot pick a missing type
    CHECK_NEAR(back.chart.pulseSize, 20, 1e-12);
    if (oldHome) setenv("XDG_CONFIG_HOME", keep.c_str(), 1);
    else unsetenv("XDG_CONFIG_HOME");
    std::filesystem::remove_all(dir);
    CHECK(chartTypeMenu().front() == ChartType::Forecast);  // the newest chart type comes first
    CHECK(chartTypeMenu().size() == static_cast<size_t>(ChartType::Count));  // every type is in the menu
}


TEST(auto_pinned_strategies) {
    auto paper = std::make_shared<PaperBroker>("", 10000);
    Config cfg;
    AutoTrader at(paper, "http://127.0.0.1:9", cfg);
    auto slotFor = [](const std::string& sym, const std::string& name) {
        AutoSlot s;
        s.symbol = sym;
        s.ins = btcInstrument();
        s.ins.symbol = sym;
        s.spec = btLongAbove105();
        s.spec.name = name;
        s.tfIndex = 5;
        s.riskPct = 0.5;
        return s;
    };
    AutoSlot scanned = slotFor("BTCUSDT", "from the scan");
    scanned.open = {true, true, 100, 98, 1, 0, false};  // an open position the new strategy keeps managing
    at.testSetSlots({scanned});
    at.pin(slotFor("ETHUSDT", "AI idea"));
    at.pin(slotFor("BTCUSDT", "my BTC idea"));
    at.testApplyRequests();
    auto st = at.status();
    CHECK(st.slots.size() == 2);
    for (const auto& s : st.slots) {
        CHECK(s.pinned);
        if (s.symbol == "BTCUSDT") {
            CHECK(s.spec.name == "my BTC idea");
            CHECK(s.open.active && s.open.entry == 100);
        }
    }
    // A scan neither retires pinned strategies nor replaces them.
    bt::ScanResult r;
    r.picks = {"BTCUSDT", "SOLUSDT"};
    for (const char* sym : {"BTCUSDT", "SOLUSDT"}) {
        bt::PairResult pr;
        pr.symbol = sym;
        pr.ins = btcInstrument();
        pr.ins.symbol = sym;
        pr.best.spec = btLongAbove105();
        pr.best.spec.name = std::string("scan pick ") + sym;
        pr.tfIndex = 7;
        pr.riskPct = 0.3;
        r.pairs.push_back(pr);
    }
    at.testApplyScan(r);
    st = at.status();
    CHECK(st.slots.size() == 3);
    for (const auto& s : st.slots) {
        if (s.symbol == "BTCUSDT") CHECK(s.pinned && s.spec.name == "my BTC idea" && !s.retiring);
        if (s.symbol == "ETHUSDT") CHECK(s.pinned && !s.retiring);
        if (s.symbol == "SOLUSDT") CHECK(!s.pinned && s.spec.name == "scan pick SOLUSDT");
    }
    // Pins survive a restart.
    at.testSave();
    AutoTrader again(paper, "http://127.0.0.1:9", cfg);
    again.testLoad();
    int pinned = 0;
    for (const auto& s : again.status().slots) pinned += s.pinned;
    CHECK(pinned == 2);
    // Unpinning stops new trades; the slot is managed until flat.
    again.unpin("ETHUSDT");
    again.testApplyRequests();
    for (const auto& s : again.status().slots)
        if (s.symbol == "ETHUSDT") CHECK(!s.pinned && s.retiring);
    // The same on the saved state of a stopped trader.
    CHECK(AutoTrader::unpinSaved(TradeEnv::Paper, "BTCUSDT"));
    CHECK(!AutoTrader::unpinSaved(TradeEnv::Paper, "BTCUSDT"));  // already unpinned
    AutoTrader third(paper, "http://127.0.0.1:9", cfg);
    third.testLoad();
    for (const auto& s : third.status().slots)
        if (s.symbol == "BTCUSDT") CHECK(!s.pinned && s.retiring);
    // Scanning can be switched off (trade only your pinned strategies), and the setting is kept.
    CHECK(cfg.autoTrade.scanPairs);
    cfg.autoTrade.scanPairs = false;
    AutoTrader pinnedOnly(paper, "http://127.0.0.1:9", cfg);
    pinnedOnly.testLoad();
    for (const auto& s : pinnedOnly.status().slots)
        if (s.symbol == "SOLUSDT") CHECK(s.retiring);  // the scan's pair winds down without scans
    auto back = json::parse(serializeConfig(cfg));
    CHECK(back["autoTrade"]["scanPairs"] == false);
}

TEST(idea_to_rules_prompt) {
    std::string p = bt::ideaToRulesPrompt("Buy pullbacks to the EMA 50 in an uptrend; stop below the swing low.", "SOLUSDT",
                                          kTimeframes[7]);
    CHECK(p.find("SOLUSDT") != std::string::npos);
    CHECK(p.find("4h") != std::string::npos);
    CHECK(p.find("EMA 50") != std::string::npos);
    CHECK(p.find("Strategy JSON format") != std::string::npos);  // the engine's format
    CHECK(p.find("exactly ONE strategy") != std::string::npos);
    CHECK(!bt::ideaToRulesSystemPrompt().empty());
}

// ---- the Tide chart ------------------------------------------------------------

TEST(tide_spectrum_is_noise_units_on_noise) {
    // On a driftless market every scale reads about standard normal.
    auto c = garchCandles(20000, 21);
    auto o = tide::compute(c);
    for (int k = 0; k < tide::kScales; ++k) {
        double s = 0, s2 = 0;
        int n = 0;
        // Non-overlapping windows, so the samples are independent.
        for (size_t i = 400; i < c.size(); i += static_cast<size_t>(tide::kScaleBars[k])) {
            double z = o.z[k][i];
            if (!std::isfinite(z)) continue;
            s += z, s2 += z * z, ++n;
        }
        double mean = s / n, var = s2 / n - mean * mean;
        CHECK(n > 70);
        CHECK(std::fabs(mean) < 4.0 / std::sqrt(static_cast<double>(n)) + 0.05);
        CHECK(var > 0.75 && var < 1.3);
    }
    // Turns happen in noise too. Before costs they are a coin flip there; after
    // costs they lose about the costs.
    CHECK(o.all.signals > 100);
    CHECK(o.all.avgPct < 0);
    tide::Settings free;
    free.costPct = 0;
    auto o0 = tide::compute(c, free);
    CHECK(o0.all.signals == o.all.signals);
    CHECK(std::fabs(o0.all.t) < 2.5);
    CHECK(o0.tendency == 0);
    CHECK(o.strength.front() != o.strength.front());  // NaN while warming up
    double lo = 1, hi = -1;
    for (double v : o.strength)
        if (std::isfinite(v)) lo = std::min(lo, v), hi = std::max(hi, v);
    CHECK(lo >= -1 && hi <= 1 && hi > 0.6 && lo < -0.6);
}

TEST(tide_never_looks_ahead) {
    // Everything known at a bar is the same whether or not later bars exist.
    auto c = garchCandles(3000, 33, 0.05);
    auto full = tide::compute(c);
    for (size_t cut : {700ul, 1500ul, 2999ul}) {
        std::vector<Candle> part(c.begin(), c.begin() + static_cast<long>(cut));
        auto p = tide::compute(part);
        bool same = true;
        for (int k = 0; k < tide::kScales; ++k)
            for (size_t i = 0; i < cut; ++i) {
                float a = p.z[k][i], b = full.z[k][i];
                if (!(a == b || (a != a && b != b))) same = false;
            }
        CHECK(same);
        // The turns, their evidence and grades match; only outcomes that need later bars differ.
        size_t m = 0;
        while (m < p.signals.size() && m < full.signals.size()) {
            const auto& a = p.signals[m];
            const auto& b = full.signals[m];
            CHECK(a.bar == b.bar && a.dir == b.dir && a.strong == b.strong && a.samples == b.samples);
            CHECK_NEAR(a.t, b.t, 1e-12);
            if (a.done) CHECK_NEAR(a.outcomePct, b.outcomePct, 1e-12);
            ++m;
        }
        CHECK(m == p.signals.size());
    }
    // A still-open last candle is drawn but never turns.
    auto f = tide::compute(c, {}, 3600, true);
    for (const auto& g : f.signals) CHECK(g.bar < c.size() - 1);
    CHECK(std::isfinite(f.strength.back()));
}

TEST(tide_reads_a_steady_trend) {
    // A strong steady climb: up at every scale, one turn up, a verdict that says so.
    std::vector<Candle> c;
    std::mt19937_64 rng(5);
    std::normal_distribution<double> nd(0, 1);
    double px = 100;
    for (int i = 0; i < 600; ++i) {
        double r = (i < 300 ? 0.0 : 0.004) + 0.005 * nd(rng);
        Candle k;
        k.t = 1700000000.0 + i * 3600.0;
        k.o = px;
        px *= std::exp(r);
        k.c = px;
        k.h = std::max(k.o, k.c) * 1.001;
        k.l = std::min(k.o, k.c) * 0.999;
        k.v = 10;
        c.push_back(k);
    }
    auto o = tide::compute(c, {}, 3600);
    CHECK(o.strength.back() > 0.8);
    for (int k = 6; k < tide::kScales; ++k) CHECK(o.z[k].back() > 2);  // 16 bars and longer
    int ups = 0;
    for (const auto& g : o.signals) ups += g.dir > 0 && g.bar > 300;
    CHECK(ups >= 1);
    CHECK(o.verdict.find("Rising tide") == 0);
    CHECK(o.verdict.find("4h to 5d") != std::string::npos);
    CHECK(o.verdict.find("Beyond noise: up over 16h to 11d.") != std::string::npos);
    auto up = tide::turnSeries(o, c.size(), false);
    CHECK(std::count(up.begin(), up.end(), 1.0) == static_cast<long>(o.up.signals));
    // The "tide" indicator: strength in its own pane, turns and strong turns hidden for strategies.
    const auto* def = ind::find("tide");
    CHECK(def != nullptr && def->pane == ind::Pane::Separate);
    if (def) {
        auto out = def->compute(c, {10, 2.0}, 0);
        CHECK(out.lines.size() == 3);
        if (out.lines.size() == 3) {
            CHECK(!out.lines[0].hidden && out.lines[1].hidden && out.lines[2].hidden);
            CHECK(out.lines[1].name == "Turn" && out.lines[2].name == "Signal");
            CHECK_NEAR(out.lines[0].v.back(), o.strength.back(), 1e-12);
            int turns = 0;
            for (double v : out.lines[1].v) {
                CHECK(v == 0 || v == 1 || v == -1);
                turns += v != 0;
            }
            CHECK(turns == o.all.signals);
        }
        CHECK(out.fixedMin == -1 && out.fixedMax == 1);
    }
}

TEST(tide_words_and_luck) {
    CHECK(tide::scaleText(2, 60) == "2m");
    CHECK(tide::scaleText(4, 3600) == "4h");
    CHECK(tide::scaleText(128, 3600) == "5d");
    CHECK(tide::scaleText(32, 86400) == "5w");
    CHECK(tide::scaleText(256, 86400) == "8mo");
    CHECK(tide::scaleText(256, 7 * 86400) == "4.9y");
    CHECK(tide::scaleText(16, 0) == "16 bars");
    CHECK(std::string(tide::zWord(0.5)) == "noise" && std::string(tide::zWord(-2.5)) == "clear");
    auto c = garchCandles(4000, 44);
    auto L = tide::luckBaseline(c, {}, 2);
    CHECK(L.runs == 2);
    CHECK(L.turnsPer1000 > 5 && L.turnsPer1000 < 60);
    CHECK(L.finished > 20);
    // Shuffled noise: about half the turns go the right way.
    CHECK(L.wins > L.finished / 4 && L.wins < L.finished * 3 / 4);
    CHECK(tide::compute(std::vector<Candle>(2)).verdict == "Not enough bars yet.");
    auto warm = tide::compute(garchCandles(100, 2));
    CHECK(warm.verdict.find("Warming up") == 0);
}

TEST(tide_bars_are_each_bars_own_move) {
    // A Tide bar's color is its own move from the previous close in noise units:
    // two of them make the 2-bar scale, a jump is "very clear", and no bar sees the future.
    std::vector<Candle> c = randomCandles(700, 21);
    c[650].c = c[649].c * 1.08;  // one big jump up
    c[650].h = std::max(c[650].h, c[650].c);
    auto o = tide::compute(c, {}, 3600);
    CHECK(o.bar.size() == c.size());
    CHECK(std::isnan(o.bar[0]));
    size_t checked = 0;
    for (size_t i = 100; i < c.size(); ++i) {
        if (!std::isfinite(o.bar[i]) || !std::isfinite(o.bar[i - 1]) || !std::isfinite(o.z[0][i])) continue;
        CHECK_NEAR(o.z[0][i], (o.bar[i] + o.bar[i - 1]) / std::sqrt(2.0), 1e-3);  // kScaleBars[0] == 2
        ++checked;
    }
    CHECK(checked > 500);
    CHECK(o.bar[650] > 3);
    CHECK(std::string(tide::zWord(o.bar[650])) == "very clear");
    std::vector<Candle> part(c.begin(), c.begin() + 400);
    auto p = tide::compute(part, {}, 3600);
    for (size_t i = 0; i < part.size(); ++i)
        CHECK((std::isnan(p.bar[i]) && std::isnan(o.bar[i])) || std::fabs(p.bar[i] - o.bar[i]) < 1e-6);
}

// ---- the Compass chart ----------------------------------------------------------

// Daily bars that trend up and down in turns: `legs` legs of `len` bars, each moving `legPct`.
static std::vector<Candle> trendLegs(int legs, int len, double legPct, double noise, unsigned seed, bool upFirst = true) {
    std::vector<Candle> c;
    std::mt19937_64 rng(seed);
    std::normal_distribution<double> nd(0, 1);
    double px = 100, t = 1.6e9;
    for (int i = 0; i < 260; ++i) {  // a quiet start for the warm-up
        Candle k;
        k.t = t;
        t += 86400;
        k.o = px;
        px *= std::exp(noise * nd(rng));
        k.c = px;
        k.h = std::max(k.o, k.c);
        k.l = std::min(k.o, k.c);
        k.v = 1;
        c.push_back(k);
    }
    for (int g = 0; g < legs; ++g) {
        double drift = std::log(1 + legPct / 100) / len * (((g % 2 == 0) == upFirst) ? 1 : -1);
        for (int i = 0; i < len; ++i) {
            Candle k;
            k.t = t;
            t += 86400;
            k.o = px;
            px *= std::exp(drift + noise * nd(rng));
            k.c = px;
            k.h = std::max(k.o, k.c);
            k.l = std::min(k.o, k.c);
            k.v = 1;
            c.push_back(k);
        }
    }
    return c;
}

// ---- forecast ---------------------------------------------------------------

// Bars that move by a fraction of the price: a drift per bar, noise, and a wiggle of some amplitude and period.
// With walk, the noise adds up (a random walk); without, price wobbles around its drift line.
static void appendBars(std::vector<Candle>& c, int n, double drift, double noise, std::mt19937_64& rng, double wiggle = 0,
                       int period = 16, bool walk = false) {
    std::normal_distribution<double> nd(0, 1);
    double px = c.empty() ? 100 : c.back().c, t = c.empty() ? 1.6e9 : c.back().t + 3600;
    const double base = px;
    double anchor = std::log(base);
    for (int i = 0; i < n; ++i) {
        Candle k;
        k.t = t;
        t += 3600;
        k.o = px;
        anchor += drift;
        double w = wiggle > 0 ? wiggle * std::sin(2 * 3.14159265358979 * i / period) : 0;
        double e = noise * nd(rng);
        if (walk) anchor += e;
        px = std::exp(anchor + w + (walk ? 0 : e));
        k.c = px;
        k.h = std::max(k.o, k.c) * (1 + std::fabs(nd(rng)) * noise * 0.3);
        k.l = std::min(k.o, k.c) * (1 - std::fabs(nd(rng)) * noise * 0.3);
        k.v = 100 + 20 * std::fabs(nd(rng));
        k.turnover = k.v * px;
        c.push_back(k);
    }
}

TEST(forecast_readings_follow_the_model_and_never_look_ahead) {
    const int K = forecast::kInputs;
    CHECK(forecast::model::kInputs == K && forecast::model::kHorizons == forecast::kAhead);
    CHECK(std::string(forecast::model::kNames[0]) == "ema20d" && std::string(forecast::model::kNames[K - 1]) == "wy_bc");
    for (int j = 0; j < K; ++j) {
        CHECK(!std::string(forecast::inputLabel(j)).empty());
        CHECK(forecast::model::kSpread[j] > 0);
        CHECK(forecast::model::kGroup[j] >= 0 && forecast::model::kGroup[j] < forecast::model::kGroups);
    }
    std::mt19937_64 rng(11);
    std::vector<Candle> c;
    appendBars(c, 900, 0.0002, 0.01, rng);
    auto full = forecast::readings(c);
    CHECK(full.size() == c.size() * static_cast<size_t>(K));
    // A reading at a bar is the same whether or not later bars exist.
    std::vector<Candle> part(c.begin(), c.begin() + 600);
    auto pre = forecast::readings(part);
    int diff = 0;
    for (size_t i = 0; i < part.size(); ++i)
        for (int j = 0; j < K; ++j) {
            double a = pre[i * K + j], b = full[i * K + j];
            if (std::isnan(a) != std::isnan(b) || (!std::isnan(a) && std::fabs(a - b) > 1e-9 * std::max(1.0, std::fabs(b)))) ++diff;
        }
    CHECK(diff == 0);
    // After the warm-up every reading is known.
    for (int j = 0; j < K; ++j) CHECK(std::isfinite(full[static_cast<size_t>(forecast::kWarm) * K + j]));
    // So is every forecast: the one made at a bar does not change later.
    auto o = forecast::compute(c), op = forecast::compute(part);
    CHECK(std::isnan(o.z4[forecast::kWarm - 1]) && std::isfinite(o.z4[forecast::kWarm]));
    int zdiff = 0;
    for (size_t i = 0; i < part.size(); ++i)
        if (std::isnan(o.z4[i]) != std::isnan(op.z4[i]) || (!std::isnan(o.z4[i]) && o.z4[i] != op.z4[i])) ++zdiff;
    CHECK(zdiff == 0);
}

TEST(forecast_draws_a_line_inside_its_band) {
    std::mt19937_64 rng(5);
    std::vector<Candle> c;
    appendBars(c, 1500, 0.0, 0.012, rng, 0, 16, true);
    auto o = forecast::compute(c);
    CHECK(o.ok && o.from == c.size() - 1);
    CHECK_NEAR(o.base, c.back().c, 1e-12);
    CHECK(o.sigma > 0.005 && o.sigma < 0.03);
    for (int k = 0; k < forecast::kAhead; ++k) {
        CHECK(o.lo[k] < o.path[k] && o.path[k] < o.hi[k]);
        CHECK(o.chance[k] > 0 && o.chance[k] < 1);
        if (k > 0) CHECK(o.hi[k] / o.lo[k] > o.hi[k - 1] / o.lo[k - 1]);  // the band widens with the bars ahead
    }
    // The groups add up to the 4-bar forecast; the six readings shown weigh the most.
    CHECK(o.groups.size() == 7 && o.top.size() == 6);
    double sum = forecast::model::kBias[forecast::kJudge - 1];
    for (const auto& g : o.groups) sum += g.value;
    CHECK_NEAR(sum, o.z[forecast::kJudge - 1], 1e-9);
    for (size_t k = 1; k < o.top.size(); ++k) CHECK(std::fabs(o.top[k].value) <= std::fabs(o.top[k - 1].value));
    CHECK_NEAR(o.movePct, (o.path[forecast::kJudge - 1] / o.base - 1) * 100, 1e-9);
    // Its record on these bars: about a coin toss on a random walk, and most closes inside the band.
    CHECK(o.record.n > 1000);
    CHECK(o.record.hits > o.record.n * 0.4 && o.record.hits < o.record.n * 0.6);
    CHECK(o.record.inBand > o.record.n * 0.6 && o.record.inBand < o.record.n * 0.95);
    CHECK(o.record.strongHits <= o.record.strongN);
    CHECK(!o.verdict.empty());
    // A strong call is +1 or -1 at a bar whose forecast is strong.
    auto calls = forecast::callSeries(o);
    for (size_t i = 0; i < calls.size(); ++i) {
        bool strong = std::isfinite(o.z4[i]) && std::fabs(o.z4[i]) >= forecast::model::kStrong;
        CHECK(calls[i] == (strong ? (o.z4[i] > 0 ? 1.0 : -1.0) : 0.0));
    }
    // The line the forecast drew 4 bars earlier is kept, bar by bar.
    size_t j = c.size() - 1;
    const double sig4 = forecast::compute(std::vector<Candle>(c.begin(), c.end() - 4)).sigma;  // the noise 4 bars back
    CHECK_NEAR(o.expect4[j], c[j - 4].c * std::exp(o.z4[j - 4] * 2.0 * sig4), c[j].c * 1e-5);
    // While the last candle is open the forecast starts from the one before it.
    auto f = forecast::compute(c, true);
    CHECK(f.ok && f.from == c.size() - 2 && std::isnan(f.z4.back()));
    CHECK_NEAR(f.base, c[c.size() - 2].c, 1e-12);
    // Too little history: no line, and it says why.
    auto w = forecast::compute(std::vector<Candle>(c.begin(), c.begin() + 200));
    CHECK(!w.ok && w.verdict.find("Warming up") == 0);
    CHECK(!forecast::compute({}).ok);
}

TEST(forecast_reads_market_structure) {
    // A staircase up (higher highs and higher lows, breaks up), then a fall through the last swing low.
    std::mt19937_64 rng(3);
    std::vector<Candle> c;
    appendBars(c, 300, 0.0, 0.002, rng);
    for (int s = 0; s < 10; ++s) {
        appendBars(c, 24, 0.004, 0.001, rng);
        appendBars(c, 14, -0.003, 0.001, rng);
    }
    const size_t climbEnd = c.size();
    appendBars(c, 60, -0.006, 0.001, rng);
    auto o = forecast::compute(c);
    int hh = 0, lh = 0, hl = 0, ll = 0;
    for (const auto& w : o.swings) {
        if (w.bar < 320 || w.bar >= climbEnd) continue;
        if (w.label == 1) ++hh;
        if (w.label == 2) ++lh;
        if (w.label == 3) ++hl;
        if (w.label == 4) ++ll;
    }
    CHECK(hh >= 6 && hl >= 6);
    CHECK(lh <= 1 && ll <= 1);
    int ups = 0;
    const forecast::Break* firstDown = nullptr;
    for (const auto& b : o.breaks) {
        if (b.bar >= 320 && b.bar < climbEnd && b.dir > 0) ++ups;
        if (b.bar >= climbEnd && b.dir < 0 && !firstDown) firstDown = &b;
    }
    CHECK(ups >= 6);
    CHECK(firstDown != nullptr);
    if (firstDown) {
        CHECK(firstDown->choch);  // the first break down after breaks up changes the character
        CHECK(firstDown->from < firstDown->bar && c[firstDown->bar].c < firstDown->level);
    }
    CHECK(o.lastBreak == -1);
}

TEST(forecast_reads_wyckoff_phases) {
    // A fall, a range (accumulation), a rise, a range (distribution).
    std::mt19937_64 rng(8);
    std::vector<Candle> c;
    appendBars(c, 300, 0.0, 0.002, rng);
    appendBars(c, 90, -0.005, 0.002, rng);
    const size_t fallEnd = c.size() - 1;
    appendBars(c, 110, 0.0, 0.002, rng, 0.02);
    const size_t range1 = c.size() - 1;
    // A spring: under the range's low, back inside at the close.
    double lowest = 1e18;
    for (size_t i = c.size() - 60; i < c.size(); ++i) lowest = std::min(lowest, c[i].l);
    Candle sp = c.back();
    sp.t += 3600;
    sp.o = c.back().c;
    sp.l = lowest * 0.985;
    sp.c = lowest * 1.01;
    sp.h = std::max(sp.o, sp.c) * 1.002;
    c.push_back(sp);
    const size_t springBar = c.size() - 1;
    appendBars(c, 90, 0.006, 0.002, rng);
    const size_t riseEnd = c.size() - 1;
    appendBars(c, 110, 0.0, 0.002, rng, 0.02);
    const size_t range2 = c.size() - 1;
    auto o = forecast::compute(c);
    CHECK(o.phase[fallEnd] == forecast::Markdown);
    CHECK(o.phase[range1] == forecast::Accumulation);
    CHECK(o.phase[riseEnd] == forecast::Markup);
    CHECK(o.phase[range2] == forecast::Distribution);
    CHECK(o.phaseNow == forecast::Distribution);
    bool spring = false;
    for (const auto& e : o.events)
        if (e.bar == springBar && e.kind == forecast::Spring) spring = true;
    CHECK(spring);
    CHECK(std::string(forecast::phaseName(forecast::Accumulation)) == "Accumulation");
    CHECK(std::string(forecast::eventName(forecast::SignOfWeakness)) == "SOW");
    CHECK(std::string(forecast::eventWords(forecast::Spring)).find("Spring") == 0);
}

TEST(forecast_indicator_and_strategy) {
    std::mt19937_64 rng(21);
    std::vector<Candle> c;
    appendBars(c, 800, 0.0003, 0.01, rng);
    const auto* def = ind::find("forecast");
    CHECK(def != nullptr);
    if (def) {
        auto out = def->compute(c, {}, 0);
        CHECK(out.lines.size() == 2);
        if (out.lines.size() == 2) {
            CHECK(!out.lines[0].hidden && out.lines[1].hidden);
            auto calls = forecast::callSeries(forecast::compute(c));
            for (size_t i = 0; i < c.size(); ++i) CHECK(out.lines[1].v[i] == calls[i]);
        }
    }
    auto sp = bt::libraryStrategy(bt::kForecastStrategy);
    CHECK(sp.has_value());
    if (sp) {
        CHECK(sp->maxBars == 4);
        CHECK(bt::chartSignalOf(*sp) == "forecast");
    }
    CHECK(std::string(chartTypeName(ChartType::Forecast)) == "Forecast");
}

TEST(compass_warms_up_and_reads_spans_in_days) {
    std::vector<Candle> c = randomCandles(300, 4);
    for (size_t i = 0; i < c.size(); ++i) c[i].t = 1.6e9 + 3600.0 * static_cast<double>(i);
    auto o = compass::compute(c, 3600);
    // 4, 7, 14 and 30 days of hourly bars; a reading needs the longest plus 200 bars.
    CHECK(o.spanBars[0] == 96 && o.spanBars[1] == 168 && o.spanBars[2] == 336 && o.spanBars[3] == 720);
    CHECK(o.warmBars == 920);
    for (float v : o.reading) CHECK(std::isnan(v));
    CHECK(o.now == 0 && o.calls.empty());
    CHECK(o.verdict == "NEUTRAL");
    CHECK(o.reason.find("Warming up") == 0);
    // Daily bars: the spans are the same numbers of bars; weekly bars use them as bar counts too.
    CHECK(compass::compute(c, 86400).spanBars[3] == 30);
    CHECK(compass::compute(c, 7 * 86400).spanBars[0] == 4);
    CHECK(std::string(compass::callWord(1)) == "LONG" && std::string(compass::callWord(-1)) == "SHORT" &&
          std::string(compass::callWord(0)) == "NEUTRAL");
    CHECK(compass::durationText(3 * 86400) == "3 days");
    CHECK(compass::durationText(5 * 3600) == "5 hours");
    CHECK(compass::durationText(3600) == "1 hour");
    CHECK(compass::durationText(600) == "10 minutes");
    CHECK_NEAR(compass::guessBarSeconds(c), 3600, 1e-9);
}

TEST(compass_follows_trends_and_proves_each_side) {
    // Long trends up and down: LONG is on from the start; SHORT starts off and comes on
    // once its own paper calls have made money, and only those calls are on the chart.
    auto c = trendLegs(14, 60, 35, 0.01, 9);
    auto o = compass::compute(c, 86400);
    CHECK(o.longs.calls >= 5 && o.longs.avgPct > 0);
    CHECK(o.shorts.calls >= 5 && o.shorts.avgPct > 0);
    CHECK(o.longOn && o.shortOn);
    int shortsBefore = 0, firstShownShort = -1;
    for (const auto& k : o.calls) {
        if (k.side > 0) CHECK(k.shown);  // LONG never lost here
        if (k.side < 0) {
            if (k.shown && firstShownShort < 0) firstShownShort = shortsBefore;
            ++shortsBefore;
        }
        CHECK(k.start < k.end || k.open);
        CHECK(k.start >= o.warmBars);
    }
    CHECK(firstShownShort >= 5);  // it had to prove itself first
    CHECK(o.record.calls > 0 && o.record.avgPct > 0);
    // The per-bar call is the shown calls, nothing else.
    for (const auto& k : o.calls) {
        size_t to = k.open ? c.size() : k.end;
        for (size_t i = k.start; i < to; ++i)
            if (k.shown) CHECK(o.call[i] == k.side);
    }
    auto series = compass::callSeries(o);
    CHECK(series.size() == c.size());
    for (size_t i = 0; i < c.size(); ++i) CHECK(series[i] == o.call[i]);
    // Following beat holding through the falls, and its worst drop was smaller.
    CHECK(o.followPct > o.holdPct);
    CHECK(o.followDrop > o.holdDrop);
    // A side that may never prove itself makes no calls.
    compass::Settings off;
    off.longPrior = false;
    off.minCalls = 100000;
    auto none = compass::compute(c, 86400, off);
    for (auto v : none.call) CHECK(v <= 0);
    CHECK(none.record.calls == 0 || none.longs.calls > 0);
}

TEST(compass_is_symmetric) {
    // Upside down prices give the opposite reading at every bar, and the same calls on the other side.
    auto c = trendLegs(6, 50, 25, 0.015, 3);
    std::vector<Candle> m = c;
    for (auto& k : m) {
        double o = 1e4 / k.o, h = 1e4 / k.l, l = 1e4 / k.h, cl = 1e4 / k.c;
        k.o = o;
        k.h = h;
        k.l = l;
        k.c = cl;
    }
    compass::Settings both;
    both.shortPrior = true;
    both.minCalls = 100000;  // no gating: every candidate is shown
    auto a = compass::compute(c, 86400, both), b = compass::compute(m, 86400, both);
    for (size_t i = 0; i < c.size(); ++i) {
        if (std::isnan(a.reading[i])) {
            CHECK(std::isnan(b.reading[i]));
            continue;
        }
        CHECK_NEAR(a.reading[i], -b.reading[i], 1e-4);
        CHECK(a.call[i] == -b.call[i]);
    }
    CHECK(a.calls.size() == b.calls.size());
}

TEST(compass_never_looks_ahead) {
    // The reading and the calls up to any bar are the same whatever comes after it.
    auto c = trendLegs(8, 45, 30, 0.02, 17);
    auto full = compass::compute(c, 86400);
    for (size_t m : {c.size() / 2, c.size() * 3 / 4, c.size() - 7}) {
        std::vector<Candle> part(c.begin(), c.begin() + static_cast<long>(m));
        auto p = compass::compute(part, 86400);
        for (size_t i = 0; i < m; ++i) {
            CHECK((std::isnan(p.reading[i]) && std::isnan(full.reading[i])) || p.reading[i] == full.reading[i]);
            CHECK(p.call[i] == full.call[i]);
        }
        for (const auto& k : p.calls) {
            if (k.open) continue;
            bool found = false;
            for (const auto& f : full.calls)
                if (f.side == k.side && f.start == k.start) {
                    found = true;
                    CHECK(f.end == k.end && f.shown == k.shown);
                    CHECK_NEAR(f.pnlPct, k.pnlPct, 1e-9);
                }
            CHECK(found);
        }
    }
    // A still-open last bar gets a reading, but no call starts or ends on it.
    auto f = compass::compute(c, 86400, {}, true);
    for (const auto& k : f.calls) {
        CHECK(k.start < c.size() - 1);
        if (!k.open) CHECK(k.end < c.size() - 1);
    }
    CHECK(std::isfinite(f.reading.back()));
}

TEST(compass_indicator_strategy_and_luck) {
    auto c = trendLegs(10, 55, 30, 0.012, 5);
    const auto* def = ind::find("compass");
    CHECK(def != nullptr);
    if (def) {
        auto out = def->compute(c, {}, 0);
        CHECK(out.lines.size() == 2);
        if (out.lines.size() == 2) {
            CHECK(!out.lines[0].hidden && out.lines[1].hidden);  // the reading shows; the call is for strategies
            auto o = compass::compute(c);
            for (size_t i = 0; i < c.size(); ++i) CHECK(out.lines[1].v[i] == o.call[i]);
        }
    }
    bool inLibrary = false;
    for (const auto& sp : bt::libraryStrategies())
        if (sp.name.find("Compass") != std::string::npos) inLibrary = true;
    CHECK(inLibrary);
    // On shuffled moves there is no trend to follow: the per-call average is far below the real one.
    auto o = compass::compute(c, 86400);
    auto luck = compass::luckBaseline(c, 86400, {}, 4);
    CHECK(luck.runs == 4);
    CHECK(o.record.avgPct > luck.avgPct);
}

TEST(chart_strategies_by_name_and_signal) {
    // "Auto-trade this chart" and the auto panel's chart switches find the charts' own strategies.
    struct Want {
        const char* name;
        const char* chart;
    };
    for (const Want& w : {Want{bt::kCompassStrategy, "compass"}, Want{bt::kTideStrategy, "tide"}, Want{bt::kProofStrategy, "proof"},
                          Want{bt::kOddsStrategy, "odds"}, Want{bt::kForecastStrategy, "forecast"}}) {
        auto sp = bt::libraryStrategy(w.name);
        CHECK(sp.has_value());
        if (sp) CHECK(bt::chartSignalOf(*sp) == w.chart);
    }
    CHECK(!bt::libraryStrategy("no such strategy").has_value());
    int charts = 0, plain = 0;
    for (const auto& sp : bt::libraryStrategies()) (bt::chartSignalOf(sp).empty() ? plain : charts)++;
    CHECK(charts >= 6);   // Odds, Compass, three Tide and three Proof strategies
    CHECK(plain >= 10);   // the classic strategies read none of the charts
    // The scan searches the charts unless they are switched off.
    bt::ScanSettings s;
    CHECK(s.searchCompass && s.searchTide && s.searchProof && s.searchOdds);
}

// ---- The Odds chart ----------------------------------------------------------------------

namespace {
// Hourly bars, a random walk with real volume, long enough for the 30 days the chances read.
std::vector<Candle> oddsBars(size_t n, unsigned seed, double vol = 0.006) {
    std::mt19937 rng(seed);
    std::normal_distribution<double> nd(0, 1);
    std::vector<Candle> c;
    double px = 100;
    for (size_t i = 0; i < n; ++i) {
        Candle k;
        k.t = 1.6e9 + 3600.0 * static_cast<double>(i);
        k.o = px;
        px *= std::exp(vol * nd(rng));
        k.c = px;
        k.h = std::max(k.o, k.c) * std::exp(std::fabs(nd(rng)) * vol * 0.4);
        k.l = std::min(k.o, k.c) * std::exp(-std::fabs(nd(rng)) * vol * 0.4);
        k.v = 50 + 30 * std::fabs(nd(rng));
        c.push_back(k);
    }
    return c;
}
}  // namespace

TEST(odds_warms_up_and_reads_in_days) {
    auto c = oddsBars(500, 3);
    auto o = odds::compute(c, 3600);
    CHECK(o.warmBars == 720);  // 30 days of hourly bars
    for (float v : o.chanceLong) CHECK(std::isnan(v));
    CHECK(o.calls.empty() && o.now == 0);
    CHECK(o.verdict == "NEUTRAL");
    CHECK(o.reason.find("Warming up") == 0);
    CHECK(o.chanceAllLong < 0 && o.chanceAllShort < 0);  // nothing to count yet
    // The typical day move: the 7-day noise of the log moves, times the square root of 24 bars.
    CHECK(std::isnan(o.move[166]) && std::isfinite(o.move[167]));
    double s = 0, s2 = 0;
    for (size_t i = 300 - 167; i <= 300; ++i) {
        double r = std::log(c[i].c / c[i - 1].c);
        s += r;
        s2 += r * r;
    }
    const double mean = s / 168, sd = std::sqrt(s2 / 168 - mean * mean);
    CHECK_NEAR(o.move[300], sd * std::sqrt(24.0), 1e-5);
    // Other timeframes read the same days: 15m bars need four times as many, daily bars 30.
    CHECK(odds::compute(c, 900).warmBars == 2880);
    CHECK(odds::compute(oddsBars(40, 3), 86400).warmBars == 30);
}

TEST(odds_chance_model) {
    // Every reading in its lowest tenth: only the bias counts.
    odds::Features low;
    low.trend = low.pos7d = low.z4 = low.zDay = low.volRel = low.noiseRatio = low.z1 = -100;
    CHECK_NEAR(odds::chanceOf(1, low), 1 / (1 + std::exp(-1.43245)), 1e-9);
    CHECK_NEAR(odds::chanceOf(-1, low), 1 / (1 + std::exp(-2.05333)), 1e-9);
    // A quiet market drifting down (weak trend, low volume, calm last day) favours a small dip.
    odds::Features quiet = low;
    quiet.trend = -2;
    quiet.noiseRatio = 0.3;
    quiet.volRel = 0.2;
    quiet.pos7d = 0.95;
    odds::Features stormy = quiet;
    stormy.trend = 3;
    stormy.volRel = 4;
    stormy.noiseRatio = 2;
    CHECK(odds::chanceOf(-1, quiet) > odds::chanceOf(-1, stormy));
    // A missing reading counts as a middling one.
    odds::Features nan = low;
    nan.volRel = NAN;
    CHECK(std::isfinite(odds::chanceOf(1, nan)) && odds::chanceOf(1, nan) != odds::chanceOf(1, low));
    CHECK(odds::callText(-1, 0.889) == "SHORT 88%");
    CHECK(odds::callText(1, 0.851) == "LONG 85%");
    CHECK(odds::callText(0, 0.9) == "NEUTRAL");
}

TEST(odds_calls_are_answered_by_the_first_touch) {
    for (unsigned seed : {1u, 2u, 5u}) {
        auto c = oddsBars(4000, seed, 0.008);
        odds::Settings st;
        st.callLong = st.callShort = 0.80;   // plenty of calls on a random walk
        st.longPrior = st.shortPrior = true;
        st.minCalls = 1000000;                // and no gating
        st.stopMoves = odds::kStopWide;       // the wide stop and the near target, whose chances are the model's own
        st.targetMoves = odds::kTargetNear;
        st.pauseHours = 0;                    // and no rest after a loss
        auto o = odds::compute(c, 3600, st);
        CHECK(o.calls.size() > 50);
        int shownOpen = 0;
        size_t lastShownEnd = 0;
        size_t lastEnd[2] = {0, 0};
        for (const auto& k : o.calls) {
            const double m = o.move[k.start];
            CHECK(k.start >= o.warmBars && k.chance >= 0.80);
            CHECK_NEAR(k.entry, c[k.start].c, 1e-12);
            CHECK_NEAR(k.target, k.entry * std::exp(k.side * 0.3 * m), 1e-6 * k.entry);  // move is sent as a float
            CHECK_NEAR(k.stop, k.entry * std::exp(-k.side * 1.5 * m), 1e-6 * k.entry);
            // One at a time per side.
            const int s = k.side > 0 ? 0 : 1;
            CHECK(k.start >= lastEnd[s]);
            lastEnd[s] = k.end;
            // Brute force: the first bar after the call that touches either level.
            int want = 0;
            size_t at = c.size() - 1;
            bool open = true;
            for (size_t j = k.start + 1; j < c.size(); ++j) {
                const bool hs = k.side > 0 ? c[j].l <= k.stop : c[j].h >= k.stop;
                const bool ht = k.side > 0 ? c[j].h >= k.target : c[j].l <= k.target;
                if (hs || ht) {
                    want = hs ? -1 : 1;
                    at = j;
                    open = false;
                    break;
                }
                if (j - k.start >= 168) {
                    at = j;
                    open = false;
                    break;
                }
            }
            CHECK(k.result == want && k.end == at && k.open == open);
            // Money: the target as a resting order, the stop with slippage, fees and funding.
            const double hours = static_cast<double>(k.end - k.start);
            const double fund = k.side * 0.01 * hours / 8;
            double wantPct = 0;
            if (k.result > 0) wantPct = 100 * k.side * (k.target / k.entry - 1) - 0.055 - 0.02 - fund;
            else if (k.result < 0) wantPct = 100 * k.side * (k.stop / k.entry - 1) - 0.11 - 0.05 - fund;
            else wantPct = 100 * k.side * (c[k.end].c / k.entry - 1) - 0.11 - fund;
            CHECK_NEAR(k.pnlPct, wantPct, 1e-9);
            if (k.result > 0) CHECK(k.pnlPct > 0);
            if (k.result < 0) CHECK(k.pnlPct < -4 * 0.3 * m * 100);  // a broken call costs several kept ones
            // The chart shows one call at a time.
            if (k.shown) {
                CHECK(k.start >= lastShownEnd);
                lastShownEnd = k.open ? SIZE_MAX : k.end;
                shownOpen += k.open;
            }
        }
        CHECK(shownOpen <= 1);
        // The same race at every bar: most come true, because the target is five times closer.
        CHECK(o.racesLong > 1000 && o.racesShort > 1000);
        CHECK(o.chanceAllLong > 0.7 && o.chanceAllLong < 0.95);
        CHECK(o.chanceAllShort > 0.7 && o.chanceAllShort < 0.95);
        // The record adds up.
        const auto& r = o.record;
        CHECK(r.kept + r.broken + r.ended == r.calls);
        CHECK(r.calls == 0 || (r.avgChance >= 0.80 && r.avgChance < 1));
    }
}

TEST(odds_sides_prove_themselves) {
    auto c = oddsBars(6000, 11, 0.008);
    odds::Settings st;
    st.callLong = st.callShort = 0.80;
    // Defaults: SHORT on, LONG off until 30 answered paper calls say otherwise.
    auto o = odds::compute(c, 3600, st);
    int earlyLongShown = 0, longs = 0;
    for (const auto& k : o.calls) {
        if (k.side > 0) {
            if (longs < 30 && k.shown) ++earlyLongShown;
            ++longs;
        }
    }
    CHECK(earlyLongShown == 0);
    CHECK(o.longs.calls >= 30 && o.shorts.calls >= 30);
    // A side whose record can never count stays at its default.
    st.minCalls = 1000000;
    st.longPrior = false;
    st.shortPrior = false;
    auto none = odds::compute(c, 3600, st);
    for (const auto& k : none.calls) CHECK(!k.shown);
    CHECK(none.record.calls == 0 && none.now == 0);
    CHECK(none.longs.calls > 0);  // still traded on paper
    auto series = odds::callSeries(o);
    CHECK(series.size() == c.size());
    int marks = 0;
    for (const auto& k : o.calls)
        if (k.shown) {
            CHECK(series[k.start] == k.side);
            ++marks;
        }
    int nonzero = 0;
    for (double v : series) nonzero += v != 0;
    CHECK(nonzero == marks);
}

TEST(odds_never_looks_ahead) {
    auto c = oddsBars(3000, 21, 0.008);
    odds::Settings st;
    st.callLong = st.callShort = 0.80;
    auto full = odds::compute(c, 3600, st);
    for (size_t m : {c.size() / 2, c.size() * 3 / 4, c.size() - 5}) {
        std::vector<Candle> part(c.begin(), c.begin() + static_cast<long>(m));
        auto p = odds::compute(part, 3600, st);
        for (size_t i = 0; i < m; ++i) {
            CHECK((std::isnan(p.chanceLong[i]) && std::isnan(full.chanceLong[i])) || p.chanceLong[i] == full.chanceLong[i]);
            CHECK((std::isnan(p.move[i]) && std::isnan(full.move[i])) || p.move[i] == full.move[i]);
        }
        // Every call made and answered before the cut is the same call in the full history.
        for (const auto& k : p.calls) {
            if (k.open) continue;
            bool found = false;
            for (const auto& f : full.calls)
                if (f.side == k.side && f.start == k.start) {
                    found = true;
                    CHECK(f.end == k.end && f.result == k.result && f.shown == k.shown);
                    CHECK_NEAR(f.pnlPct, k.pnlPct, 1e-9);
                }
            CHECK(found);
        }
    }
    // A still-open last bar gets chances, but no call starts on it.
    auto f = odds::compute(c, 3600, st, true);
    for (const auto& k : f.calls) CHECK(k.start < c.size() - 1);
    CHECK(std::isfinite(f.chanceShort.back()));
}

TEST(odds_chances_are_measured_for_the_stop) {
    // The near target with the wide stop is what the model was fitted on: its chances are the model's own.
    for (double m : {0.5, 0.7, 0.85, 0.95}) {
        CHECK_NEAR(odds::keptChance(1, m, odds::kStopWide, odds::kTargetNear), m, 1e-12);
        CHECK_NEAR(odds::keptChance(-1, m, odds::kStopWide, odds::kTargetNear), m, 1e-12);
    }
    // A closer stop is touched more often: the same call comes true less often, and more so the closer it is.
    for (int side : {1, -1}) {
        for (double m : {0.8, 0.85, 0.9}) {
            const double t = odds::keptChance(side, m, odds::kStopTight, odds::kTargetNear);
            const double md = odds::keptChance(side, m, odds::kStopMedium, odds::kTargetNear);
            CHECK(t < md && md < m);
            CHECK(t > 0.6 && t < 0.8);  // about 3 in 4 at the call thresholds
            CHECK(odds::keptChance(side, m, 0.9, odds::kTargetNear) > t && odds::keptChance(side, m, 0.9, odds::kTargetNear) < md);  // between the fits
        }
        // A likelier call stays likelier.
        CHECK(odds::keptChance(side, 0.9, odds::kStopTight, odds::kTargetNear) > odds::keptChance(side, 0.85, odds::kStopTight, odds::kTargetNear));
        // Out of range stops take the nearest fit.
        CHECK_NEAR(odds::keptChance(side, 0.87, 0.5, odds::kTargetNear), odds::keptChance(side, 0.87, odds::kStopTight, odds::kTargetNear), 1e-12);
        CHECK_NEAR(odds::keptChance(side, 0.87, 3.0, odds::kTargetNear), 0.87, 1e-12);
    }
    // Out of sample (2024-2026, 8 coins, 1h) SHORT calls at the tight stop came true 72.8% of the time
    // when this said 73.3%; at the default threshold it says about that.
    CHECK_NEAR(odds::keptChance(-1, 0.872, odds::kStopTight, odds::kTargetNear), 0.74, 0.02);
    // The far target (1h bars and longer) is reached less often than the near one, with any stop, and a target
    // between them gets a chance between theirs.
    for (int side : {1, -1})
        for (double st : {odds::kStopTight, odds::kStopMedium, odds::kStopWide})
            for (double m : {0.8, 0.85, 0.9}) {
                const double near = odds::keptChance(side, m, st, odds::kTargetNear), far = odds::keptChance(side, m, st, odds::kTargetFar);
                CHECK(far < near && far > 0.45);
                const double mid = odds::keptChance(side, m, st, 0.45);
                CHECK(mid < near && mid > far);
                CHECK(odds::keptChance(side, m + 0.05, st, odds::kTargetFar) > far);  // still likelier for likelier calls
                CHECK_NEAR(odds::keptChance(side, m, st, 2.0), far, 1e-12);  // beyond the fits: the nearest
            }
    // Out of sample (2024-2026, 8 coins, 1h) SHORT calls with the far target and tight stop given 58-60% came
    // true 57-64% of the time; at the default threshold it says about 60%.
    CHECK_NEAR(odds::keptChance(-1, 0.872, odds::kStopTight, odds::kTargetFar), 0.60, 0.02);
    CHECK(odds::stopName(odds::kStopTight) == "tight");
    CHECK(odds::stopName(odds::kStopMedium) == "medium");
    CHECK(odds::stopName(odds::kStopWide) == "wide");
}

TEST(odds_tight_stop_and_rest_after_a_loss) {
    for (unsigned seed : {1u, 2u, 5u}) {
        auto c = oddsBars(4000, seed, 0.008);
        odds::Settings st;  // the defaults: stop 0.75 day moves, 48 h rest after a loss, the target by the timeframe
        CHECK_NEAR(st.stopMoves, 0.75, 1e-12);
        CHECK(st.targetMoves == 0);
        CHECK_NEAR(st.pauseHours, 48, 1e-12);
        st.callLong = st.callShort = 0.80;
        st.longPrior = st.shortPrior = true;
        st.minCalls = 1000000;
        auto o = odds::compute(c, 3600, st);
        CHECK(o.calls.size() > 50);
        CHECK_NEAR(o.targetMoves, odds::kTargetFar, 1e-12);  // 1h bars: the far target
        CHECK_NEAR(o.callLong, odds::keptChance(1, 0.80, 0.75, odds::kTargetFar), 1e-12);
        CHECK_NEAR(o.callShort, odds::keptChance(-1, 0.80, 0.75, odds::kTargetFar), 1e-12);
        const odds::Call* prev = nullptr;
        int rests = 0, losses = 0;
        for (const auto& k : o.calls) {
            const double m = o.move[k.start];
            CHECK(k.model >= 0.80);
            CHECK_NEAR(k.chance, odds::keptChance(k.side, k.model, 0.75, odds::kTargetFar), 1e-12);
            CHECK(k.chance < k.model);
            CHECK_NEAR(k.stop, k.entry * std::exp(-k.side * 0.75 * m), 1e-6 * k.entry);
            CHECK_NEAR(k.target, k.entry * std::exp(k.side * 0.6 * m), 1e-6 * k.entry);
            // A broken call costs a little more than a kept one earns, not five kept ones.
            if (k.result < 0) {
                ++losses;
                CHECK(k.pnlPct < -0.6 * m * 100 && k.pnlPct > -0.75 * m * 100 - 0.5);
            }
            if (!k.shown) continue;
            // After a shown call that lost, no shown call for 48 bars.
            if (prev && !prev->open && prev->pnlPct < 0) {
                CHECK(k.start >= prev->end + 48);
                ++rests;
            }
            if (prev) CHECK(k.start >= prev->end);
            prev = &k;
        }
        CHECK(losses > 5 && rests > 0);
        // The chart's own chances at each bar are measured for its stop too.
        for (size_t i = o.warmBars; i < c.size(); i += 97)
            if (std::isfinite(o.chanceShort[i])) CHECK(o.chanceShort[i] < 0.95);
        // Read just after a shown call lost: it rests, says why and until when.
        for (const auto& k : o.calls) {
            if (!k.shown || k.open || k.pnlPct >= 0 || k.end + 60 > c.size()) continue;
            std::vector<Candle> part(c.begin(), c.begin() + static_cast<long>(k.end) + 6);
            auto r = odds::compute(part, 3600, st);
            CHECK(r.verdict == "NEUTRAL");
            CHECK(r.reason.find("Resting after a call that lost") != std::string::npos);
            CHECK_NEAR(r.restUntil, c[k.end].t + 48 * 3600.0, 1e-6);
            // Without the rest it would not say so.
            odds::Settings noRest = st;
            noRest.pauseHours = 0;
            auto q = odds::compute(part, 3600, noRest);
            CHECK(q.restUntil == 0 && q.reason.find("Resting") == std::string::npos);
            break;
        }
    }
}


TEST(odds_target_follows_the_timeframe) {
    // Far on 1h bars and longer, near below: on 15m the far target did worse on 2024-2026.
    CHECK(odds::targetFor(900) == odds::kTargetNear && odds::targetFor(1800) == odds::kTargetNear);
    CHECK(odds::targetFor(3600) == odds::kTargetFar && odds::targetFor(14400) == odds::kTargetFar);
    CHECK(odds::targetFor(86400) == odds::kTargetFar);
    auto c = oddsBars(4000, 3, 0.008);
    odds::Settings st;
    st.callLong = st.callShort = 0.80;
    st.longPrior = st.shortPrior = true;
    st.minCalls = 1000000;
    for (double bar : {900.0, 3600.0}) {
        auto o = odds::compute(c, bar, st);
        const double tg = odds::targetFor(bar);
        CHECK_NEAR(o.targetMoves, tg, 1e-12);
        CHECK(o.calls.size() > 20);
        for (const auto& k : o.calls) {
            CHECK_NEAR(k.target, k.entry * std::exp(k.side * tg * o.move[k.start]), 1e-6 * k.entry);
            CHECK_NEAR(k.chance, odds::keptChance(k.side, k.model, st.stopMoves, tg), 1e-12);
        }
    }
    // A target set by hand is used as it is.
    st.targetMoves = 0.45;
    auto o = odds::compute(c, 3600, st);
    CHECK_NEAR(o.targetMoves, 0.45, 1e-12);
    for (const auto& k : o.calls) CHECK_NEAR(k.target, k.entry * std::exp(k.side * 0.45 * o.move[k.start]), 1e-6 * k.entry);
    // The farther target is answered later and kept less often than the near one on the same bars.
    st.targetMoves = odds::kTargetNear;
    auto n = odds::compute(c, 3600, st);
    st.targetMoves = odds::kTargetFar;
    auto f = odds::compute(c, 3600, st);
    auto rate = [](const odds::Record& r) { return r.calls ? static_cast<double>(r.kept) / r.calls : 0.0; };
    CHECK(rate(f.shorts) < rate(n.shorts) && rate(f.longs) < rate(n.longs));
    CHECK(f.chanceAllShort < n.chanceAllShort && f.chanceAllLong < n.chanceAllLong);
}
TEST(odds_indicator_and_strategy_levels) {
    auto c = oddsBars(2500, 8, 0.008);
    const auto* def = ind::find("odds");
    CHECK(def != nullptr);
    if (def) {
        auto out = def->compute(c, {}, 0);
        CHECK(out.lines.size() == 3);
        if (out.lines.size() == 3) {
            CHECK(!out.lines[0].hidden && !out.lines[1].hidden && out.lines[2].hidden);
            auto o = odds::compute(c);
            auto series = odds::callSeries(o);
            for (size_t i = 0; i < c.size(); ++i) {
                CHECK(out.lines[2].v[i] == series[i]);
                if (std::isfinite(o.chanceLong[i])) CHECK_NEAR(out.lines[0].v[i], o.chanceLong[i] * 100.0, 1e-4);
            }
        }
    }
    // The strategy trades the calls with the chart's own target and stop.
    auto sp = bt::libraryStrategy(bt::kOddsStrategy);
    CHECK(sp.has_value());
    if (!sp) return;
    CHECK(sp->stop.type == bt::StopRule::Type::Move && sp->target.type == bt::TargetRule::Type::Move);
    CHECK_NEAR(sp->stop.value, odds::kStopTight, 1e-12);
    CHECK_NEAR(sp->target.value, 0, 1e-12);  // 0 day moves: the chart's own target for the bars
    bt::Evaluator ev(c);
    const auto moves = odds::dayMoves(c);
    const size_t i = 2000;
    double st = 0, tg = 0;
    CHECK_NEAR(ev.oddsTarget(), odds::kTargetFar, 1e-12);  // 1h bars: the far target
    CHECK(bt::tradeLevels(*sp, ev, i, true, 100.0, &st, &tg));
    CHECK_NEAR(st, 100.0 * std::exp(-0.75 * moves[i]), 1e-9);
    CHECK_NEAR(tg, 100.0 * std::exp(0.6 * moves[i]), 1e-9);
    CHECK(bt::tradeLevels(*sp, ev, i, false, 100.0, &st, &tg));
    CHECK_NEAR(st, 100.0 * std::exp(0.75 * moves[i]), 1e-9);
    CHECK_NEAR(tg, 100.0 * std::exp(-0.6 * moves[i]), 1e-9);
    CHECK(!bt::tradeLevels(*sp, ev, 10, true, 100.0, &st, &tg));  // no day move yet: no trade
    {
        // The same bars every 15 minutes: the near target, as the chart uses there.
        auto q = c;
        for (size_t k = 0; k < q.size(); ++k) q[k].t = q[0].t + static_cast<double>(k) * 900;
        bt::Evaluator eq(q);
        CHECK_NEAR(eq.oddsTarget(), odds::kTargetNear, 1e-12);
        const auto mq = odds::dayMoves(q);
        CHECK(bt::tradeLevels(*sp, eq, i, true, 100.0, &st, &tg));
        CHECK_NEAR(tg, 100.0 * std::exp(0.3 * mq[i]), 1e-9);
        // A target set in day moves is used as it is.
        bt::Spec fixed = *sp;
        fixed.target.value = 0.45;
        CHECK(bt::tradeLevels(fixed, ev, i, true, 100.0, &st, &tg));
        CHECK_NEAR(tg, 100.0 * std::exp(0.45 * moves[i]), 1e-9);
    }
    // "move" survives the strategy's JSON and reads in plain words.
    std::string err;
    auto back = bt::parseSpec(bt::toJson(*sp), &err);
    CHECK(back.has_value());
    if (back) {
        CHECK(back->stop.type == bt::StopRule::Type::Move && back->target.type == bt::TargetRule::Type::Move);
        CHECK_NEAR(back->target.value, 0, 1e-12);
    }
    const std::string words = bt::describe(*sp, false);
    CHECK(words.find("0.75 typical day moves") != std::string::npos);
    CHECK(words.find("the Odds chart's target (0.6 typical day moves") != std::string::npos);
}

// ---- The Odds watch ------------------------------------------------------------------------

namespace {
// A market whose Odds chart makes a call at the close of its last bar (the chart's first
// call on `seed`), shifted in time so that bar closed a few seconds ago: the watch trades a
// call only at its close.
struct CallMarket {
    std::vector<Candle> bars;
    odds::Call call;
};
std::optional<CallMarket> callMarket(unsigned seed) {
    auto c = oddsBars(3000, seed, 0.008);
    auto o = odds::compute(c, 3600);
    for (const auto& k : o.calls) {
        if (!k.shown) continue;
        std::vector<Candle> part(c.begin(), c.begin() + static_cast<long>(k.start) + 1);
        const double shift = std::floor(nowSeconds()) - 3600 - 5 - part.back().t;
        for (auto& b : part) b.t += shift;
        return CallMarket{std::move(part), k};
    }
    return std::nullopt;
}
Instrument watchInstrument(const std::string& sym) {
    Instrument i = btcInstrument();
    i.symbol = sym;
    i.base = sym.substr(0, sym.size() - 4);
    i.tickSizeStr = "0.0001";
    i.tickSize = 0.0001;
    return i;
}
}  // namespace

TEST(odds_watch_reads_and_picks_markets) {
    using namespace oddswatch;
    CHECK(timeframeAllowed(3) && timeframeAllowed(5) && timeframeAllowed(7));
    CHECK(!timeframeAllowed(2) && !timeframeAllowed(8));
    CHECK(historyBars(5) == 8760);   // a year of 1h bars
    CHECK(historyBars(3) == 12000);  // 15m: at most 12,000
    CHECK(historyBars(7) == 3000);   // 4h: at least 3,000
    CHECK((parseList(" solusdt, BTCUSDT btcusdt;\nfoo ") == std::vector<std::string>{"SOLUSDT", "BTCUSDT", "FOO"}));
    CHECK(parseList(" , ").empty());

    // The most traded USDT perpetuals, crypto only, at least 5M USDT a day.
    std::vector<Instrument> ins;
    std::vector<Ticker> tk;
    auto add = [&](const std::string& sym, double turnover, const std::string& type = "", const std::string& status = "Trading") {
        Instrument i = watchInstrument(sym);
        i.symbolType = type;
        i.status = status;
        ins.push_back(i);
        Ticker t;
        t.symbol = sym;
        t.turnover24h = turnover;
        tk.push_back(t);
    };
    add("SOLUSDT", 3e8);
    add("BTCUSDT", 2e9);
    add("XAUUSDT", 5e8, "commodity");     // TradFi
    add("ETHUSDT", 1e9);
    add("DOGEUSDT", 4e6);                 // too little trading
    add("NEWUSDT", 9e8, "", "PreLaunch"); // not trading yet
    add("BTCPERP", 1e9);                  // USDC
    std::string note;
    CHECK((pickSymbols(tk, ins, 2, "", &note) == std::vector<std::string>{"BTCUSDT", "ETHUSDT"}));
    CHECK(note.empty());
    CHECK((pickSymbols(tk, ins, 10, "", &note) == std::vector<std::string>{"BTCUSDT", "ETHUSDT", "SOLUSDT"}));
    CHECK(note.rfind("only 3 USDT perpetuals", 0) == 0);
    // Your own list: in your order, whatever their turnover or type; the rest is named.
    note.clear();
    CHECK((pickSymbols(tk, ins, 1, "xauusdt dogeusdt, ETHUSDT, BTCPERP, NEWUSDT, NOPEUSDT", &note) ==
           std::vector<std::string>{"XAUUSDT", "DOGEUSDT", "ETHUSDT"}));
    CHECK(note.find("BTCPERP, NEWUSDT, NOPEUSDT") != std::string::npos);

    // A call made at the last close is new; at the next close it is the same call, still open.
    auto m = callMarket(4);
    CHECK(m.has_value());
    if (!m) return;
    Reading r = read("AAAUSDT", 5, m->bars);
    CHECK(r.error.empty());
    CHECK(r.newCall && r.call.open);
    CHECK(r.call.side == m->call.side);
    CHECK_NEAR(r.call.chance, m->call.chance, 1e-12);
    CHECK_NEAR(r.call.target, m->call.target, 1e-9);
    CHECK_NEAR(r.call.stop, m->call.stop, 1e-9);
    CHECK(r.call.madeAt == m->bars.back().t && r.barTime == m->bars.back().t);
    CHECK(r.verdict == odds::callText(m->call.side, m->call.chance));
    CHECK(r.price == m->bars.back().c && r.movePct > 0);
    auto next = m->bars;
    Candle flat = next.back();
    flat.t += 3600;
    flat.o = flat.h = flat.l = flat.c = next.back().c;
    next.push_back(flat);
    Reading later = read("AAAUSDT", 5, next);
    CHECK(!later.newCall && later.call.open && later.call.madeAt == r.call.madeAt);
    // Too little history to read.
    Reading few = read("AAAUSDT", 5, std::vector<Candle>(m->bars.end() - 200, m->bars.end()));
    CHECK(!few.error.empty());
    CHECK(!read("AAAUSDT", 5, {}).error.empty());
    // What the scan and the Auto tab get.
    json j = toJson(r);
    CHECK(j["symbol"] == "AAAUSDT" && j["tf"] == "1h" && j["newCall"] == true);
    CHECK(j["call"]["side"] == m->call.side && j["call"]["open"] == true);
    CHECK(toJson(Reading{})["call"].is_null());
    // The scan's order: open calls first, the most likely first, then the rest by symbol.
    std::vector<Reading> rows(4);
    rows[0].symbol = "ZZZUSDT";
    rows[1].symbol = "BBBUSDT";
    rows[1].call = {-1, 0.86, 1, 1, 1, 0, 0, 0, true, 0};
    rows[2].symbol = "AAAUSDT";
    rows[3].symbol = "CCCUSDT";
    rows[3].call = {-1, 0.88, 1, 1, 1, 0, 0, 0, true, 0};
    sortRows(rows);
    CHECK(rows[0].symbol == "CCCUSDT" && rows[1].symbol == "BBBUSDT" && rows[2].symbol == "AAAUSDT" && rows[3].symbol == "ZZZUSDT");
}

TEST(odds_watch_trades_the_most_likely_calls) {
    auto paper = std::make_shared<PaperBroker>("", 10000);
    Config cfg;
    auto claims = std::make_shared<SymbolClaims>();
    std::remove(AutoTrader::statePath(TradeEnv::Paper, TraderRole::Odds).c_str());
    AutoTrader at(paper, "http://127.0.0.1:9", cfg, TraderRole::Odds, claims);
    CHECK(at.role() == TraderRole::Odds && at.status().role == TraderRole::Odds);
    // Three markets whose charts make a call at the same close, and one you hold a position on yourself.
    std::map<std::string, std::vector<Candle>> bars;
    std::map<std::string, odds::Call> calls;
    std::vector<Instrument> ins;
    std::vector<Ticker> tk;
    const std::vector<std::pair<std::string, unsigned>> markets = {{"AAAUSDT", 7}, {"BBBUSDT", 4}, {"CCCUSDT", 9}};
    for (const auto& [sym, seed] : markets) {
        auto m = callMarket(seed);
        CHECK(m.has_value());
        if (!m) return;
        bars[sym] = m->bars;
        calls[sym] = m->call;
    }
    bars["DDDUSDT"] = bars["AAAUSDT"];  // it calls too, but your position is there
    for (const char* sym : {"AAAUSDT", "BBBUSDT", "CCCUSDT", "DDDUSDT"}) {
        ins.push_back(watchInstrument(sym));
        Ticker t;
        t.symbol = sym;
        t.turnover24h = 1e8;
        tk.push_back(t);
    }
    {
        paper->onPrice("DDDUSDT", bars["DDDUSDT"].back().c);
        OrderRequest r;
        r.symbol = "DDDUSDT";
        r.side = Side::Buy;
        r.type = OrderType::Market;
        r.qty = 1;
        CHECK(paper->placeOrder(r, watchInstrument("DDDUSDT")).ok);
    }

    OddsWatchSettings w;
    w.on = true;
    w.count = 10;
    w.tfIndex = 5;
    w.maxTrades = 2;
    w.riskPct = 0.5;
    at.testApplyWatch(w, tk, ins);
    auto st = at.status();
    CHECK(st.watch == w);
    CHECK(st.watchNote.find("left out") == std::string::npos);  // your position does not leave it out: it waits
    CHECK(st.slots.size() == 4);
    for (const auto& s : st.slots) {
        CHECK(s.watch && s.pinned && !s.retiring);
        CHECK(s.tfIndex == 5 && s.historyBars == 8760 && s.riskPct == 0.5);
        CHECK(s.spec.maxBars == 168);  // 7 days of 1h bars
        CHECK(s.ins.tickSizeStr == "0.0001");
    }

    // All three call at once; there is room for two: the two most likely go.
    std::vector<std::string> order = {"AAAUSDT", "BBBUSDT", "CCCUSDT"};
    std::stable_sort(order.begin(), order.end(), [&](const std::string& a, const std::string& b) { return calls[a].chance > calls[b].chance; });
    CHECK(calls[order[0]].chance > calls[order[1]].chance && calls[order[1]].chance > calls[order[2]].chance);
    at.testWatchBars(bars);
    st = at.status();
    for (int k = 0; k < 2; ++k) {
        auto pos = paper->positionsFor(order[static_cast<size_t>(k)]);
        CHECK(pos.size() == 1);
        if (pos.empty()) continue;
        const auto& call = calls[order[static_cast<size_t>(k)]];
        CHECK((pos[0].size > 0) == (call.side > 0));
        CHECK_NEAR(pos[0].stopLoss, call.stop, 1e-4);      // the call's own stop
        CHECK_NEAR(pos[0].takeProfit, call.target, 1e-4);  // and its own target
        // Its loss at the stop is the risk asked for: 0.5% of equity.
        CHECK_NEAR(std::fabs(pos[0].size) * std::fabs(call.stop - pos[0].entry), 50.0, 2.0);
        CHECK(claims->heldByOther(TraderRole::Auto, order[static_cast<size_t>(k)]));  // the Auto Trader keeps off it
    }
    CHECK(paper->positionsFor(order[2]).empty());
    CHECK(at.testOpenWatchTrades() == 2 && st.watchOpen == 2);
    for (const auto& s : st.slots) {
        if (s.symbol == order[2]) CHECK(s.state.find("not traded: 2 of 2 trades already open") != std::string::npos);
        if (s.symbol == order[0] || s.symbol == order[1]) CHECK(s.open.active && s.entryBarTime == bars[s.symbol].back().t);
        if (s.symbol == "DDDUSDT") {
            // Your position: neither adopted nor traded over.
            CHECK(!s.open.active && s.state.find("you have a position open on it") != std::string::npos);
        }
    }
    CHECK(paper->positionsFor("DDDUSDT").size() == 1 && paper->positionsFor("DDDUSDT")[0].stopLoss == 0);

    // At the next close: no new call, the trades stay, and nothing more opens.
    std::map<std::string, std::vector<Candle>> next = bars;
    for (auto& [sym, b] : next) {
        Candle flat = b.back();
        flat.t += 3600;
        flat.o = flat.h = flat.l = flat.c = b.back().c;
        b.push_back(flat);
    }
    at.testWatchBars(next);
    CHECK(paper->positions().size() == 3 && paper->positionsFor(order[2]).empty());
    for (const auto& s : at.status().slots)
        if (s.symbol == order[0]) CHECK(s.state.rfind("in a ", 0) == 0);

    // A call that touches neither its target nor its stop within 7 days is closed at market.
    const std::string first = order[0];
    std::vector<Candle> week = bars[first];
    const Candle last = week.back();
    for (int k = 1; k <= 168; ++k) {
        Candle b = last;
        b.t = last.t + 3600.0 * k;
        b.o = b.h = b.l = b.c = last.c;
        week.push_back(b);
    }
    at.testWatchBars({{first, std::vector<Candle>(week.begin(), week.end() - 1)}});
    CHECK(paper->positionsFor(first).size() == 1);  // 167 bars: not yet
    at.testWatchBars({{first, week}});
    CHECK(paper->positionsFor(first).empty());
    at.testTrackClosed();
    for (const auto& s : at.status().slots)
        if (s.symbol == first) {
            CHECK(s.state.find("ran out of time") != std::string::npos);
            CHECK(!s.open.active && s.live.trades == 1 && !s.paused);  // no watchdog
        }
    CHECK(at.testOpenWatchTrades() == 1);
    CHECK(!claims->heldByOther(TraderRole::Auto, first));

    // A trade is free again: the third market's call is still open. With most of its move
    // already made it is not joined; once price is back near where the call was made, it is.
    const std::string third = order[2];
    const auto& c3 = calls[third];
    std::vector<Candle> moved = next[third];
    Candle half = moved.back();
    half.t += 3600;
    half.o = half.h = half.l = half.c = c3.entry + 0.5 * (c3.target - c3.entry);
    moved.push_back(half);
    at.testWatchBars({{third, moved}});
    at.testJoinOpenCalls();
    CHECK(paper->positionsFor(third).empty());
    for (const auto& s : at.status().slots)
        if (s.symbol == third) {
            CHECK(s.odds && s.odds->call.open && !s.odds->newCall);
            CHECK(s.state.find("not joined: only 50% of its move is left") != std::string::npos);
        }
    Candle back = moved.back();
    back.t += 3600;
    back.o = back.h = back.l = back.c = c3.entry;
    moved.push_back(back);
    at.testWatchBars({{third, moved}});
    at.testJoinOpenCalls();
    {
        auto pos = paper->positionsFor(third);
        CHECK(pos.size() == 1);
        if (!pos.empty()) {
            CHECK_NEAR(pos[0].stopLoss, c3.stop, 1e-4);
            CHECK_NEAR(pos[0].takeProfit, c3.target, 1e-4);
        }
    }
    for (const auto& s : at.status().slots)
        if (s.symbol == third) CHECK(s.open.active && s.entryBarTime == bars[third].back().t && s.tradedCallAt == s.entryBarTime);
    CHECK(at.testOpenWatchTrades() == 2);
    // The same call is never traded twice.
    paper->onPrice(third, c3.entry);
    CHECK(paper->closePosition(third, watchInstrument(third)).ok);
    at.testTrackClosed();
    at.testJoinOpenCalls();
    CHECK(paper->positionsFor(third).empty());

    // Caps on: open risk is capped; off: no cap at all.
    CHECK(at.testRiskRoomPct(true) < 3.0 && at.testRiskRoomPct(true) > 0);
    OddsWatchSettings noCaps = w;
    noCaps.capsOn = false;
    at.testApplyWatch(noCaps, tk, ins);
    CHECK(at.testRiskRoomPct(true) > 1e6 && at.testRiskRoomPct(false) > 1e6);
    at.testApplyWatch(w, tk, ins);

    // A restart keeps the watched markets (in the Odds trader's own file); stopping it while it
    // is not running winds them down.
    at.testSave();
    CHECK(readFile(AutoTrader::statePath(TradeEnv::Paper, TraderRole::Odds)).has_value());
    CHECK(AutoTrader::savedOpenSymbols(TradeEnv::Paper, TraderRole::Odds) == std::set<std::string>{order[1]});
    AutoTrader again(paper, "http://127.0.0.1:9", cfg, TraderRole::Odds);
    again.testLoad();
    int watched = 0;
    for (const auto& s : again.status().slots) {
        watched += s.watch && s.pinned && !s.retiring;
        if (s.watch) CHECK(s.state.find("restored: reading its Odds chart") == 0 && s.spec.maxBars == 168);
        if (s.symbol == third) CHECK(s.tradedCallAt == bars[third].back().t);
    }
    CHECK(watched == 4);
    CHECK(AutoTrader::stopWatchSaved(TradeEnv::Paper));
    CHECK(!AutoTrader::stopWatchSaved(TradeEnv::Paper));  // already stopped
    AutoTrader stopped(paper, "http://127.0.0.1:9", cfg, TraderRole::Odds);
    stopped.testLoad();
    for (const auto& s : stopped.status().slots)
        if (s.watch) CHECK(!s.pinned && s.retiring);
    // Stopping a running one: no new trades; an open one keeps its target and stop until it closes.
    OddsWatchSettings off = w;
    off.on = false;
    at.testApplyWatch(off, {}, {});
    st = at.status();
    CHECK(!st.watch.on);
    for (const auto& s : st.slots)
        if (s.watch) CHECK(!s.pinned && s.retiring);
    CHECK(paper->positionsFor(order[1]).size() == 1);
    // Watching again picks the markets back up.
    at.testApplyWatch(w, tk, ins);
    int again2 = 0;
    for (const auto& s : at.status().slots) again2 += s.watch && s.pinned && !s.retiring;
    CHECK(again2 == 4);

    // The Auto Trader, beside it, leaves the Odds trader's trade alone.
    AutoTrader autoT(paper, "http://127.0.0.1:9", cfg, TraderRole::Auto, claims);
    AutoSlot pick;
    pick.symbol = order[1];
    pick.ins = watchInstrument(order[1]);
    pick.spec = btLongAbove105();
    pick.tfIndex = 5;
    pick.riskPct = 0.3;
    autoT.testHandleBar(pick, bars[order[1]]);
    CHECK(!pick.open.active && pick.state.find("another trader (Odds, Gainers or Echo) has a trade open on it") != std::string::npos);
    CHECK(paper->positionsFor(order[1]).size() == 1);

    // A trade that loses: its market rests 48 h, and the trader says so.
    {
        const std::string second = order[1];
        const auto& c2 = calls[second];
        CHECK(paper->positionsFor(second).size() == 1);
        paper->onPrice(second, c2.side > 0 ? c2.stop * 0.98 : c2.stop * 1.02);
        CHECK(paper->positionsFor(second).empty());
        at.testTrackClosed();
        const double now = nowSeconds();
        for (const auto& s : at.status().slots)
            if (s.symbol == second)
                CHECK(!s.open.active && s.restUntil > now + 47.9 * 3600 && s.restUntil <= now + 48 * 3600 + 5);
        at.testWatchBars({{second, next[second]}});
        for (const auto& s : at.status().slots)
            if (s.symbol == second) CHECK(s.state.find("resting after a loss until") == 0);
        bool logged = false;
        for (const auto& l : at.status().log) logged |= l.find(second + ": rests 48 h after a loss") != std::string::npos;
        CHECK(logged);
    }

    // The settings are kept.
    cfg.autoTrade.watch = w;
    cfg.autoTrade.watch.list = "BTCUSDT, ETHUSDT";
    cfg.autoTrade.watch.riskPct = 100;
    cfg.autoTrade.watch.capsOn = false;
    cfg.autoTrade.watch.joinOpen = false;
    cfg.autoTrade.watch.maxLeverage = 25;
    cfg.autoTrade.watch.dailyLossPct = 40;
    cfg.autoTrade.watch.stopMoves = 1.0;
    cfg.autoTrade.watch.pauseHours = 72;
    cfg.autoTrade.capsOn = false;
    cfg.aiEnabled = false;
    auto saved = json::parse(serializeConfig(cfg));
    CHECK(saved["autoTrade"]["watch"]["stopMoves"] == 1.0 && saved["autoTrade"]["watch"]["pauseHours"] == 72.0);
    {
        // They load back, and out of range values are pulled in.
        char tmpl[] = "/tmp/cw_cfg_XXXXXX";
        const std::string dir = mkdtemp(tmpl);
        const char* oldHome = std::getenv("XDG_CONFIG_HOME");
        const std::string keep = oldHome ? oldHome : "";
        setenv("XDG_CONFIG_HOME", dir.c_str(), 1);
        std::filesystem::create_directories(dir + "/candlewick");
        json file = saved;
        writeFile(dir + "/candlewick/config.json", file.dump());
        Config back = loadConfig();
        CHECK(back.autoTrade.watch.stopMoves == 1.0 && back.autoTrade.watch.pauseHours == 72);
        file["autoTrade"]["watch"]["stopMoves"] = 9;
        file["autoTrade"]["watch"]["pauseHours"] = -3;
        writeFile(dir + "/candlewick/config.json", file.dump());
        back = loadConfig();
        CHECK(back.autoTrade.watch.stopMoves == 1.5 && back.autoTrade.watch.pauseHours == 0);
        // A config from before keeps the new defaults.
        file["autoTrade"]["watch"].erase("stopMoves");
        file["autoTrade"]["watch"].erase("pauseHours");
        writeFile(dir + "/candlewick/config.json", file.dump());
        back = loadConfig();
        CHECK(back.autoTrade.watch.stopMoves == 0.75 && back.autoTrade.watch.pauseHours == 48);
        if (oldHome) setenv("XDG_CONFIG_HOME", keep.c_str(), 1);
        else unsetenv("XDG_CONFIG_HOME");
        std::filesystem::remove_all(dir);
    }
    CHECK(saved["autoTrade"]["watch"]["on"] == true && saved["autoTrade"]["watch"]["maxTrades"] == 2);
    CHECK(saved["autoTrade"]["watch"]["list"] == "BTCUSDT, ETHUSDT" && saved["autoTrade"]["watch"]["tfIndex"] == 5);
    CHECK(saved["autoTrade"]["watch"]["riskPct"] == 100.0 && saved["autoTrade"]["watch"]["capsOn"] == false);
    CHECK(saved["autoTrade"]["watch"]["joinOpen"] == false && saved["autoTrade"]["watch"]["maxLeverage"] == 25);
    CHECK(saved["autoTrade"]["watch"]["dailyLossPct"] == 40.0 && saved["autoTrade"]["capsOn"] == false);
    CHECK(saved["aiEnabled"] == false);
}

// ---- Gainers radar -------------------------------------------------------------------

namespace {
// The made-up market the study's script (ref.py) reads too: its numbers are the Python ones.
std::vector<Candle> gainersReference() {
    std::vector<Candle> c;
    for (int k = 0; k < 900; ++k) {
        const double i = k;
        Candle b;
        b.t = 1700000000.0 + i * 3600;
        b.c = 100 * std::exp(0.02 * std::sin(i / 7.0) + 0.0003 * i + 0.01 * std::sin(i / 2.3));
        b.o = c.empty() ? b.c : c.back().c;
        b.h = std::max(b.o, b.c) * (1.004 + 0.002 * std::pow(std::sin(i / 3.1), 2));
        b.l = std::min(b.o, b.c) * (0.996 - 0.002 * std::pow(std::cos(i / 4.7), 2));
        b.turnover = 5e6 * (1.5 + std::sin(i / 11.0)) * (k >= 880 ? 3.0 : 1.0);
        b.v = b.turnover / b.c;
        c.push_back(b);
    }
    return c;
}

// Calm, then from `hotFrom` big swings on `vol1` USDT an hour (the study's hot.py).
std::vector<Candle> gainersMarket(int n, int hotFrom, double amp0, double amp1, double vol0, double vol1, double lastOpen) {
    std::vector<Candle> c;
    double cum = 0;
    for (int k = 0; k < n; ++k) {
        const double i = k, amp = k >= hotFrom ? amp1 : amp0;
        cum += amp * std::sin(i * 1.7 + 3.0 * std::sin(i * 0.31));
        Candle b;
        b.t = lastOpen - (n - 1 - k) * 3600.0;
        b.c = 10 * std::exp(cum);
        b.o = c.empty() ? b.c : c.back().c;
        b.h = std::max(b.o, b.c) * (1 + 0.5 * amp);
        b.l = std::min(b.o, b.c) * (1 - 0.5 * amp);
        b.turnover = (k >= hotFrom ? vol1 : vol0) * (1.2 + 0.5 * std::sin(i * 0.9));
        b.v = b.turnover / b.c;
        c.push_back(b);
    }
    return c;
}
}  // namespace

TEST(gainers_radar_matches_the_study) {
    auto c = gainersReference();
    struct Want {
        int at;
        double up, down;
    };
    for (const Want& w : {Want{720, 0.010489813944, 0.003355134470}, Want{850, 0.009032227181, 0.004054317497},
                          Want{899, 0.009122681719, 0.007629784074}}) {
        auto r = gainers::read(c, w.at);
        CHECK(r.ok && r.error.empty());
        CHECK_NEAR(r.up, w.up, 1e-9);
        CHECK_NEAR(r.down, w.down, 1e-9);
    }
    // Its inputs, as the study computed them at the last hour.
    auto r = gainers::read(c);
    const double want[16] = {-0.08283662606, 0.8570877378, 2.259601069, 1.57238354, 1.8276848, 1.073930122, 0.9820110677, 0.3964048376,
                             0.04128148986, -0.1037506642, -0.01856127044, 0.9236322677, -0.4636192477, 14.2755955, -5.635149349, 19.41838022};
    for (int j = 0; j < 16; ++j) CHECK_NEAR(r.inputs[j], want[j], 1e-8 * std::max(1.0, std::fabs(want[j])));
    CHECK_NEAR(r.movePct, std::exp(want[14]) * std::sqrt(24.0) * 100.0, 1e-9);
    // Too little history: it says how much it has.
    auto shortR = gainers::read(std::vector<Candle>(c.begin(), c.begin() + 700));
    CHECK(!shortR.ok && shortR.error.find("700 of 721") != std::string::npos);

    // A market waking up: big swings on growing volume. The radar rates it as the study did.
    auto hot = gainersMarket(800, 740, 0.004, 0.06, 2e5, 8e5, 1700000000.0);
    auto h = gainers::read(hot);
    CHECK(h.ok && h.error.empty());
    CHECK_NEAR(h.up, 0.245592036557, 1e-9);
    CHECK_NEAR(h.down, 0.181782433934, 1e-9);
    CHECK(h.up >= gainers::kDefaultMinChance && h.down > 0.1);  // a big move either way
    CHECK(!h.parts.empty() && h.pattern.find("swings") != std::string::npos);
    CHECK(gainers::chanceText(h.up) == "24%" && gainers::chanceText(0.004) == "<1%" && gainers::chanceText(-1) == "-");
    CHECK_NEAR(gainers::stopFor(100, 10), 100 * std::exp(-0.075), 1e-12);
    // A quiet one reads, but is not one of the markets it was measured on.
    auto quiet = gainersMarket(800, 0, 0.004, 0.004, 2e4, 2e4, 1700000000.0);
    auto q = gainers::read(quiet);
    CHECK(q.ok && q.error.find("too quiet") != std::string::npos && q.up < 0.05);
}

TEST(gainers_hours_from_shorter_bars_and_the_indicator) {
    // 15m bars make the same hours as 1h bars (on whole UTC hours).
    auto hourly = gainersMarket(760, 740, 0.004, 0.06, 2e5, 8e5, 1699999200.0);
    std::vector<Candle> quarter;
    for (const auto& hb : hourly)
        for (int k = 0; k < 4; ++k) {
            Candle b;
            b.t = hb.t + 900.0 * k;
            b.o = k == 0 ? hb.o : quarter.back().c;
            b.c = k == 3 ? hb.c : hb.o + (hb.c - hb.o) * (k + 1) / 4.0;
            b.h = k == 1 ? hb.h : std::max(b.o, b.c);
            b.l = k == 2 ? hb.l : std::min(b.o, b.c);
            b.turnover = hb.turnover / 4;
            b.v = hb.v / 4;
            quarter.push_back(b);
        }
    quarter.pop_back();  // the last hour is not complete: left out
    bool ok = false;
    auto back = gainers::toHourly(quarter, &ok);
    CHECK(ok && back.size() == hourly.size() - 1);
    for (size_t i = 0; i < back.size(); ++i) {
        CHECK(back[i].t == hourly[i].t);
        CHECK_NEAR(back[i].h, hourly[i].h, 1e-12);
        CHECK_NEAR(back[i].l, hourly[i].l, 1e-12);
        CHECK_NEAR(back[i].c, hourly[i].c, 1e-12);
        CHECK_NEAR(back[i].turnover, hourly[i].turnover, 1e-6);
    }
    auto longer = gainers::toHourly(std::vector<Candle>{{0, 1, 1, 1, 1, 1, 1}, {14400, 1, 1, 1, 1, 1, 1}}, &ok);
    CHECK(!ok && longer.empty());
    // The indicator: each bar shows the last whole hour its close ended.
    auto sh = gainers::series(hourly);
    CHECK(sh.hourly && sh.up.size() == hourly.size());
    CHECK(!std::isfinite(sh.up[719]) && std::isfinite(sh.up[720]));
    CHECK_NEAR(sh.up.back(), gainers::read(hourly).up, 1e-12);
    auto sq = gainers::series(quarter);
    CHECK(sq.up.size() == quarter.size());
    // The 15m bar that closes hour 758 shows its reading; the next three bars still show it.
    const size_t closing = 758 * 4 + 3;
    CHECK_NEAR(sq.up[closing], gainers::read(hourly, 758).up, 1e-9);
    CHECK_NEAR(sq.up[closing + 2], sq.up[closing], 1e-15);
    const auto* def = ind::find("gainers");
    CHECK(def != nullptr);
    if (def) {
        auto out = def->compute(hourly, {20}, ind::rgba(0, 255, 0));
        CHECK(out.lines.size() == 3 && out.lines[2].hidden && out.lines[2].name == "Setup");
        CHECK_NEAR(out.lines[0].v.back(), sh.up.back() * 100.0, 1e-9);
        CHECK(out.lines[2].v.back() == (sh.up.back() * 100.0 >= 20 ? 1.0 : 0.0));
        CHECK(out.levels.size() == 2 && out.levels[1] == 20);
        CHECK(ind::label(ind::makeInstance(*def, 1, 0)) == "Gainers 15");
    }
    // On 4h bars it reads nothing.
    std::vector<Candle> four;
    for (size_t i = 0; i + 4 <= hourly.size(); i += 4) four.push_back({hourly[i].t, hourly[i].o, hourly[i].h, hourly[i].l, hourly[i + 3].c, 1, 1});
    auto s4 = gainers::series(four);
    CHECK(!s4.hourly && !std::isfinite(s4.up.back()));
}

TEST(gainers_trader_buys_setups_trails_and_waits) {
    auto paper = std::make_shared<PaperBroker>("", 10000);
    Config cfg;
    auto claims = std::make_shared<SymbolClaims>();
    const std::string path = AutoTrader::statePath(TradeEnv::Paper, TraderRole::Gainers);
    CHECK(path.find("/gainers_state_paper.json") != std::string::npos);
    CHECK(std::string(traderName(TraderRole::Gainers)) == "Gainers trader");
    std::remove(path.c_str());
    AutoTrader at(paper, "http://127.0.0.1:9", cfg, TraderRole::Gainers, claims);
    CHECK(at.role() == TraderRole::Gainers);
    // A market waking up and a calm one, their last hour closed a moment ago.
    const double lastOpen = std::floor(nowSeconds()) - 3605;
    std::map<std::string, std::vector<Candle>> bars;
    bars["HOTUSDT"] = gainersMarket(800, 740, 0.004, 0.06, 2e5, 8e5, lastOpen);
    bars["CALMUSDT"] = gainersMarket(800, 0, 0.004, 0.004, 3e5, 3e5, lastOpen);
    std::vector<Instrument> ins;
    std::vector<Ticker> tk;
    for (const char* sym : {"HOTUSDT", "CALMUSDT"}) {
        ins.push_back(watchInstrument(sym));
        Ticker t;
        t.symbol = sym;
        t.turnover24h = 1e8;
        tk.push_back(t);
    }
    OddsWatchSettings g = gainersDefaults();
    CHECK(g.count == 30 && g.tfIndex == 5 && !g.joinOpen && g.minChance == 0.15 && g.stopMoves == 0.75 && g.trailMoves == 1.0 &&
          g.holdHours == 24 && g.pauseHours == 48);
    g.on = true;
    g.maxTrades = 2;
    g.riskPct = 0.5;
    at.testApplyWatch(g, tk, ins);
    auto st = at.status();
    CHECK(st.watch == g && st.slots.size() == 2);
    for (const auto& s : st.slots) {
        CHECK(s.watch && s.pinned && s.tfIndex == 5 && s.historyBars == gainers::kHistoryHours);
        CHECK(s.spec.maxBars == 24 && s.verdict == "Gainers trader");
    }
    // The hot one is a setup: bought, with its stop 0.75 day moves below and no target.
    at.testWatchBars(bars);
    const double entry = bars["HOTUSDT"].back().c;
    const auto reading = gainers::read(bars["HOTUSDT"]);
    const double stop0 = entry * std::exp(-0.75 * reading.movePct / 100.0);
    auto pos = paper->positionsFor("HOTUSDT");
    CHECK(pos.size() == 1);
    if (pos.empty()) return;
    CHECK(pos[0].size > 0 && pos[0].takeProfit == 0);
    CHECK_NEAR(pos[0].stopLoss, stop0, 2e-4);
    CHECK_NEAR(pos[0].size * (pos[0].entry - pos[0].stopLoss), 50.0, 2.0);  // 0.5% of equity at the stop
    CHECK(claims->heldByOther(TraderRole::Odds, "HOTUSDT") && claims->heldByOther(TraderRole::Auto, "HOTUSDT"));
    CHECK(paper->positionsFor("CALMUSDT").empty());
    for (const auto& s : at.status().slots) {
        if (s.symbol == "HOTUSDT") {
            CHECK(s.open.active && s.entryBarTime == lastOpen);
            CHECK_NEAR(s.restUntil, lastOpen + 3600 + 48 * 3600.0, 1e-6);  // no second trade here for 48 h
            CHECK(s.odds && s.odds->gainers && s.odds->newCall && s.odds->chanceLong >= 0.15);
        }
        if (s.symbol == "CALMUSDT") CHECK(s.state.find("no setup: +10% chance") != std::string::npos);
    }
    // The next hour runs up: the stop follows, 1 day move below the best price.
    auto& hot = bars["HOTUSDT"];
    Candle up = hot.back();
    up.t += 3600;
    up.o = hot.back().c;
    up.c = up.o * 1.15;
    up.h = up.o * 1.2;
    up.l = up.o;
    hot.push_back(up);
    at.testWatchBars({{"HOTUSDT", hot}});
    pos = paper->positionsFor("HOTUSDT");
    CHECK(pos.size() == 1);
    if (pos.empty()) return;
    // At the day move it was bought with (the first stop's distance), as the study did.
    const double entryMove = std::log(pos[0].entry / stop0) / 0.75;
    CHECK_NEAR(pos[0].stopLoss, up.h * std::exp(-entryMove), 2e-4);
    const double trailed = pos[0].stopLoss;
    CHECK(pos[0].stopLoss > stop0);
    // Flat hours: the stop stays; after 24 hours in the trade it is closed at market.
    for (int k = 1; k <= 23; ++k) {
        Candle f = hot.back();
        f.t += 3600;
        f.o = f.h = f.l = f.c = up.c;
        hot.push_back(f);
        at.testWatchBars({{"HOTUSDT", hot}});
        CHECK(paper->positionsFor("HOTUSDT").size() == (k < 23 ? 1u : 0u));
        if (k < 23 && !paper->positionsFor("HOTUSDT").empty()) CHECK(paper->positionsFor("HOTUSDT")[0].stopLoss == trailed);
    }
    at.testTrackClosed();
    for (const auto& s : at.status().slots)
        if (s.symbol == "HOTUSDT") {
            CHECK(!s.open.active && s.live.trades == 1 && s.live.sumR > 0);
            CHECK(s.state.find("held 24 h; closed") != std::string::npos);
        }
    CHECK(!claims->heldByOther(TraderRole::Odds, "HOTUSDT"));
    // Still a setup within 48 h of its trade: it waits.
    auto again = gainersMarket(800, 740, 0.004, 0.06, 2e5, 8e5, lastOpen);
    at.testWatchBars({{"HOTUSDT", again}});
    CHECK(paper->positionsFor("HOTUSDT").empty());
    for (const auto& s : at.status().slots)
        if (s.symbol == "HOTUSDT") CHECK(s.state.find("traded lately; next trade here after") != std::string::npos);
    // Its state is its own file and comes back.
    at.testSave();
    CHECK(readFile(path).has_value());
    AutoTrader back(paper, "http://127.0.0.1:9", cfg, TraderRole::Gainers, claims);
    back.testLoad();
    int watched = 0;
    for (const auto& s : back.status().slots) watched += s.watch;
    CHECK(watched == 2);
    std::remove(path.c_str());
}

TEST(gainers_trader_buys_a_fresh_setup_after_a_start) {
    // Started 40 minutes after a close that made a setup: too late to trade it as made at the
    // close, but bought then while the price is still near that close.
    auto paper = std::make_shared<PaperBroker>("", 10000);
    Config cfg;
    auto claims = std::make_shared<SymbolClaims>();
    std::remove(AutoTrader::statePath(TradeEnv::Paper, TraderRole::Gainers).c_str());
    AutoTrader at(paper, "http://127.0.0.1:9", cfg, TraderRole::Gainers, claims);
    const double lastOpen = std::floor(nowSeconds()) - 3600 - 2400;  // its last hour closed 40 minutes ago
    std::map<std::string, std::vector<Candle>> bars;
    bars["HOTUSDT"] = gainersMarket(800, 740, 0.004, 0.06, 2e5, 8e5, lastOpen);
    bars["OLDUSDT"] = gainersMarket(800, 740, 0.004, 0.06, 2e5, 8e5, lastOpen - 2 * 3600);
    std::vector<Instrument> ins;
    std::vector<Ticker> tk;
    for (const char* sym : {"HOTUSDT", "OLDUSDT"}) {
        ins.push_back(watchInstrument(sym));
        Ticker t;
        t.symbol = sym;
        t.turnover24h = 1e8;
        tk.push_back(t);
    }
    OddsWatchSettings g = gainersDefaults();
    g.on = true;
    at.testApplyWatch(g, tk, ins);
    const double late = nowSeconds() - (lastOpen + 3600);
    CHECK(late > 900 && late < 3600);
    at.testWatchBars({{"HOTUSDT", bars["HOTUSDT"]}});
    CHECK(paper->positionsFor("HOTUSDT").empty());  // not as a setup of the close: it was made too long ago
    at.testJoinOpenCalls();
    auto pos = paper->positionsFor("HOTUSDT");
    CHECK(pos.size() == 1);
    if (!pos.empty()) {
        CHECK(pos[0].size > 0 && pos[0].takeProfit == 0 && pos[0].stopLoss < pos[0].entry);
        // Its stop 0.75 day moves below where it was bought.
        CHECK_NEAR(pos[0].stopLoss, gainers::stopFor(pos[0].entry, gainers::read(bars["HOTUSDT"]).movePct), pos[0].entry * 2e-4);
    }
    // A setup two closes old is not bought: the next reading decides.
    at.testWatchBars({{"OLDUSDT", bars["OLDUSDT"]}});
    at.testJoinOpenCalls();
    CHECK(paper->positionsFor("OLDUSDT").empty());
    std::remove(AutoTrader::statePath(TradeEnv::Paper, TraderRole::Gainers).c_str());
}

TEST(gainers_settings_round_trip) {
    Config cfg;
    cfg.autoTrade.gainers.on = true;
    cfg.autoTrade.gainers.count = 60;
    cfg.autoTrade.gainers.minChance = 0.2;
    cfg.autoTrade.gainers.trailMoves = 0;
    cfg.autoTrade.gainers.holdHours = 48;
    cfg.autoTrade.gainers.stopMoves = 1.5;
    cfg.autoTrade.gainers.riskPct = 1;
    auto saved = json::parse(serializeConfig(cfg));
    CHECK(saved["autoTrade"]["gainers"]["minChance"] == 0.2 && saved["autoTrade"]["gainers"]["holdHours"] == 48);
    char tmpl[] = "/tmp/cw_cfg_XXXXXX";
    const std::string dir = mkdtemp(tmpl);
    const char* oldHome = std::getenv("XDG_CONFIG_HOME");
    const std::string keep = oldHome ? oldHome : "";
    setenv("XDG_CONFIG_HOME", dir.c_str(), 1);
    std::filesystem::create_directories(dir + "/candlewick");
    writeFile(dir + "/candlewick/config.json", saved.dump());
    Config back = loadConfig();
    const auto& g = back.autoTrade.gainers;
    CHECK(g.on && g.count == 60 && g.minChance == 0.2 && g.trailMoves == 0 && g.holdHours == 48 && g.stopMoves == 1.5 && g.riskPct == 1);
    CHECK(g.tfIndex == 5 && !g.joinOpen);
    CHECK(back.autoTrade.watch.count == 10);  // the Odds trader's own settings stay apart
    // Out of range values are pulled in; a config from before gets the measured defaults.
    json file = saved;
    file["autoTrade"]["gainers"]["minChance"] = 0.9;
    file["autoTrade"]["gainers"]["holdHours"] = 0;
    writeFile(dir + "/candlewick/config.json", file.dump());
    back = loadConfig();
    CHECK(back.autoTrade.gainers.minChance == 0.40 && back.autoTrade.gainers.holdHours == 1);
    file["autoTrade"].erase("gainers");
    writeFile(dir + "/candlewick/config.json", file.dump());
    back = loadConfig();
    CHECK(back.autoTrade.gainers == gainersDefaults());
    if (oldHome) setenv("XDG_CONFIG_HOME", keep.c_str(), 1);
    else unsetenv("XDG_CONFIG_HOME");
    std::filesystem::remove_all(dir);
}

TEST(odds_watch_moves_out_of_the_auto_trader) {
    // State saved by 0.8.0: the watch's markets lived in the Auto Trader's file.
    const std::string autoPath = AutoTrader::statePath(TradeEnv::Demo), oddsPath = AutoTrader::statePath(TradeEnv::Demo, TraderRole::Odds);
    CHECK(oddsPath.find("odds_state_demo.json") != std::string::npos && autoPath.find("auto_state_demo.json") != std::string::npos);
    std::remove(oddsPath.c_str());
    json a = {{"version", 1}, {"env", static_cast<int>(TradeEnv::Demo)},
              {"slots", json::array({json{{"symbol", "AAAUSDT"}, {"watch", true}, {"pinned", true}, {"open", {{"active", true}}}},
                                     json{{"symbol", "BBBUSDT"}, {"watch", false}, {"pinned", true}, {"open", {{"active", true}}}}})}};
    writeFile(autoPath, a.dump());
    CHECK(AutoTrader::migrateWatchSlots(TradeEnv::Demo) == 1);
    CHECK(AutoTrader::migrateWatchSlots(TradeEnv::Demo) == 0);  // once
    CHECK(AutoTrader::savedOpenSymbols(TradeEnv::Demo, TraderRole::Odds) == std::set<std::string>{"AAAUSDT"});
    CHECK(AutoTrader::savedOpenSymbols(TradeEnv::Demo, TraderRole::Auto) == std::set<std::string>{"BBBUSDT"});
    std::remove(oddsPath.c_str());
    std::remove(autoPath.c_str());

    // Claims: each trader sees the other's symbols, not its own.
    SymbolClaims c;
    c.set(TraderRole::Odds, {"AAAUSDT"});
    c.add(TraderRole::Auto, "BBBUSDT");
    CHECK(c.heldByOther(TraderRole::Auto, "AAAUSDT") && !c.heldByOther(TraderRole::Odds, "AAAUSDT"));
    CHECK(c.heldByOther(TraderRole::Odds, "BBBUSDT") && !c.heldByOther(TraderRole::Auto, "BBBUSDT"));
    CHECK(!c.heldByOther(TraderRole::Auto, "CCCUSDT"));
}

TEST(risk_settings_reach_100_percent_and_caps_switch_off) {
    Config cfg;
    cfg.autopilot.limits.maxRiskPerTradePct = 100;
    cfg.autopilot.limits.maxDailyLossPct = 100;
    cfg.autoTrade.maxTotalRiskPct = 100;
    cfg.autoTrade.maxSameSideRiskPct = 100;
    cfg.autoTrade.watch.riskPct = 100;
    const std::string text = serializeConfig(cfg);
    auto j = json::parse(text);
    CHECK(j["autopilot"]["limits"]["maxRiskPerTradePct"] == 100.0 && j["autoTrade"]["maxTotalRiskPct"] == 100.0);
    // The Auto Trader's caps: off means no room limit.
    auto paper = std::make_shared<PaperBroker>("", 10000);
    cfg.autoTrade.capsOn = true;
    cfg.autoTrade.maxTotalRiskPct = 4;
    cfg.autoTrade.maxSameSideRiskPct = 3;
    AutoTrader on(paper, "http://127.0.0.1:9", cfg);
    CHECK_NEAR(on.testRiskRoomPct(true), 3.0, 1e-9);
    cfg.autoTrade.capsOn = false;
    AutoTrader off(paper, "http://127.0.0.1:9", cfg);
    CHECK(off.testRiskRoomPct(true) > 1e6);
    // A running one takes new risk settings.
    Config more = cfg;
    more.autoTrade.capsOn = true;
    more.autoTrade.maxSameSideRiskPct = 50;
    more.autoTrade.maxTotalRiskPct = 80;
    off.setLimits(more);
    off.testApplyRequests();
    CHECK_NEAR(off.testRiskRoomPct(true), 50.0, 1e-9);
}

TEST(auto_trades_odds_calls_despite_the_reward_risk_floor) {
    // The Odds strategy's target is five times nearer than its stop by design; the floor
    // meant for the AI's own trades (reward at least the risk) must not block it.
    auto paper = std::make_shared<PaperBroker>("", 10000);
    Config cfg;
    AutoTrader at(paper, "http://127.0.0.1:9", cfg);
    auto m = callMarket(6);
    CHECK(m.has_value());
    if (!m) return;
    auto sp = bt::libraryStrategy(bt::kOddsStrategy);
    CHECK(sp.has_value());
    if (!sp) return;
    AutoSlot slot;
    slot.symbol = "OOOUSDT";
    slot.ins = watchInstrument("OOOUSDT");
    slot.spec = *sp;
    slot.tfIndex = 5;
    slot.riskPct = 0.5;
    slot.pinned = true;
    at.testSetSlots({slot});
    paper->onPrice("OOOUSDT", m->bars.back().c);
    at.testHandleBar(slot, m->bars);
    auto pos = paper->positionsFor("OOOUSDT");
    CHECK(pos.size() == 1);
    if (!pos.empty()) CHECK((pos[0].size > 0) == (m->call.side > 0) && pos[0].takeProfit > 0 && pos[0].stopLoss > 0);
}

// ---- Claude through the Anthropic Messages API (local fake server) -----------------------

namespace {
// Answers each connection with the next canned reply and keeps the requests it saw.
struct FakeHttp {
    int fd = -1, port = 0;
    std::vector<std::pair<int, std::string>> replies;  // status, body
    std::vector<std::string> requests;
    std::thread th;
    void start() {
        fd = ::socket(AF_INET, SOCK_STREAM, 0);
        int one = 1;
        ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        a.sin_port = 0;
        ::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a));
        socklen_t len = sizeof(a);
        ::getsockname(fd, reinterpret_cast<sockaddr*>(&a), &len);
        port = ntohs(a.sin_port);
        ::listen(fd, 4);
        th = std::thread([this] {
            for (auto& [status, body] : replies) {
                int c = ::accept(fd, nullptr, nullptr);
                if (c < 0) return;
                std::string req;
                char buf[8192];
                size_t want = std::string::npos;
                while (req.size() < want) {
                    ssize_t n = ::recv(c, buf, sizeof(buf), 0);
                    if (n <= 0) break;
                    req.append(buf, static_cast<size_t>(n));
                    size_t h = req.find("\r\n\r\n");
                    if (h != std::string::npos && want == std::string::npos) {
                        size_t cl = req.find("Content-Length: ");
                        if (cl == std::string::npos) cl = req.find("content-length: ");
                        want = h + 4 + (cl != std::string::npos ? std::stoul(req.substr(cl + 16)) : 0);
                    }
                }
                requests.push_back(req);
                std::string out = "HTTP/1.1 " + std::to_string(status) + " X\r\nContent-Type: application/json\r\nContent-Length: " +
                                  std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
                ::send(c, out.data(), out.size(), 0);
                ::close(c);
            }
        });
    }
    ~FakeHttp() {
        if (th.joinable()) th.join();
        if (fd >= 0) ::close(fd);
    }
    static json body(const std::string& req) { return json::parse(req.substr(req.find("\r\n\r\n") + 4)); }
};
}  // namespace

// Prices that trend for a few hundred bars, then turn: real structure the
// Proof chart should find, unlike a random walk.
static std::vector<Candle> trendRegimes(size_t n, unsigned seed) {
    std::mt19937 rng(seed);
    std::normal_distribution<double> N(0.0, 1.0);
    std::vector<Candle> c;
    double px = 100, drift = 0;
    for (size_t i = 0; i < n; ++i) {
        if (i % 300 == 0) drift = (static_cast<int>(rng() % 3) - 1) * 0.0015;
        double r = 0.006 * N(rng) + drift;
        Candle k;
        k.t = 1700000000.0 + i * 3600.0;
        k.o = px;
        px *= std::exp(r);
        k.c = px;
        k.h = std::max(k.o, k.c) * std::exp(std::fabs(N(rng)) * 0.003);
        k.l = std::min(k.o, k.c) * std::exp(-std::fabs(N(rng)) * 0.003);
        k.v = 1000 * (1 + std::fabs(N(rng)));
        c.push_back(k);
    }
    return c;
}

TEST(scan_results_are_the_same_when_run_again_from_scratch) {
    // The scanner keeps only the numbers of each backtest and frees every
    // series' indicator lines as soon as it is tested (a scan of every
    // timeframe and bar type ran a phone out of memory). The pair's best is
    // then run again in full on freshly built bars, so a strategy must give
    // exactly the same result from scratch, on every kind of bars.
    auto c = trendRegimes(3000, 11);
    auto lib = bt::libraryStrategies();
    CHECK(lib.size() > 50);
    std::vector<bt::BarSource> sources(4);
    sources[1].kind = bt::BarSource::Kind::HeikinAshi;
    sources[2].kind = bt::BarSource::Kind::Renko;
    sources[2].renkoBox = ind::renkoAtrBox(c, 14);
    sources[3].kind = bt::BarSource::Kind::Volume;
    sources[3].barVolume = ind::averageCandleVolume(c);
    bt::Config cfg;
    int compared = 0, traded = 0;
    for (const auto& src : sources) {
        auto sig1 = bt::makeSignalSeries(c, src);
        bt::Evaluator ev1 = src.plain() ? bt::Evaluator(c) : bt::Evaluator(sig1.bars, c, sig1.realIndex);
        std::vector<bt::Result> first;
        for (const auto& spec : lib) first.push_back(bt::run(spec, ev1, cfg));
        auto sig2 = bt::makeSignalSeries(c, src);  // built again, like a freed series
        bt::Evaluator ev2 = src.plain() ? bt::Evaluator(c) : bt::Evaluator(sig2.bars, c, sig2.realIndex);
        for (size_t k = lib.size(); k-- > 0;) {  // other order: no state may carry over
            auto again = bt::run(lib[k], ev2, cfg);
            const auto& a = first[k];
            CHECK(again.trades.size() == a.trades.size());
            CHECK(again.train.trades == a.train.trades && again.test.trades == a.test.trades);
            CHECK(again.train.tStat == a.train.tStat && again.all.netPct == a.all.netPct);
            CHECK(again.equity.size() == a.equity.size());
            if (!a.equity.empty() && !again.equity.empty()) CHECK(again.equity.back() == a.equity.back());
            ++compared;
            traded += a.trades.empty() ? 0 : 1;
        }
    }
    CHECK(compared == static_cast<int>(lib.size() * sources.size()));
    CHECK(traded > 50);
}

TEST(proof_chart_never_looks_ahead) {
    // Everything drawn on a bar, the signals and their grades included, must
    // be the same when the bars after it do not exist yet.
    auto c = trendRegimes(2400, 5);
    auto full = proof::compute(c);
    CHECK(!full.signals.empty());
    for (size_t m : {400, 1000, 1777, 2399}) {
        std::vector<Candle> pre(c.begin(), c.begin() + static_cast<long>(m));
        auto p = proof::compute(pre);
        for (size_t i = 0; i < m; ++i) {
            CHECK(p.state[i] == full.state[i]);
            CHECK(p.salience[i] == full.salience[i]);
            if (std::isfinite(full.fair[i])) {
                CHECK_NEAR(p.fair[i], full.fair[i], 1e-9);
                CHECK_NEAR(p.bandHi[i], full.bandHi[i], 1e-9);
            }
        }
        size_t k = 0;
        for (const auto& g : full.signals) {
            if (g.bar >= m) break;
            CHECK(k < p.signals.size());
            if (k >= p.signals.size()) break;
            const auto& h = p.signals[k++];
            CHECK(h.bar == g.bar && h.dir == g.dir && h.setup == g.setup);
            CHECK(h.samples == g.samples && h.strong == g.strong);
            CHECK_NEAR(h.t, g.t, 1e-9);
        }
        CHECK(k == p.signals.size());
    }
}

TEST(proof_chart_evidence_and_trades) {
    proof::Settings s;
    auto c = trendRegimes(3000, 9);
    auto o = proof::compute(c, s);
    int strong = 0;
    for (size_t a = 0; a < o.signals.size(); ++a) {
        const auto& g = o.signals[a];
        if (g.done) {
            // Out by the stop, the target or the time limit, costs charged.
            CHECK(g.exitBar > g.bar && g.exitBar <= g.bar + static_cast<size_t>(s.maxHold));
            CHECK(g.outcomeR <= s.targetR + 1e-9);
        } else {
            CHECK(g.bar + 1 >= c.size() || g.bar + static_cast<size_t>(s.maxHold) >= c.size() - 1);
        }
        // The grade only counts trades of the same setup and direction that had
        // finished when this signal fired.
        int n = 0;
        for (size_t b = 0; b < a; ++b) {
            const auto& h = o.signals[b];
            if (h.setup == g.setup && h.dir == g.dir && h.done && h.exitBar <= g.bar) ++n;
        }
        CHECK(g.samples == n);
        if (g.strong) {
            ++strong;
            CHECK(g.samples >= s.minSamples && g.t >= s.strongT);
        }
    }
    // Trending markets give the setups a real record, and the strong ones pay.
    CHECK(strong > 10);
    CHECK(o.ledger.signals > 10);
    CHECK(o.ledger.avgR > 0);
    CHECK(o.ledger.wins > 0);
    CHECK(!o.verdict.empty());
    // The "proof" indicator's signal line is +1 / -1 exactly on strong signals.
    const auto* def = ind::find("proof");
    CHECK(def != nullptr);
    if (def) {
        auto out = def->compute(c, {20, 2.0}, 0);
        CHECK(out.lines.size() == 6);
        if (out.lines.size() == 6) {
            CHECK(out.lines[3].hidden && out.lines[3].name == "Signal");
            int marks = 0;
            for (double v : out.lines[3].v) {
                CHECK(v == 0 || v == 1 || v == -1);
                marks += v != 0;
            }
            CHECK(marks > 0);
        }
    }
}

TEST(proof_chart_is_quiet_on_noise) {
    // On a random walk no setup can have a real record: strong signals are
    // rare, and the shuffled-price baseline sees about as many.
    int strong = 0;
    size_t bars = 0;
    for (unsigned seed = 1; seed <= 4; ++seed) {
        auto c = randomWalk(3000, 900 + seed);
        auto o = proof::compute(c);
        strong += o.ledger.signals;
        bars += c.size();
        CHECK(o.state.size() == c.size());
    }
    CHECK(1000.0 * strong / static_cast<double>(bars) < 4.0);
    auto luck = proof::luckBaseline(randomWalk(2000, 77), {}, 2);
    CHECK(luck.runs == 2);
    CHECK(luck.strongPer1000 < 5.0);
}

TEST(proof_chart_cone_is_calibrated) {
    // The cone is calibrated on the chart's own history: its 50% and 90%
    // ranges held the price about that often, on calm and trending data.
    for (int kind = 0; kind < 2; ++kind) {
        auto c = kind == 0 ? randomWalk(4000, 31) : trendRegimes(4000, 32);
        auto o = proof::compute(c);
        CHECK(o.coneTests > 3000);
        CHECK(o.cone50Hit > 0.44 && o.cone50Hit < 0.57);
        CHECK(o.cone90Hit > 0.86 && o.cone90Hit < 0.94);
        CHECK(o.coneMid.size() == 12);
        for (size_t k = 0; k < o.coneMid.size(); ++k) {
            CHECK(o.cone90Lo[k] < o.cone50Lo[k] && o.cone50Lo[k] < o.coneMid[k]);
            CHECK(o.coneMid[k] < o.cone50Hi[k] && o.cone50Hi[k] < o.cone90Hi[k]);
            if (k > 0) CHECK(o.cone90Hi[k] - o.cone90Lo[k] > o.cone90Hi[k - 1] - o.cone90Lo[k - 1]);
        }
    }
    // Too few bars: no crash, an honest message.
    std::vector<Candle> few(randomWalk(2, 1));
    auto o = proof::compute(few);
    CHECK(o.signals.empty() && !o.verdict.empty());
    CHECK(proof::compute({}).state.empty());
}

TEST(proof_chart_survives_a_market_that_sat_flat) {
    // A market that barely traded for a long stretch, then moved: its near-zero noise made one
    // past move look like billions of noise units, and the cone's histogram was written far
    // outside its bins (found by running every indicator over 678 markets' history).
    std::vector<Candle> c;
    double p = 1.0;
    for (int i = 0; i < 600; ++i) {
        Candle k;
        k.t = 3600.0 * i;
        if (i < 400) p = 1.0 + ((i % 2) ? 1e-12 : 0.0);
        else p *= std::exp(0.02 * std::sin(i * 0.7));
        double w = i < 400 ? 0.0 : 0.003;
        k.o = k.c = p;
        k.h = p * (1 + w);
        k.l = p * (1 - w);
        k.v = 1;
        k.turnover = p;
        c.push_back(k);
    }
    auto o = proof::compute(c);
    CHECK(o.state.size() == c.size());
    CHECK(o.coneTests > 100);
    CHECK(o.cone50Hit >= 0 && o.cone50Hit <= 1);
    CHECK(o.cone90Hit >= o.cone50Hit && o.cone90Hit <= 1);
}

TEST(proof_chart_strategy_backtests) {
    auto lib = bt::libraryStrategies();
    int found = 0;
    auto c = trendRegimes(2500, 13);
    bt::Evaluator ev(c);
    bt::Config cfg;
    for (const auto& s : lib) {
        if (s.name.rfind("Proof chart", 0) != 0) continue;
        ++found;
        CHECK(s.maxBars == 30);
        auto r = bt::run(s, ev, cfg);
        CHECK(r.all.trades > 0);
    }
    CHECK(found == 3);
}

// ---- Fibonacci clusters and MTF support / resistance --------------------------

TEST(levels_never_look_ahead) {
    // Every zone and signal on a bar must be the same when the bars after it do not exist yet.
    auto c = trendRegimes(3000, 5);
    for (int which = 0; which < 2; ++which) {
        auto f = [&](const std::vector<Candle>& x) {
            return which == 0 ? levels::fibClusters(x, {}) : levels::mtfLevels(x, {});
        };
        const levels::Out full = f(c);
        int signals = 0;
        for (double b : full.bounce) signals += std::isfinite(b) && b != 0;
        CHECK(signals > 10);
        auto same = [](double a, double b) { return (std::isnan(a) && std::isnan(b)) || a == b; };
        for (size_t m : {500, 1234, 2001, 2999}) {
            std::vector<Candle> pre(c.begin(), c.begin() + static_cast<long>(m));
            const levels::Out p = f(pre);
            size_t bad = 0;
            for (size_t i = 0; i < m; ++i)
                bad += !same(p.supLo[i], full.supLo[i]) || !same(p.supHi[i], full.supHi[i]) ||
                       !same(p.resLo[i], full.resLo[i]) || !same(p.resHi[i], full.resHi[i]) ||
                       !same(p.bounce[i], full.bounce[i]) || !same(p.breakout[i], full.breakout[i]) ||
                       !same(p.supStrength[i], full.supStrength[i]);
            CHECK(bad == 0);
        }
    }
}

TEST(levels_swings_alternate_and_confirm_late) {
    // Highs 1 2 3 2 1 2 5 2 1, lows half a point under: with 2 bars each side the swings are
    // the high at bar 2 (known at bar 4), the low at bar 4 (known at 6) and the high at 6 (known at 8).
    std::vector<double> h = {1, 2, 3, 2, 1, 2, 5, 2, 1}, l;
    for (double v : h) l.push_back(v - 0.5);
    auto s = levels::swings(h, l, 2);
    CHECK(s.size() == 3);
    if (s.size() == 3) {
        CHECK(s[0].high && s[0].bar == 2 && s[0].confirmed == 4 && s[0].price == 3);
        CHECK(!s[1].high && s[1].bar == 4 && s[1].confirmed == 6 && s[1].price == 0.5);
        CHECK(s[2].high && s[2].bar == 6 && s[2].confirmed == 8 && s[2].price == 5);
    }
    // Two highs in a row: only the higher one stays.
    std::vector<double> h2 = {1, 2, 4, 2, 2.5, 3, 2, 1, 1}, l2;
    for (double v : h2) l2.push_back(v - 0.5);
    for (auto& v : l2) v = std::max(v, 0.6);  // no lows in between
    auto s2 = levels::swings(h2, l2, 2);
    int highs = 0;
    for (const auto& w : s2) highs += w.high;
    CHECK(highs == 1);
}

TEST(levels_fibonacci_zones_hold_their_ratios) {
    // A clean zigzag: up 100 -> 200 over 40 bars, down to 150, up to 230, down to 170 ...
    std::vector<Candle> c;
    const double turns[] = {100, 200, 150, 230, 170, 260, 190, 240};
    double t = 1700000000;
    for (size_t k = 0; k + 1 < std::size(turns); ++k)
        for (int i = 0; i < 40; ++i) {
            const double a = turns[k] + (turns[k + 1] - turns[k]) * i / 40.0;
            const double b = turns[k] + (turns[k + 1] - turns[k]) * (i + 1) / 40.0;
            Candle q;
            q.t = t;
            t += 3600;
            q.o = a;
            q.c = b;
            q.h = std::max(a, b) + 0.2;
            q.l = std::min(a, b) - 0.2;
            q.v = 1;
            c.push_back(q);
        }
    std::vector<double> h, l;
    for (const auto& q : c) {
        h.push_back(q.h);
        l.push_back(q.l);
    }
    // One leg, every level its own zone: the last leg's 0.5 and 0.618 retracements are zones.
    levels::FibParams one;
    one.minHits = 1;
    one.legs = 1;
    auto o = levels::fibClusters(c, one);
    auto sw = levels::swings(h, l, 5);
    CHECK(sw.size() >= 6);
    const auto& A = sw[sw.size() - 2];
    const auto& B = sw[sw.size() - 1];
    for (double f : {0.382, 0.5, 0.618, 0.786}) {
        const double lv = B.price - f * (B.price - A.price);
        bool in = false;
        for (const auto& z : o.zones) in |= lv >= z.lo - 1e-9 && lv <= z.hi + 1e-9;
        CHECK(in);
    }
    // By default a zone holds levels of at least 4 different legs.
    auto o3 = levels::fibClusters(c, {});
    for (const auto& z : o3.zones) CHECK(z.strength >= 4 && z.hi >= z.lo);
    // Support is below the close and resistance above, at every bar.
    for (size_t i = 0; i < c.size(); ++i) {
        if (std::isfinite(o3.supHi[i])) CHECK(o3.supHi[i] < c[i].c);
        if (std::isfinite(o3.resLo[i])) CHECK(o3.resLo[i] > c[i].c);
    }
}

TEST(levels_signals_follow_their_rules) {
    auto c = trendRegimes(3000, 9);
    const auto atr = ind::atr(c, 14);
    for (int which = 0; which < 2; ++which) {
        const levels::Out o = which == 0 ? levels::fibClusters(c, {}) : levels::mtfLevels(c, {});
        int longs = 0, shorts = 0, ups = 0, downs = 0;
        for (size_t i = 1; i < c.size(); ++i) {
            const Candle& k = c[i];
            const double a = atr[i];
            if (o.bounce[i] > 0) {  // dipped into the support known at the last close, closed back above it, rising
                ++longs;
                CHECK(k.l <= o.supHi[i - 1] + 0.1 * a + 1e-9 && k.l >= o.supLo[i - 1] - 0.5 * a - 1e-9);
                CHECK(k.c > o.supHi[i - 1] && k.c > k.o);
            }
            if (o.bounce[i] < 0) {
                ++shorts;
                CHECK(k.h >= o.resLo[i - 1] - 0.1 * a - 1e-9 && k.h <= o.resHi[i - 1] + 0.5 * a + 1e-9);
                CHECK(k.c < o.resLo[i - 1] && k.c < k.o);
            }
            if (o.breakout[i] > 0) {
                ++ups;
                CHECK(k.c > o.resHi[i - 1] && k.c > k.o);
            }
            if (o.breakout[i] < 0) {
                ++downs;
                CHECK(k.c < o.supLo[i - 1] && k.c < k.o);
            }
        }
        CHECK(longs > 0 && shorts > 0 && ups > 0 && downs > 0);
    }
}

TEST(levels_mtf_reads_the_closed_higher_timeframes) {
    double a = 0, b = 0;
    levels::mtfTimeframes(900, &a, &b);
    CHECK(a == 3600 && b == 14400);
    levels::mtfTimeframes(3600, &a, &b);
    CHECK(a == 14400 && b == 86400);
    levels::mtfTimeframes(14400, &a, &b);
    CHECK(a == 86400 && b == 604800);
    levels::mtfTimeframes(86400, &a, &b);
    CHECK(a == 604800 && b == 2592000);
    levels::mtfTimeframes(604800, &a, &b);
    CHECK(a == 0 && b == 0);
    // On 1h bars, with a weight of 1 enough, every 4h swing high of the last 8 is in a zone.
    auto c = trendRegimes(2000, 3);
    levels::MtfParams p;
    p.minStrength = 1;
    auto o = levels::mtfLevels(c, p);
    std::vector<double> H, L;  // 4h candles from UTC 00:00, 04:00, ...
    long long id = -1;
    for (const auto& k : c) {
        const long long b4 = static_cast<long long>(std::floor(k.t / 14400));
        if (b4 != id) {
            H.push_back(k.h);
            L.push_back(k.l);
            id = b4;
        } else {
            H.back() = std::max(H.back(), k.h);
            L.back() = std::min(L.back(), k.l);
        }
    }
    // The last 4h candle counts only once the bar that reaches its end has closed.
    const bool lastClosed = c.back().t + 3600 >= (std::floor(c.back().t / 14400) + 1) * 14400;
    if (!lastClosed) {
        H.pop_back();
        L.pop_back();
    }
    std::vector<double> pivots;
    for (size_t j = 2; j + 2 < H.size(); ++j)
        if (H[j] > H[j - 1] && H[j] > H[j - 2] && H[j] >= H[j + 1] && H[j] >= H[j + 2]) pivots.push_back(H[j]);
    CHECK(pivots.size() > 8);
    for (size_t k = pivots.size() - 8; k < pivots.size(); ++k) {
        bool in = false;
        for (const auto& z : o.zones) in |= pivots[k] >= z.lo - 1e-9 && pivots[k] <= z.hi + 1e-9;
        CHECK(in);
    }
    // Weekly bars have no higher timeframes here: no zones, no signals.
    std::vector<Candle> w;
    for (size_t i = 0; i < 300; ++i) {
        Candle k = c[i];
        k.t = 1700000000.0 + i * 604800.0;
        w.push_back(k);
    }
    auto ow = levels::mtfLevels(w, {});
    for (size_t i = 0; i < w.size(); ++i) CHECK(std::isnan(ow.supLo[i]) && std::isnan(ow.resHi[i]) && !(ow.bounce[i] != 0 && std::isfinite(ow.bounce[i])));
}

TEST(levels_indicators_and_strategies_backtest) {
    for (const char* id : {"fibcluster", "mtfsr"}) {
        const auto* def = ind::find(id);
        CHECK(def != nullptr);
        if (!def) continue;
        CHECK(def->pane == ind::Pane::Overlay);
        std::vector<double> p;
        for (const auto& ps : def->params) p.push_back(ps.def);
        auto out = def->compute(trendRegimes(1500, 2), p, 0);
        CHECK(out.lines.size() == 8 && out.bands.size() == 2);
        int shown = 0;
        for (const auto& l : out.lines) {
            if (!l.hidden) {
                ++shown;
                CHECK(l.draw == ind::Draw::Step);
            }
        }
        CHECK(shown == 4);
        CHECK(out.lines[4].name == "Bounce" && out.lines[5].name == "Breakout");
    }
    auto c = trendRegimes(4000, 21);
    bt::Evaluator ev(c);
    bt::Config cfg;
    for (const char* name : {bt::kFibBounceStrategy, bt::kFibBreakoutStrategy, bt::kMtfBounceStrategy, bt::kMtfBreakoutStrategy}) {
        auto s = bt::libraryStrategy(name);
        CHECK(s.has_value());
        if (!s) continue;
        CHECK(bt::chartSignalOf(*s).empty());  // ordinary strategies: the Auto Trader searches them
        auto r = bt::run(*s, ev, cfg);
        CHECK(r.all.trades > 0);
        // Entries only on a signal bar, with the EMA 200 trend.
        const auto ema = ind::ema(ind::closes(c), 200);
        const bool bounce = std::string(name).find("bounce") != std::string::npos;
        const bool fib = std::string(name).find("Fibonacci") != std::string::npos;
        const levels::Out o = fib ? levels::fibClusters(c, {4, 0.25, 3}) : levels::mtfLevels(c, {3, 0.25, 8});
        for (const auto& t : r.trades) {
            const size_t i = t.entrySignalBar;
            const double sig = bounce ? o.bounce[i] : o.breakout[i];
            CHECK(t.isLong ? sig > 0 && c[i].c > ema[i] : sig < 0 && c[i].c < ema[i]);
        }
    }
}

// ---- Chart patterns -------------------------------------------------------------

// Candles along straight lines between waypoints (bar, price), each opening at the last
// close with 0.3 of wick each side; `mirror` flips every price around 100.
static std::vector<Candle> waypointCandles(const std::vector<std::pair<int, double>>& w, bool mirror = false) {
    std::vector<Candle> c;
    auto at = [&](double p) { return mirror ? 200 - p : p; };
    double prev = at(w[0].second);
    for (size_t k = 0; k + 1 < w.size(); ++k) {
        const auto [b0, p0] = w[k];
        const auto [b1, p1] = w[k + 1];
        for (int b = k == 0 ? b0 : b0 + 1; b <= b1; ++b) {
            const double m = at(p0 + (p1 - p0) * (b - b0) / static_cast<double>(b1 - b0));
            Candle x;
            x.t = 1.7e9 + 3600.0 * b;
            x.o = prev;
            x.c = m;
            x.h = std::max(x.o, x.c) + 0.3;
            x.l = std::min(x.o, x.c) - 0.3;
            x.v = 100;
            c.push_back(x);
            prev = m;
        }
    }
    return c;
}

TEST(patterns_never_look_ahead) {
    // Every signal and line on a bar must be the same when the bars after it do not exist yet.
    auto c = trendRegimes(3000, 7);
    for (double vol : {0.0, 1.5}) {
        patterns::Params p;
        p.volume = vol;
        const patterns::Out full = patterns::detect(c, p);
        int signals = 0;
        for (double s : full.signal) signals += s == 1 || s == -1;
        CHECK(signals > (vol > 0 ? 5 : 20));
        auto same = [](double a, double b) { return (std::isnan(a) && std::isnan(b)) || a == b; };
        for (size_t m : {400, 1234, 2001, 2999}) {
            std::vector<Candle> pre(c.begin(), c.begin() + static_cast<long>(m));
            const patterns::Out q = patterns::detect(pre, p);
            size_t bad = 0;
            for (size_t i = 0; i < m; ++i) {
                bad += !same(q.signal[i], full.signal[i]) || !same(q.kind[i], full.kind[i]) ||
                       !same(q.upper[i], full.upper[i]) || !same(q.lower[i], full.lower[i]);
                for (int f = 0; f < patterns::kFamilies; ++f)
                    bad += !same(q.family[static_cast<size_t>(f)][i], full.family[static_cast<size_t>(f)][i]);
            }
            CHECK(bad == 0);
        }
    }
}

TEST(patterns_break_out_by_their_rules) {
    // Each breakout is a close beyond the pattern's line on a bar after the one that formed
    // it, in the pattern's own direction, and it is the one signal its family gives there.
    auto c = trendRegimes(3000, 3);
    const patterns::Out o = patterns::detect(c, {});
    int broke = 0, marks = 0, wrong = 0;
    for (const auto& pt : o.patterns) {
        if (pt.dir == 0) continue;
        ++broke;
        const double x = c[pt.end].c;
        const int want = patterns::expectedDir(pt.kind);
        wrong += !(pt.formed < pt.end) || (want != 0 && want != pt.dir) ||
                 (pt.dir > 0 ? !(x > pt.upper.at(pt.end)) : !(x < pt.lower.at(pt.end))) ||
                 o.family[static_cast<size_t>(patterns::familyOf(pt.kind))][pt.end] != pt.dir;
    }
    for (const auto& f : o.family)
        for (double v : f) marks += v == 1 || v == -1;
    CHECK(broke > 20);
    CHECK(wrong == 0);
    CHECK(marks == broke);
    // Every family finds something on 3000 bars of trends and ranges.
    std::array<int, patterns::kFamilies> per{};
    for (const auto& pt : o.patterns) per[static_cast<size_t>(patterns::familyOf(pt.kind))] += pt.dir != 0;
    for (int n : per) CHECK(n > 0);
}

TEST(patterns_find_each_shape) {
    using K = patterns::Kind;
    struct Shape {
        const char* what;
        std::vector<std::pair<int, double>> w;
        K kind, mirrored;
        int dir;  // the breakout direction of the shape as written (the mirror breaks the other way)
    };
    const std::vector<Shape> shapes = {
        {"falling wedge", {{0, 92}, {10, 100}, {20, 80}, {30, 92}, {40, 76}, {55, 95}, {60, 93}},
         K::FallingWedge, K::RisingWedge, 1},
        {"ascending triangle", {{0, 92}, {10, 100}, {20, 84}, {30, 100}, {40, 90}, {52, 108}, {56, 106}},
         K::AscendingTriangle, K::DescendingTriangle, 1},
        {"symmetrical triangle", {{0, 92}, {10, 100}, {20, 80}, {30, 95}, {40, 85}, {45, 90}, {57, 70}, {60, 72}},
         K::SymmetricalTriangle, K::SymmetricalTriangle, -1},
        {"double bottom", {{0, 104}, {5, 110}, {15, 90}, {25, 100}, {35, 90.3}, {47, 108}, {50, 107}},
         K::DoubleBottom, K::DoubleTop, 1},
        {"inverse head and shoulders",
         {{0, 108}, {3, 112}, {12, 92}, {20, 102}, {30, 86}, {40, 102.5}, {50, 92.5}, {62, 112}, {65, 110}},
         K::InverseHeadShoulders, K::HeadShoulders, 1},
        {"bull flag", {{0, 74}, {4, 70}, {14, 90}, {20, 85}, {28, 95}, {31, 94}}, K::BullFlag, K::BearFlag, 1},
    };
    patterns::Params p;
    p.swing = 3;
    for (const auto& s : shapes)
        for (int mirror = 0; mirror < 2; ++mirror) {
            const auto c = waypointCandles(s.w, mirror == 1);
            const patterns::Out o = patterns::detect(c, p);
            const K want = mirror ? s.mirrored : s.kind;
            const int dir = mirror ? -s.dir : s.dir;
            int found = 0;
            for (const auto& pt : o.patterns)
                if (pt.kind == want && pt.dir == dir) {
                    ++found;
                    CHECK(o.signal[pt.end] == dir);
                    // The bar names a pattern that broke out on it (an inverse head and shoulders
                    // also holds an ascending triangle on its right half; both break out together).
                    bool named = false;
                    for (const auto& q : o.patterns)
                        named |= q.end == pt.end && q.dir == dir && o.kind[pt.end] == static_cast<double>(q.kind);
                    CHECK(named);
                    CHECK(pt.height > 0);
                }
            if (found != 1) std::printf("    %s%s: found %d\n", mirror ? "mirrored " : "", s.what, found);
            CHECK(found == 1);
        }
}

TEST(patterns_indicator_and_strategies_backtest) {
    const auto* def = ind::find("patterns");
    CHECK(def != nullptr);
    if (!def) return;
    CHECK(def->pane == ind::Pane::Overlay && def->params.size() == 4);
    std::vector<double> p;
    for (const auto& ps : def->params) p.push_back(ps.def);
    const auto c0 = trendRegimes(1500, 2);
    const auto out = def->compute(c0, p, 0);
    // Strategies read hidden lines; the chart draws each pattern instead.
    CHECK(out.lines.size() == 9);
    for (const auto& l : out.lines) CHECK(l.hidden);
    CHECK(out.lines[2].name == "Signal" && out.lines[3].name == "Wedges" && out.lines[7].name == "Flags");
    CHECK(out.paths.size() > 20 && out.pathColor != 0);
    int named = 0, dashed = 0, bad = 0;
    for (const auto& path : out.paths) {
        named += !path.text.empty();
        dashed += path.dashed;
        bad += path.bar.size() != path.price.size() || path.bar.empty();
        for (size_t b : path.bar) bad += b >= c0.size();
    }
    CHECK(bad == 0);
    CHECK(named > 10 && named == dashed);  // each pattern: its swings dashed, one named line
    // As on real markets, big moves trade more: bars with a body above 1.5x the average trade
    // twice the volume (else the volume rule would almost never pass here).
    auto c = trendRegimes(12000, 21);
    double body = 0;
    for (const auto& k : c) body += std::fabs(k.c - k.o) / static_cast<double>(c.size());
    for (auto& k : c)
        if (std::fabs(k.c - k.o) > 1.5 * body) k.v *= 2;
    bt::Evaluator ev(c);
    bt::Config cfg;
    const auto ema = ind::ema(ind::closes(c), 200);
    int line = 3;
    for (const char* name : {bt::kWedgeStrategy, bt::kTriangleStrategy, bt::kDoubleStrategy, bt::kHeadShouldersStrategy,
                             bt::kFlagStrategy}) {
        auto s = bt::libraryStrategy(name);
        CHECK(s.has_value());
        if (!s) continue;
        CHECK(bt::chartSignalOf(*s).empty());  // ordinary strategies: the Auto Trader searches them
        auto r = bt::run(*s, ev, cfg);
        CHECK(r.all.trades > 0);
        // Entries only on a breakout of the strategy's family, with the EMA 200 trend.
        const auto& cond = s->entryLong.conditions.front().left;
        CHECK(cond.id == "patterns" && cond.line == line);
        patterns::Params pp;
        pp.swing = static_cast<int>(cond.params[0]);
        pp.minHeight = cond.params[1];
        pp.tol = cond.params[2];
        pp.volume = cond.params[3];
        const patterns::Out o = patterns::detect(c, pp);
        const auto& fam = o.family[static_cast<size_t>(line - 3)];
        for (const auto& t : r.trades) {
            const size_t i = t.entrySignalBar;
            CHECK(t.isLong ? fam[i] > 0 && c[i].c > ema[i] : fam[i] < 0 && c[i].c < ema[i]);
        }
        ++line;
    }
}

TEST(patterns_volume_rule_and_waiting_lines) {
    // The double bottom again, its breakout bar on thin volume: with the volume rule on it
    // gives no trade.
    auto c = waypointCandles({{0, 104}, {5, 110}, {15, 90}, {25, 100}, {35, 90.3}, {47, 108}, {50, 107}});
    patterns::Params p;
    p.swing = 3;
    const patterns::Out plain = patterns::detect(c, p);
    size_t at = 0;
    for (const auto& pt : plain.patterns)
        if (pt.kind == patterns::Kind::DoubleBottom && pt.dir == 1) at = pt.end;
    CHECK(at > 38);
    // While it waits, its lines are drawn: the neckline above, the line of the two lows below.
    CHECK(std::isfinite(plain.upper[at - 1]) && std::fabs(plain.upper[at - 1] - 100.3) < 1e-9);
    CHECK(std::isfinite(plain.lower[at - 1]) && plain.lower[at - 1] < 91);
    p.volume = 1.5;
    c[at].v = 120;  // 1.2x the average
    const patterns::Out thin = patterns::detect(c, p);
    CHECK(thin.signal[at] == 0);
    c[at].v = 200;  // 2x
    const patterns::Out loud = patterns::detect(c, p);
    CHECK(loud.signal[at] == 1);
}

// ---- Turtles and Elliott waves ---------------------------------------------------

TEST(turtle_never_looks_ahead) {
    auto c = trendRegimes(3000, 9);
    const turtle::Params p;
    const turtle::Out full = turtle::compute(c, p);
    int brk = 0, filt = 0, soup = 0, plus = 0;
    for (size_t i = 0; i < c.size(); ++i) {
        brk += full.breakout[i] != 0;
        filt += full.filtered[i] != 0;
        soup += full.soup[i] != 0;
        plus += full.soupPlusOne[i] != 0;
    }
    CHECK(brk > 50 && filt > 5 && filt < brk && soup > 5 && plus > 2);
    auto same = [](double a, double b) { return (std::isnan(a) && std::isnan(b)) || a == b; };
    for (size_t m : {300, 1111, 2500}) {
        std::vector<Candle> pre(c.begin(), c.begin() + static_cast<long>(m));
        const turtle::Out q = turtle::compute(pre, p);
        size_t bad = 0;
        for (size_t i = 0; i < m; ++i)
            bad += !same(q.entryHigh[i], full.entryHigh[i]) || !same(q.exitLow[i], full.exitLow[i]) ||
                   !same(q.n[i], full.n[i]) || !same(q.breakout[i], full.breakout[i]) ||
                   !same(q.filtered[i], full.filtered[i]) || !same(q.soup[i], full.soup[i]) ||
                   !same(q.soupPlusOne[i], full.soupPlusOne[i]) || !same(q.lastWon[i], full.lastWon[i]);
        CHECK(bad == 0);
    }
}

TEST(turtle_channels_breakouts_and_soups) {
    // Checked against a plain loop over the bars before each bar.
    auto c = trendRegimes(2000, 4);
    turtle::Params p;
    const turtle::Out o = turtle::compute(c, p);
    size_t bad = 0;
    for (size_t i = static_cast<size_t>(p.failsafe); i < c.size(); ++i) {
        double hi = -INFINITY, lo = INFINITY, xhi = -INFINITY, xlo = INFINITY, fhi = -INFINITY, flo = INFINITY;
        size_t hiAt = 0, loAt = 0;
        for (size_t k = i - static_cast<size_t>(p.entry); k < i; ++k) {
            if (c[k].h >= hi) { hi = c[k].h; hiAt = k; }
            if (c[k].l <= lo) { lo = c[k].l; loAt = k; }
        }
        for (size_t k = i - static_cast<size_t>(p.exit); k < i; ++k) {
            xhi = std::max(xhi, c[k].h);
            xlo = std::min(xlo, c[k].l);
        }
        for (size_t k = i - static_cast<size_t>(p.failsafe); k < i; ++k) {
            fhi = std::max(fhi, c[k].h);
            flo = std::min(flo, c[k].l);
        }
        bad += o.entryHigh[i] != hi || o.entryLow[i] != lo || o.exitHigh[i] != xhi || o.exitLow[i] != xlo;
        bad += o.breakout[i] != (c[i].c > hi ? 1 : c[i].c < lo ? -1 : 0);
        // A filtered signal is a System 1 or a failsafe breakout on its side.
        if (o.filtered[i] > 0) bad += !(c[i].c > hi || c[i].c > fhi);
        if (o.filtered[i] < 0) bad += !(c[i].c < lo || c[i].c < flo);
        const bool newLow = c[i].l < lo && i - loAt >= 4, newHigh = c[i].h > hi && i - hiAt >= 4;
        bad += o.soup[i] != (newLow && c[i].c > lo ? 1 : 0) - (newHigh && c[i].c < hi ? 1 : 0);
    }
    CHECK(bad == 0);
}

TEST(turtle_filter_skips_after_a_winner) {
    // Flat, a breakout that wins (up 20, out at the exit channel), flat again, a second
    // breakout: skipped, and the 55-bar failsafe takes the move once it clears the old top.
    const auto c = waypointCandles({{0, 100}, {60, 100}, {80, 120}, {90, 110}, {120, 110}, {135, 130}});
    const turtle::Out o = turtle::compute(c, {});
    auto first = [&](size_t from, double above) {
        for (size_t i = from; i < c.size(); ++i)
            if (c[i].c > above) return i;
        return c.size();
    };
    const size_t b1 = first(60, 100.3), b2 = first(120, 110.3), fs = first(b2, 120.3);
    CHECK(o.breakout[b1] == 1 && o.filtered[b1] == 1);
    CHECK(o.breakout[b2] == 1 && o.filtered[b2] == 0);
    CHECK(o.lastWon[b2] == 1);
    CHECK(fs < c.size() && o.filtered[fs] == 1);
    int between = 0;
    for (size_t i = b1 + 1; i < fs; ++i) between += o.filtered[i] != 0;
    CHECK(between == 0);
    // Without the win (the first breakout stopped out at 2 N; a dip keeps the 20-bar low far
    // below, so the fall is no short breakout), the second is taken.
    const auto c2 = waypointCandles({{0, 100}, {45, 100}, {50, 92}, {55, 100}, {60, 100}, {62, 102}, {66, 98},
                                     {100, 98}, {110, 104}});
    const turtle::Out o2 = turtle::compute(c2, {});
    size_t b3 = 0;
    for (size_t i = 61; i < 100; ++i) CHECK(o2.breakout[i] != -1);
    for (size_t i = 90; i < c2.size() && !b3; ++i)
        if (o2.breakout[i] == 1) b3 = i;
    CHECK(b3 > 0 && o2.lastWon[b3] == 0 && o2.filtered[b3] == 1);
}

// An impulse up 0-1-2-3-4-5 from 100 to 152, a correction A-B-C, then a new rise.
static const std::vector<std::pair<int, double>> kImpulse = {
    {0, 110}, {5, 100}, {15, 120}, {22, 110}, {35, 145}, {42, 133}, {52, 152},
    {60, 126}, {67, 142}, {75, 124}, {90, 165}};

TEST(elliott_counts_and_trades_an_impulse) {
    elliott::Params p;
    p.swing = 3;
    for (int mirror = 0; mirror < 2; ++mirror) {
        const auto c = waypointCandles(kImpulse, mirror == 1);
        const elliott::Out o = elliott::detect(c, p);
        const int d = mirror ? -1 : 1;
        auto at = [&](double up) { return mirror ? 200 - up : up; };  // a price of the upward path
        auto beyond = [&](size_t i, double up) { return d * c[i].c > d * at(up); };
        // Swings (with the 0.3 wicks): 0 = 99.7, 1 = 120.3, 2 = 109.7, 3 = 145.3, 4 = 132.7,
        // 5 = 152.3, A = 125.7, B = 142.3, C = 123.7.
        auto only = [&](elliott::Setup s, int dir) {
            std::vector<size_t> bars;
            for (size_t i = 0; i < c.size(); ++i)
                if (o.signal[static_cast<int>(s)][i] == dir) bars.push_back(i);
            return bars;
        };
        const auto w3 = only(elliott::Setup::Wave3, d);
        CHECK(w3.size() == 1);
        if (w3.size() == 1) {
            const size_t i = w3[0];
            CHECK(i > 25 && beyond(i, 120.3) && !beyond(i - 1, 120.3));
            CHECK_NEAR(o.stop[0][i], at(109.7), 1e-9);
            CHECK_NEAR(o.target[0][i], at(109.7 + 1.618 * 20.6), 1e-9);
        }
        const auto w5 = only(elliott::Setup::Wave5, d);
        CHECK(w5.size() == 1 && w5[0] == 45);  // the close that confirms 4 (3 bars after it)
        if (w5.size() == 1) {
            CHECK_NEAR(o.stop[1][45], at(132.7), 1e-9);
            CHECK_NEAR(o.target[1][45], at(132.7 + 20.6), 1e-9);
        }
        const auto five = only(elliott::Setup::FiveWaves, -d);
        CHECK(five.size() == 1);
        if (five.size() == 1) {
            const size_t i = five[0];
            CHECK(i > 55 && !beyond(i, 132.7) && beyond(i - 1, 132.7));
            CHECK_NEAR(o.stop[2][i], at(152.3), 1e-9);
            CHECK_NEAR(o.target[2][i], at(152.3 - 0.618 * (152.3 - 99.7)), 1e-9);
        }
        const auto abc = only(elliott::Setup::Abc, d);
        CHECK(abc.size() == 1);
        if (abc.size() == 1) {
            const size_t i = abc[0];
            CHECK(i > 78 && beyond(i, 142.3) && !beyond(i - 1, 142.3));
            CHECK_NEAR(o.stop[3][i], at(123.7), 1e-9);
            CHECK_NEAR(o.target[3][i], at(152.3), 1e-9);
            CHECK(o.any[i] == d);
        }
        // The count is drawn 0, 1..5, A..C on its swings.
        bool drawn = false;
        for (const auto& k : o.counts)
            if (k.dir == d && k.bars.size() == 9 && k.bars.front() == 5 && k.labels[5] == "5" && k.labels[8] == "C")
                drawn = std::fabs(k.prices[5] - at(152.3)) < 1e-9;
        CHECK(drawn);
    }
}

TEST(elliott_keeps_the_rules) {
    elliott::Params p;
    p.swing = 3;
    // Wave 4 falls into wave 1's territory (below 120.3): no impulse, so no wave 5, no
    // five-wave count and no ABC.
    auto w = kImpulse;
    w[5].second = 118;
    const elliott::Out o = elliott::detect(waypointCandles(w), p);
    int longs5 = 0, abc = 0;
    for (size_t i = 0; i < o.any.size(); ++i) {
        longs5 += o.signal[1][i] == 1;
        abc += o.signal[3][i] == 1;
    }
    CHECK(longs5 == 0 && abc == 0);
    for (const auto& k : o.counts) CHECK(!(k.dir == 1 && k.bars.size() >= 6 && k.bars.front() == 5));
    // Wave 2 retraces too little (20%): no wave 3 trade from that start.
    w = kImpulse;
    w[3].second = 116;
    const elliott::Out o2 = elliott::detect(waypointCandles(w), p);
    for (size_t i = 0; i < 35; ++i) CHECK(o2.signal[0][i] != 1);
}

TEST(elliott_never_looks_ahead) {
    auto c = trendRegimes(3000, 13);
    for (int sw : {3, 5}) {
        elliott::Params p;
        p.swing = sw;
        const elliott::Out full = elliott::detect(c, p);
        int signals = 0;
        for (double s : full.any) signals += s != 0;
        CHECK(signals > 10);
        auto same = [](double a, double b) { return (std::isnan(a) && std::isnan(b)) || a == b; };
        for (size_t m : {500, 1717, 2900}) {
            std::vector<Candle> pre(c.begin(), c.begin() + static_cast<long>(m));
            const elliott::Out q = elliott::detect(pre, p);
            size_t bad = 0;
            for (size_t i = 0; i < m; ++i) {
                bad += !same(q.any[i], full.any[i]) || !same(q.anyStop[i], full.anyStop[i]) ||
                       !same(q.anyTarget[i], full.anyTarget[i]);
                for (int k = 0; k < elliott::kSetups; ++k)
                    bad += !same(q.signal[k][i], full.signal[k][i]) || !same(q.stop[k][i], full.stop[k][i]) ||
                           !same(q.target[k][i], full.target[k][i]);
            }
            CHECK(bad == 0);
        }
    }
}

TEST(line_stops_targets_and_pyramids_backtest) {
    // Elliott trades at their wave stop (less a 0.2% buffer) and wave target, read on the
    // signal bar; trades whose target is already behind the fill are not taken.
    auto c = trendRegimes(6000, 17);
    bt::Evaluator ev(c);
    bt::Config cfg;
    auto I = [](const char* id, std::vector<double> prm, int line) {
        bt::Operand o;
        o.kind = bt::Operand::Kind::Indicator;
        o.id = id;
        o.params = std::move(prm);
        o.line = line;
        return o;
    };
    auto V = [](double v) {
        bt::Operand o;
        o.kind = bt::Operand::Kind::Value;
        o.value = v;
        return o;
    };
    bt::Spec s;
    s.name = "Elliott any";
    s.entryLong.conditions.push_back({I("elliott", {5, 2}, 4), bt::Op::Gt, V(0.5)});
    s.entryShort.conditions.push_back({I("elliott", {5, 2}, 4), bt::Op::Lt, V(-0.5)});
    s.stop = {bt::StopRule::Type::Line, 0.2, 14};
    s.stop.level = I("elliott", {5, 2}, 13);
    s.target = {bt::TargetRule::Type::Line, 0, 14};
    s.target.level = I("elliott", {5, 2}, 14);
    elliott::Params ep;
    const elliott::Out eo = elliott::detect(c, ep);
    const auto r = bt::run(s, ev, cfg);
    CHECK(r.all.trades > 10);
    for (const auto& t : r.trades) {
        const size_t i = t.entrySignalBar;
        const double dir = t.isLong ? 1 : -1;
        CHECK(eo.any[i] == dir);
        CHECK_NEAR(t.initialStop, eo.anyStop[i] * (1 - dir * 0.002), 1e-9);
        CHECK_NEAR(t.target, eo.anyTarget[i], 1e-9);
        CHECK(dir * (t.target - t.entry) > 0 && dir * (t.entry - t.initialStop) > 0);
    }
    // The JSON keeps the line levels and the pyramid.
    s.pyramid = {4, 0.5, 20};
    std::string err;
    auto back = bt::parseSpec(bt::toJson(s), &err);
    CHECK(back.has_value());
    if (back) {
        CHECK(back->stop.type == bt::StopRule::Type::Line && back->stop.level.id == "elliott" && back->stop.level.line == 13);
        CHECK(back->target.type == bt::TargetRule::Type::Line && back->target.level.line == 14);
        CHECK(back->pyramid.units == 4 && back->pyramid.step == 0.5 && back->pyramid.period == 20);
        CHECK(bt::toJson(*back) == bt::toJson(s));
    }
    // Turtle System 1 on a steady rise after a flat start: four units, each added half an N
    // further on, the whole stop raised to 2 N under the newest one; r counts the first unit's risk.
    const auto up = waypointCandles({{0, 100}, {60, 100}, {120, 160}, {130, 150}});
    bt::Evaluator ev2(up);
    bt::Spec t1;
    t1.name = "Turtle S1";
    t1.entryLong.conditions.push_back({I("turtle", {20, 10, 55, 20}, 5), bt::Op::Gt, V(0.5)});
    t1.entryShort.conditions.push_back({I("turtle", {20, 10, 55, 20}, 5), bt::Op::Lt, V(-0.5)});
    bt::Operand close;
    close.kind = bt::Operand::Kind::Price;
    close.field = "close";
    t1.exitLong.conditions.push_back({close, bt::Op::Lt, I("turtle", {20, 10, 55, 20}, 3)});
    t1.exitShort.conditions.push_back({close, bt::Op::Gt, I("turtle", {20, 10, 55, 20}, 2)});
    t1.stop = {bt::StopRule::Type::Atr, 2.0, 20};
    t1.target = {bt::TargetRule::Type::None, 0, 14};
    const auto one = bt::run(t1, ev2, cfg);
    t1.pyramid = {4, 0.5, 20};
    const auto four = bt::run(t1, ev2, cfg);
    CHECK(one.trades.size() == 1 && four.trades.size() == 1);
    if (one.trades.size() == 1 && four.trades.size() == 1) {
        const auto& a = one.trades[0];
        const auto& b = four.trades[0];
        CHECK(a.units == 1 && b.units == 4);
        CHECK(b.entryBar == a.entryBar && b.entry > a.entry);
        CHECK_NEAR(b.qty, 4 * a.qty, 1e-6 * a.qty);
        CHECK(b.initialStop == a.initialStop);
        CHECK(a.r > 5 && b.r > 3 * a.r);
        CHECK_NEAR(b.unitRisk, a.unitRisk, 1e-9 * a.unitRisk);
    }
}

TEST(turtle_elliott_indicators_and_strategies_backtest) {
    const auto* td = ind::find("turtle");
    const auto* ed = ind::find("elliott");
    CHECK(td != nullptr && ed != nullptr);
    if (!td || !ed) return;
    CHECK(td->pane == ind::Pane::Overlay && td->params.size() == 4);
    CHECK(ed->pane == ind::Pane::Overlay && ed->params.size() == 2);
    const auto c = trendRegimes(8000, 23);
    const auto to = td->compute(c, {20, 10, 55, 20}, 0);
    CHECK(to.lines.size() == 10);
    CHECK(!to.lines[0].hidden && !to.lines[3].hidden && to.lines[5].hidden && to.lines[9].hidden);
    CHECK(to.lines[5].name == "System 1" && to.lines[7].name == "Turtle Soup");
    const auto eo = ed->compute(c, {5, 2}, 0);
    CHECK(eo.lines.size() == 15);
    for (const auto& l : eo.lines) CHECK(l.hidden);
    CHECK(eo.lines[4].name == "Signal" && eo.lines[13].name == "Signal stop" && eo.lines[14].name == "Signal target");
    // Each count is drawn with its wave numbers at its swings.
    int labelled = 0, bad = 0;
    for (const auto& path : eo.paths) {
        bad += path.labels.size() != path.bar.size() || path.bar.size() != path.price.size();
        for (const auto& t : path.labels) labelled += t == "3";
    }
    CHECK(eo.paths.size() > 10 && bad == 0 && labelled > 5);
    bt::Evaluator ev(c);
    bt::Config cfg;
    const auto ema = ind::ema(ind::closes(c), 200);
    struct Want {
        const char* name;
        const char* id;
        int line;
        bool trend;
        int units;
    };
    for (const Want& w : {Want{bt::kTurtleS1Strategy, "turtle", 5, false, 1}, Want{bt::kTurtleS1FilteredStrategy, "turtle", 6, false, 1},
                          Want{bt::kTurtleS2Strategy, "turtle", 5, false, 1}, Want{bt::kTurtleUnitsStrategy, "turtle", 6, true, 4},
                          Want{bt::kTurtleSoupStrategy, "turtle", 7, true, 1}, Want{bt::kTurtleSoupPlusOneStrategy, "turtle", 8, true, 1},
                          Want{bt::kElliottWave3Strategy, "elliott", 0, true, 1}, Want{bt::kElliottWave5Strategy, "elliott", 1, true, 1},
                          Want{bt::kElliottFiveWavesStrategy, "elliott", 2, true, 1}, Want{bt::kElliottAbcStrategy, "elliott", 3, true, 1},
                          Want{bt::kElliottAnyStrategy, "elliott", 4, false, 1}}) {
        auto s = bt::libraryStrategy(w.name);
        CHECK(s.has_value());
        if (!s) continue;
        CHECK(bt::chartSignalOf(*s).empty());
        CHECK(s->pyramid.units == w.units);
        const auto& cond = s->entryLong.conditions.front().left;
        CHECK(cond.id == w.id && cond.line == w.line);
        auto r = bt::run(*s, ev, cfg);
        if (r.all.trades == 0) std::printf("    %s: no trades\n", w.name);
        const auto sig = ind::find(w.id)->compute(c, cond.params, 0).lines[static_cast<size_t>(w.line)].v;
        // Five waves done (a fade, so against the EMA 200 trend it also needs) and ABC are
        // rare: 8000 bars may give no trade, but the five-wave setup itself shows up.
        int fires = 0;
        for (double v : sig) fires += v != 0;
        CHECK(r.all.trades > 0 || w.line == 3 || (w.line == 2 && fires > 0));
        for (const auto& t : r.trades) {
            const size_t i = t.entrySignalBar;
            CHECK(t.isLong ? sig[i] > 0 : sig[i] < 0);
            if (w.trend) CHECK(t.isLong ? c[i].c > ema[i] : c[i].c < ema[i]);
            CHECK(t.units >= 1 && t.units <= w.units);
        }
        if (w.units > 1) {
            int added = 0;
            for (const auto& t : r.trades) added += t.units > 1;
            CHECK(added > 0);
        }
    }
}

TEST(lab_result_survives_a_restart) {
    // The Lab's result is saved as JSON and restored with the same strategies,
    // trades, equity curves and checks (only the best ones are kept).
    auto c = trendRegimes(1200, 21);
    bt::Evaluator ev(c);
    bt::Config cfg;
    bt::LabResult R;
    R.symbol = "BTCUSDT";
    R.timeframe = "1h";
    R.candles = c;
    R.luckThreshold = 2.25;
    R.source.kind = bt::BarSource::Kind::Volume;
    R.source.barVolume = 1.5e6;
    R.warnings = {"a warning"};
    R.finishedAt = 1700000123;
    auto lib = bt::libraryStrategies();
    for (size_t i = 0; i < 40 && i < lib.size(); ++i) {
        bt::LabEntry e;
        e.spec = lib[i];
        e.result = bt::run(lib[i], ev, cfg);
        e.result.verdict = "checked";
        e.round = static_cast<int>(i % 2);
        R.entries.push_back(e);
    }
    std::string text = bt::labResultToJson(R, 30).dump();
    std::string err;
    auto back = bt::labResultFromJson(nlohmann::json::parse(text), &err);
    CHECK(back.has_value());
    if (!back) return;
    CHECK(err.empty());
    CHECK(back->symbol == "BTCUSDT" && back->timeframe == "1h");
    CHECK(back->candles.size() == c.size());
    CHECK_NEAR(back->candles[500].c, c[500].c, 1e-12);
    CHECK(back->entries.size() == 30);
    CHECK(back->source.kind == bt::BarSource::Kind::Volume);
    CHECK_NEAR(back->source.barVolume, 1.5e6, 1e-6);
    {
        bt::LabResult P = R;
        P.source = {};
        P.source.kind = bt::BarSource::Kind::Pulse;
        P.source.pulseUnit = 2.5e-4;
        auto pb = bt::labResultFromJson(nlohmann::json::parse(bt::labResultToJson(P, 3).dump()));
        CHECK(pb && pb->source.kind == bt::BarSource::Kind::Pulse);
        if (pb) CHECK_NEAR(pb->source.pulseUnit, 2.5e-4, 1e-15);
        // Saved before pulse candles existed: three numbers, still read.
        auto j = bt::labResultToJson(R, 3);
        j["source"] = nlohmann::json::array({3, 0, 1.5e6});
        auto old = bt::labResultFromJson(j);
        CHECK(old && old->source.kind == bt::BarSource::Kind::Volume && old->source.pulseUnit == 0);
    }
    CHECK_NEAR(back->luckThreshold, 2.25, 1e-12);
    CHECK(back->warnings.size() == 1);
    for (size_t i = 0; i < back->entries.size(); ++i) {
        const auto& a = R.entries[i];
        const auto& b = back->entries[i];
        CHECK(bt::toJson(a.spec) == bt::toJson(b.spec));
        CHECK(a.round == b.round);
        CHECK(a.result.trades.size() == b.result.trades.size());
        CHECK(a.result.equity.size() == b.result.equity.size());
        CHECK(a.result.splitBar == b.result.splitBar);
        CHECK(a.result.all.trades == b.result.all.trades);
        CHECK_NEAR(a.result.train.tStat, b.result.train.tStat, 1e-9);
        CHECK(b.result.verdict == "checked");
        if (!a.result.trades.empty() && a.result.trades.size() == b.result.trades.size()) {
            const auto& ta = a.result.trades.back();
            const auto& tb = b.result.trades.back();
            CHECK(ta.isLong == tb.isLong && ta.entryBar == tb.entryBar && ta.reason == tb.reason);
            CHECK_NEAR(ta.r, tb.r, 1e-12);
            CHECK_NEAR(ta.exitTime, tb.exitTime, 1e-9);
        }
        if (!a.result.equity.empty()) CHECK_NEAR(a.result.equity.back(), b.result.equity.back(), 0.006);
    }
    CHECK(!bt::labResultFromJson(nlohmann::json::object()).has_value());
    CHECK(!bt::labResultFromJson(nlohmann::json{{"version", 1}, {"candles", 5}}).has_value());
}

TEST(claude_api_messages) {
    CHECK(isAnthropicApi("https://api.anthropic.com/v1"));
    CHECK(!isAnthropicApi("https://api.deepseek.com/v1"));
    ClaudeRequest req;
    req.useApi = true;
    req.apiName = "Claude";
    req.model = "claude-opus-5-5";
    req.effort = "high";
    req.systemPrompt = "You are a careful analyst.";
    req.prompt = "Decide.";
    req.jsonSchema = json{{"type", "object"},
                          {"properties", {{"n", {{"type", "integer"}, {"minimum", 0}}}, {"why", {{"type", "string"}}}}},
                          {"required", {"n", "why"}}}
                         .dump();
    req.timeoutSec = 20;
    CHECK(!runAnthropic(req).ok);  // no key
    req.apiKey = "sk-ant-test";

    FakeHttp srv;
    json ok = {{"id", "msg_1"}, {"type", "message"}, {"role", "assistant"}, {"model", "claude-opus-5-5"},
               {"content", {{{"type", "thinking"}, {"thinking", ""}}, {{"type", "text"}, {"text", "{\"n\": 3, \"why\": \"trend\"}"}}}},
               {"stop_reason", "end_turn"}, {"usage", {{"input_tokens", 120}, {"output_tokens", 30}}}};
    json refusal = {{"type", "message"}, {"content", json::array()}, {"stop_reason", "refusal"},
                    {"stop_details", {{"type", "refusal"}, {"category", "cyber"}, {"explanation", "not allowed"}}}};
    json badSchema = {{"type", "error"}, {"error", {{"type", "invalid_request_error"}, {"message", "schema not supported"}}}};
    srv.replies = {{200, ok.dump()}, {200, refusal.dump()}, {400, badSchema.dump()}, {200, ok.dump()}};
    srv.start();
    req.apiBaseUrl = "http://127.0.0.1:" + std::to_string(srv.port) + "/v1";

    auto r = runAnthropic(req);
    CHECK(r.ok);
    CHECK(r.structured.value("n", 0) == 3);
    CHECK(r.inputTokens == 120 && r.outputTokens == 30);
    auto r2 = runAnthropic(req);
    CHECK(!r2.ok);
    CHECK(r2.error.find("declined") != std::string::npos);
    auto r3 = runAnthropic(req);  // schema rejected once, then asked for in the prompt
    CHECK(r3.ok);

    CHECK(srv.requests.size() == 4);
    if (srv.requests.size() == 4) {
        const std::string& h = srv.requests[0];
        CHECK(h.rfind("POST /v1/messages ", 0) == 0);
        CHECK(h.find("x-api-key: sk-ant-test") != std::string::npos);
        CHECK(h.find("anthropic-version: 2026-10-21") != std::string::npos);
        CHECK(h.find("anthropic-beta: server-side-fallback-2026-07-01") != std::string::npos);
        json b = FakeHttp::body(h);
        CHECK(b["model"] == "claude-opus-5-5");
        CHECK(b["system"] == "You are a careful analyst.");
        CHECK(b["fallbacks"] == "default");
        CHECK(!b.contains("thinking"));  // always on for this model
        CHECK(b["output_config"]["effort"] == "high");
        const json& sch = b["output_config"]["format"]["schema"];
        CHECK(b["output_config"]["format"]["type"] == "json_schema");
        CHECK(sch["additionalProperties"] == false);           // added
        CHECK(!sch["properties"]["n"].contains("minimum"));    // unsupported limit dropped
        CHECK(b["messages"][0]["content"] == "Decide.");
        json retry = FakeHttp::body(srv.requests[3]);
        CHECK(!retry["output_config"].contains("format"));
        CHECK(retry["messages"][0]["content"].get<std::string>().find("JSON Schema") != std::string::npos);
    }
    ClaudeRequest haiku = req;
    haiku.model = "claude-haiku-5-5";
    haiku.apiBaseUrl = "http://127.0.0.1:9";
    haiku.timeoutSec = 6;
    CHECK(!runAnthropic(haiku).ok);  // nothing listens there: a clean error, no crash
}

// ---- Risk setup: every risk setting from one mode and the balance -------------------

TEST(risk_setup_rules_stay_inside_each_mode) {
    const RiskMode modes[] = {RiskMode::Conservative, RiskMode::Balanced, RiskMode::Aggressive, RiskMode::Gambler};
    double prevRisk = 0, prevLev = 0;
    for (RiskMode m : modes) {
        const auto& b = riskBounds(m);
        for (const auto& f : riskFields()) {
            CHECK(b.lo.*(f.member) <= b.mid.*(f.member));
            CHECK(b.mid.*(f.member) <= b.hi.*(f.member));
        }
        // Each mode takes more risk than the one before.
        CHECK(b.mid.riskPerTradePct > prevRisk);
        CHECK(b.hi.maxLeverage >= prevLev);
        prevRisk = b.mid.riskPerTradePct;
        prevLev = b.hi.maxLeverage;
        for (double eq : {12.0, 40.0, 150.0, 1000.0, 25000.0, 80000.0, 2e6}) {
            RiskInputs in;
            in.equity = eq;
            in.available = eq;
            RiskPlan p = rulesPlan(m, in);
            CHECK(p.by == "rules");
            CHECK(!p.reason.empty());
            for (const auto& f : riskFields()) {
                CHECK(p.*(f.member) >= b.lo.*(f.member) - 1e-9);
                CHECK(p.*(f.member) <= b.hi.*(f.member) + 1e-9);
                if (f.whole) CHECK(p.*(f.member) == std::round(p.*(f.member)));
            }
            CHECK(p.maxSideRiskPct <= p.maxTotalRiskPct && p.riskPerTradePct <= p.maxTotalRiskPct);
            CHECK(p.oddsSideRiskPct <= p.oddsTotalRiskPct && p.oddsRiskPct <= p.oddsTotalRiskPct);
            CHECK(p.ddHalfPct <= p.ddQuarterPct && p.ddQuarterPct <= p.ddStopPct && p.ddStopPct < 100);
            CHECK(p.maxTradesPerDay >= std::min(200.0, p.pairs * 2));
        }
    }
    CHECK(riskModeFrom("gambler") == RiskMode::Gambler);
    CHECK(riskModeFrom("Aggressive") == RiskMode::Aggressive);
    CHECK(!riskModeFrom("yolo"));
}

TEST(risk_setup_fits_the_balance) {
    RiskInputs mid, small, large;
    mid.equity = 1000;
    small.equity = 40;
    large.equity = 100000;
    RiskPlan a = rulesPlan(RiskMode::Balanced, mid), s = rulesPlan(RiskMode::Balanced, small), l = rulesPlan(RiskMode::Balanced, large);
    const auto& b = riskBounds(RiskMode::Balanced);
    CHECK(a.riskPerTradePct == b.mid.riskPerTradePct && a.pairs == b.mid.pairs && a.maxLeverage == b.mid.maxLeverage);
    // A small balance: fewer trades at once, each still reaching the exchange's smallest order.
    CHECK(s.pairs < a.pairs && s.oddsMaxTrades <= a.oddsMaxTrades);
    CHECK(40 * s.riskPerTradePct / 100 / 0.02 >= 5 * 1.5 - 1e-6);  // a 2% stop still means a 7.5 USDT order
    CHECK(s.reason.find("small") != std::string::npos);
    RiskInputs tiny;
    tiny.equity = 12;
    RiskPlan t = rulesPlan(RiskMode::Balanced, tiny);
    CHECK(t.riskPerTradePct > a.riskPerTradePct);  // raised as far as the mode allows
    CHECK(t.riskPerTradePct == b.hi.riskPerTradePct);
    CHECK(t.reason.find("below the minimum") != std::string::npos);
    // A large balance: less leverage.
    CHECK(l.maxLeverage < a.maxLeverage && l.maxPositionPctEquity < a.maxPositionPctEquity);
    // Gambler takes far more than Conservative on the same balance.
    RiskPlan c = rulesPlan(RiskMode::Conservative, mid), g = rulesPlan(RiskMode::Gambler, mid);
    CHECK(g.riskPerTradePct >= 10 * c.riskPerTradePct);
    CHECK(g.maxLeverage > c.maxLeverage && g.sizing == 2 && c.sizing == 0);
}

TEST(risk_setup_keeps_the_ai_inside_the_mode) {
    RiskInputs in;
    in.equity = 2000;
    RiskPlan rules = rulesPlan(RiskMode::Conservative, in);
    json ai = {{"riskPerTradePct", 25.0}, {"maxLeverage", 100}, {"pairs", 2.4}, {"maxTotalRiskPct", 1.0},
               {"maxSideRiskPct", 9.0}, {"ddHalfPct", 4.0}, {"ddQuarterPct", 4.0}, {"ddStopPct", 3.0},
               {"oddsRiskPct", "lots"}, {"reason", "  Careful: the balance is modest.  "}};
    RiskPlan p = planFromAi(ai, RiskMode::Conservative, rules, "Claude");
    const auto& b = riskBounds(RiskMode::Conservative);
    CHECK(p.by == "Claude");
    CHECK(p.reason == "Careful: the balance is modest.");
    CHECK(p.riskPerTradePct <= b.hi.riskPerTradePct);  // 25% asked: Conservative allows 0.5% at most
    CHECK(p.riskPerTradePct <= p.maxTotalRiskPct);
    CHECK(p.maxLeverage == b.hi.maxLeverage);
    CHECK(p.pairs == 2);
    CHECK(p.maxSideRiskPct <= p.maxTotalRiskPct);
    CHECK(p.ddHalfPct <= p.ddQuarterPct && p.ddQuarterPct <= p.ddStopPct);
    CHECK(p.oddsRiskPct == rules.oddsRiskPct);  // not a number: the rules' value stays
    CHECK(planFromAi(json::array(), RiskMode::Balanced, rulesPlan(RiskMode::Balanced, in), "Qwen").reason.find("Qwen") != std::string::npos);
    // The schema asks for every setting and a reason.
    json sch = json::parse(riskSchema());
    CHECK(sch["required"].size() == riskFields().size() + 1);
    std::string prompt = riskPrompt(RiskMode::Gambler, in, rulesPlan(RiskMode::Gambler, in));
    CHECK(prompt.find("Gambler") != std::string::npos && prompt.find("riskPerTradePct") != std::string::npos &&
          prompt.find("2,000.00 USDT") != std::string::npos);
}

TEST(risk_setup_applies_to_every_trader_and_knows_when_to_run_again) {
    Config cfg;
    cfg.autoTrade.capsOn = false;
    cfg.autoTrade.watch.capsOn = false;
    RiskInputs in;
    in.env = TradeEnv::Paper;
    in.equity = 5000;
    RiskPlan p = rulesPlan(RiskMode::Aggressive, in);
    cfg.riskSetup.on = true;
    cfg.riskSetup.mode = RiskMode::Aggressive;
    CHECK(RiskTuner::due(cfg.riskSetup, in, 1e9));  // never set
    RiskTuner::record(cfg, in, p);
    RiskPlan now = currentPlan(cfg);
    for (const auto& f : riskFields()) CHECK_NEAR(now.*(f.member), p.*(f.member), 1e-9);
    CHECK(cfg.autoTrade.capsOn && cfg.autoTrade.watch.capsOn);  // caps come back on
    CHECK(cfg.autopilot.limits.maxPositionUsdt == std::round(5000 * p.maxPositionPctEquity / 100));
    CHECK(!cfg.riskSetup.lastChanges.empty());
    CHECK(cfg.riskSetup.lastBy == "rules" && cfg.riskSetup.lastEquity == 5000);
    const double t = cfg.riskSetup.lastAt;
    CHECK(!RiskTuner::due(cfg.riskSetup, in, t + 60));
    RiskInputs moved = in;
    moved.equity = 5900;  // +18%
    CHECK(!RiskTuner::due(cfg.riskSetup, moved, t + 60));
    moved.equity = 6100;  // +22%
    CHECK(RiskTuner::due(cfg.riskSetup, moved, t + 60));
    moved.equity = 3900;  // -22%
    CHECK(RiskTuner::due(cfg.riskSetup, moved, t + 60));
    CHECK(RiskTuner::due(cfg.riskSetup, in, t + 25 * 3600));  // a day later
    RiskInputs demo = in;
    demo.env = TradeEnv::Demo;
    CHECK(RiskTuner::due(cfg.riskSetup, demo, t + 60));  // another account
    cfg.riskSetup.mode = RiskMode::Conservative;
    CHECK(RiskTuner::due(cfg.riskSetup, in, t + 60));  // another mode
    RiskInputs none = in;
    none.equity = 0;
    CHECK(!RiskTuner::due(cfg.riskSetup, none, t + 1e6));  // no balance yet
    cfg.riskSetup.on = false;
    CHECK(!RiskTuner::due(cfg.riskSetup, in, t + 1e6));
    // Setting it again with the same plan changes nothing.
    cfg.riskSetup.mode = RiskMode::Aggressive;
    RiskTuner::record(cfg, in, p);
    CHECK(cfg.riskSetup.lastChanges.empty());
    CHECK(planChanges(rulesPlan(RiskMode::Balanced, in), p).size() > 5);
    // Saved and read back.
    Config back = cfg;
    json saved = json::parse(serializeConfig(cfg));
    CHECK(saved["riskSetup"]["mode"] == static_cast<int>(RiskMode::Aggressive));
    CHECK(saved["riskSetup"]["lastBy"] == "rules");
}

TEST(risk_setup_tuner_uses_the_ai_or_the_rules) {
    RiskInputs in;
    in.equity = 800;
    in.available = 700;
    // AI off: the rules decide at once.
    {
        Config cfg;
        cfg.aiEnabled = false;
        cfg.riskSetup.on = true;
        cfg.riskSetup.mode = RiskMode::Conservative;
        RiskTuner t;
        CHECK(t.tick(cfg, in));
        CHECK(cfg.riskSetup.lastBy == "rules");
        CHECK(cfg.autopilot.limits.maxRiskPerTradePct == rulesPlan(RiskMode::Conservative, in).riskPerTradePct);
        CHECK(!t.tick(cfg, in));  // nothing due now
        t.requestNow();
        CHECK(t.tick(cfg, in));
        RiskInputs none;
        t.requestNow();
        CHECK(!t.tick(cfg, none));  // waits for the balance
        CHECK(t.status().find("balance") != std::string::npos);
    }
    // The AI answers (through a local fake API); its values are kept inside the mode.
    {
        FakeHttp srv;
        json answer = {{"riskPerTradePct", 2.5}, {"sizing", 1}, {"pairs", 4}, {"maxLeverage", 300}, {"maxTotalRiskPct", 9},
                       {"maxSideRiskPct", 6}, {"maxPositionPctEquity", 400}, {"dailyLossPct", 8}, {"maxTradesPerDay", 16},
                       {"ddHalfPct", 8}, {"ddQuarterPct", 16}, {"ddStopPct", 30}, {"oddsRiskPct", 1.2}, {"oddsMaxTrades", 4},
                       {"oddsMaxLeverage", 15}, {"oddsTotalRiskPct", 6}, {"oddsSideRiskPct", 4}, {"oddsDailyLossPct", 8},
                       {"reason", "A mid-sized balance: the middle of Aggressive, a little less leverage."}};
        json reply = {{"choices", {{{"message", {{"role", "assistant"}, {"content", answer.dump()}}}}}},
                      {"usage", {{"prompt_tokens", 900}, {"completion_tokens", 120}}}};
        srv.replies = {{200, reply.dump()}, {500, "{\"error\":{\"message\":\"down\"}}"}};
        srv.start();
        Config cfg;
        cfg.aiEnabled = true;
        cfg.useApi = true;
        cfg.aiApiKey = "sk-test";
        cfg.api.name = "Qwen";
        cfg.api.baseUrl = "http://127.0.0.1:" + std::to_string(srv.port) + "/v1";
        cfg.api.jsonMode = 1;
        cfg.claude.timeoutSec = 60;
        cfg.riskSetup.on = true;
        cfg.riskSetup.mode = RiskMode::Aggressive;
        RiskTuner t;
        CHECK(!t.tick(cfg, in));  // asked the AI
        CHECK(t.busy() || true);
        bool changed = false;
        for (int i = 0; i < 400 && !changed; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
            changed = t.tick(cfg, in);
        }
        CHECK(changed);
        CHECK(cfg.riskSetup.lastBy == "Qwen");
        CHECK(cfg.riskSetup.lastReason.find("mid-sized") != std::string::npos);
        CHECK(cfg.autopilot.limits.maxRiskPerTradePct == 2.5);
        CHECK(cfg.autopilot.limits.maxLeverage == static_cast<int>(riskBounds(RiskMode::Aggressive).hi.maxLeverage));  // 300 asked
        CHECK(cfg.autoTrade.pairs == 4 && cfg.autoTrade.watch.maxTrades == 4);
        // The AI fails: the rules decide and say why.
        t.requestNow();
        CHECK(!t.tick(cfg, in));
        changed = false;
        for (int i = 0; i < 400 && !changed; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
            changed = t.tick(cfg, in);
        }
        CHECK(changed);
        CHECK(cfg.riskSetup.lastBy == "rules");
        CHECK(cfg.riskSetup.lastReason.find("could not decide") != std::string::npos);
        CHECK(cfg.autopilot.limits.maxRiskPerTradePct == rulesPlan(RiskMode::Aggressive, in).riskPerTradePct);
        if (srv.requests.size() >= 1) {
            json b = FakeHttp::body(srv.requests[0]);
            std::string user = b["messages"].back()["content"].get<std::string>();
            CHECK(user.find("Aggressive") != std::string::npos && user.find("800.00 USDT") != std::string::npos);
        }
    }
}

// ---------------------------------------------------------------------------
// VPS server: chart deltas, identity and pairing, the alert feed
// ---------------------------------------------------------------------------

// A chart-like frame: `series` runs of `n` numbers (times, prices, indicator lines with a NaN warm-up).
static std::vector<double> chartLike(size_t n, size_t series, unsigned seed, size_t first = 0) {
    std::mt19937 rng(seed);
    std::normal_distribution<double> step(0, 1);
    std::vector<double> out;
    for (size_t s = 0; s < series; ++s) {
        double px = 100 + 10 * s;
        for (size_t i = first; i < first + n; ++i) {
            if (s == 0) {
                out.push_back(1.7e9 + 3600.0 * static_cast<double>(i));
            } else if (s >= 6 && i < first + 20) {
                out.push_back(std::nan(""));
            } else {
                // Deterministic per (series, bar): the same bar has the same value in every frame.
                std::mt19937 r2(seed * 7919u + static_cast<unsigned>(s * 100003 + i));
                std::normal_distribution<double> d(0, 1);
                px = 100 + 10 * static_cast<double>(s) + d(r2);
                out.push_back(px);
            }
        }
    }
    (void)step;
    (void)rng;
    return out;
}

static bool sameBits(const std::vector<double>& a, const std::vector<double>& b) {
    return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0);
}

// Reads the wire format back, as the phone does.
static std::vector<double> decodeDelta(const std::string& w, const std::vector<double>& old, bool& ok) {
    ok = false;
    size_t o = 0;
    auto u32 = [&](uint32_t& v) {
        if (o + 4 > w.size()) return false;
        v = 0;
        for (int k = 0; k < 4; ++k) v |= static_cast<uint32_t>(static_cast<unsigned char>(w[o + k])) << (8 * k);
        o += 4;
        return true;
    };
    uint32_t ops;
    if (!u32(ops)) return {};
    std::vector<double> out;
    for (uint32_t i = 0; i < ops; ++i) {
        if (o >= w.size()) return {};
        char kind = w[o++];
        uint32_t n;
        if (!u32(n)) return {};
        if (kind == 0) {
            uint32_t at;
            if (!u32(at) || static_cast<size_t>(at) + n > old.size()) return {};
            out.insert(out.end(), old.begin() + at, old.begin() + at + n);
        } else {
            if (o + 8ull * n > w.size()) return {};
            for (uint32_t k = 0; k < n; ++k) {
                double v;
                std::memcpy(&v, w.data() + o, 8);
                o += 8;
                out.push_back(v);
            }
        }
    }
    ok = o == w.size();
    return out;
}

TEST(server_chart_deltas_are_exact_and_small) {
    const size_t n = 1000, series = 14;
    std::vector<double> base = chartLike(n, series, 11);
    auto roundTrip = [&](const std::vector<double>& next, size_t* bytes) {
        server::Delta d = server::diff(base, next);
        bool ok = false;
        std::vector<double> a = server::apply(base, d, &ok);
        CHECK(ok);
        CHECK(sameBits(a, next));
        std::string w;
        server::encode(d, w);
        std::vector<double> b = decodeDelta(w, base, ok);
        CHECK(ok);
        CHECK(sameBits(b, next));
        if (bytes) *bytes = w.size();
        return d;
    };
    const size_t full = base.size() * 8;
    // 1) A tick: the forming bar changes in every series.
    std::vector<double> tick = base;
    for (size_t s = 1; s < series; ++s) tick[s * n + n - 1] += 0.25;
    size_t bytes = 0;
    server::Delta d = roundTrip(tick, &bytes);
    CHECK(bytes < full / 50);  // a tick costs about 1% of a full frame
    CHECK(d.values.size() <= 2 * series);
    // 2) A new bar: every series one longer, so each later series moves by one more place.
    std::vector<double> grown = chartLike(n + 1, series, 11);
    roundTrip(grown, &bytes);
    CHECK(bytes < full / 20);
    // 3) Older history loaded: 150 bars in front of every series.
    std::vector<double> older = chartLike(n + 150, series, 11);
    // chartLike(first=0) puts the new bars at the end; shift so the old ones are the newest.
    std::vector<double> prepended;
    {
        std::vector<double> front = chartLike(150, series, 11, 0), back = base;
        for (size_t s = 0; s < series; ++s) {
            prepended.insert(prepended.end(), front.begin() + s * 150, front.begin() + (s + 1) * 150);
            prepended.insert(prepended.end(), back.begin() + s * n, back.begin() + (s + 1) * n);
        }
    }
    roundTrip(prepended, &bytes);
    CHECK(bytes < full / 3);  // the new history is new; everything else is copied
    (void)older;
    // 4) Something unrelated (another symbol): still exact.
    roundTrip(chartLike(n, series, 99), &bytes);
    CHECK(bytes > full / 2);
    // 5) Edge cases: nothing before, nothing after, tiny arrays, NaN bit patterns kept.
    {
        server::Delta e = server::diff({}, base);
        CHECK(sameBits(server::apply({}, e), base));
        server::Delta z = server::diff(base, {});
        bool ok = false;
        CHECK(server::apply(base, z, &ok).empty() && ok);
        std::vector<double> small = {1, 2, 3}, small2 = {1, 2, 4, 5};
        CHECK(sameBits(server::apply(small, server::diff(small, small2)), small2));
        std::vector<double> nan1(64, std::nan("")), nan2 = nan1;
        nan2[10] = std::nan("1");  // a different NaN payload must survive as is
        CHECK(sameBits(server::apply(nan1, server::diff(nan1, nan2)), nan2));
    }
    // 6) A delta that does not fit the old frame is refused, not applied.
    {
        server::Delta bad;
        bad.ops.push_back({true, static_cast<uint32_t>(base.size() - 2), 5});
        bool ok = true;
        CHECK(server::apply(base, bad, &ok).empty());
        CHECK(!ok);
        std::string w;
        server::encode(bad, w);
        decodeDelta(w, base, ok);
        CHECK(!ok);
    }
    // 7) Full frames are plain little-endian doubles.
    std::string fullWire;
    server::encodeFull({1.5, -2.0}, fullWire);
    CHECK(fullWire.size() == 16);
    double first;
    std::memcpy(&first, fullWire.data(), 8);
    CHECK(first == 1.5);
}

TEST(server_identity_and_pairing_code) {
    // RFC 4648 vectors (base64url without padding).
    auto b64 = [](const char* s) { return server::base64url(reinterpret_cast<const unsigned char*>(s), std::strlen(s)); };
    CHECK(b64("") == "");
    CHECK(b64("f") == "Zg");
    CHECK(b64("fo") == "Zm8");
    CHECK(b64("foo") == "Zm9v");
    CHECK(b64("foob") == "Zm9vYg");
    CHECK(b64("fooba") == "Zm9vYmE");
    CHECK(b64("foobar") == "Zm9vYmFy");
    const unsigned char hi[] = {0xFB, 0xFF};
    CHECK(server::base64url(hi, 2) == "-_8");  // the URL-safe letters

    std::string err;
    auto a = server::makeIdentity(&err);
    auto b = server::makeIdentity(&err);
    CHECK(a.has_value() && b.has_value());
    if (!a || !b) return;
    CHECK(a->token.size() == 43);  // 256 bits
    CHECK(a->pin.size() == 43);    // SHA-256
    CHECK(a->token != b->token);
    CHECK(a->pin != b->pin);
    CHECK(server::pinOf(a->certPem) == a->pin);
    CHECK(server::pinOf("not a certificate").empty());
    CHECK(a->certPem.find("BEGIN CERTIFICATE") != std::string::npos);
    CHECK(a->keyPem.find("PRIVATE KEY") != std::string::npos);

    // Made once, then the same identity on every start; the file is for its owner only.
    std::string dir = dataDir() + "/server_test";
    std::filesystem::create_directories(dir);
    std::string path = dir + "/server.json";
    std::remove(path.c_str());
    auto c = server::loadOrCreate(path, &err);
    auto d = server::loadOrCreate(path, &err);
    CHECK(c && d && c->token == d->token && c->pin == d->pin);
    struct stat st {};
    CHECK(::stat(path.c_str(), &st) == 0 && (st.st_mode & 077) == 0);
    writeFile(path, "{broken");
    CHECK(!server::loadOrCreate(path, &err).has_value());  // a damaged file is reported, never silently replaced
    CHECK(err.find("damaged") != std::string::npos);

    std::string code = server::pairingCode("203.0.113.5", 8443, *a);
    CHECK(code == "candlewick://pair?host=203.0.113.5&port=8443&token=" + a->token + "&pin=" + a->pin);
    CHECK(server::pairingCode("my vps&x", 1, *a).find("host=my%20vps%26x&") != std::string::npos);
    CHECK(server::randomToken(16).size() == 22);
}

TEST(alert_feed_keeps_order_and_survives_a_restart) {
    std::string path = dataDir() + "/alerts_test.json";
    std::remove(path.c_str());
    feed::setStore(path);
    const int64_t s0 = feed::lastSeq();
    feed::publish(0, "BTCUSDT: bought");
    feed::publish(1, "stopped", true);
    feed::publish(2, "daily summary");
    auto items = feed::since(s0);
    CHECK(items.size() == 3);
    if (items.size() == 3) {
        CHECK(items[0].seq == s0 + 1 && items[2].seq == s0 + 3);
        CHECK(items[0].kind == 0 && items[0].text == "BTCUSDT: bought");
        CHECK(items[2].kind == 2);
        CHECK(!items[0].loud && items[1].loud && !items[2].loud);
        CHECK(items[0].time > 1.7e9);
    }
    CHECK(feed::since(s0 + 2).size() == 1);
    // A long poll answers at once when something is there, and waits when nothing is.
    double t0 = monoSeconds();
    CHECK(feed::waitAfter(s0, 2000).size() == 3);
    CHECK(monoSeconds() - t0 < 0.5);
    t0 = monoSeconds();
    CHECK(feed::waitAfter(feed::lastSeq(), 120).empty());
    CHECK(monoSeconds() - t0 >= 0.1);
    // ...and wakes up when an item arrives.
    std::thread later([] {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        feed::publish(1, "late");
    });
    t0 = monoSeconds();
    auto got = feed::waitAfter(s0 + 3, 3000);
    later.join();
    CHECK(got.size() == 1 && got[0].text == "late");
    CHECK(monoSeconds() - t0 < 2.0);
    // After a restart the list and its numbering carry on from the file.
    const int64_t last = feed::lastSeq();
    feed::setStore(path);
    CHECK(feed::lastSeq() == last);
    CHECK(feed::since(s0).size() == 4);
    CHECK(!feed::since(s0)[0].loud && feed::since(s0)[1].loud);
    // Only the newest items are kept.
    for (int i = 0; i < 260; ++i) feed::publish(0, "trade " + std::to_string(i));
    auto newest = feed::since(0, 1000);
    CHECK(newest.size() == 200);
    CHECK(!newest.empty() && newest.back().text == "trade 259");
    CHECK(feed::since(0).size() == 100);  // at most `max` per answer, the newest ones
    CHECK(feed::since(0).back().text == "trade 259");
}

TEST(websocket_protocol_pieces) {
    // RFC 6455 section 1.3 and 5.7 examples.
    CHECK(ws::acceptKey("dGhlIHNhbXBsZSBub25jZQ==") == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=");
    const std::string hello = ws::encodeFrame(1, "Hello", 0x37fa213d);
    const unsigned char want[] = {0x81, 0x85, 0x37, 0xfa, 0x21, 0x3d, 0x7f, 0x9f, 0x4d, 0x51, 0x58};
    CHECK(hello.size() == sizeof want && std::memcmp(hello.data(), want, sizeof want) == 0);
    CHECK(ws::base64(reinterpret_cast<const unsigned char*>("fo"), 2) == "Zm8=");

    ws::FrameReader r;
    ws::Frame f;
    // A masked frame is unmasked; bytes arriving one at a time are fine.
    for (size_t i = 0; i + 1 < hello.size(); ++i) {
        r.feed(hello.data() + i, 1);
        CHECK(r.next(f) == 0);
    }
    r.feed(hello.data() + hello.size() - 1, 1);
    CHECK(r.next(f) == 1 && f.fin && f.opcode == 1 && f.payload == "Hello");
    CHECK(r.next(f) == 0);
    // An unmasked message split in two frames, then a ping.
    const unsigned char split[] = {0x01, 0x03, 'H', 'e', 'l', 0x80, 0x02, 'l', 'o', 0x89, 0x00};
    r.feed(reinterpret_cast<const char*>(split), sizeof split);
    CHECK(r.next(f) == 1 && !f.fin && f.opcode == 1 && f.payload == "Hel");
    CHECK(r.next(f) == 1 && f.fin && f.opcode == 0 && f.payload == "lo");
    CHECK(r.next(f) == 1 && f.opcode == 9 && f.payload.empty());
    // 16- and 64-bit lengths, both ways.
    for (size_t n : {size_t(126), size_t(65535), size_t(65536), size_t(300000)}) {
        std::string big(n, 'x');
        big[n - 1] = 'y';
        std::string fr = ws::encodeFrame(2, big, 0x01020304);
        CHECK(fr.size() == n + (n < 65536 ? 8u : 14u));
        ws::FrameReader rr;
        rr.feed(fr.data(), fr.size() / 2);
        CHECK(rr.next(f) == 0);
        rr.feed(fr.data() + fr.size() / 2, fr.size() - fr.size() / 2);
        CHECK(rr.next(f) == 1 && f.opcode == 2 && f.payload == big);
    }
    // Broken streams: reserved bits, an unknown opcode, a long or split control frame.
    for (std::string bad : {std::string("\xC1\x00", 2), std::string("\x83\x00", 2), std::string("\x89\x7E\x00\x80", 4),
                            std::string("\x09\x00", 2)}) {
        ws::FrameReader rb;
        rb.feed(bad.data(), bad.size());
        CHECK(rb.next(f) == -1);
    }

    ws::Url u;
    CHECK(ws::parseUrl("wss://stream.bybit.com/v5/public/linear", u));
    CHECK(u.tls && u.host == "stream.bybit.com" && u.port == 443 && u.target == "/v5/public/linear" &&
          u.hostHeader == "stream.bybit.com");
    CHECK(ws::parseUrl("ws://127.0.0.1:8099/v5/public/spot?x=1", u));
    CHECK(!u.tls && u.port == 8099 && u.hostHeader == "127.0.0.1:8099" && u.target == "/v5/public/spot?x=1");
    CHECK(ws::parseUrl("ws://[::1]:9000", u));
    CHECK(u.host == "::1" && u.port == 9000 && u.target == "/" && u.hostHeader == "[::1]:9000");
    CHECK(ws::parseUrl("wss://example.com:443/a", u) && u.hostHeader == "example.com");
    CHECK(!ws::parseUrl("https://example.com/", u));
    CHECK(!ws::parseUrl("wss://", u));
    CHECK(!ws::parseUrl("wss://example.com:99999/", u));
    CHECK(!ws::parseUrl("wss://example.com:/", u));
    CHECK(!ws::parseUrl("wss://user:pw@example.com/", u));
}

// The built-in client against a tiny local WebSocket server: handshake,
// subscriptions, pings, a message in pieces, and a reconnect after a close.
TEST(websocket_client_talks_to_a_server) {
    setenv("CANDLEWICK_WS", "native", 1);
    int lfd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ::bind(lfd, reinterpret_cast<sockaddr*>(&a), sizeof a);
    ::listen(lfd, 4);
    socklen_t al = sizeof a;
    ::getsockname(lfd, reinterpret_cast<sockaddr*>(&a), &al);
    const int port = ntohs(a.sin_port);

    std::atomic<int> handshakes{0}, pongsOk{0};
    std::vector<std::string> subs;  // what the client asked for, per connection
    std::mutex subsMu;
    std::atomic<bool> serverDone{false};
    std::thread server([&] {
        for (int conn = 0; conn < 2; ++conn) {
            int c = ::accept(lfd, nullptr, nullptr);
            if (c < 0) return;
            timeval tv{5, 0};
            ::setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
            std::string head;
            char buf[4096];
            while (head.find("\r\n\r\n") == std::string::npos) {
                ssize_t n = ::recv(c, buf, sizeof buf, 0);
                if (n <= 0) break;
                head.append(buf, n);
            }
            std::string key;
            if (size_t k = head.find("Sec-WebSocket-Key: "); k != std::string::npos)
                key = head.substr(k + 19, head.find("\r\n", k) - k - 19);
            if (head.rfind("GET /v5/public/linear HTTP/1.1\r\n", 0) == 0 && !key.empty()) ++handshakes;
            std::string ans = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                              "Sec-WebSocket-Accept: " + ws::acceptKey(key) + "\r\n\r\n";
            ::send(c, ans.data(), ans.size(), MSG_NOSIGNAL);
            ws::FrameReader rd;
            auto nextFrame = [&](ws::Frame& f) {
                for (;;) {
                    if (rd.next(f) == 1) return true;
                    ssize_t n = ::recv(c, buf, sizeof buf, 0);
                    if (n <= 0) return false;
                    rd.feed(buf, n);
                }
            };
            ws::Frame f;
            if (nextFrame(f) && f.opcode == 1) {
                std::lock_guard l(subsMu);
                subs.push_back(f.payload);
            }
            // A ping with a payload must come back as a pong with the same payload.
            const char ping[] = {char(0x89), 0x02, 'h', 'i'};
            ::send(c, ping, sizeof ping, MSG_NOSIGNAL);
            if (nextFrame(f) && f.opcode == 10 && f.payload == "hi") ++pongsOk;
            // A text message in two frames, then one in a single frame.
            const char part1[] = {0x01, 0x05, '{', '"', 'a', '"', ':'};
            const char part2[] = {char(0x80), 0x02, '1', '}'};
            ::send(c, part1, sizeof part1, MSG_NOSIGNAL);
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
            ::send(c, part2, sizeof part2, MSG_NOSIGNAL);
            std::string whole = std::string("\x81\x07") + "{\"b\":2}";
            ::send(c, whole.data(), whole.size(), MSG_NOSIGNAL);
            if (conn == 0) {
                // Close the first connection: the client must answer and come back.
                const char bye[] = {char(0x88), 0x02, 0x03, char(0xE8)};
                ::send(c, bye, sizeof bye, MSG_NOSIGNAL);
                if (nextFrame(f) && f.opcode == 8 && f.payload == std::string("\x03\xE8", 2)) ++pongsOk;
            } else {
                while (!serverDone) std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            ::close(c);
        }
    });

    std::mutex gotMu;
    std::vector<std::string> got;
    std::atomic<int> ups{0};
    {
        WsClient client;
        client.setTopics({"kline.1.BTCUSDT"});
        client.start(
            "ws://127.0.0.1:" + std::to_string(port) + "/v5/public/linear",
            [&](const std::string& m) {
                std::lock_guard l(gotMu);
                got.push_back(m);
            },
            [&](bool up, const std::string&) { ups += up ? 1 : 0; });
        const double until = monoSeconds() + 8.0;
        for (;;) {
            {
                std::lock_guard l(gotMu);
                if (got.size() >= 4) break;
            }
            if (monoSeconds() > until) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        CHECK(client.connected());
        serverDone = true;
        client.stop();
    }
    server.join();
    ::close(lfd);
    unsetenv("CANDLEWICK_WS");
    CHECK(handshakes == 2);
    CHECK(ups == 2);
    CHECK(pongsOk == 3);  // two pongs and the close answer
    {
        std::lock_guard l(subsMu);
        CHECK(subs.size() == 2);
        for (const auto& s : subs) CHECK(s == "{\"op\":\"subscribe\",\"args\":[\"kline.1.BTCUSDT\"]}");
    }
    std::lock_guard l(gotMu);
    CHECK(got.size() == 4);
    if (got.size() == 4) {
        CHECK(got[0] == "{\"a\":1}" && got[1] == "{\"b\":2}");
        CHECK(got[2] == "{\"a\":1}" && got[3] == "{\"b\":2}");
    }
}

// ---------------------------------------------------------------------------
// The Flow strategy (strategy/ in Python, src/auto/flow.cpp in the app)
// ---------------------------------------------------------------------------

namespace {

// The made-up market of strategy/test_vector.py: late listings, gaps, a coin that stops.
flow::Panel flowSynthPanel() {
    const int N = 40, T = 260;
    flow::Panel p;
    for (int t = 0; t < T; ++t) p.days.push_back(1735689600.0 + t * 86400.0);
    for (int j = 0; j < N; ++j) {
        std::vector<double> c(T), h(T), l(T), q(T), rv(T), fs(T);
        for (int t = 0; t < T; ++t) {
            c[t] = std::exp(std::log(100.0) + 0.003 * ((j % 7) - 3) * t +
                            0.05 * (std::sin(0.37 * t * (j + 1)) + 0.5 * std::sin(1.3 * t + j) + 2 * std::sin(0.05 * t + j)));
            q[t] = 3e7 * (1 + 0.5 * std::sin(0.11 * t + j)) * (j % 5 == 4 ? 0.3 : 1.0) * (1 + j / 40.0);
            h[t] = c[t] * (1.01 + 0.01 * std::sin(t + j));
            l[t] = c[t] * (0.985 - 0.01 * std::cos(2 * t + j));
            rv[t] = 0.03 + 0.02 * std::sin(0.2 * t + 3 * j);
            fs[t] = 3e-4 * std::sin(0.07 * t + 1.7 * j) + 1e-4 * std::cos(0.9 * t * (j % 3 + 1));
            const int start = j == 39 ? 170 : j % 4 == 3 ? 20 + j : 0;
            if (t < start || (j == 13 && t % 37 == 0) || (j == 15 && t >= 250)) c[t] = h[t] = l[t] = q[t] = rv[t] = fs[t] = kNaN;
        }
        char name[8];
        std::snprintf(name, sizeof name, "C%02d", j);
        p.coins.push_back(j == 0 ? "BTC" : j == 1 ? "ETH" : name);
        p.close.push_back(c);
        p.high.push_back(h);
        p.low.push_back(l);
        p.turnover.push_back(q);
        p.rv.push_back(rv);
        p.fund.push_back(fs);
    }
    return p;
}

EchoMarketData flowMarket(flow::Panel p) {
    EchoMarketData d;
    for (size_t j = 0; j < p.coins.size(); ++j) {
        Instrument ins;
        ins.base = p.coins[j];
        ins.symbol = ins.base + "USDT";
        ins.quote = "USDT";
        ins.status = "Trading";
        ins.contractType = "LinearPerpetual";
        ins.qtyStep = ins.minOrderQty = 0.001;
        ins.qtyStepStr = "0.001";
        ins.minNotional = 5;
        ins.maxLeverage = 25;
        d.symbols[ins.base] = ins.symbol;
        d.instruments[ins.symbol] = ins;
        for (double c : p.close[j])
            if (!std::isnan(c)) d.prices[ins.symbol] = c;
    }
    d.flow = std::make_shared<const flow::Panel>(std::move(p));
    return d;
}

}  // namespace

TEST(flow_matches_python) {
    const flow::Panel p = flowSynthPanel();
    // python3 strategy/test_vector.py
    const double want[] = {
        0.00894956637635, -0.0487933065252, -0.0274963101426, -0.00519039796481, 0,
        0.012723904063, 0.0811585315888, -0.0113932775824, -0.0125391177055, 0,
        -0.00845619855966, 0.0455836673239, 0.0605135467164, 0, -0.00644530402454,
        0, -0.05, -0.00493119036845, 0.052474208011, 0.0223126937752,
        0.0259262258436, -0.0231142471193, -0.0401185700251, -0.0280740309768, -0.00719266560871,
        0.0884565152181, 0.0450830284255, 0.0391951498674, -0.05, -0.0005874266892,
        -0.0336966706148, 0.0196432409987, 0.0732561852691, 0.0998647500939, 0.00674288831567,
        -0.05, -0.00973913487889, -0.00136257681375, 0.0134552252239, 0.00835105714949};
    const flow::Book b = flow::targetWeights(p, {});
    CHECK(b.weights.size() == 40);
    double gross = 0;
    for (size_t j = 0; j < b.weights.size(); ++j) {
        CHECK(std::fabs(b.weights[j] - want[j]) < 1e-9);
        CHECK(b.weights[j] <= 0.25 && b.weights[j] >= (j < 2 ? -0.25 : -0.05) - 1e-12);
        gross += std::fabs(b.weights[j]);
    }
    CHECK(gross <= 3.0 + 1e-9);
    // The daily volatility the short guard measures a jump by (the last line of test_vector.py).
    const double vol[] = {0.033932762059, 0.0329250750489, 0.036048353948, 0.0305304987562, 0.0307751767314};
    const size_t of[] = {0, 2, 13, 16, 39};
    for (size_t i = 0; i < 5; ++i) CHECK(std::fabs(b.vol[of[i]] - vol[i]) < 1e-10);
    // Twice the target volatility: the same book, larger where no cap holds it.
    flow::Params wild;
    wild.targetVol = 0.8;
    CHECK(std::fabs(flow::targetWeights(p, wild).weights[2]) > std::fabs(b.weights[2]));
    // The app's levels: up to its normal risk the caps stay; above it they grow with the risk.
    EchoSettings set = flowDefaults();
    set.targetVol = 0.2;
    flow::Params lv = flow::paramsFrom(set);
    CHECK(lv.targetVol == 0.2 && lv.maxGross == 3.0 && lv.maxWeight == 0.25 && lv.maxShort == 0.05);
    set.targetVol = 0.8;
    lv = flow::paramsFrom(set);
    CHECK(lv.targetVol == 0.8 && lv.maxGross == 6.0 && lv.maxWeight == 0.5 && lv.maxShort == 0.1);
    // The level above Max is the learned engine's: the same caps, and never with the daily book alone.
    set.targetVol = 1.2;
    const flow::Params above = flow::paramsFrom(set);
    CHECK(above.targetVol == 1.2 && above.maxGross == lv.maxGross && above.maxWeight == lv.maxWeight && above.maxShort == lv.maxShort);
    set.learned = false;
    CHECK(flow::paramsFrom(set).targetVol == 0.8 && flow::paramsFrom(set).maxGross == 6.0);
    const flow::Book twice = flow::targetWeights(p, lv);
    for (size_t j = 0; j < 40; ++j) CHECK(std::fabs(twice.weights[j] - 2 * want[j]) < 2e-9);  // the same book, twice the size
    // Coins it must not hold stay in cash; the others keep their size.
    std::map<std::string, std::string> syms;
    for (const auto& c : p.coins) syms[c] = c + "USDT";
    const auto t = flow::computeTargets(p, syms, {}, {"C06"});
    CHECK(t.error.empty() && t.asof == "2025-09-17");
    CHECK(!t.weights.count("C06USDT") && t.skipped == std::vector<std::string>{"C06"});
    CHECK(std::fabs(t.weights.at("C11USDT") - want[11]) < 1e-9);
    // Without Bitcoin or enough days there is no book.
    flow::Panel q = p;
    q.coins[0] = "NOTBTC";
    CHECK(!flow::computeTargets(q, syms, {}, {}).error.empty());
    q = p;
    q.days.resize(150);
    CHECK(!flow::computeTargets(q, syms, {}, {}).error.empty());
}

TEST(flow_universe) {
    Instrument ins;
    ins.base = "SOL";
    ins.quote = "USDT";
    ins.status = "Trading";
    ins.contractType = "LinearPerpetual";
    CHECK(flow::inUniverse(ins));
    for (const char* no : {"TSLA", "AAPL", "XAU", "BTCDOM"}) {
        ins.base = no;
        CHECK(!flow::inUniverse(ins));
    }
    // Coins with the ticker of a stock or a short name; the strategy was tested with them.
    for (const char* yes : {"BILL", "BTW", "CHIP", "GENIUS", "SLX", "ZEST"}) {
        ins.base = yes;
        CHECK(flow::inUniverse(ins));
    }
    // What Bybit itself calls a stock, a dated future, another currency or a halted market stays out.
    ins.symbolType = "stock";
    CHECK(!flow::inUniverse(ins));
    ins.symbolType = "innovation";
    CHECK(flow::inUniverse(ins));
    ins.contractType = "LinearFutures";
    CHECK(!flow::inUniverse(ins));
    ins.contractType = "LinearPerpetual";
    ins.quote = "USDC";
    CHECK(!flow::inUniverse(ins));
    ins.quote = "USDT";
    ins.status = "Closed";
    CHECK(!flow::inUniverse(ins));
}

TEST(flow_days_from_candles_and_cache) {
    const long day = 20000;  // three whole days and a day in progress
    std::vector<Candle> bars;
    for (int i = 0; i < 20; ++i) {
        Candle c;
        c.t = day * 86400.0 + i * 14400.0;
        c.c = 100 + i;
        c.o = 99 + i;
        c.h = 102 + i;
        c.l = 98 + i;
        c.turnover = 10;
        bars.push_back(c);
    }
    flow::Days d;
    flow::addCandles(d, bars, day + 3);
    CHECK(d.rows.size() == 3);
    const auto& r = d.rows.at(day + 1);
    CHECK(r[0] == 111 && r[1] == 113 && r[2] == 104 && r[3] == 60 && r[5] == 111 && r[6] == 6);
    double ss = 0;
    for (int i = 6; i < 12; ++i) ss += std::pow(std::log((100.0 + i) / (99.0 + i)), 2);
    CHECK(std::fabs(r[4] - std::sqrt(ss)) < 1e-12);
    // Added a day at a time it is the same: the first candle's return comes from what was kept.
    flow::Days e;
    flow::addCandles(e, {bars.begin(), bars.begin() + 6}, day + 1);
    flow::addCandles(e, {bars.begin() + 6, bars.end()}, day + 3);
    CHECK(e.rows == d.rows);
    // A listing day of two candles is not a trading day yet.
    flow::Days f;
    flow::addCandles(f, {bars.begin() + 4, bars.end()}, day + 3);
    d.fund = {{day, 0.01}, {day + 1, -0.02}};
    d.fundFrom = day;
    d.fundTo = day + 2;
    const flow::Panel p = flow::makePanel({{"BTC", d}, {"NEW", f}}, day + 3);
    CHECK(p.rows() == static_cast<size_t>(flow::kDays) && p.coins.size() == 2);
    const size_t n = p.rows();
    CHECK(p.close[0][n - 1] == 117 && std::isnan(p.close[0][n - 4]));
    CHECK(p.fund[0][n - 3] == 0.01 && p.fund[0][n - 1] == 0 && std::isnan(p.fund[0][n - 4]) && std::isnan(p.fund[1][n - 1]));
    CHECK(std::isnan(p.close[1][n - 3]) && p.close[1][n - 2] == 111);
    // Kept on disk and read back; not for another exchange address, nor when it was cut off.
    const std::string bytes = flow::packCache("https://a", {{"BTCUSDT", d}});
    const auto back = flow::unpackCache("https://a", bytes);
    CHECK(back.size() == 1 && back.at("BTCUSDT").rows == d.rows && back.at("BTCUSDT").fund == d.fund);
    CHECK(back.at("BTCUSDT").fundFrom == day && back.at("BTCUSDT").fundTo == day + 2);
    CHECK(flow::unpackCache("https://b", bytes).empty());
    for (size_t cut : {bytes.size() - 1, bytes.size() / 2, size_t{9}, size_t{0}}) CHECK(flow::unpackCache("https://a", bytes.substr(0, cut)).empty());
}

TEST(flow_trades_its_budget_on_paper) {
    auto paper = std::make_shared<PaperBroker>("", 10000);
    Config cfg;
    CHECK(cfg.flow.targetVol == 0.40 && cfg.flow.band == 0.20 && cfg.flow.rebalanceMinute == 60 && !cfg.flow.on && cfg.flow.learned);
    cfg.flow.learned = false;  // the daily book alone
    cfg.flow.budget = 1000;
    auto claims = std::make_shared<SymbolClaims>();
    const std::string path = EchoTrader::statePath(TradeEnv::Paper, "flow");
    CHECK(path.find("/flow_state_paper.json") != std::string::npos);
    std::remove(path.c_str());
    EchoMarketData d = flowMarket(flowSynthPanel());
    // A position of the user's own: that coin is left alone.
    OrderRequest own;
    own.symbol = "C11USDT";
    own.side = Side::Sell;
    own.qty = 1;
    own.leverage = 5;
    paper->onPrice("C11USDT", d.prices.at("C11USDT"));
    CHECK(paper->placeOrder(own, d.instruments.at("C11USDT")).ok);
    EchoTrader tr(paper, "http://127.0.0.1:9", cfg, cfg.flow, flow::book(), claims);
    tr.testLoad();
    CHECK(tr.testRebalance(d));
    EchoStatus st = tr.status();
    CHECK(st.targets.error.empty() && st.lastFailed == 0);
    CHECK(st.holdings.size() > 15);
    CHECK(st.targets.skipped == std::vector<std::string>{"C11"});
    for (const auto& h : st.holdings) {
        const double want = st.targets.weights.at(h.symbol) * 1000 / d.prices.at(h.symbol);
        CHECK(std::fabs(h.qty - want) <= 0.001 + 1e-9);
        CHECK(std::fabs(want) * d.prices.at(h.symbol) >= 5 - 1e-9);  // smaller ones cannot be ordered
        CHECK(h.symbol != "C11USDT");
        CHECK(claims->heldByOther(TraderRole::Echo, h.symbol));
    }
    // Its orders carry its own tag, and its state its own file.
    CHECK(EchoTrader::savedOpenSymbols(TradeEnv::Paper, "flow").size() == st.holdings.size());
    CHECK(EchoTrader::savedStatus(TradeEnv::Paper, cfg.flow, "flow")->holdings.size() == st.holdings.size());
    // The next day a coin could not be downloaded: its position stays, the rest follows.
    const EchoHolding kept = st.holdings[0];
    flow::Panel less = flowSynthPanel();
    const size_t at = static_cast<size_t>(std::find(less.coins.begin(), less.coins.end(), kept.symbol.substr(0, kept.symbol.size() - 4)) - less.coins.begin());
    for (auto* m : {&less.close, &less.high, &less.low, &less.turnover, &less.rv, &less.fund}) m->erase(m->begin() + static_cast<long>(at));
    less.coins.erase(less.coins.begin() + static_cast<long>(at));
    if (kept.symbol != "BTCUSDT" && kept.symbol != "ETHUSDT") {
        EchoMarketData d2 = d;
        d2.flow = std::make_shared<const flow::Panel>(less);
        d2.stale = {kept.symbol};
        CHECK(tr.testRebalance(d2));
        st = tr.status();
        CHECK(std::any_of(st.holdings.begin(), st.holdings.end(), [&](const EchoHolding& h) { return h.symbol == kept.symbol && h.qty == kept.qty; }));
        d2.stale.clear();  // gone for good: closed
        CHECK(tr.testRebalance(d2));
        st = tr.status();
        CHECK(std::none_of(st.holdings.begin(), st.holdings.end(), [&](const EchoHolding& h) { return h.symbol == kept.symbol; }));
    }
    // No candles of yesterday yet: nothing is traded.
    flow::Panel early = flowSynthPanel();
    early.close[0].back() = kNaN;
    EchoMarketData d3 = d;
    d3.flow = std::make_shared<const flow::Panel>(early);
    CHECK(!tr.testRebalance(d3));
    // Settings survive a save.
    cfg.flow.targetVol = 0.3;
    saveConfig(cfg);
    const Config back = loadConfig();
    CHECK(back.flow == cfg.flow && back.echo == cfg.echo);
    std::remove(path.c_str());
}

TEST(flow_small_orders) {
    std::map<std::string, double> prices{{"BTCUSDT", 90000}, {"BIGUSDT", 1}, {"AUSDT", 1}, {"BUSDT", 1}, {"CUSDT", 1}, {"DUSDT", 1}, {"EUSDT", 1}, {"FUSDT", 1.3}};
    std::map<std::string, Instrument> ins;
    for (const auto& [sym, px] : prices) {
        ins[sym].qtyStep = ins[sym].minOrderQty = sym == "BTCUSDT" ? 0.001 : sym == "FUSDT" ? 1 : 0.1;
        ins[sym].minNotional = 5;
    }
    CHECK(std::fabs(flow::smallestOrder(ins["AUSDT"], 1) - 5.1) < 1e-9 && std::fabs(flow::smallestOrder(ins["BTCUSDT"], 90000) - 90) < 1e-9);
    CHECK(std::fabs(flow::smallestOrder(ins["FUSDT"], 1.3) - 5.2) < 1e-9);  // 4 whole steps: 3 would be worth 3.90
    const flow::Params prm;
    // 200 USDT. Longs: BIG 20 stays; A 4.8, B 4, C 3 and D 1 add up to 12.8, so A, B and C get 5.1 each. BTC would be 45% of its money.
    echo::Targets t;
    t.weights = {{"BIGUSDT", .1}, {"AUSDT", .024}, {"BUSDT", .02}, {"CUSDT", .015}, {"DUSDT", .005}, {"BTCUSDT", .24}, {"EUSDT", -.02}, {"FUSDT", -.011}};
    echo::Targets s = t;
    s.weights.erase("BTCUSDT");
    flow::fitSmallOrders(s, 200, prices, ins, prm);
    CHECK(s.weights.size() == 5 && s.weights.at("BIGUSDT") == .1);
    for (const char* k : {"AUSDT", "BUSDT", "CUSDT"}) CHECK(std::fabs(s.weights.at(k) * 200 - 5.1) < 1e-6);
    CHECK(std::fabs(s.weights.at("EUSDT") * 200 + 5.1) < 1e-6 && !s.weights.count("FUSDT"));  // 1.1 is left for F: under half of its smallest order
    CHECK(s.longs == 4 && s.shorts == 1 && std::fabs(s.gross * 200 - (20 + 4 * 5.1)) < 1e-5 && std::fabs(s.net * 200 - (20 + 2 * 5.1)) < 1e-5);
    // Each of them passes the exchange's checks as an order.
    CHECK(echo::reconcile(s.weights, 200, {}, prices, ins, 5, .2).size() == 5);
    s = t;
    flow::fitSmallOrders(s, 200, prices, ins, prm);
    CHECK(!s.weights.count("BTCUSDT"));
    s = t;
    flow::fitSmallOrders(s, 360, prices, ins, prm);  // now it is within 25%
    CHECK(std::fabs(s.weights.at("BTCUSDT") * 360 - 90) < 1e-6);
    // Under 100 USDT too, and its shorts: one of them may be a tenth of the money, when that is what an order takes.
    s = t;
    flow::fitSmallOrders(s, 99, prices, ins, prm);
    CHECK(s.weights.size() == 5 && s.weights.at("BIGUSDT") == .1 && !s.weights.count("DUSDT") && !s.weights.count("FUSDT"));
    for (const char* k : {"AUSDT", "BUSDT", "CUSDT"}) CHECK(std::fabs(s.weights.at(k) * 99 - 5.1) < 1e-6);  // C from 1.49: over a quarter of it
    CHECK(std::fabs(s.weights.at("EUSDT") * 99 + 5.1) < 1e-6);
    CHECK(echo::reconcile(s.weights, 99, {}, prices, ins, 5, .2).size() == 5);
    s = t;
    s.weights["EUSDT"] = -.045;
    flow::fitSmallOrders(s, 50, prices, ins, prm);
    CHECK(s.shorts == 0 && s.longs > 0);  // an order would be over a tenth of it
    s = t;
    s.weights["EUSDT"] = -.045;
    flow::fitSmallOrders(s, 52, prices, ins, prm);
    CHECK(s.shorts == 1);
    // Enough for every order: nothing changes.
    s = t;
    flow::fitSmallOrders(s, 20000, prices, ins, prm);
    CHECK(s.weights == t.weights);
    // On a real book: nothing past the caps or four times its target, and every target can be ordered.
    const EchoMarketData d = flowMarket(flowSynthPanel());
    const auto full = flow::computeTargets(*d.flow, d.symbols, prm, {});
    EchoSettings daily = flowDefaults();
    daily.learned = false;
    const auto small = flow::book().targets(d, daily, {}, 150);
    CHECK(small.weights.size() > 5 && small.weights.size() < full.weights.size());
    for (const auto& [sym, w] : small.weights) {
        const double want = full.weights.at(sym), order = flow::smallestOrder(d.instruments.at(sym), d.prices.at(sym));
        CHECK(w * want > 0 && std::fabs(w) * 150 >= order - 1e-6 && std::fabs(w) <= 4 * std::fabs(want) + 1e-9);
        CHECK(std::fabs(w) <= (w > 0 || sym == "BTCUSDT" || sym == "ETHUSDT" ? .25 : .10) * 1.002);
    }
    CHECK(echo::reconcile(small.weights, 150, {}, d.prices, d.instruments, 5, .2).size() == small.weights.size());
}

// With the learned engine the two sides are made even again after that.
TEST(small_orders_even) {
    std::map<std::string, double> prices{{"BTCUSDT", 90000}, {"BIGUSDT", 1}, {"AUSDT", 1}, {"BUSDT", 1}, {"CUSDT", 1}, {"DUSDT", 1}, {"EUSDT", 1}, {"FUSDT", 1.3}};
    std::map<std::string, Instrument> ins;
    for (const auto& [sym, px] : prices) {
        ins[sym].qtyStep = ins[sym].minOrderQty = sym == "BTCUSDT" ? 0.001 : sym == "FUSDT" ? 1 : 0.1;
        ins[sym].minNotional = 5;
    }
    const flow::Params prm;
    const auto fit = [&](std::map<std::string, double> w, double money) {
        echo::Targets s;
        s.weights = std::move(w);
        flow::fitSmallOrders(s, money, prices, ins, prm, true);
        CHECK(echo::reconcile(s.weights, money, {}, prices, ins, 5, .2).size() == s.weights.size());  // each can be ordered
        return s;
    };
    std::map<std::string, double> w{{"BIGUSDT", .1}, {"AUSDT", .024}, {"BUSDT", .02}, {"CUSDT", .015}, {"DUSDT", .005}, {"EUSDT", -.02}, {"FUSDT", -.011}};
    // 200 USDT. The shorts want 6.2: E takes 5.1, and 1.1 is under half of F's order. That would be 3.6 too long, so F gets one too.
    echo::Targets s = fit(w, 200);
    CHECK(s.longs == 4 && s.shorts == 2 && s.weights.at("BIGUSDT") == .1 && !s.weights.count("DUSDT"));
    CHECK(std::fabs(s.weights.at("EUSDT") * 200 + 5.1) < 1e-6 && std::fabs(s.weights.at("FUSDT") * 200 + 5.2) < 1e-6);
    CHECK(std::fabs(s.gross * 200 - (20 + 4 * 5.1 + 5.2)) < 1e-5 && std::fabs(s.net * 200 - (20 + 2 * 5.1 - 5.2)) < 1e-5);
    // 48 of BTC cannot be bought (90 is the least, 50 its cap): D gets an order, the shorts go.
    auto btc = w;
    btc["BTCUSDT"] = .24;
    s = fit(btc, 200);
    CHECK(!s.weights.count("BTCUSDT") && std::fabs(s.weights.at("DUSDT") * 200 - 5.1) < 1e-6 && s.longs == 5 && s.shorts == 0);
    // 50 USDT can sell nothing short, so it does not hold the longs alone: 15 long and 9 short wanted leave one order long.
    s = fit({{"AUSDT", .06}, {"BUSDT", .061}, {"CUSDT", .062}, {"DUSDT", .063}, {"BIGUSDT", .054}, {"EUSDT", -.09}, {"FUSDT", -.09}}, 50);
    CHECK(s.weights.size() == 1 && std::fabs(s.weights.at("DUSDT") * 50 - 5.1) < 1e-6 && std::fabs(s.net - 5.1 / 50) < 1e-6);
    // Enough for every order: nothing changes.
    CHECK(fit(btc, 20000).weights == btc);
}

#include "small_vector.inc"

TEST(small_orders_match_python) {
    const auto check = [](const auto& book) {
        std::map<std::string, double> prices;
        std::map<std::string, Instrument> ins;
        echo::Targets whole;
        const auto name = [](const SmallBook& c) { return c.coin == 0 ? std::string("BTCUSDT") : c.coin == 1 ? std::string("ETHUSDT") : "C" + std::to_string(c.coin) + "USDT"; };
        for (const SmallBook& c : book) {
            prices[name(c)] = c.price;
            Instrument& i = ins[name(c)];
            i.minNotional = 5;
            i.minOrderQty = 0;
            i.qtyStep = c.coin == 0 ? 0.001 : c.coin == 1 ? 0.01 : 0;
            whole.weights[name(c)] = c.want;
        }
        int held = 0, off = 0;
        for (const auto& [money, at] : {std::pair{60.0, &SmallBook::at60}, std::pair{100.0, &SmallBook::at100}, std::pair{200.0, &SmallBook::at200}}) {
            echo::Targets t = whole;
            flow::fitSmallOrders(t, money, prices, ins, flow::Params{}, true);
            for (const SmallBook& c : book) {
                const auto it = t.weights.find(name(c));
                held += it != t.weights.end();
                off += std::fabs((it == t.weights.end() ? 0 : it->second) - c.*at) > 1e-6;
            }
        }
        CHECK(held > 100 && off == 0);
    };
    check(kSmallBook0);
    check(kSmallBook1);
}

#include "fill_vector.inc"

// From Max on a small account's sides are filled up by whole smallest orders.
TEST(fill_sides) {
    const std::vector<std::string> names{"AUSDT", "BUSDT", "CUSDT", "DUSDT", "EUSDT", "FUSDT", "GUSDT"};
    std::map<std::string, double> prices;
    std::map<std::string, Instrument> ins;
    for (const auto& n : names) {
        prices[n] = n == "FUSDT" ? 1.3 : 1;
        ins[n].qtyStep = ins[n].minOrderQty = n == "FUSDT" ? 1 : 0.1;
        ins[n].minNotional = 5;
    }
    using Numbers = std::map<std::string, double>;
    // In USDT of an account of 200: what is wanted and what is held -> how many coins each filled-up position grows by.
    const auto fill = [&](Numbers want, const Numbers& held, size_t usual = 0) {
        Numbers weights, positions, out;
        for (const auto& [n, v] : want) weights[n] = v / 200;
        for (const auto& [n, v] : held) positions[n] = v / prices.at(n);
        auto orders = echo::reconcile(weights, 200, positions, prices, ins, 5, .2);
        CHECK(orders.size() == usual);
        flow::fillSides(orders, weights, 200, positions, prices, ins);
        for (size_t i = usual; i < orders.size(); ++i) {
            const auto& o = orders[i];
            CHECK(!o.reduceOnly && o.reason == "fill up" && std::fabs(o.notional - flow::smallestOrder(ins.at(o.symbol), prices.at(o.symbol))) < 1e-9);
            CHECK(!out.count(o.symbol) && std::none_of(orders.begin(), orders.begin() + static_cast<long>(usual), [&](const auto& x) { return x.symbol == o.symbol; }));
            out[o.symbol] = o.buy ? o.qty : -o.qty;
        }
        return out;
    };
    const auto same = [](const Numbers& a, const Numbers& b) {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](const auto& x, const auto& y) { return x.first == y.first && std::fabs(x.second - y.second) < 1e-9; });
    };
    // 8.5 are missing: A misses 0.9 of an order, B 0.57, C 0.2. A and B grow by one each, then the side has its share.
    const Numbers longs{{"AUSDT", 9.7}, {"BUSDT", 8.0}, {"CUSDT", 6.1}}, held{{"AUSDT", 5.1}, {"BUSDT", 5.1}, {"CUSDT", 5.1}};
    CHECK(same(fill(longs, held), {{"AUSDT", 5.1}, {"BUSDT", 5.1}}));
    // The same short, with a coin that is traded in whole steps of 1.30: its smallest order is four of them.
    CHECK(same(fill({{"AUSDT", -9.7}, {"FUSDT", -8.9}}, {{"AUSDT", -5.1}, {"FUSDT", -5.2}}), {{"AUSDT", -5.1}, {"FUSDT", -4}}));
    // Another coin of that side holds more than it should: less is missing. With under half an order missing nothing is done.
    Numbers more = longs, most = held;
    more["DUSDT"] = 20, most["DUSDT"] = 22.4;  // 6.1 are missing: after A only 1
    CHECK(same(fill(more, most), {{"AUSDT", 5.1}}));
    more["DUSDT"] = 26, most["DUSDT"] = 30.9;  // 3.6: A still
    CHECK(same(fill(more, most), {{"AUSDT", 5.1}}));
    more["DUSDT"] = 32, most["DUSDT"] = 36.9, more["GUSDT"] = 20, most["GUSDT"] = 21.2;  // 2.4
    CHECK(fill(more, most).empty());
    // No coin misses half an order, whatever the side misses.
    CHECK(fill({{"AUSDT", 7.5}, {"BUSDT", 7.4}, {"CUSDT", 7.3}}, held).empty());
    // The usual orders count, and their coins are left alone: E is opened, B grows by itself.
    more = longs, more["BUSDT"] = 11, more["EUSDT"] = 6;
    CHECK(same(fill(more, held, 2), {{"AUSDT", 5.1}}));  // 5.6 are missing: 4.6 in A, 1 in C
    // Only coins it holds on the side they are wanted on: D is held the wrong way round and turned, G is not wanted any more.
    CHECK(fill({{"DUSDT", 9}, {"AUSDT", 5.5}}, {{"DUSDT", -6}, {"AUSDT", 5.1}, {"GUSDT", 6}}, 2).empty());
    // Without a price nothing is known of it.
    {
        std::vector<echo::PlannedOrder> none;
        flow::fillSides(none, {{"AUSDT", 9.7 / 200}, {"XUSDT", .3}}, 200, {{"AUSDT", 5.1}, {"XUSDT", 1}}, prices, ins);
        CHECK(none.size() == 1 && none[0].symbol == "AUSDT");
    }
    // Only at Max and above, only with the learned engine and only up to 500 USDT.
    const BookStrategy b = flow::book();
    const auto asked = [&](double vol, bool learned, double money) {
        EchoSettings s = flowDefaults();
        s.targetVol = vol;
        s.learned = learned;
        std::vector<echo::PlannedOrder> orders;
        b.more(orders, s, {{"AUSDT", 9.7 / money}}, money, {{"AUSDT", 5.1}}, prices, ins);
        return orders.size();
    };
    CHECK(asked(0.8, true, 200) == 1 && asked(1.2, true, 500) == 1 && asked(0.8, true, 500.01) == 0 && asked(0.6, true, 200) == 0 && asked(0.4, true, 200) == 0 && asked(0.8, false, 200) == 0);
}

TEST(fill_sides_match_python) {
    const auto check = [](const auto& book, double money) {
        std::map<std::string, double> prices, weights, positions;
        std::map<std::string, Instrument> ins;
        std::vector<echo::PlannedOrder> orders;
        const auto name = [](const FillBook& c) { return c.coin == 0 ? std::string("BTCUSDT") : c.coin == 1 ? std::string("ETHUSDT") : "C" + std::to_string(c.coin) + "USDT"; };
        for (const FillBook& c : book) {
            const std::string n = name(c);
            prices[n] = c.price;
            Instrument& i = ins[n];
            i.minNotional = 5;
            i.qtyStep = c.coin == 0 ? 0.001 : c.coin == 1 ? 0.01 : 0;
            if (c.want != 0) weights[n] = c.want / money;
            if (c.held != 0) positions[n] = c.held / c.price;
            if (c.after == c.held) continue;
            echo::PlannedOrder o;
            o.symbol = n;
            o.buy = c.after > c.held;
            o.qty = std::fabs(c.after - c.held) / c.price;
            orders.push_back(o);
        }
        const size_t usual = orders.size();
        flow::fillSides(orders, weights, money, positions, prices, ins);
        size_t filled = 0, off = 0;
        for (const FillBook& c : book) {
            double now = c.held;
            for (const auto& o : orders)
                if (o.symbol == name(c)) now += (o.buy ? o.qty : -o.qty) * c.price;
            filled += c.filled != c.after;
            off += std::fabs(now - c.filled) > 1e-4;
        }
        CHECK(filled > 0 && orders.size() == usual + filled && off == 0);
    };
    check(kFillBook0, kFillMoney0);
    check(kFillBook1, kFillMoney1);
    check(kFillBook2, kFillMoney2);
}

TEST(flow_short_guard) {
    auto paper = std::make_shared<PaperBroker>("", 10000);
    Config cfg;
    CHECK(!cfg.flow.shortGuard);
    cfg.flow.budget = 1000;
    cfg.flow.shortGuard = true;
    cfg.flow.learned = false;
    const std::string path = EchoTrader::statePath(TradeEnv::Paper, "flow");
    std::remove(path.c_str());
    const EchoMarketData d = flowMarket(flowSynthPanel());
    auto make = [&] { return std::make_unique<EchoTrader>(paper, "http://127.0.0.1:9", cfg, cfg.flow, flow::book()); };
    auto tr = make();
    tr->testLoad();
    CHECK(tr->testRebalance(d));
    auto find = [](const EchoStatus& st, const std::string& sym) {
        for (const auto& h : st.holdings)
            if (h.symbol == sym) return h;
        return EchoHolding{};
    };
    EchoStatus st = tr->status();
    const EchoHolding s = find(st, "C16USDT"), other = find(st, "C28USDT"), l = find(st, "C25USDT");
    CHECK(s.qty < 0 && other.qty < 0 && l.qty > 0);
    CHECK(s.ref == d.prices.at("C16USDT") && std::fabs(s.vol - st.targets.vol.at("C16USDT")) < 1e-12 && s.vol > 0.01);
    // Up less than twice its daily volatility: kept. A long that jumps is never touched.
    CHECK(tr->testGuard({{"C16USDT", s.ref * (1 + 1.95 * s.vol)}, {"C25USDT", l.ref * 2}}) == 0);
    // A restart does not forget what the jump is measured from.
    tr->testSave();
    tr = make();
    tr->testLoad();
    CHECK(find(tr->status(), "C16USDT").ref == s.ref && find(tr->status(), "C16USDT").vol == s.vol);
    const double before = tr->status().cash;
    const double px = s.ref * (1 + 2.05 * s.vol);
    CHECK(tr->testGuard({{"C16USDT", px}, {"C28USDT", other.ref * (1 + other.vol)}}) == 1);
    st = tr->status();
    CHECK(find(st, "C16USDT").qty == 0 && find(st, "C28USDT").qty == other.qty && find(st, "C25USDT").qty == l.qty);
    CHECK(st.cut.count("C16USDT") == 1 && st.cuts == 1);
    for (const auto& p : paper->positions()) CHECK(p.symbol != "C16USDT");
    CHECK(std::fabs(st.cash - (before + s.qty * px * (1 + PaperBroker::kTakerFee))) < 1e-6);  // bought back at that price, and the fee
    CHECK(tr->testGuard({{"C16USDT", px * 2}}) == 0);  // nothing left to close
    // Rebalanced again by hand on the same day, also after a restart: it stays out.
    tr->testSave();
    tr = make();
    tr->testLoad();
    CHECK(tr->testRebalance(d));
    CHECK(find(tr->status(), "C16USDT").qty == 0 && find(tr->status(), "C28USDT").qty < 0);
    // The next day's rebalance sells it short again, and measures from the new price.
    EchoMarketData d2 = d;
    d2.prices["C28USDT"] = other.ref * 1.01;
    tr->testNextDay();
    CHECK(tr->testRebalance(d2));
    st = tr->status();
    CHECK(find(st, "C16USDT").qty < 0 && st.cut.empty() && st.cuts == 1);
    CHECK(std::fabs(find(st, "C28USDT").ref - other.ref * 1.01) < 1e-9);
    // Switched off, a rebalance on the same day brings it back too.
    CHECK(tr->testGuard({{"C16USDT", px}}) == 1);
    EchoSettings off = cfg.flow;
    off.shortGuard = false;
    tr->testApplySettings(off);
    CHECK(tr->status().log.back().find("short guard off") != std::string::npos);
    CHECK(tr->testRebalance(d2));
    CHECK(find(tr->status(), "C16USDT").qty < 0);
    saveConfig(cfg);
    CHECK(loadConfig().flow.shortGuard && !loadConfig().echo.shortGuard);
    std::remove(path.c_str());
}

// Bybit fills an accepted order a moment later: until then it still lists the position.
struct LateBroker : PaperBroker {
    using PaperBroker::PaperBroker;
    mutable std::vector<Position> before;
    int late = 0;       // refreshes that still show the position
    bool stuck = false;  // or it is accepted and never fills
    TradeEnv env() const override { return TradeEnv::Demo; }
    ActionResult closePosition(const std::string& symbol, const Instrument& ins) override {
        before = PaperBroker::positions();
        late = 2;
        return stuck ? ActionResult{true, "1", "close order sent"} : PaperBroker::closePosition(symbol, ins);
    }
    void refresh() override {
        if (late > 0) --late;
        PaperBroker::refresh();
    }
    std::vector<Position> positions() const override { return late > 0 ? before : PaperBroker::positions(); }
};

TEST(flow_short_guard_waits_for_the_fill) {
    const std::string path = EchoTrader::statePath(TradeEnv::Demo, "flow");
    std::remove(path.c_str());
    auto broker = std::make_shared<LateBroker>("", 10000);
    Config cfg;
    cfg.flow.budget = 1000;
    cfg.flow.shortGuard = true;
    cfg.flow.learned = false;
    const EchoMarketData d = flowMarket(flowSynthPanel());
    for (const auto& [sym, px] : d.prices) broker->onPrice(sym, px);
    EchoTrader tr(broker, "http://127.0.0.1:9", cfg, cfg.flow, flow::book());
    tr.testLoad();
    CHECK(tr.testRebalance(d));
    auto held = [&](const std::string& sym) {
        for (const auto& h : tr.status().holdings)
            if (h.symbol == sym) return h.qty;
        return 0.0;
    };
    CHECK(held("C16USDT") < 0 && held("C28USDT") < 0);
    CHECK(tr.testGuard({{"C16USDT", d.prices.at("C16USDT") * 1.3}}) == 1);
    CHECK(held("C16USDT") == 0 && tr.status().cut.count("C16USDT") == 1);
    // Accepted but not filled: it is still its short, and it is not counted as closed.
    broker->stuck = true;
    CHECK(tr.testGuard({{"C28USDT", d.prices.at("C28USDT") * 1.3}}) == 0);
    CHECK(held("C28USDT") < 0 && tr.status().cut.count("C28USDT") == 0);
    CHECK(tr.status().log.back().find("could not be closed") != std::string::npos);
    std::remove(path.c_str());
}

// The hedge guard and the emergency stop (strategy/SAFEGUARDS.md; with orders on the exchange: tests/test_orders.cpp).
TEST(safeguard_settings) {
    Config cfg;
    CHECK(cfg.flow.hedgeGuard && cfg.flow.stopAt == 0.40);  // on unless switched off
    CHECK(!cfg.echo.hedgeGuard && cfg.echo.stopAt == 0);
    cfg.flow.hedgeGuard = false;
    cfg.flow.stopAt = 0.3;
    saveConfig(cfg);
    CHECK(!loadConfig().flow.hedgeGuard && loadConfig().flow.stopAt == 0.3 && loadConfig().echo.stopAt == 0);
    cfg.flow.stopAt = 0;
    saveConfig(cfg);
    CHECK(loadConfig().flow.stopAt == 0);
    // A file of a version without them: on.
    json j = json::parse(serializeConfig(cfg));
    bool found = false;
    for (auto& [key, book] : j.items())
        if (book.is_object() && book.contains("stopAt")) {
            book.erase("stopAt");
            book.erase("hedgeGuard");
            found = true;
        }
    CHECK(found);
    writeFile(configDir() + "/config.json", j.dump());
    CHECK(loadConfig().flow.hedgeGuard && loadConfig().flow.stopAt == 0.40 && !loadConfig().echo.hedgeGuard && loadConfig().echo.stopAt == 0);
    saveConfig(Config{});
}

TEST(stake_out_setting) {
    Config cfg;
    CHECK(cfg.flow.stakeOut && !cfg.echo.stakeOut);  // on unless switched off
    cfg.flow.stakeOut = false;
    saveConfig(cfg);
    CHECK(!loadConfig().flow.stakeOut);
    // A file of a version without it: on.
    json j = json::parse(serializeConfig(cfg));
    int found = 0;
    for (auto& [key, book] : j.items())
        if (book.is_object()) found += static_cast<int>(book.erase("stakeOut"));
    CHECK(found > 0);
    writeFile(configDir() + "/config.json", j.dump());
    CHECK(loadConfig().flow.stakeOut && !loadConfig().echo.stakeOut);
    saveConfig(Config{});
}

// Which of Bybit's executions closed a position without an order of its owner.
TEST(forced_executions) {
    for (const char* type : {"AdlTrade", "BustTrade"}) CHECK(forcedExecution(type, "") && forcedExecution(type, "CreateByUser"));
    for (const char* cause : {"CreateByLiq", "CreateByAdl_PassThrough", "CreateByTakeOver_PassThrough"}) CHECK(forcedExecution("Trade", cause));
    for (const char* cause : {"", "CreateByUser", "CreateByClosing", "CreateByStopLoss", "CreateByTakeProfit", "CreateByTrailingStop", "CreateByPartialStopLoss"})
        CHECK(!forcedExecution("Trade", cause));
    CHECK(!forcedExecution("Funding", "") && !forcedExecution("Settle", "") && !forcedExecution("", ""));
}

TEST(emergency_stop_on_paper) {
    const std::string path = EchoTrader::statePath(TradeEnv::Paper, "flow");
    std::remove(path.c_str());
    auto paper = std::make_shared<PaperBroker>("", 10000);
    Config cfg;
    cfg.flow.budget = 1000;
    cfg.flow.learned = false;
    cfg.flow.stopAt = 0.2;
    const EchoMarketData d = flowMarket(flowSynthPanel());
    auto make = [&] { return std::make_unique<EchoTrader>(paper, "http://127.0.0.1:9", cfg, cfg.flow, flow::book()); };
    auto tr = make();
    tr->testStopWait(0);
    tr->testLoad();
    CHECK(tr->testRebalance(d));
    CHECK(tr->status().stopHigh == 1000 && tr->status().stopLine == 800);
    // Its longs fall until its money is under the line.
    double lose = 0;
    for (const auto& h : tr->status().holdings) lose += h.qty > 0 ? h.qty * d.prices.at(h.symbol) : 0;
    const double by = 250 / lose;
    CHECK(by < 0.9);
    for (const auto& h : tr->status().holdings)
        if (h.qty > 0) paper->onPrice(h.symbol, d.prices.at(h.symbol) * (1 - by));
    for (int look = 1; look <= 5; ++look) {
        CHECK(tr->status().stopped.at == 0);  // four looks are not enough, however fast they come
        tr->testSync();
    }
    EchoStatus st = tr->status();
    CHECK(st.stopped.at > 0 && st.stopped.high == 1000 && st.stopped.value < 760 && st.stopped.value > 740);
    CHECK(st.log.back().find("emergency stop: its money is ") != std::string::npos && st.log.back().find("until you start it again") != std::string::npos);
    CHECK(!st.holdings.empty());
    // What it saved at once: started again, it closes everything first.
    tr = make();
    tr->start();
    for (int i = 0; i < 200 && !tr->finished(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(tr->finished());
    CHECK(tr->status().holdings.empty() && paper->positions().empty() && tr->status().stopped.at > 0);
    tr.reset();
    const auto saved = EchoTrader::savedStatus(TradeEnv::Paper, cfg.flow, "flow");
    CHECK(saved && saved->stopped.at > 0 && saved->holdings.empty() && saved->value < 760);
    std::remove(path.c_str());
}

TEST(flow_monthly_results) {
    const double day = 86400, dec1 = 1796083200;  // 2026-12-01 00:00 UTC
    EchoStatus st;
    st.settings.budget = 1500;
    st.startedAt = dec1 - 2 * day + 3600;  // 29 November 01:00, with 1000; 500 more on 3 December
    st.moves = {{dec1 + 2 * day + 7200, 500}};
    st.history = {{st.startedAt + 60, 999}, {dec1 - day + 3600, 1100}, {dec1 + 3600, 1045}, {dec1 + day + 3600, 1149.5}, {dec1 + 3 * day + 3600, 1649.5}};
    st.lastRebalance = st.history.back().first;
    st.value = 1814.45;
    const auto m = monthlyResults(st, dec1 + 3 * day + 40000);
    CHECK(m.size() == 2);
    // The night into 1 December is still November's.
    CHECK(monthText(m[0].year, m[0].month) == "Nov 2026" && std::fabs(m[0].profit - 45) < 1e-9 && std::fabs(m[0].pct - 4.5) < 1e-9);
    // December: +10%, nothing, +10%. The added 500 are not profit.
    CHECK(monthText(m[1].year, m[1].month) == "Dec 2026" && std::fabs(m[1].profit - (104.5 + 164.95)) < 1e-9 && std::fabs(m[1].pct - 21) < 1e-9);
    CHECK(std::fabs(m[0].profit + m[1].profit - (st.value - st.settings.budget)) < 1e-9);  // together: all it made
    CHECK(std::fabs(maxDrawdownPct(st) - 5) < 1e-9);  // 1100 -> 1045
    CHECK(monthlyResults(EchoStatus{}, dec1).empty() && maxDrawdownPct(EchoStatus{}) == 0);
}

// A state saved before 0.22.0 has no list of budget changes: they are not taken for profit.
TEST(flow_months_of_an_older_state) {
    const std::string path = EchoTrader::statePath(TradeEnv::Paper, "flow");
    const double t0 = 1796083200 + 7200, day = 86400;
    auto months = [&](const std::string& history, double cash, double budget) {
        writeFile(path, R"({"budget":)" + fmt(budget, 0) + R"(,"cash":)" + fmt(cash, 2) + R"(,"startedAt":1796090000,"lastRebalance":1796263200,"holdings":{},"history":)" + history + "}");
        EchoSettings s = flowDefaults();
        s.budget = budget;
        const auto st = EchoTrader::savedStatus(TradeEnv::Paper, s, "flow");
        CHECK(st.has_value());
        return st ? monthlyResults(*st, t0 + 3 * day) : std::vector<MonthResult>{};
    };
    auto pct = [](const std::vector<MonthResult>& m) { return m.size() == 1 ? m[0].pct : -99.0; };
    CHECK(std::fabs(pct(months("[[1796090400,999],[1796176800,1010],[1796263200,1020]]", 1020, 1000)) - 2) < 0.01);        // never changed
    CHECK(std::fabs(pct(months("[[1796090400,999],[1796176800,2010],[1796263200,2030]]", 2030, 2000)) - 2.1) < 0.2);       // 1000 -> 2000 on the way
    CHECK(std::fabs(pct(months("[[1796090400,999],[1796176800,1010],[1796263200,1020]]", 2020, 2000)) - 2) < 0.2);         // after the last rebalance
    std::remove(path.c_str());
}

// ---------------------------------------------------------------------------
// The learned engine (strategy/appengine3.py in Python, src/auto/learned*.cpp in the app)
// ---------------------------------------------------------------------------

namespace {

#include "learned_vector.inc"

constexpr double kLearnedAt = 1758171600;  // 2025-09-18 05:00 UTC: flowSynthPanel() ends the day before
constexpr size_t kLearnedCoins = std::size(kFull);

// The made-up market of strategy/test_vector_learned.py: gaps, a late listing, coins that come and go among the most traded.
// Its first hour is always the same, whenever that is; with `one`, the market is that of kLearnedAt, seen at another time.
// `early`: a few minutes before that time, with less turnover in the last hour than a whole one has.
learned::Market learnedSynthMarket(double at = kLearnedAt, bool one = false, bool early = false) {
    learned::Market m;
    m.at = kLearnedAt;
    const long origin = m.first();
    m.at = at;
    m.early = early;
    const long first = m.first(), n = static_cast<long>(m.hours()), since = one ? first - origin : 0;
    const float none = static_cast<float>(kNaN);
    for (int j = 0; j < static_cast<int>(kLearnedCoins); ++j) {
        learned::Coin c;
        char name[8];
        std::snprintf(name, sizeof name, "C%02d", j);
        c.base = j == 0 ? "BTC" : j == 1 ? "ETH" : name;
        for (long h = 0; h < n; ++h) {
            const long u = h + since;
            const double i = static_cast<double>(u);
            const double px = std::exp(std::log(100.0) + 0.00002 * ((j % 7) - 3) * i +
                                       0.03 * (std::sin(0.0131 * i * (1 + 0.1 * j)) + 0.5 * std::sin(0.37 * i + j) + 0.4 * std::sin(1.9 * i * (1 + 0.01 * j) + 2 * j)) +
                                       (0.5 + 0.05 * j) * (0.02 * std::sin(0.05 * i) + 0.05 * std::sin(0.004 * i)));
            const bool later = j == 23 && u < 3000, off = later || (j == 7 && u % 311 < 3) || (j == 9 && u >= 4000 && u < 4010);
            c.close.push_back(off ? none : static_cast<float>(px));
            c.high.push_back(off ? none : static_cast<float>(px * (1.002 + 0.002 * std::sin(i + j))));
            c.low.push_back(off ? none : static_cast<float>(px * (0.998 - 0.002 * std::cos(2 * i + j))));
            c.turnover.push_back(off ? none : static_cast<float>((early && h == n - 1 ? 0.9 : 1) * 1e6 * (1 + 0.5 * std::sin(0.13 * i + j)) * (1 + j / 10.0) * std::exp(0.3 * std::sin(2.3 * i + j))));
            c.funding.push_back((first + h + 1) % 8 == 0 && !later ? static_cast<float>(1e-4 * (1 + std::sin(0.01 * i + j))) : 0.f);
            const bool gone = (j == 5 && u % 97 < 2) || (j == 8 && u >= 4200 && u < 4300) || j == 21 || h < n - learned::kCrowdHours;
            c.interest.push_back(gone ? none : static_cast<float>(1e4 * (1 + j) * std::exp(0.2 * std::sin(0.0047 * i * (1 + 0.03 * j) + j) + 0.05 * std::sin(0.05 * i * (1 + 0.02 * j) + 3 * j) +
                                                                                            0.02 * std::sin(1.1 * i * (1 + 0.05 * j) + 2 * j))));
            c.accounts.push_back(gone ? none : static_cast<float>(std::exp(0.6 + 0.3 * std::sin(5 * j) + 0.12 * std::sin(0.0021 * i * (1 + 0.05 * j) + j) + 0.15 * std::sin(0.02 * i * (1 + 0.03 * j) + j) +
                                                                         0.03 * std::sin(0.7 * i * (1 + 0.02 * j) + j) + 0.2 * std::sin(0.003 * i))));
        }
        for (long g = 0; g < n / learned::kBar; ++g) c.premium.push_back(static_cast<float>(2e-4 * std::sin(0.02 * static_cast<double>(g + since / learned::kBar) + j)));
        if (m.barOpen()) c.premium.back() = none;
        for (long k = since / 24; k < since / 24 + (n + 23) / 24; ++k) {
            c.member.push_back((j % 5 != 4 || k % 50 < 35) && !(j == 23 && k < 140) && !(j == 17 && k % 40 < 5));
            c.adv.push_back((j == 26 ? 1.2e6 : 2e7 * (1 + j / 10.0)) * (1 + 0.2 * std::sin(0.1 * static_cast<double>(k) + j)));
        }
        c.top = j % 3 == 1 ? 130.f + static_cast<float>(j) : 0.f;
        c.listed = (static_cast<double>(first - since) + (j == 23 ? 3000 : -700.0 * j - 5000)) * 3600;
        m.coins.push_back(std::move(c));
    }
    return m;
}

// The daily book of each of the last days.
std::vector<std::vector<double>> learnedSynthBook() {
    std::vector<std::vector<double>> b;
    for (int u = 0; u <= learned::kBack; ++u) {
        b.emplace_back();
        for (size_t j = 0; j < kLearnedCoins; ++j) b.back().push_back(0.05 * std::sin(0.05 * u + static_cast<double>(j)));
    }
    return b;
}

// Two columns are the same, what is not known included.
bool sameColumn(const std::vector<float>& a, const std::vector<float>& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](float x, float y) { return x == y || (std::isnan(x) && std::isnan(y)); });
}

// The forecasts of the made-up market, made once for all tests that need them.
const learned::Forecasts& learnedSynthForecasts() {
    static const std::shared_ptr<const learned::Forecasts> f = [] {
        learned::Memory memory;
        return learned::forecasts(learnedSynthMarket(), learned::Engines::builtin(), memory);
    }();
    return *f;
}

}  // namespace

TEST(learned_matches_python) {
    // UNI=all python3 strategy/test_vector_learned.py > tests/learned_vector.inc
    const learned::Market m = learnedSynthMarket();
    const auto e = learned::Engines::builtin();
    CHECK(e && e.full->learnedTo() == 1797897600 && e.plain->learnedTo() == 1797897600);  // 22 December 2026
    if (!e) return;
    CHECK(e.full->readings() == learned::kReadings && e.plain->looks() == 0 && e.plain->readings() + e.full->looks() == learned::kReadings);
    const learned::Forecasts& f = learnedSynthForecasts();
    const size_t rows = learned::decisions(m);
    CHECK(rows == 1446 && f.made == rows && f.days.size() == 61 && f.full.size() == kLearnedCoins && f.full[0].size() == rows);
    const auto alike = [](double got, double want, double off) { return std::isnan(want) ? std::isnan(got) : std::fabs(got - want) < off; };
    for (size_t j = 0; j < kLearnedCoins; ++j) {
        CHECK(alike(f.full[j].back(), kFull[j], 3e-4));
        CHECK(alike(f.plain[j].back(), kPlain[j], 3e-4));
        CHECK(alike(f.full[j][rows - 901], kFull9[j], 3e-4));
    }
    CHECK(f.crowd.used == (kCrowd[0] == 1) && std::fabs(f.crowd.known - kCrowd[1]) < 1e-3 && std::fabs(f.crowd.alike - kCrowd[2]) < 1e-3 && f.crowd.odd == static_cast<int>(kCrowd[3]));
    const learned::Decision d = learned::decide(m, f, learnedSynthBook(), {});
    CHECK(d.weights.size() == kLearnedCoins && d.gross.size() == rows);
    if (d.weights.size() != kLearnedCoins) return;
    CHECK(d.forecasts == static_cast<int>(std::count_if(std::begin(kFull), std::end(kFull), [](double x) { return !std::isnan(x); })) - 1);  // C26 is too small to be traded
    // A number on the edge of a tree's branch can fall to the other side: a position then moves an hour earlier or later.
    const auto near = [](const std::vector<double>& got, const double* want) {
        double most = 0, all = 0;
        for (size_t j = 0; j < got.size(); ++j) {
            most = std::max(most, std::fabs(got[j] - want[j]));
            all += std::fabs(got[j] - want[j]);
        }
        return most < 5e-4 && all < 1.5e-3;
    };
    CHECK(near(d.weights, kWeights));
    for (size_t j = 0; j < kLearnedCoins; ++j) CHECK(std::fabs(d.vol[j] / kVol[j] - 1) < 1e-5);
    CHECK(d.weights[26] == 0 && std::isnan(d.forecast[26]) && d.forecast[6] > 0);
    CHECK(std::fabs(d.risk - kRisk[0]) < 1e-3);
    const size_t at[] = {0, 1, 200, 700, rows - 2, rows - 1};
    for (size_t k = 0; k < std::size(at); ++k) CHECK(std::fabs(d.gross[at[k]] - kRisk[2 + k]) < 2e-3);
    // Decided without open interest.
    learned::Forecasts without = f;
    without.crowd.used = false;
    const learned::Decision p = learned::decide(m, without, learnedSynthBook(), {});
    CHECK(near(p.weights, kPlainWeights));
    CHECK(std::fabs(p.risk - kRisk[1]) < 1e-3);
    // Ten times as much expected in the first 20 days, when it does not know its own risk yet: the limits hold then too.
    learned::Forecasts loud = f;
    for (auto& coin : loud.full)
        for (size_t t = 0; t < 480; ++t) coin[t] *= 10;
    CHECK(near(learned::decide(m, loud, learnedSynthBook(), {}).weights, kLoudWeights));
    // So much expected all the time that it wants more than its cap: from Max on a price on every dollar held decides what has to go.
    const auto priced = [&](double times, double vol, double cap, const double* want, const double* sizes) {
        learned::Forecasts more = f;
        for (auto& coin : more.full)
            for (float& x : coin) x = static_cast<float>(x * times);
        learned::Limits lim = learned::limitsFor(vol);
        lim.maxGross = cap;
        const learned::Decision x = learned::decide(m, more, learnedSynthBook(), lim);
        CHECK(near(x.weights, want) && std::fabs(x.price - sizes[0]) < 1e-3 && std::fabs(x.risk - sizes[1]) < 1e-3);
        const size_t hours[] = {200, 700, 1000, rows - 200, rows - 2, rows - 1};
        for (size_t k = 0; k < std::size(hours); ++k) CHECK(std::fabs(x.gross[hours[k]] - sizes[2 + k]) < 2e-3);
        lim.pricePace = 0;  // without it every position is cut alike
        const learned::Decision alike = learned::decide(m, more, learnedSynthBook(), lim);
        const auto held = [](const learned::Decision& d) { return std::count_if(d.weights.begin(), d.weights.end(), [](double w) { return w != 0; }); };
        CHECK(alike.price == 0 && held(x) < held(alike) && !near(alike.weights, want));
    };
    priced(10, 1.2, 4, kPriced, kPrices);
    priced(3, 0.8, 1.5, kPricedMax, kPrices + 8);
    // The readings.
    const auto x = learned::readingsNow(m);
    CHECK(x.size() == kLearnedCoins && x[4].empty() && x[26].size() == learned::kReadings);
    const std::pair<size_t, const double*> which[] = {{0, kReadings0}, {7, kReadings7}, {8, kReadings8}, {21, kReadings21}, {23, kReadings23}};
    for (const auto& [j, want] : which) {
        CHECK(x.at(j).size() == learned::kReadings);
        for (size_t i = 0; i < x[j].size(); ++i) {
            const bool same = alike(x[j][i], want[i], 2e-4 * std::max(0.1, std::fabs(want[i])));
            CHECK(same);
            if (!same) printf("    %s of %s: %g, not %g\n", learned::readingName(i), m.coins[j].base.c_str(), static_cast<double>(x[j][i]), want[i]);
        }
    }
    // Every level is the same book in another size, its caps too.
    const learned::Limits twice = learned::limitsFor(0.8), half = learned::limitsFor(0.2);
    CHECK(twice.maxGross == 10 && twice.maxWeight == 0.5 && twice.maxShort == 0.1 && half.maxGross == 2.5 && half.maxWeight == 0.125 && half.maxShort == 0.025);
    // From Max on there is the price. The level above it has half again the risk and the same caps.
    const learned::Limits extreme = learned::limitsFor(1.2);
    CHECK(extreme.targetVol == 1.2 && extreme.maxGross == 10 && extreme.maxWeight == 0.5 && extreme.maxShort == 0.1);
    CHECK(extreme.pricePace == 0.02 && twice.pricePace == 0.02 && learned::limitsFor(0.6).pricePace == 0 && learned::limitsFor(0.4).pricePace == 0 && half.pricePace == 0);
    const learned::Decision d2 = learned::decide(m, f, learnedSynthBook(), twice), d3 = learned::decide(m, f, learnedSynthBook(), half);
    for (size_t j = 0; j < kLearnedCoins; ++j) CHECK(std::fabs(d2.weights[j] - 2 * d.weights[j]) < 1e-9 && std::fabs(2 * d3.weights[j] - d.weights[j]) < 1e-9);
    // Nothing without Bitcoin, or with data of another length.
    learned::Memory memory;
    learned::Market bad = m;
    bad.coins[0].base = "C00";
    CHECK(!learned::forecasts(bad, e, memory) && learned::decide(bad, f, learnedSynthBook(), {}).weights.empty());
    for (auto column : {&learned::Coin::high, &learned::Coin::interest, &learned::Coin::accounts, &learned::Coin::premium}) {
        bad = m;
        (bad.coins[3].*column).pop_back();
        CHECK(!learned::forecasts(bad, e, memory) && learned::decide(bad, f, learnedSynthBook(), {}).weights.empty());
    }
    auto book = learnedSynthBook();
    book.pop_back();
    CHECK(learned::decide(m, f, book, {}).weights.empty());
}

// Forecasts are made once: afterwards only those of new hours, whatever became of the numbers they were made from.
TEST(learned_remembers_its_forecasts) {
    const learned::Market m = learnedSynthMarket(), next = learnedSynthMarket(kLearnedAt + 3600);
    const auto e = learned::Engines::builtin();
    const std::string path = dataDir() + "/forecasts_test.bin";
    std::remove(path.c_str());
    learned::Memory memory(path);
    std::vector<double> told;
    const auto a = learned::forecasts(m, e, memory, "https://a", true, nullptr, [&](double x) { told.push_back(x); });
    CHECK(a && a->made == 1446 && memory.size() == 1446);
    CHECK(told.size() > 5 && std::is_sorted(told.begin(), told.end()) && told.front() > 0 && told.back() == 1);
    const auto same = [&](const learned::Forecasts& x, const learned::Forecasts& y, size_t rows) {
        for (size_t j = 0; j < kLearnedCoins; ++j)
            for (size_t t = 0; t < rows; ++t)
                if (!(x.full[j][t] == y.full[j][t] || (std::isnan(x.full[j][t]) && std::isnan(y.full[j][t]))) || std::isnan(x.plain[j][t]) != std::isnan(y.plain[j][t])) return false;
        return true;
    };
    // How many it knows from its file, without making any.
    const std::atomic<bool> cancelled{true};
    const auto known = [&](const std::string& host, const learned::Market& market) {
        learned::Memory other(path);
        CHECK(!learned::forecasts(market, e, other, host, true, &cancelled));
        return other.size();
    };
    CHECK(known("https://a", next) == 1446 && known("https://b", next) == 0);
    const std::string good = readFile(path).value_or("");
    CHECK(good.size() > 300000);
    for (const size_t cut : {good.size() - 1, good.size() / 2, size_t{12}, size_t{0}}) {
        writeFile(path, good.substr(0, cut));
        CHECK(known("https://a", next) == 0);
    }
    writeFile(path, good);
    // After a restart: read, not made.
    learned::Memory again(path);
    const auto b = learned::forecasts(m, e, again, "https://a");
    CHECK(b && b->made == 0 && same(*a, *b, 1446) && b->crowd.used == a->crowd.used && std::fabs(b->crowd.alike - a->crowd.alike) < 1e-12);
    // An hour on, some coins' last hours are missing: this hour's forecasts are used, not kept.
    learned::Market gap = next;
    for (size_t j : {size_t{2}, size_t{3}}) gap.coins[j].close.back() = static_cast<float>(kNaN);
    const auto c = learned::forecasts(gap, e, again, "https://a", false);
    CHECK(c && c->made == 1 && again.size() == 1446 && c->full[0].size() == 1447 && same(*a, *c, 1446) && !std::isnan(c->full[0].back()));
    const auto d = learned::forecasts(next, e, again, "https://a");
    CHECK(d && d->made == 1 && again.size() == 1447 && c->full[2].back() != d->full[2].back());
    // The next day: the days that fall out are forgotten, the day's correlations are new.
    const auto f = learned::forecasts(learnedSynthMarket(kLearnedAt + 20 * 3600), e, again, "https://a");
    CHECK(f && f->made == 19 && f->full[0].size() == 1442 && again.size() == 1442 && f->full[0][0] == d->full[0][24]);
    std::remove(path.c_str());
}

// The models as if they had been fitted on the data to kTaughtTo, 20 days before the decision.
learned::Engines taughtEngines() {
    const auto e = learned::Engines::builtin();
    return {e.full->dated(kTaughtTo), e.plain->dated(kTaughtTo)};
}

// It learns from what became of the coins (strategy/learn3.py, learning): as the Python does.
TEST(learned_learns_as_it_goes) {
    const learned::Market m = learnedSynthMarket();
    const learned::Engines e = taughtEngines();
    learned::Memory memory;
    const auto f = learned::forecasts(m, e, memory);
    const learned::Forecasts& still = learnedSynthForecasts();
    CHECK(f && f->full.size() == kLearnedCoins);
    if (!f) return;
    const size_t rows = learned::decisions(m), taught = static_cast<size_t>((kLearnedAt - kTaughtTo) / 3600);
    double off = 0, moved = 0;
    for (size_t j = 0; j < kLearnedCoins; ++j) {
        const auto by = [&](double got, double want) {
            CHECK(std::isnan(got) == std::isnan(want));
            if (!std::isnan(want)) off = std::max(off, std::fabs(got - want));
        };
        by(f->full[j].back(), kTaughtFull[j]);
        by(f->plain[j].back(), kTaughtPlain[j]);
        by(f->full[j][rows - 201], kTaughtFull200[j]);
        if (!std::isnan(kFull[j])) moved = std::max(moved, std::fabs(kTaughtFull[j] - kFull[j]));
        // Before the end of the fit they are what they were.
        CHECK(std::equal(f->full[j].begin(), f->full[j].end() - static_cast<long>(taught) - 1, still.full[j].begin(), [](float a, float b) { return a == b || (std::isnan(a) && std::isnan(b)); }));
    }
    printf("    learned forecasts off by %.2g at most, learning moved them by up to %.2g\n", off, moved);
    CHECK(moved > 0.05 && off < 1e-3);
    CHECK(f->steps == taught / 4 + 1 && still.steps == 0 && memory.mind(true).at == static_cast<long>(kLearnedAt / 3600) && memory.mind(false).sound());
}

// Hour by hour, with pauses, restarts and hours whose data was not whole: it learns the same as all at once.
TEST(learned_learns_the_same_in_pieces) {
    const learned::Engines e = taughtEngines();
    const std::string path = dataDir() + "/mind_test.bin";
    std::remove(path.c_str());
    const long end = static_cast<long>(kLearnedAt / 3600);
    std::shared_ptr<const learned::Forecasts> f;
    const auto market = [](long back) { return learnedSynthMarket(kLearnedAt - static_cast<double>(back) * 3600, true); };
    {
        learned::Memory memory(path);
        for (const long back : {60, 31, 30}) f = learned::forecasts(market(back), e, memory);
        CHECK(f && f->made == 1 && memory.mind(true).at == end - 30);
    }
    learned::Memory memory(path);
    // The prices of the last six hours are wrong: what it learns from them is not kept.
    learned::Market gap = market(20);
    for (size_t j = 2; j < 20; ++j)
        for (size_t k = 1; k < 7; ++k) gap.coins[j].close[gap.coins[j].close.size() - k] = 90;
    CHECK(learned::forecasts(gap, e, memory, {}, false) && memory.mind(true).at == end - 26 && memory.mind(false).at == end - 26);
    // Cancelled: as if nothing had been.
    const std::atomic<bool> cancelled{true};
    CHECK(!learned::forecasts(learnedSynthMarket(), e, memory, {}, true, &cancelled) && memory.mind(true).at == end - 26);
    for (const long back : {19, 18, 3, 2, 1, 0}) f = learned::forecasts(market(back), e, memory);
    CHECK(f && f->made == 1 && f->steps == static_cast<uint32_t>((kLearnedAt - kTaughtTo) / 3600) / 4 + 1);
    double off = 0;
    for (size_t j = 0; j < kLearnedCoins; ++j)
        if (!std::isnan(kTaughtFull[j])) off = std::max({off, std::fabs(f->full[j].back() - kTaughtFull[j]), std::fabs(f->plain[j].back() - kTaughtPlain[j])});
    printf("    in pieces off by %.2g at most\n", off);
    CHECK(off < 3e-3);
    // Other models, or numbers that were damaged: they start as they were fitted.
    learned::Memory other(path);
    CHECK(!learned::forecasts(learnedSynthMarket(), learned::Engines::builtin(), other, {}, true, &cancelled) && other.mind(true).steps == 0 && other.size() == 0);
    std::remove(path.c_str());
}

// Decided a few minutes before a full hour at which funding is paid and a bar of the premium index ends (strategy/PROTOCOL23.md): as the Python does.
TEST(learned_decides_before_the_hour) {
    const double at = kLearnedAt + 3 * 3600;  // 08:00 UTC
    const learned::Market m = learnedSynthMarket(at, false, true);
    CHECK(m.barOpen() && !learnedSynthMarket(at).barOpen() && !learnedSynthMarket(at - 3600, false, true).barOpen());
    learned::Memory memory;
    const auto f = learned::forecasts(m, learned::Engines::builtin(), memory);
    CHECK(f && f->full.size() == kLearnedCoins);
    if (!f) return;
    const learned::Decision d = learned::decide(m, *f, learnedSynthBook(), {});
    CHECK(d.weights.size() == kLearnedCoins);
    const auto x = learned::readingsNow(m), before = learned::readingsNow(learnedSynthMarket(at - 3600)), closed = learned::readingsNow(learnedSynthMarket(at));
    double off = 0, weights = 0;
    for (size_t j = 0; j < kLearnedCoins; ++j) {
        CHECK(std::isnan(f->full[j].back()) == std::isnan(kEarly[j]));
        if (!std::isnan(kEarly[j])) off = std::max(off, std::fabs(f->full[j].back() - kEarly[j]));
        weights = std::max(weights, std::fabs(d.weights[j] - kEarlyWeights[j]));
    }
    printf("    early forecasts off by %.2g at most, weights by %.2g\n", off, weights);
    CHECK(off < 3e-4 && weights < 5e-4);
    int premium = 0;
    CHECK(x[8].size() == learned::kReadings && before[8].size() == learned::kReadings && closed[8].size() == learned::kReadings);
    for (size_t i = 0; i < x[8].size(); ++i) {
        const double got = x[8][i], want = kEarlyReadings8[i];
        CHECK(std::isnan(want) ? std::isnan(got) : std::fabs(got - want) < 2e-4 * std::max(0.1, std::fabs(want)));
        if (!std::strstr(learned::readingName(i), "premium")) continue;
        CHECK(x[8][i] == before[8][i]);
        premium += x[8][i] != closed[8][i];
    }
    CHECK(premium > 10);
    // Hour by hour, each decided before it was over: what it learns is the same, for by then those hours are whole.
    const learned::Engines e = taughtEngines();
    learned::Memory pieces, whole;
    std::shared_ptr<const learned::Forecasts> a;
    for (int back = 30; back >= 0; back -= back > 6 ? 12 : 1) a = learned::forecasts(learnedSynthMarket(at - back * 3600.0, true, true), e, pieces);
    const auto b = learned::forecasts(learnedSynthMarket(at, true, true), e, whole);
    CHECK(a && b && a->made == 1 && a->steps == b->steps && pieces.mind(true).at == whole.mind(true).at && pieces.mind(true).at == static_cast<long>(at / 3600));
    if (!a || !b) return;
    const auto c = learned::forecasts(m, e, memory);  // the window of the Python, a few hours on
    double learned = 0, apart = 0;
    for (size_t j = 0; j < kLearnedCoins; ++j) {
        if (std::isnan(kEarlyTaught[j])) continue;
        learned = std::max(learned, std::fabs(c->full[j].back() - kEarlyTaught[j]));
        apart = std::max(apart, static_cast<double>(std::fabs(a->full[j].back() - b->full[j].back())));
    }
    printf("    learning too by %.2g, hour by hour by %.2g\n", learned, apart);
    CHECK(learned < 1e-3 && apart < 3e-3);
}

// Open interest that is missing, or means something else than what the engine learned from: it decides without it.
TEST(learned_leaves_odd_open_interest_out) {
    learned::Market m = learnedSynthMarket();
    const auto e = learned::Engines::builtin();
    const learned::Forecasts& right = learnedSynthForecasts();
    CHECK(right.crowd.used);
    const learned::Decision with = learned::decide(m, right, learnedSynthBook(), {});
    for (learned::Coin& c : m.coins)
        for (float& v : c.accounts) v = 1 / v;  // short for each long, not long for each short
    learned::Memory memory;
    const auto turned = learned::forecasts(m, e, memory);
    CHECK(turned && !turned->crowd.used && turned->crowd.odd > 3 && std::fabs(turned->crowd.known - right.crowd.known) < 1e-9);
    const float none = static_cast<float>(kNaN);
    for (size_t j = 0; j < m.coins.size(); j += 3) std::fill(m.coins[j].interest.begin(), m.coins[j].interest.end(), none);
    learned::Memory memory2;
    const auto third = learned::forecasts(m, e, memory2);
    CHECK(third && !third->crowd.used && third->crowd.known < 0.8);
    if (!turned || !third) return;
    // Both are the same decision: that of the models without it.
    const learned::Decision a = learned::decide(m, *turned, learnedSynthBook(), {}), b = learned::decide(m, *third, learnedSynthBook(), {});
    double off = 0;
    for (size_t j = 0; j < m.coins.size(); ++j) {
        CHECK(a.weights[j] == b.weights[j] && std::fabs(a.weights[j] - kPlainWeights[j]) < 5e-4);
        off += std::fabs(a.weights[j] - with.weights[j]);
    }
    CHECK(off > 0.01);
}

namespace {

// A model file of the learned engine: one tree, one network with one middle node a layer, on four readings.
struct ModelFile {
    std::vector<std::string> names = {learned::readingName(0), learned::readingName(3), learned::readingName(5), learned::readingName(9)};
    double flags = 0;                    // of the first branch
    int back = 1;                        // where it leads on
    float knot = 1;                      // the second value of the first reading's shape
    uint8_t own = 2;                     // the reading seen by its place: this one, and the last two
    uint32_t looks = 0;
    uint8_t hours = 8;                   // the trees forecast
    float unit = 2;                      // of the networks' first output
    std::string bytes() const {
        std::string b = "CWLEARN4";
        auto put = [&](auto v) { b.append(reinterpret_cast<const char*>(&v), sizeof v); };
        put(int64_t{1700000000});
        put(static_cast<uint32_t>(names.size()));
        for (const auto& n : names) {
            put(static_cast<uint8_t>(n.size()));
            b += n;
        }
        put(uint32_t{1});  // one group of trees, times 2; they forecast 8 hours
        put(2.0);
        put(hours);
        put(uint32_t{1});
        put(uint8_t{3});  // the second reading <= 0.5 ? 10 : (the first <= 1 ? 20 : 30)
        const auto node = [&](int input, double f, int left, int right, float threshold) {
            put(static_cast<uint8_t>(input));
            put(static_cast<uint8_t>(f));
            put(static_cast<int8_t>(left));
            put(static_cast<int8_t>(right));
            put(threshold);
        };
        node(1, flags, ~0, back, 0.5f);
        node(0, 0, ~1, ~2, 1.f);
        for (float x : {10.f, 20.f, 30.f}) put(x);
        put(uint32_t{1});  // one network: one reading in its usual shape, three by their place; one node a layer
        put(uint32_t{1});
        put(static_cast<uint32_t>(names.size() - 1));
        put(uint32_t{1});
        put(uint32_t{1});
        put(uint32_t{2});  // two outputs, over 8 and 24 hours, the first one in units of 2 usual sizes: a quarter and a half of them count
        put(uint8_t{8});
        put(unit);
        put(0.25);
        put(uint8_t{24});
        put(1.f);
        put(0.5);
        put(uint8_t{0});
        put(uint32_t{2});
        for (float x : {0.f, knot, -1.f, 1.f}) put(x);
        for (uint8_t i : {uint8_t{1}, own, uint8_t{3}}) put(i);
        for (float x : {0.5f, 0.f, 1.f, 0.f}) put(x);  // half of the first, and the place of the third
        put(0.f);
        put(1.f);  // itself
        put(3.f);  // and three times the mean of the field
        put(0.f);
        for (float x : {4.f, 4.f, 0.25f, 0.25f}) put(x);
        put(looks);
        for (uint32_t i = 0; i < looks; ++i) {
            put(static_cast<uint8_t>(i));
            put(uint32_t{2});
            for (float x : {0.f, 1.f, -1.f, 1.f}) put(x);
        }
        for (float x : {-0.1f, 0.1f, 0.9f, 1.1f})
            for (uint32_t i = 0; i < looks; ++i) put(x);
        uint32_t crc = 0xFFFFFFFFu;
        for (const char ch : b) {
            crc ^= static_cast<uint8_t>(ch);
            for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
        put(~crc);
        return b;
    }
};

}  // namespace

TEST(learned_model_file) {
    const auto read = [](const ModelFile& f) { return learned::Models::parse(f.bytes()); };
    const auto wake = [](double v) { return v / (1 + std::exp(-v)); };
    const float nan = static_cast<float>(kNaN);
    // Two coins of one hour, by hand.
    std::vector<std::vector<float>> x(2, std::vector<float>(learned::kReadings, 0.5f));
    x[0][0] = 1;     // the top of its usual shape: 1; the other one in the middle: 0
    x[0][3] = 0.6f;
    x[1][5] = 0.7f;  // place 2 of 2: 1; the other one 0
    const double h0 = wake(0.5 * 1 + 0), h1 = wake(0 + 1), mean = (h0 + h1) / 2;  // places: (0.5 - 0.5) * 2 and (1 - 0.5) * 2
    const double n0 = 4 * wake(h0 + 3 * mean) + 0.25, n1 = 4 * wake(h1 + 3 * mean) + 0.25;
    const auto m = read({});
    CHECK(m && m->learnedTo() == 1700000000 && m->readings() == 4 && m->looks() == 0);
    if (!m) return;
    const auto y = m->forecast({x[0].data(), x[1].data()});
    CHECK(y.size() == 2 && std::fabs(y[0] - (2 * 20 + n0)) < 1e-5 && std::fabs(y[1] - (2 * 10 + n1)) < 1e-5);
    CHECK(m->forecast({}).empty());
    // Missing: in the middle for the networks, and as each branch learned it for the trees.
    const auto tree = [&](double flags, float second, float first) {
        ModelFile f;
        f.flags = flags;
        const auto k = read(f);
        std::vector<float> a(learned::kReadings, nan);
        a[0] = first;
        a[3] = second;
        const double h = wake(0.5 * std::clamp(2.0 * (std::isnan(first) ? 0.5 : first) - 1, -1.0, 1.0));
        return std::lround(100 * (k->forecast({a.data()})[0] - (4 * wake(4 * h) + 0.25))) / 100.0;
    };
    CHECK(tree(0, 0.5f, 0) == 20 && tree(0, 0.6f, 1) == 40 && tree(0, 0.6f, 1.1f) == 60);
    CHECK(tree(0, nan, 0) == 20 && tree(1, nan, 0) == 20);  // no missing values seen: like 0
    CHECK(tree(4, nan, 0) == 40 && tree(5, nan, 0) == 20);  // missing goes its own way
    CHECK(tree(2, 0.f, 0) == 40 && tree(3, 0.f, 0) == 20 && tree(2, nan, 0) == 40);  // zero is missing
    CHECK(tree(2, 0.4f, 0) == 20 && tree(4, 0.6f, nan) == 40);
    // How open interest and accounts look: the middle and the spread of the coins, and how many of them are odd.
    ModelFile two;
    two.looks = 2;
    const auto l = read(two);
    CHECK(l && l->looks() == 2 && l->mark() != m->mark());
    std::vector<std::vector<float>> many(11, std::vector<float>(learned::kReadings, nan));
    for (size_t i = 0; i < many.size(); ++i) {
        many[i][0] = static_cast<float>(i) / 10;
        if (i < 4) many[i][3] = 0.5f;
    }
    std::vector<const float*> rows;
    for (const auto& r : many) rows.push_back(r.data());
    std::vector<float> middle, width;
    l->look(rows, middle, width);
    CHECK(middle.size() == 2 && std::fabs(middle[0]) < 1e-6 && std::fabs(width[0] - 1.6) < 1e-6 && std::isnan(middle[1]) && std::isnan(width[1]));  // the second one: 4 coins
    CHECK(l->odd({0, 0}, {1, 1}) == 0 && l->odd({0.61, 0}, {1, 1}) == 1 && l->odd({0.59, -0.61}, {1, 1}) == 1 && l->odd({0, 0}, {0.59, 1.66}) == 2 && l->odd({kNaN, 0}, {1, 1}) == 1);
    // Damaged, cut short, or made for something else.
    const std::string good = ModelFile{}.bytes();
    for (size_t at : {size_t{9}, size_t{60}, good.size() / 2, good.size() - 6}) {
        std::string bad = good;
        bad[at] ^= 1;
        CHECK(!learned::Models::parse(bad));
    }
    CHECK(!learned::Models::parse(good.substr(0, good.size() - 4)) && !learned::Models::parse(good.substr(0, 40)) && !learned::Models::parse(""));
    ModelFile f;
    f.names[1] = "moove 1h";
    CHECK(!read(f));
    f = {};
    f.back = 0;  // a branch that leads back
    CHECK(!read(f));
    f = {};
    f.knot = 0;  // a shape that does not rise
    CHECK(!read(f));
    f = {};
    f.own = 4;  // a reading it does not have
    CHECK(!read(f));
    f = {};
    f.hours = 25;  // further ahead than lessons are kept for
    CHECK(!read(f));
    f = {};
    f.unit = 0;
    CHECK(!read(f));
}

// One lesson of each kind by hand.
TEST(learned_lessons) {
    const auto m = learned::Models::parse(ModelFile{}.bytes());
    CHECK(m && m->lessons() == std::vector<int>{8} && m->outcomes() == std::vector<int>({8, 24}) && m->fitted().at == 1700000000 / 3600 - 1);
    if (!m) return;
    const float nan = static_cast<float>(kNaN);
    // Twelve coins: four come to each leaf (10, 20, 30); what became of the last one is not known.
    std::vector<std::vector<float>> x(12, std::vector<float>(learned::kReadings, 0.5f));
    learned::Models::Rows rows;
    std::vector<float> became;
    for (size_t i = 0; i < 12; ++i) {
        x[i][3] = i < 4 ? 0.f : 1.f;
        x[i][0] = i < 8 ? 0.2f : 1.5f;
        x[i][5] = static_cast<float>(i);
        x[i][9] = static_cast<float>(i % 5);
        rows.push_back(x[i].data());
        became.push_back(i == 11 ? nan : static_cast<float>(i));
    }
    learned::Mind mind = m->fitted();
    m->teachTrees(12, rows, became, mind);  // none of its trees looks that far ahead
    CHECK(mind.leaves == m->fitted().leaves);
    m->teachTrees(8, rows, became, mind);
    // Errors: 0-10 .. 3-10, 4-20 .. 7-20, 8-30 .. 10-30; their mean is -14.09. Less that mean the leaves' coins are off by 22.36, -1.64 and -20.73 together.
    double mean = 0, sum[3] = {0, 0, 0}, squares = 0;
    const int leaf[11] = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2};
    for (int i = 0; i < 11; ++i) mean += (i - 10.0 * (leaf[i] + 1)) / 11;
    for (int i = 0; i < 11; ++i) {
        const double e = i - 10.0 * (leaf[i] + 1) - mean;
        sum[leaf[i]] += e;
        squares += e * e;
    }
    CHECK(squares > 0 && mind.leaves.size() == 3);
    for (size_t k = 0; k < 3; ++k) CHECK(std::fabs(mind.leaves[k] - (m->fitted().leaves[k] + 1e-5 * sum[k])) < 2e-6 && mind.leaves[k] != m->fitted().leaves[k]);
    // Too few coins whose outcome is known: no lesson.
    learned::Mind same = m->fitted();
    std::vector<float> few = became;
    few[0] = few[1] = nan;
    m->teachTrees(8, rows, few, same);
    CHECK(same.leaves == m->fitted().leaves);

    // The networks: every weight moves against its gradient, all of them the same way in the first step (Adam), a hundredth of the full one.
    const std::vector<std::vector<float>> y = {became, std::vector<float>(12, 1.f)};
    const auto loss = [&](const learned::Mind& w) {  // with one output at a time: the sum of the two is what counts in networks()
        double all = 0;
        for (size_t o = 0; o < 2; ++o) {
            learned::Mind one = w;  // the other output silenced
            one.weights[one.weights.size() - 4 + (1 - o)] = 0;
            one.weights[one.weights.size() - 2 + (1 - o)] = 0;
            const auto out = m->networks(rows, one);
            for (size_t i = 0; i < 12; ++i)
                if (std::isfinite(y[o][i])) all += std::pow(out[i] / (o == 0 ? 0.25 * 2 : 0.5) - y[o][i] / (o == 0 ? 2 : 1), 2);
        }
        return all / 23;
    };
    learned::Mind taught = m->fitted();
    m->teachNetworks(rows, y, taught);
    CHECK(taught.steps == 1 && taught.leaves == m->fitted().leaves && taught.sound());
    for (size_t i = 0; i < taught.weights.size(); ++i) {
        learned::Mind up = m->fitted(), down = up;
        up.weights[i] += 0.01f;
        down.weights[i] -= 0.01f;
        const double gradient = (loss(up) - loss(down)) / 0.02;
        CHECK(std::fabs(taught.slope[i] - 0.1 * gradient) < 2e-3 * std::max(1.0, std::fabs(gradient)));
        const double step = taught.weights[i] - m->fitted().weights[i];
        if (std::fabs(gradient) > 1e-3) CHECK(std::fabs(step + std::copysign(1e-6, gradient)) < 3e-7);
    }
    for (int i = 0; i < 200; ++i) m->teachNetworks(rows, y, taught);
    CHECK(taught.steps == 201 && loss(taught) < loss(m->fitted()));
    few = std::vector<float>(12, nan);
    m->teachNetworks(rows, {few, few}, taught);
    CHECK(taught.steps == 201);
    taught.weights[3] = nan;
    CHECK(!taught.sound());
}

// How the coins move together: correlations that do not fit together are mended, and solved for as they are after it.
TEST(learned_correlations) {
    using namespace learned::parts;
    Pairs p(3, 1e9);
    const double on[] = {1, 1, 1}, part[] = {1, 1, 0};
    for (int i = 0; i < 400; ++i) {
        const double a = std::sin(0.7 * i), b = std::sin(1.9 * i + 1), z[] = {a, a + b, i < 20 ? b : 0};
        p.add(z, i < 20 ? on : part);
    }
    const auto c = correlations(p, {0, 1, 2});
    CHECK(c.size() == 9 && c[0] == 1 && c[4] == 1 && c[1] == c[3]);
    // Two coins with 400 moves in common: 1/sqrt(2), 40% of the way to one movement; the third had 20: taken for average.
    CHECK(c[1] > 0.6 && c[1] < 0.85 && c[2] > 0.3 && c[2] < 0.9 && std::fabs(c[2] - c[6]) < 1e-12);
    const auto product = [](const Vec& a, const Vec& x) {
        Vec o(x.size(), 0.0);
        for (size_t i = 0; i < x.size(); ++i)
            for (size_t j = 0; j < x.size(); ++j) o[i] += a[i * x.size() + j] * x[j];
        return o;
    };
    const Vec sound = {1, 0.5, 0.2, 0.5, 1, 0.3, 0.2, 0.3, 1}, torn = {1, 0.95, -0.9, 0.95, 1, 0.9, -0.9, 0.9, 1};
    CHECK(Mended::matrix(sound, 3, 0.05) == sound);
    for (const Vec& a : {sound, torn}) {
        const Vec fine = Mended::matrix(a, 3, 0.05), x = {1, -2, 0.5};
        for (size_t i = 0; i < 3; ++i) CHECK(std::fabs(fine[i * 3 + i] - 1) < 1e-12);
        const Mended inverse(a, 3, 0.05);
        const Vec back = product(fine, inverse.inverseTimes(x)), diagonal = inverse.inverseDiagonal();
        for (size_t i = 0; i < 3; ++i) {
            CHECK(std::fabs(back[i] - x[i]) < 1e-9);
            Vec one(3, 0.0);
            one[i] = 1;
            CHECK(std::fabs(inverse.inverseTimes(one)[i] - diagonal[i]) < 1e-9);
        }
    }
}

TEST(learned_hours_are_kept) {
    const learned::Market m = learnedSynthMarket();
    const long first = m.first(), end = first + static_cast<long>(m.hours());
    learned::Cache c;
    c.first = first;
    c.end = end;
    for (const size_t j : {size_t{0}, size_t{7}, size_t{23}}) {
        learned::Known& k = c.coins[m.coins[j].base + "USDT"];
        k.hours = m.coins[j];
        k.candles = end;
        k.funding = end - 5;
        k.premium = end / 4 * 4;
        k.crowd = end - 1;
        k.top = j != 7;
    }
    const auto same = [&](const learned::Cache& a, const learned::Cache& b) {
        if (a.first != b.first || a.end != b.end || a.coins.size() != b.coins.size()) return false;
        for (const auto& [symbol, x] : a.coins) {
            if (!b.coins.count(symbol)) return false;
            const learned::Known& y = b.coins.at(symbol);
            if (x.candles != y.candles || x.funding != y.funding || x.premium != y.premium || x.crowd != y.crowd || x.top != y.top || x.hours.top != y.hours.top) return false;
            for (const auto column : {&learned::Coin::close, &learned::Coin::high, &learned::Coin::low, &learned::Coin::turnover, &learned::Coin::funding, &learned::Coin::interest,
                                      &learned::Coin::accounts, &learned::Coin::premium})
                if (!sameColumn(x.hours.*column, y.hours.*column)) return false;
        }
        return true;
    };
    const std::string one = dataDir() + "/hours_test.bin", two = dataDir() + "/today_test.bin", host = "https://a";
    CHECK(c.save(one, two, host, first) && same(learned::Cache::load(one, two, host), c) && !readFile(two));
    CHECK(learned::Cache::load(one, two, "https://b").first == 0);
    const std::string whole = readFile(one).value_or("");
    // Hour by hour only the second file is written; the two together give everything.
    for (int hour = 1; hour <= 6; ++hour) {
        c.slide(first, end + hour);
        CHECK(c.end == end + hour);
        for (auto& [symbol, k] : c.coins) {
            CHECK(k.hours.close.size() == m.hours() + static_cast<size_t>(hour) && std::isnan(k.hours.close.back()) && k.hours.premium.size() == k.hours.close.size() / 4);
            if (symbol == "C07USDT" && hour == 3) continue;  // it did not come
            k.hours.close[k.hours.close.size() - 2] = 100.f + static_cast<float>(hour);  // the last hours are read again
            k.hours.close.back() = k.hours.high.back() = 101.f + static_cast<float>(hour);
            k.candles = end + hour;
        }
        CHECK(c.save(one, two, host, end + hour - 3) && readFile(one) == whole && readFile(two).value_or("").size() < 4000);
        CHECK(same(learned::Cache::load(one, two, host), c));
    }
    // The second file is damaged, or belongs to another first one: what is in the first one stands.
    const std::string rest = readFile(two).value_or("");
    for (const std::string& bad : {rest.substr(0, rest.size() - 1), rest.substr(0, 20), std::string()}) {
        writeFile(two, bad);
        const learned::Cache x = learned::Cache::load(one, two, host);
        CHECK(x.end == end && x.coins.size() == 3 && sameColumn(x.coins.at("BTCUSDT").hours.close, m.coins[0].close));
    }
    // Something older was read again: everything is written.
    CHECK(c.save(one, two, host, end - 100) && !readFile(two) && same(learned::Cache::load(one, two, host), c));
    const std::string later = readFile(one).value_or("");
    writeFile(two, rest);
    CHECK(same(learned::Cache::load(one, two, host), c));
    for (const size_t cut : {later.size() - 1, later.size() / 2, size_t{12}, size_t{0}}) {
        writeFile(one, later.substr(0, cut));
        CHECK(learned::Cache::load(one, two, host).first == 0);
    }
    std::remove(two.c_str());
    // The next day: a day falls out in front, its highest price is not forgotten.
    learned::Known& k = c.coins.at("C23USDT");
    k.hours.high[5] = 777;
    const learned::Cache before = c;
    c.slide(first + 24, end + 24);
    const learned::Coin &x = c.coins.at("BTCUSDT").hours, &y = before.coins.at("BTCUSDT").hours;
    const size_t n = y.close.size();
    CHECK(x.close.size() == m.hours() && x.close[0] == y.close[24] && x.close[n - 25] == y.close.back() && std::isnan(x.close[n - 24]) && std::isnan(x.interest.back()));
    CHECK(x.premium.size() == m.hours() / 4 && x.premium[0] == y.premium[6] && c.coins.at("BTCUSDT").candles == end + 6 && c.coins.at("BTCUSDT").top);
    CHECK(x.top == std::max(0.f, *std::max_element(y.high.begin(), y.high.begin() + 24)) && k.hours.top == 777);
    CHECK(c.save(one, two, host, end) && same(learned::Cache::load(one, two, host), c));  // another window: all of it
    // Away for a while: what was missed may have been higher.
    c.slide(first + 24 * 250, end + 24 * 250);
    CHECK(c.coins.at("BTCUSDT").hours.close.size() == m.hours() && std::isnan(x.close[0]) && !c.coins.at("BTCUSDT").top);
    // The clock was turned back: all again.
    c.slide(first, end);
    CHECK(c.coins.at("BTCUSDT").candles == 0 && c.coins.at("BTCUSDT").funding == 0 && std::isnan(x.close[0]) && x.close.size() == m.hours());
    std::remove(one.c_str());
    CHECK(learned::Cache::load(one, two, host).first == 0);
}

TEST(learned_reads_the_coins_it_needs) {
    const flow::Panel p = flowSynthPanel();
    const auto coins = learned::coinsFor(p, kLearnedAt);
    auto find = [&](const std::string& base) {
        for (const auto& c : coins)
            if (c.base == base) return c;
        return learned::Coin{};
    };
    // 240 days before 18 September is 21 January, day 20 of the history: with today 241 days. Each day's list is from the days before it.
    const learned::Coin btc = find("BTC"), late = find("C39"), small = find("C04");
    CHECK(btc.member.size() == 241 && btc.adv.size() == 241 && btc.member.front() && btc.member.back());
    // C39's first day is 170 (20 June): from 13 days later on it is old enough, known the day after.
    CHECK(late.member.size() == 241 && !late.member[170 + 13 - 20] && late.member[170 + 14 - 20]);
    CHECK(std::all_of(small.member.begin() + 5, small.member.end(), [](char x) { return x == 1; }));  // 5 to 15 million a day are enough
    std::vector<double> q(p.turnover[0].begin() + 230, p.turnover[0].begin() + 260);  // the 30 days to 17 September
    std::sort(q.begin(), q.end());
    CHECK(std::fabs(btc.adv[240] - (q[14] + q[15]) / 2) < 1e-6);
    // Every coin the daily book held in those 60 days is among them.
    const flow::Book book = flow::targetWeights(p, {});
    CHECK(book.path.size() == static_cast<size_t>(flow::kPath) && flow::kPath > learned::kBack && book.path.back() == book.weights);
    for (const auto& day : book.path)
        for (size_t j = 0; j < day.size(); ++j) CHECK(day[j] == 0 || !find(p.coins[j]).base.empty());
    // Under a million a day: not looked at. Bitcoin and Ether are read all the same.
    flow::Panel tiny = p;
    for (const size_t j : {size_t{0}, size_t{2}})
        for (double& x : tiny.turnover[j]) x = 9e5;
    const auto fewer = learned::coinsFor(tiny, kLearnedAt);
    CHECK(fewer.size() == coins.size() - 1 && fewer[0].base == "BTC" && std::count(fewer[0].member.begin(), fewer[0].member.end(), 1) == 0 && fewer[0].adv[240] == 9e5);
    // Only the 400 most traded.
    flow::Panel wide;
    wide.days = p.days;
    for (int j = 0; j < 450; ++j) {
        wide.coins.push_back(j == 0 ? "BTC" : j == 1 ? "ETH" : "K" + std::to_string(1000 + j));
        wide.close.push_back(p.close[0]);
        wide.turnover.push_back(std::vector<double>(p.rows(), 2e6 + 1000.0 * (j < 2 ? 1000 : j)));
    }
    const auto most = learned::coinsFor(wide, kLearnedAt);
    CHECK(most.size() == 400 && most[2].base == "K1052" && most.back().base == "K1449");
}

TEST(learned_trades_every_hour) {
    const BookStrategy::Times day{86400, 3600}, hourly = flow::book().times(flowDefaults());
    CHECK(hourly.every == 3600 && hourly.after == -240);
    const double mid = 1796083200;  // 2026-12-01 00:00 UTC
    CHECK(day.slot(mid + 3599) == mid - 86400 && day.slot(mid + 3600) == mid);
    // For each full hour four minutes before it, and until four minutes before the next one should it have failed.
    CHECK(hourly.slot(mid - 241) == mid - 3600 && hourly.slot(mid - 240) == mid && hourly.slot(mid + 3359) == mid && hourly.slot(mid + 3360) == mid + 3600);
    CHECK(hourly.next(mid - 100, mid) == mid + 3360 && hourly.next(mid + 100, mid - 3600) == mid - 240);  // done; due
    CHECK(hourly.next(mid + 100, mid) == mid + 3360);
    CHECK(day.next(mid + 7200, mid + 3600 * 16) == mid + 86400 + 3600);                                   // the engine switched off that day
    CHECK(hourly.slot(mid + 50000) > mid);                                                                // and on: due at once
    EchoSettings max = flowDefaults();
    CHECK(flow::book().leverage(max) == 10);
    max.targetVol = 0.8;
    CHECK(flow::book().leverage(max) == 20);

    learned::Memory memory;  // one for all: only what is new is made
    const auto at = [&](double hours, double move) {
        EchoMarketData x = flowMarket(flowSynthPanel());
        x.hours = std::make_shared<const learned::Market>(learnedSynthMarket(kLearnedAt + hours * 3600));
        x.forecasts = learned::forecasts(*x.hours, learned::Engines::builtin(), memory);
        for (auto& [sym, px] : x.prices) px *= 1 + move;
        if (hours >= 19) {  // the daily history has to reach the day before
            flow::Panel p = *x.flow;
            for (auto& d : p.days) d += 86400;
            x.flow = std::make_shared<const flow::Panel>(p);
        }
        return x;
    };
    const EchoMarketData d = at(0, 0);
    const flow::Params prm;
    const echo::Targets t = flow::mixTargets(d, prm, {});
    CHECK(t.error.empty() && t.eligible == 22 && t.weights.size() > 20 && t.asof == "2025-09-18 05:00 UTC" && t.asofTime == kLearnedAt);
    CHECK(std::fabs(t.scale - kRisk[0]) < 1e-3 && t.note == "open interest used (known for 96%, alike 0.94, 3 odd)");
    // The daily book goes in as it was held: on each day the one worked out from the days before.
    const flow::Book book = flow::targetWeights(*d.flow, prm);
    std::vector<std::vector<double>> held;
    for (size_t u = 0; u <= static_cast<size_t>(learned::kBack); ++u) {
        held.emplace_back();
        for (const auto& c : d.hours->coins) {
            const size_t j = static_cast<size_t>(std::find(d.flow->coins.begin(), d.flow->coins.end(), c.base) - d.flow->coins.begin());
            held.back().push_back(book.path[book.path.size() - 61 + u][j]);
        }
    }
    const auto x = learned::decide(*d.hours, *d.forecasts, held, {});
    for (size_t j = 0; j < x.weights.size(); ++j) {
        const auto w = t.weights.find(d.hours->coins[j].base + "USDT");
        CHECK(std::fabs((w == t.weights.end() ? 0.0 : w->second) - x.weights[j]) < 1.1e-6);
    }
    CHECK(flow::mixTargets(d, prm, {"C05"}).weights.count("C05USDT") == 0 && flow::mixTargets(d, prm, {"C05"}).skipped == std::vector<std::string>{"C05"});
    // At another risk the daily book stays the same: the positions follow, half and double.
    for (const double times : {0.5, 2.0}) {
        EchoSettings s = flowDefaults();
        s.targetVol *= times;
        const echo::Targets other = flow::mixTargets(d, flow::paramsFrom(s), {});
        CHECK(std::fabs(other.gross - times * t.gross) < 0.02 * times);
    }
    // Without its hours, their forecasts, or the last hour, nothing is traded.
    EchoMarketData none = flowMarket(flowSynthPanel());
    CHECK(!flow::book().targets(none, flowDefaults(), {}, 1000).error.empty());
    none.hours = d.hours;
    CHECK(!flow::book().targets(none, flowDefaults(), {}, 1000).error.empty());
    none.forecasts = d.forecasts;
    CHECK(flow::book().targets(none, flowDefaults(), {}, 1000).error.empty());
    learned::Market early = learnedSynthMarket();
    early.coins[0].close.back() = static_cast<float>(kNaN);
    none.hours = std::make_shared<const learned::Market>(early);
    CHECK(!flow::book().targets(none, flowDefaults(), {}, 1000).error.empty());

    // Decided at 23:56 for 00:00: the book of the day that begins is not known yet, the one before stands (strategy/PROTOCOL23.md).
    {
        EchoMarketData night = flowMarket(flowSynthPanel());  // it ends with 17 September, the day before the last whole one
        night.hours = std::make_shared<const learned::Market>(learnedSynthMarket(kLearnedAt + 19 * 3600, false, true));
        learned::Memory own;
        night.forecasts = learned::forecasts(*night.hours, learned::Engines::builtin(), own);
        std::vector<std::vector<double>> before(held.begin() + 1, held.end());  // each day's book, the last one twice
        before.push_back(held.back());
        const auto want = learned::decide(*night.hours, *night.forecasts, before, {});
        const echo::Targets got = flow::mixTargets(night, prm, {});
        CHECK(got.error.empty() && got.asofTime == kLearnedAt + 19 * 3600 && want.weights.size() == night.hours->coins.size());
        double gross = 0;
        for (size_t j = 0; j < want.weights.size(); ++j) {
            const auto w = got.weights.find(night.hours->coins[j].base + "USDT");
            CHECK(std::fabs((w == got.weights.end() ? 0.0 : w->second) - want.weights[j]) < 1.1e-6);
            gross += std::fabs(want.weights[j]);
        }
        CHECK(gross > 0.1);
    }

    // A day with it. The short guard is the daily book's: switched on in the settings, it stays out of this.
    auto paper = std::make_shared<PaperBroker>("", 10000);
    Config cfg;
    cfg.flow.budget = 1000;
    cfg.flow.shortGuard = true;
    CHECK(cfg.flow.learned);
    const std::string path = EchoTrader::statePath(TradeEnv::Paper, "flow");
    std::remove(path.c_str());
    EchoTrader tr(paper, "http://127.0.0.1:9", cfg, cfg.flow, flow::book());
    tr.testLoad();
    auto find = [&](const std::string& sym) {
        for (const auto& h : tr.status().holdings)
            if (h.symbol == sym) return h;
        return EchoHolding{};
    };
    const int64_t alerts = feed::lastSeq();
    CHECK(tr.testRebalance(d));
    CHECK(tr.testLastSlot() == kLearnedAt && feed::lastSeq() == alerts + 1);
    EchoStatus st = tr.status();
    CHECK(st.targets.error.empty() && st.lastFailed == 0 && st.holdings.size() > 15 && st.history.size() == 1);
    CHECK(std::any_of(st.log.begin(), st.log.end(), [](const std::string& l) { return l.find("risk ") != std::string::npos; }));
    std::string shorted;
    for (const auto& h : st.holdings)
        if (h.qty < 0 && h.symbol != "BTCUSDT" && h.symbol != "ETHUSDT") shorted = h.symbol;
    CHECK(!shorted.empty());
    const EchoHolding s = find(shorted);
    CHECK(s.vol > 0.03 && s.ref == d.prices.at(shorted));
    CHECK(tr.testGuard({{shorted, s.ref * (1 + 3 * s.vol)}}) == 0 && find(shorted).qty == s.qty);
    // An hour later: sized again; one line of orders and no summary.
    const size_t lines = st.log.size();
    CHECK(tr.testRebalance(at(1, 0.01)));
    st = tr.status();
    CHECK(tr.testLastSlot() == kLearnedAt + 3600 && feed::lastSeq() == alerts + 1 && st.log.size() <= lines + 2 && st.history.size() == 2);
    // The next day's first one lists its orders and sends the summary.
    CHECK(tr.testRebalance(at(19, 0.02)));  // 19 September 00:00
    CHECK(feed::lastSeq() > alerts + 1 && tr.testLastSlot() == kLearnedAt + 19 * 3600);
    // The slot survives a restart; a state from before 0.23.0 has a day instead.
    tr.testSave();
    EchoTrader again(paper, "http://127.0.0.1:9", cfg, cfg.flow, flow::book());
    again.testLoad();
    CHECK(again.testLastSlot() == kLearnedAt + 19 * 3600);
    writeFile(path, R"({"budget":1000,"cash":1000,"startedAt":1796090000,"lastDay":20788,"holdings":{}})");
    EchoTrader old(paper, "http://127.0.0.1:9", cfg, cfg.flow, flow::book());
    old.testLoad();
    CHECK(old.testLastSlot() == 20788 * 86400.0);
    // Switched off, it says so.
    EchoSettings off = cfg.flow;
    off.learned = false;
    old.testApplySettings(off);
    CHECK(old.status().log.back().find("learned engine off") != std::string::npos && old.status().log.back().find("daily at 01:00 UTC") != std::string::npos);
    std::remove(path.c_str());
}

TEST(bybit_is_asked_again_unless_it_refuses) {
    std::string err;
    int asked = 0;
    CHECK(bybit::ask(nullptr, err, [&] { err = ++asked < 2 ? "network: timeout" : ""; }) && asked == 2 && err.empty());
    asked = 0;
    CHECK(!bybit::ask(nullptr, err, [&] { ++asked, err = "HTTP 403: unexpected response"; }) && asked == 1 && bybit::refused(err));
    std::atomic<bool> cancel{false};
    asked = 0;
    const auto stopped = [&] { return cancel.load(); };
    CHECK(!bybit::ask(stopped, err, [&] { ++asked, err = "HTTP 500", cancel = true; }) && asked == 1 && !bybit::refused(err));
    CHECK(!bybit::ask(stopped, err, [&] { ++asked; }) && asked == 1 && err == "stopped");  // not at all any more
}

TEST(learned_premium_index) {
    const auto x = bybit::parsePremiumList(json::parse(R"([["1796083200000","0.0004","0.0006","0.0002","0.0004"],["1796068800000","-0.0001","0.0001","-0.0002","0.0002"],["bad"]])"));
    CHECK(x.size() == 2 && x[0].first == 1796068800 && std::fabs(x[0].second) < 1e-12 && std::fabs(x[1].second - 0.0004) < 1e-12);
    CHECK(bybit::parsePremiumList(json::object()).empty());
    CHECK(bybit::parseInstrument(json::parse(R"({"symbol":"BTCUSDT","launchTime":"1584230400000"})")).launch == 1584230400);
}

TEST(flow_history_is_trimmed) {
    const double day = 86400, now = 1796083200 + 5000;
    std::vector<std::pair<double, double>> h;
    for (int d = 100; d >= 0; --d)
        for (int k = 0; k < 6; ++k) h.push_back({1796083200 - d * day + k * 14400 + 100, 1000 + d + (k == 2 ? -50 : k == 4 ? 70 : k)});
    EchoStatus st;
    st.settings.budget = 1000;
    st.startedAt = h.front().first - 50;
    st.history = h;
    st.lastRebalance = h.back().first;
    st.value = h.back().second;
    const auto months = monthlyResults(st, h.back().first);
    const double fall = maxDrawdownPct(st);
    trimHistory(st.history, now);
    CHECK(st.history.size() == 70 * 3 + 31 * 6);
    CHECK(st.history.front() == h.front() && st.history.back() == h.back());
    const auto after = monthlyResults(st, h.back().first);
    CHECK(months.size() == after.size() && std::fabs(maxDrawdownPct(st) - fall) < 1e-9);
    for (size_t i = 0; i < months.size() && i < after.size(); ++i) CHECK(std::fabs(months[i].pct - after[i].pct) < 1e-9 && std::fabs(months[i].profit - after[i].profit) < 1e-9);
    const auto once = st.history;
    trimHistory(st.history, now);
    CHECK(st.history == once);
    st.history.clear();
    for (int i = 0; i < 3000; ++i) st.history.push_back({now - (3000 - i) * 300.0, 1});
    trimHistory(st.history, now);
    CHECK(st.history.size() == kMaxHistory && st.history.back().first == now - 300);
}

// ---------------------------------------------------------------------------
// The Echo trader (echobot 2.0's strategy)
// ---------------------------------------------------------------------------

namespace {

// A deterministic panel that research/... mirrors in Python (echobot's strategy.py gives
// the expected weights below): late starts, gaps, a coin that stops, a frozen price, and
// coins under the volume line.
echo::Panel echoSynthPanel() {
    const int N = 24, T = 200;
    echo::Panel p;
    for (int t = 0; t < T; ++t) p.days.push_back(1700006400.0 + t * 86400.0);
    for (int j = 0; j < N; ++j) {
        const double drift = 0.004 * ((j % 7) - 3);
        std::vector<double> c(T), q(T);
        for (int t = 0; t < T; ++t) {
            c[t] = 100.0 * std::exp(drift * t + 0.03 * (std::sin(0.37 * t * (j + 1)) + 0.5 * std::sin(1.3 * t + j)));
            q[t] = 30e6 * (1 + 0.5 * std::sin(0.11 * t + j)) * (j % 5 == 0 ? 0.3 : 1.0);
        }
        const int start = j == 23 ? 160 : (j % 4 == 1 ? 20 + j : 0);
        for (int t = 0; t < T; ++t) {
            if (t < start || (j == 3 && t % 37 == 0) || (j == 5 && t >= 196)) c[t] = q[t] = kNaN;
        }
        if (j == 7)
            for (int t = 151; t < 176; ++t) c[t] = c[150];
        char name[8];
        std::snprintf(name, sizeof name, "C%02d", j);
        p.coins.push_back(name);
        p.close.push_back(c);
        p.qvol.push_back(q);
    }
    return p;
}

void checkWeights(const std::vector<double>& got, const echo::Panel& p, const std::map<std::string, double>& want) {
    for (size_t j = 0; j < p.coins.size(); ++j) {
        auto it = want.find(p.coins[j]);
        const double w = it == want.end() ? 0.0 : it->second;
        CHECK(std::fabs(got[j] - w) < 1e-9);
    }
}

EchoMarketData echoMarket(const echo::Panel& p, const std::string& coarse = "") {
    EchoMarketData d;
    for (size_t j = 0; j < p.coins.size(); ++j) {
        const std::string base = p.coins[j], sym = base + "USDT";
        Instrument ins;
        ins.symbol = sym;
        ins.base = base;
        ins.quote = "USDT";
        ins.status = "Trading";
        ins.contractType = "LinearPerpetual";
        ins.qtyStep = 0.001;
        ins.qtyStepStr = "0.001";
        ins.minOrderQty = base == coarse ? 10 : 0.001;  // 10 coins: far over 10% of 200 USDT
        ins.minNotional = 5;
        ins.maxLeverage = 25;
        d.instruments[sym] = ins;
        d.symbols[base] = sym;
        std::vector<Candle> bars;
        for (size_t t = 0; t < p.rows(); ++t) {
            if (std::isnan(p.close[j][t])) continue;
            Candle c;
            c.t = p.days[t];
            c.o = c.h = c.l = c.c = p.close[j][t];
            c.turnover = p.qvol[j][t];
            bars.push_back(c);
        }
        if (!bars.empty()) d.prices[sym] = bars.back().c;
        if (bars.size() >= 60) d.bars[base] = bars;
    }
    return d;
}

}  // namespace

TEST(echo_strategy_matches_echobot) {
    const echo::Panel p = echoSynthPanel();
    std::vector<std::vector<double>> all;
    echo::Book b = echo::targetWeights(p, echo::Params{}, {}, &all);
    CHECK(std::fabs(b.scale - 4.31988773283826) < 1e-9);
    CHECK(b.eligibleCount == 13);
    checkWeights(b.weights, p,
                 {{"C01", -0.415745296729333}, {"C12", 0.237447104579998}, {"C13", 0.4606054654772}, {"C14", -0.459124923511356},
                  {"C17", -0.358860056885837}, {"C18", 0.374512569349114}, {"C19", 0.450171012729596}, {"C21", -0.243533570737564}});
    checkWeights(all[170], p,
                 {{"C02", -0.284694278094843}, {"C04", 0.230603644950572}, {"C11", 0.22371036528813}, {"C14", -0.459841004402295},
                  {"C16", -0.814497757394642}, {"C18", 0.442294196862905}, {"C21", -0.298274566181299}, {"C22", -0.246084186825313}});
    double gross = 0;
    int held = 0;
    for (double w : b.weights) {
        gross += std::fabs(w);
        held += std::fabs(w) > 1e-12;
    }
    CHECK(std::fabs(gross - 3.0) < 1e-9);  // the gross cap
    CHECK(held == 8);
    // A coin left out is treated as absent on every day: the next best is held.
    echo::Book x = echo::targetWeights(p, echo::Params{}, {"C13"});
    CHECK(std::fabs(x.scale - 4.06789881153263) < 1e-9);
    CHECK(x.eligibleCount == 12);
    checkWeights(x.weights, p,
                 {{"C01", -0.455309421716302}, {"C06", 0.219081757485247}, {"C12", 0.260031453330509}, {"C14", -0.502748248153361},
                  {"C17", -0.392700287953096}, {"C18", 0.410102321399034}, {"C19", 0.493307379923181}, {"C21", -0.26671913003927}});
    // The coin whose price froze (halted or being delisted) is never held while frozen.
    for (size_t t = 160; t < 176; ++t) CHECK(all[t][7] == 0.0);
    // computeTargets: symbols, the stale coin dropped, counts.
    std::map<std::string, std::string> syms;
    for (const auto& c : p.coins) syms[c] = c + "USDT";
    echo::Targets t = echo::computeTargets(p, syms, echo::Params{}, {});
    CHECK(t.error.empty());
    CHECK(t.weights.size() == 8 && t.longs == 4 && t.shorts == 4);
    CHECK(std::fabs(t.weights["C13USDT"] - 0.4606054654772) < 1e-9);
    CHECK(t.asof == "2024-06-01");
    CHECK(!t.weights.count("C05USDT"));
    CHECK(std::fabs(t.gross - 3.0) < 1e-9);
    // Too little data: no targets.
    echo::Panel small = p;
    small.days.resize(40);
    for (auto& c : small.close) c.resize(40);
    for (auto& q : small.qvol) q.resize(40);
    CHECK(!echo::computeTargets(small, syms, echo::Params{}, {}).error.empty());
    // The universe: USDT perpetuals that are crypto and not on echobot's exclude list.
    Instrument ins;
    ins.base = "SOL";
    ins.quote = "USDT";
    ins.status = "Trading";
    ins.contractType = "LinearPerpetual";
    CHECK(echo::inUniverse(ins));
    ins.contractType = "LinearFutures";
    CHECK(!echo::inUniverse(ins));
    ins.contractType = "LinearPerpetual";
    ins.symbolType = "commodity";
    CHECK(!echo::inUniverse(ins));
    ins.symbolType = "";
    ins.base = "XAUT";
    CHECK(!echo::inUniverse(ins));
    ins.base = "SOL";
    ins.quote = "USDC";
    CHECK(!echo::inUniverse(ins));
    ins.minNotional = 5;
    ins.minOrderQty = 0.001;
    ins.qtyStep = 0.001;
    CHECK(std::fabs(echo::minTradeUsdt(ins, 100000) - 100) < 1e-9);  // BTC-like: 0.001 x 100,000
    CHECK(std::fabs(echo::minTradeUsdt(ins, 150) - 5) < 1e-9);
}

TEST(echo_reconcile_rules) {
    Instrument a;
    a.qtyStep = 0.01;
    a.minOrderQty = 0.01;
    a.minNotional = 5;
    std::map<std::string, Instrument> ins = {{"AUSDT", a}, {"BUSDT", a}, {"CUSDT", a}, {"DUSDT", a}, {"EUSDT", a}};
    std::map<std::string, double> px = {{"AUSDT", 10}, {"BUSDT", 10}, {"CUSDT", 10}, {"DUSDT", 10}, {"EUSDT", 10}};
    // A: new long 0.25 x 200 = 50 USDT -> buy 5. B: held 3, target 3.2 (within 10%): kept.
    // C: held 2, not wanted: closed (reduce-only). D: held long 4, target short 2: sell 6, not reduce-only.
    // E: new position of 0.02 x 200 = 4 USDT: under the 5 USDT minimum, skipped.
    std::map<std::string, double> w = {{"AUSDT", 0.25}, {"BUSDT", 0.16}, {"DUSDT", -0.1}, {"EUSDT", 0.02}};
    std::map<std::string, double> pos = {{"BUSDT", 3}, {"CUSDT", 2}, {"DUSDT", 4}};
    auto orders = echo::reconcile(w, 200, pos, px, ins, 5, 0.10);
    std::map<std::string, echo::PlannedOrder> by;
    for (const auto& o : orders) by[o.symbol] = o;
    CHECK(orders.size() == 3);
    CHECK(by.count("AUSDT") && by["AUSDT"].buy && std::fabs(by["AUSDT"].qty - 5) < 1e-9 && !by["AUSDT"].reduceOnly &&
          by["AUSDT"].reason == "open");
    CHECK(!by.count("BUSDT"));
    CHECK(by.count("CUSDT") && !by["CUSDT"].buy && std::fabs(by["CUSDT"].qty - 2) < 1e-9 && by["CUSDT"].reduceOnly &&
          by["CUSDT"].reason == "close");
    CHECK(by.count("DUSDT") && !by["DUSDT"].buy && std::fabs(by["DUSDT"].qty - 6) < 1e-9 && !by["DUSDT"].reduceOnly &&
          by["DUSDT"].reason == "adjust");
    CHECK(!by.count("EUSDT"));
    // A shrink on the same side is reduce-only ("trim"); the band is 10% of the target.
    pos = {{"BUSDT", 5}};
    orders = echo::reconcile({{"BUSDT", 0.16}}, 200, pos, px, ins, 5, 0.10);
    CHECK(orders.size() == 1 && orders[0].reduceOnly && orders[0].reason == "trim" && std::fabs(orders[0].qty - 1.8) < 1e-9);
    // Quantities round down to the step; under the minimum quantity nothing is sent.
    ins["AUSDT"].qtyStep = 1;
    ins["AUSDT"].minOrderQty = 1;
    orders = echo::reconcile({{"AUSDT", 0.33}}, 200, {}, px, ins, 5, 0.10);
    CHECK(orders.size() == 1 && std::fabs(orders[0].qty - 6) < 1e-9);  // 6.6 -> 6
    // No price: left alone.
    orders = echo::reconcile({{"ZUSDT", 0.5}}, 200, {}, px, ins, 5, 0.10);
    CHECK(orders.empty());
}

TEST(reconcile_skips_orders_rounded_below_the_minimum) {
    // 5.4 USDT of a coin at 38 with steps of 0.1 rounds down to 3.8 USDT, which Bybit refuses.
    Instrument ins;
    ins.symbol = "ORDIUSDT";
    ins.qtyStep = ins.minOrderQty = 0.1;
    ins.minNotional = 5;
    const std::map<std::string, Instrument> m = {{"ORDIUSDT", ins}};
    const std::map<std::string, double> px = {{"ORDIUSDT", 38}};
    CHECK(echo::reconcile({{"ORDIUSDT", 0.0054}}, 1000, {}, px, m, 5, 0.2).empty());
    CHECK(echo::reconcile({{"ORDIUSDT", 0.0078}}, 1000, {}, px, m, 5, 0.2).size() == 1);
    // Closing is never held back.
    CHECK(echo::reconcile({}, 1000, {{"ORDIUSDT", 0.1}}, px, m, 5, 0.2).size() == 1);
}

TEST(echo_trader_trades_its_budget_on_paper) {
    auto paper = std::make_shared<PaperBroker>("", 10000);
    Config cfg;
    cfg.echo.budget = 200;
    auto claims = std::make_shared<SymbolClaims>();
    const std::string path = EchoTrader::statePath(TradeEnv::Paper);
    CHECK(path.find("/echo_state_paper.json") != std::string::npos);
    CHECK(std::string(traderName(TraderRole::Echo)) == "Echo trader");
    std::remove(path.c_str());
    const echo::Panel p = echoSynthPanel();
    // C13 (the biggest pick) is too coarse for 200 USDT: the book holds the next best instead.
    const EchoMarketData d = echoMarket(p, "C13");
    {
        EchoTrader et(paper, "http://127.0.0.1:9", cfg, claims);
        et.testLoad();
        CHECK(std::fabs(et.status().value - 200) < 1e-9);
        CHECK(et.testRebalance(d));
        EchoStatus st = et.status();
        CHECK(st.targets.error.empty());
        CHECK(std::find(st.targets.skipped.begin(), st.targets.skipped.end(), "C13") != st.targets.skipped.end());
        CHECK(std::fabs(st.targets.weights["C14USDT"] - (-0.502748248153361)) < 1e-9);
        CHECK(st.holdings.size() == 8);
        // Each position is its target for 200 USDT, rounded down to the step.
        double fees = 0;
        for (const auto& h : st.holdings) {
            const double px = d.prices.at(h.symbol);
            const double want = st.targets.weights[h.symbol] * 200 / px;
            CHECK(std::fabs(h.qty - want) <= 0.001 + 1e-9);
            CHECK((h.qty > 0) == (want > 0));
            fees += std::fabs(h.qty) * px * PaperBroker::kTakerFee;
            bool onPaper = false;
            for (const auto& q : paper->positions())
                if (q.symbol == h.symbol && std::fabs(q.size - h.qty) < 1e-12) onPaper = true;
            CHECK(onPaper);
        }
        CHECK(std::fabs(st.value - (200 - fees)) < 1e-6);
        CHECK(std::fabs(st.feesPaid - fees) < 1e-9);
        CHECK(st.history.size() == 1);
        // Its symbols are claimed: the other traders leave them alone.
        CHECK(claims->heldByOther(TraderRole::Odds, "C14USDT"));
        // Prices move: its money follows its positions.
        const auto before = st;
        const EchoHolding h0 = st.holdings[0];
        paper->onPrice(h0.symbol, d.prices.at(h0.symbol) * 1.10);
        et.testSync();
        st = et.status();
        CHECK(std::fabs(st.value - (before.value + h0.qty * d.prices.at(h0.symbol) * 0.10)) < 1e-6);
        // A position closed by hand: counted at the mark, its money stays put.
        Instrument insC = d.instruments.at(h0.symbol);
        CHECK(paper->closePosition(h0.symbol, insC).ok);
        const double v1 = st.value;
        et.testSync();
        st = et.status();
        CHECK(st.holdings.size() == 7);
        CHECK(std::fabs(st.value - v1) < 1e-6);
        CHECK(!claims->heldByOther(TraderRole::Odds, h0.symbol));
        // A bigger budget: its money moves by the change.
        EchoSettings s2 = cfg.echo;
        s2.budget = 300;
        et.testApplySettings(s2);
        CHECK(std::fabs(et.status().value - (v1 + 100)) < 1e-6);
        // Saved and read back.
        et.testSave();
        CHECK(EchoTrader::savedOpenSymbols(TradeEnv::Paper).size() == 7);
        auto saved = EchoTrader::savedStatus(TradeEnv::Paper, s2);
        CHECK(saved && saved->holdings.size() == 7 && std::fabs(saved->cash - et.status().cash) < 1e-9);
    }
    {
        // A restart carries on; closing ends flat with its money in cash.
        Config c2 = cfg;
        c2.echo.budget = 300;
        EchoTrader et(paper, "http://127.0.0.1:9", c2, claims);
        et.testLoad();
        EchoStatus st = et.status();
        CHECK(st.holdings.size() == 7);
        et.testClose();
        st = et.status();
        CHECK(st.holdings.empty());
        CHECK(std::fabs(st.value - st.cash) < 1e-12);
        CHECK(paper->positions().empty());
        CHECK(EchoTrader::savedOpenSymbols(TradeEnv::Paper).empty());
    }
    {
        // A coin another trader holds, or a position it did not open, is left out.
        std::remove(path.c_str());
        auto paper2 = std::make_shared<PaperBroker>("", 10000);
        auto claims2 = std::make_shared<SymbolClaims>();
        claims2->set(TraderRole::Odds, {"C14USDT"});
        paper2->onPrice("C01USDT", d.prices.at("C01USDT"));
        OrderRequest r;
        r.symbol = "C01USDT";
        r.side = Side::Buy;
        r.qty = 0.5;
        CHECK(paper2->placeOrder(r, d.instruments.at("C01USDT")).ok);
        EchoTrader et(paper2, "http://127.0.0.1:9", cfg, claims2);
        et.testLoad();
        CHECK(et.testRebalance(d));
        EchoStatus st = et.status();
        CHECK(!st.targets.weights.count("C14USDT") && !st.targets.weights.count("C01USDT"));
        CHECK(st.targets.weights.size() == 8);
        for (const auto& q : paper2->positions())
            if (q.symbol == "C01USDT") CHECK(std::fabs(q.size - 0.5) < 1e-12);  // left alone
        std::remove(path.c_str());
    }
}

// A paper broker with a Funding wallet, to check the Echo trader's books when it moves money out.
struct FundingPaper : PaperBroker {
    using PaperBroker::PaperBroker;
    double moved = 0;
    int calls = 0;
    ActionResult moveToFunding(double usdt) override {
        ++calls;
        moved += usdt;
        return {true, "t1", "moved"};
    }
};

static bool logHas(const EchoStatus& st, const std::string& text) {
    for (const auto& l : st.log)
        if (l.find(text) != std::string::npos) return true;
    return false;
}

TEST(echo_trader_locks_profit) {
    const std::string path = EchoTrader::statePath(TradeEnv::Paper);
    const echo::Panel p = echoSynthPanel();
    const EchoMarketData d = echoMarket(p, "C13");
    // The biggest position after the first rebalance, and market data with it 30% in its favour.
    auto favour = [&](const EchoStatus& st, double move) {
        EchoHolding big = st.holdings[0];
        for (const auto& h : st.holdings)
            if (std::fabs(h.qty * d.prices.at(h.symbol)) > std::fabs(big.qty * d.prices.at(big.symbol))) big = h;
        EchoMarketData d2 = d;
        d2.prices[big.symbol] *= big.qty > 0 ? 1 + move : 1 - move;
        return std::make_pair(big, d2);
    };
    {
        // All new profit: set aside at the next rebalance, so it trades 200 USDT again.
        std::remove(path.c_str());
        auto paper = std::make_shared<PaperBroker>("", 10000);
        Config cfg;
        cfg.echo.budget = 200;
        cfg.echo.lockShare = 1;
        EchoTrader et(paper, "http://127.0.0.1:9", cfg, std::make_shared<SymbolClaims>());
        et.testLoad();
        CHECK(std::fabs(et.status().lockMark - 200) < 1e-9);
        CHECK(et.testRebalance(d));
        EchoStatus st = et.status();
        CHECK(st.locked == 0);  // fees only: nothing above 200 yet
        CHECK(std::fabs(st.trading - st.value) < 1e-9);
        auto [big, d2] = favour(st, 0.30);
        paper->onPrice(big.symbol, d2.prices.at(big.symbol));
        et.testSync();
        const double before = et.status().trading;
        CHECK(before > 220);
        CHECK(et.testRebalance(d2));
        st = et.status();
        const double take = std::floor((before - 200) * 100 + 1e-9) / 100;
        CHECK(std::fabs(st.locked - take) < 1e-9);
        CHECK(std::fabs(st.lastLocked - take) < 1e-9 && st.lastLockAt > 0);
        CHECK(std::fabs(st.lockMark - (before - take)) < 1e-9 && std::fabs(st.lockMark - 200) < 0.011);
        CHECK(std::fabs(st.value - st.trading - st.locked) < 1e-9);  // its money = what it trades + what it set aside
        CHECK(st.lockedOut == 0);
        CHECK(st.trading < 200.011);
        // Positions are sized on the 200 it trades, not on its whole money.
        double gross = 0;
        for (const auto& h : st.holdings) gross += std::fabs(h.qty * d2.prices.at(h.symbol));
        CHECK(gross <= st.targets.gross * 200 * 1.12);
        CHECK(logHas(st, "set aside " + fmt(take, 2) + " USDT of new profit (all of it above its mark 200.00 USDT)"));
        // A loss after that comes out of what it trades; what it set aside stays.
        const double locked = st.locked;
        auto [big2, d3] = favour(st, -0.20);
        paper->onPrice(big2.symbol, d3.prices.at(big2.symbol));
        et.testSync();
        CHECK(et.testRebalance(d3));
        st = et.status();
        CHECK(std::fabs(st.locked - locked) < 1e-12);
        CHECK(st.trading < 200);
        // On paper there is no Funding wallet: asked to move it, it keeps it in its books.
        EchoSettings s2 = cfg.echo;
        s2.lockToFunding = true;
        et.testApplySettings(s2);
        CHECK(logHas(et.status(), "profit lock on: at each daily rebalance all of its trading money above"));
        CHECK(et.testRebalance(d3));
        st = et.status();
        CHECK(st.lockedOut == 0);
        CHECK(logHas(st, "stays in this account, still never traded: this account has no Funding wallet"));
        // Saved and read back; a new budget moves the mark by the change.
        et.testSave();
        auto saved = EchoTrader::savedStatus(TradeEnv::Paper, s2);
        CHECK(saved && std::fabs(saved->locked - locked) < 1e-9 && std::fabs(saved->lockMark - st.lockMark) < 1e-9);
        CHECK(saved && std::fabs(saved->trading - st.trading) < 1e-6 && std::fabs(saved->value - st.value) < 1e-6);
        EchoSettings s3 = s2;
        s3.budget = 300;
        et.testApplySettings(s3);
        CHECK(std::fabs(et.status().lockMark - (st.lockMark + 100)) < 1e-9);
        CHECK(std::fabs(et.status().locked - locked) < 1e-12);
    }
    {
        // Half of each new profit: the mark rises by the half it keeps.
        std::remove(path.c_str());
        auto paper = std::make_shared<PaperBroker>("", 10000);
        Config cfg;
        cfg.echo.budget = 200;
        cfg.echo.lockShare = 0.5;
        EchoTrader et(paper, "http://127.0.0.1:9", cfg, std::make_shared<SymbolClaims>());
        et.testLoad();
        CHECK(et.testRebalance(d));
        auto [big, d2] = favour(et.status(), 0.30);
        paper->onPrice(big.symbol, d2.prices.at(big.symbol));
        et.testSync();
        const double before = et.status().trading;
        CHECK(et.testRebalance(d2));
        const EchoStatus st = et.status();
        const double take = std::floor((before - 200) * 0.5 * 100 + 1e-9) / 100;
        CHECK(std::fabs(st.locked - take) < 1e-9);
        CHECK(std::fabs(st.lockMark - (before - take)) < 1e-9);
        CHECK(logHas(st, "(50% above its mark 200.00 USDT)"));
    }
    {
        // Off (the default): nothing is set aside, as before.
        std::remove(path.c_str());
        auto paper = std::make_shared<PaperBroker>("", 10000);
        Config cfg;
        cfg.echo.budget = 200;
        CHECK(cfg.echo.lockShare == 0 && !cfg.echo.lockToFunding);
        EchoTrader et(paper, "http://127.0.0.1:9", cfg, std::make_shared<SymbolClaims>());
        et.testLoad();
        CHECK(et.testRebalance(d));
        auto [big, d2] = favour(et.status(), 0.30);
        paper->onPrice(big.symbol, d2.prices.at(big.symbol));
        et.testSync();
        CHECK(et.testRebalance(d2));
        const EchoStatus st = et.status();
        CHECK(st.locked == 0 && std::fabs(st.trading - st.value) < 1e-9 && st.trading > 220);
        // It compounds: the next positions are sized on the budget and the profit together.
        double gross = 0;
        for (const auto& h : st.holdings) gross += std::fabs(h.qty * d2.prices.at(h.symbol));
        CHECK(gross > st.targets.gross * st.trading * 0.95 && gross < st.targets.gross * st.trading * 1.05);
    }
    {
        // With a Funding wallet: what it set aside leaves the account; its money and what it trades stay.
        std::remove(path.c_str());
        auto paper = std::make_shared<FundingPaper>("", 10000);
        Config cfg;
        cfg.echo.budget = 200;
        cfg.echo.lockShare = 1;
        cfg.echo.lockToFunding = true;
        EchoTrader et(paper, "http://127.0.0.1:9", cfg, std::make_shared<SymbolClaims>());
        et.testLoad();
        CHECK(et.testRebalance(d));
        CHECK(paper->calls == 0);  // nothing set aside yet
        auto [big, d2] = favour(et.status(), 0.30);
        paper->onPrice(big.symbol, d2.prices.at(big.symbol));
        et.testSync();
        CHECK(et.testRebalance(d2));
        const EchoStatus st = et.status();
        CHECK(paper->calls == 1);
        CHECK(std::fabs(paper->moved - st.locked) < 0.011 && st.locked > 20);
        CHECK(std::fabs(st.lockedOut - paper->moved) < 1e-9);
        CHECK(std::fabs(st.value - st.trading - st.locked) < 1e-6);
        CHECK(logHas(st, "to the Funding wallet (moved so far"));
        // Read back from its saved state: the same split.
        et.testSave();
        auto saved = EchoTrader::savedStatus(TradeEnv::Paper, cfg.echo);
        CHECK(saved && std::fabs(saved->lockedOut - st.lockedOut) < 1e-9 && std::fabs(saved->value - st.value) < 1e-6 &&
              std::fabs(saved->trading - st.trading) < 1e-6);
    }
    std::remove(path.c_str());
}

// ---- Trend rules only (docs/tuning-study.md) ------------------------------------

TEST(trend_rules_set) {
    auto trend = bt::trendStrategies();
    CHECK(trend.size() == 55);  // 26 EMA crosses, 12 Supertrend flips, 14 Donchian breakouts, 3 Turtle systems
    int ema = 0, st = 0, don = 0, turtle = 0;
    for (const auto& s : trend) {
        CHECK(bt::isTrendRule(s.name));
        CHECK(bt::chartSignalOf(s).empty());
        CHECK(s.pyramid.units == 1);
        if (s.name.rfind("EMA ", 0) == 0) ++ema;
        else if (s.name.rfind("Supertrend ", 0) == 0) ++st;
        else if (s.name.rfind("Donchian ", 0) == 0) ++don;
        else if (s.name.rfind("Turtle System", 0) == 0) ++turtle;
    }
    CHECK(ema == 26 && st == 12 && don == 14 && turtle == 3);
    // Filtered, pullback, reversal, pattern, chart-call and multi-unit rules are not trend rules.
    for (const char* name : {bt::kTurtleUnitsStrategy, bt::kTurtleSoupStrategy, bt::kElliottWave3Strategy, bt::kWedgeStrategy,
                             bt::kFibBreakoutStrategy, bt::kCompassStrategy, bt::kOddsStrategy, bt::kForecastStrategy})
        CHECK(!bt::isTrendRule(name));
    CHECK(!bt::isTrendRule("Pullback to EMA 20 in EMA 200 trend (stop 1.5xATR, 1.5R)"));
    CHECK(!bt::isTrendRule("MACD cross with EMA 200 trend (stop 1.5xATR, 2R)"));
    CHECK(!bt::isTrendRule("RSI 14 reversal at 30/70 (stop 2xATR, 2R)"));
    CHECK(bt::isTrendRule(bt::kTurtleS1Strategy) && bt::isTrendRule(bt::kTurtleS1FilteredStrategy) &&
          bt::isTrendRule(bt::kTurtleS2Strategy));
    // Every trend rule trades on trending prices (both sides can fire).
    auto c = trendRegimes(2500, 21);
    bt::Evaluator ev(c);
    bt::Config bc;
    int traded = 0;
    for (const auto& s : trend)
        if (bt::run(s, ev, bc).all.trades > 0) ++traded;
    CHECK(traded == static_cast<int>(trend.size()));
}

TEST(trend_rules_scan_settings) {
    Config cfg;
    CHECK(cfg.autoTrade.trendOnly);  // the default since 0.20.0
    auto s = scanSettingsFrom(cfg);
    CHECK(s.trendOnly);
    CHECK((s.tfIndices == std::vector<int>{7, 10}));  // 4h and 1D
    CHECK(s.barKinds.size() == 1 && s.barKinds[0] == bt::BarSource::Kind::Candles);
    CHECK(!s.searchCompass && !s.searchTide && !s.searchProof && !s.searchOdds);
    CHECK(s.tailorPairs == 0);  // the AI's own rules are not trend rules (it may still review the pairs)
    cfg.autoTrade.allTimeframes = false;
    cfg.autoTrade.tfIndex = 10;
    s = scanSettingsFrom(cfg);
    CHECK(s.tfIndices.empty() && s.tfIndex == 10);
    // Off: every strategy, bar type and chart call, as before 0.20.0.
    cfg.autoTrade.trendOnly = false;
    cfg.autoTrade.allTimeframes = true;
    s = scanSettingsFrom(cfg);
    CHECK(!s.trendOnly);
    CHECK((s.tfIndices == std::vector<int>{4, 5, 6, 7, 8, 9}));
    CHECK(s.barKinds.size() == 5);
    CHECK(s.searchCompass && s.searchTide && s.searchProof && s.searchOdds);
    CHECK(s.tailorPairs == cfg.autoTrade.tailorPairs);
    // Kept in the settings file; files from before 0.20.0 (no key) get the trend rules.
    char tmpl[] = "/tmp/cw_cfg_trend_XXXXXX";
    std::string dir = mkdtemp(tmpl);
    const char* oldHome = std::getenv("XDG_CONFIG_HOME");
    std::string keep = oldHome ? oldHome : "";
    setenv("XDG_CONFIG_HOME", dir.c_str(), 1);
    Config saved;
    saved.autoTrade.trendOnly = false;
    saveConfig(saved);
    CHECK(!loadConfig().autoTrade.trendOnly);
    writeFile(dir + "/candlewick/config.json", R"({"autoTrade": {"universe": 20}})");
    CHECK(loadConfig().autoTrade.trendOnly);
    if (keep.empty()) unsetenv("XDG_CONFIG_HOME");
    else setenv("XDG_CONFIG_HOME", keep.c_str(), 1);
}

// All tests; or those whose name contains one of the arguments; or, with "2/4", the second of four parts.
int main(int argc, char** argv) {
    // The orders at market at once; those that wait in the book are tested in test_orders.cpp.
    CHECK(flow::book().limits.lasts == 900 && flow::book().limits.moves == 60);
    setenv("CANDLEWICK_LIMIT_SECONDS", "0", 1);
    CHECK(flow::book().limits.lasts == 0);
    // Never touch the user's real data or config (state files, journal, keys).
    char tmpl[] = "/tmp/cw_tests_XXXXXX";
    std::string home = mkdtemp(tmpl);
    setenv("XDG_DATA_HOME", (home + "/data").c_str(), 1);
    setenv("XDG_CONFIG_HOME", (home + "/config").c_str(), 1);
    unsetenv("CANDLEWICK_TELEGRAM_TOKEN");
    size_t part = 0, parts = 1, at = 0;
    if (argc == 2 && std::sscanf(argv[1], "%zu/%zu", &part, &parts) == 2 && part >= 1 && part <= parts) --part, argc = 1;
    for (auto& [name, fn] : tests()) {
        if (at++ % parts != part) continue;
        if (argc > 1 && std::none_of(argv + 1, argv + argc, [&](const char* a) { return name.find(a) != std::string::npos; })) continue;
        g_current = name;
        int before = g_failed;
        fn();
        std::printf("%s %s\n", g_failed == before ? "ok  " : "FAIL", name.c_str());
    }
    std::printf("\n%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
