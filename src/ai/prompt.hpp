// Builds the text Claude reads: market data, indicator readings, account
// state and (for the autopilot) the risk limits it must respect.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/types.hpp"
#include "indicators/indicators.hpp"
#include "news/news.hpp"
#include "trading/broker.hpp"
#include "trading/risk.hpp"

namespace cw {

struct MarketSnapshot {
    Category category = Category::Linear;
    std::string symbol;
    Timeframe tf = kTimeframes[5];
    std::vector<Candle> candles;  // oldest first; the last one may still be forming
    Ticker ticker;
    Instrument ins;
    std::vector<ind::Instance> chartIndicators;
    // Live order book (nearest levels first) and recent trades (newest first).
    std::vector<BookLevel> bids, asks;
    std::vector<PublicTrade> trades;
    // Recent headlines about this coin and the market (optional).
    std::vector<news::Item> news, marketNews;
};

struct AccountSnapshot {
    TradeEnv env = TradeEnv::Paper;
    Account account;
    std::optional<Position> position;
    std::vector<Order> orders;  // open orders on this symbol
};

// Market section shared by both prompts.
std::string buildMarketContext(const MarketSnapshot& m, int candleCount);

std::string analysisSystemPrompt();
std::string buildAnalysisPrompt(const MarketSnapshot& m, const AccountSnapshot* acct, int candleCount,
                                const std::string& question);

std::string strategySystemPrompt();
std::string buildStrategyPrompt(const MarketSnapshot& m, const AccountSnapshot* acct, int candleCount,
                                const std::string& userRequest);

std::string autopilotSystemPrompt();
std::string buildAutopilotPrompt(const MarketSnapshot& m, const AccountSnapshot& acct, const RiskLimits& limits,
                                 const std::vector<std::string>& recentDecisions, int candleCount,
                                 const std::string& userStrategy);

}  // namespace cw
