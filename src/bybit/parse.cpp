#include "bybit/parse.hpp"

#include <algorithm>

#include "core/util.hpp"

namespace cw::bybit {

double num(const json& obj, const char* key) {
    auto it = obj.find(key);
    if (it == obj.end() || it->is_null()) return 0.0;
    if (it->is_number()) return it->get<double>();
    if (it->is_string()) return toDouble(it->get_ref<const std::string&>());
    return 0.0;
}

std::string str(const json& obj, const char* key) {
    auto it = obj.find(key);
    if (it == obj.end() || it->is_null()) return {};
    if (it->is_string()) return it->get<std::string>();
    return it->dump();
}

static double elemNum(const json& v) {
    if (v.is_number()) return v.get<double>();
    if (v.is_string()) return toDouble(v.get_ref<const std::string&>());
    return 0.0;
}

std::vector<Candle> parseKlineList(const json& list) {
    std::vector<Candle> out;
    if (!list.is_array()) return out;
    out.reserve(list.size());
    for (const auto& row : list) {
        if (!row.is_array() || row.size() < 6) continue;
        Candle c;
        c.t = elemNum(row[0]) / 1000.0;
        c.o = elemNum(row[1]);
        c.h = elemNum(row[2]);
        c.l = elemNum(row[3]);
        c.c = elemNum(row[4]);
        c.v = elemNum(row[5]);
        c.turnover = row.size() > 6 ? elemNum(row[6]) : 0.0;
        out.push_back(c);
    }
    std::sort(out.begin(), out.end(), [](const Candle& a, const Candle& b) { return a.t < b.t; });
    // Drop duplicates by time, keeping the later entry.
    std::vector<Candle> dedup;
    dedup.reserve(out.size());
    for (const auto& c : out) {
        if (!dedup.empty() && dedup.back().t == c.t) dedup.back() = c;
        else dedup.push_back(c);
    }
    return dedup;
}

std::vector<std::pair<double, double>> parsePremiumList(const json& list) {
    std::vector<std::pair<double, double>> out;
    if (!list.is_array()) return out;
    for (const auto& row : list)
        if (row.is_array() && row.size() >= 5)
            out.push_back({elemNum(row[0]) / 1000.0, (elemNum(row[1]) + elemNum(row[2]) + elemNum(row[3]) + elemNum(row[4])) / 4});
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first == b.first; }), out.end());
    return out;
}

Candle parseWsKline(const json& item, bool* confirm) {
    Candle c;
    c.t = num(item, "start") / 1000.0;
    c.o = num(item, "open");
    c.h = num(item, "high");
    c.l = num(item, "low");
    c.c = num(item, "close");
    c.v = num(item, "volume");
    c.turnover = num(item, "turnover");
    if (confirm) {
        auto it = item.find("confirm");
        *confirm = it != item.end() && it->is_boolean() && it->get<bool>();
    }
    return c;
}

Instrument parseInstrument(const json& item) {
    Instrument ins;
    ins.symbol = str(item, "symbol");
    ins.base = str(item, "baseCoin");
    ins.quote = str(item, "quoteCoin");
    ins.status = str(item, "status");
    ins.symbolType = str(item, "symbolType");
    ins.contractType = str(item, "contractType");
    ins.launch = num(item, "launchTime") / 1000.0;
    ins.fundingMinutes = static_cast<int>(num(item, "fundingInterval"));
    if (auto pf = item.find("priceFilter"); pf != item.end()) {
        std::string ts = str(*pf, "tickSize");
        if (!ts.empty()) {
            ins.tickSizeStr = ts;
            ins.tickSize = toDouble(ts);
        }
    }
    if (auto lf = item.find("lotSizeFilter"); lf != item.end()) {
        // Derivatives use qtyStep; spot uses basePrecision.
        std::string step = str(*lf, "qtyStep");
        if (step.empty()) step = str(*lf, "basePrecision");
        if (!step.empty()) {
            ins.qtyStepStr = step;
            ins.qtyStep = toDouble(step);
        }
        ins.minOrderQty = num(*lf, "minOrderQty");
        double maxQ = num(*lf, "maxOrderQty");
        if (maxQ > 0) ins.maxOrderQty = maxQ;
        ins.minNotional = num(*lf, "minNotionalValue");
        if (ins.minNotional == 0) ins.minNotional = num(*lf, "minOrderAmt");
    }
    if (auto lev = item.find("leverageFilter"); lev != item.end()) {
        ins.maxLeverage = num(*lev, "maxLeverage");
    }
    if (ins.maxLeverage <= 0) ins.maxLeverage = 1;
    return ins;
}

void mergeTicker(const json& item, Ticker& t) {
    auto has = [&](const char* k) {
        auto it = item.find(k);
        return it != item.end() && !it->is_null() && !(it->is_string() && it->get_ref<const std::string&>().empty());
    };
    if (has("symbol")) t.symbol = str(item, "symbol");
    if (has("lastPrice")) t.last = num(item, "lastPrice");
    if (has("markPrice")) t.mark = num(item, "markPrice");
    if (has("indexPrice")) t.index = num(item, "indexPrice");
    if (has("price24hPcnt")) t.change24hPct = num(item, "price24hPcnt") * 100.0;
    if (has("highPrice24h")) t.high24h = num(item, "highPrice24h");
    if (has("lowPrice24h")) t.low24h = num(item, "lowPrice24h");
    if (has("volume24h")) t.volume24h = num(item, "volume24h");
    if (has("turnover24h")) t.turnover24h = num(item, "turnover24h");
    if (has("fundingRate")) t.fundingRate = num(item, "fundingRate");
    if (has("openInterest")) t.openInterest = num(item, "openInterest");
    if (has("bid1Price")) t.bid = num(item, "bid1Price");
    if (has("ask1Price")) t.ask = num(item, "ask1Price");
    if (has("nextFundingTime")) t.nextFundingTime = num(item, "nextFundingTime") / 1000.0;
}

std::string signPayload(const std::string& timestamp, const std::string& apiKey, const std::string& recvWindow,
                        const std::string& paramsOrBody) {
    return timestamp + apiKey + recvWindow + paramsOrBody;
}

}  // namespace cw::bybit
