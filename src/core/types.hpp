// Shared plain-data types used across the market, trading and UI layers.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace cw {

// One OHLCV bar. `t` is the bar's open time in Unix seconds (UTC).
struct Candle {
    double t = 0;
    double o = 0, h = 0, l = 0, c = 0;
    double v = 0;         // volume in base currency (contracts for inverse)
    double turnover = 0;  // volume in quote currency
};

// Bybit V5 product categories that have charts.
enum class Category { Spot, Linear, Inverse };

inline const char* categoryApi(Category c) {
    switch (c) {
        case Category::Spot: return "spot";
        case Category::Linear: return "linear";
        case Category::Inverse: return "inverse";
    }
    return "linear";
}

inline const char* categoryLabel(Category c) {
    switch (c) {
        case Category::Spot: return "Spot";
        case Category::Linear: return "USDT Perpetual";
        case Category::Inverse: return "Inverse";
    }
    return "?";
}

// Every kline interval Bybit V5 offers. `api` is the value the REST and
// WebSocket endpoints expect; `seconds` is the nominal bar length (the monthly
// bar uses 30 days, which is only used for drawing widths and spacing).
struct Timeframe {
    const char* label;
    const char* api;
    int seconds;
};

inline constexpr std::array<Timeframe, 13> kTimeframes = {{
    {"1m", "1", 60},
    {"3m", "3", 180},
    {"5m", "5", 300},
    {"15m", "15", 900},
    {"30m", "30", 1800},
    {"1h", "60", 3600},
    {"2h", "120", 7200},
    {"4h", "240", 14400},
    {"6h", "360", 21600},
    {"12h", "720", 43200},
    {"1D", "D", 86400},
    {"1W", "W", 604800},
    {"1M", "M", 2592000},
}};

// Trading environments. Paper is simulated locally; the others talk to Bybit.
enum class TradeEnv { Paper, Demo, Testnet, Live };

inline const char* envLabel(TradeEnv e) {
    switch (e) {
        case TradeEnv::Paper: return "PAPER";
        case TradeEnv::Demo: return "BYBIT DEMO";
        case TradeEnv::Testnet: return "TESTNET";
        case TradeEnv::Live: return "LIVE";
    }
    return "?";
}

// Contract specification needed to build valid orders.
struct Instrument {
    std::string symbol;
    std::string base, quote;
    std::string status;
    std::string tickSizeStr = "0.01";
    std::string qtyStepStr = "0.001";
    double tickSize = 0.01;
    double qtyStep = 0.001;
    double minOrderQty = 0.001;
    double maxOrderQty = 1e12;
    double minNotional = 0;
    double maxLeverage = 1;
    std::string symbolType;  // Bybit: "" for crypto, "commodity", stock types for TradFi perpetuals
    std::string contractType;  // Bybit: "LinearPerpetual", "LinearFutures", ... ("" when not given)
    double launch = 0;         // when it was listed, unix seconds (0: not given)
    int fundingMinutes = 0;    // between two fundings (0: not given)
    bool isCrypto() const { return symbolType.empty() || symbolType == "innovation" || symbolType == "adventure"; }
};

// 24h ticker snapshot (fields not offered by a category stay 0).
struct Ticker {
    std::string symbol;
    double last = 0, mark = 0, index = 0;
    double change24hPct = 0;  // percent, e.g. 2.5 for +2.5%
    double high24h = 0, low24h = 0;
    double volume24h = 0, turnover24h = 0;
    double fundingRate = 0;
    double openInterest = 0;
    double bid = 0, ask = 0;
    double nextFundingTime = 0;  // unix seconds
};

struct BookLevel {
    double price = 0, size = 0;
};

struct PublicTrade {
    double time = 0;  // unix seconds (fractional)
    double price = 0, size = 0;
    bool buy = true;
};

enum class Side { Buy, Sell };
enum class OrderType { Market, Limit };

inline const char* sideApi(Side s) { return s == Side::Buy ? "Buy" : "Sell"; }

}  // namespace cw
