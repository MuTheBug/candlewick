// Risk manager: the only path from an AI decision to an order.
//
// Claude proposes; this code decides. Every autopilot decision is checked
// against hard limits that the model cannot change: position size, leverage,
// risk per trade, mandatory stop-loss, trades per day and a daily loss limit
// that halts the autopilot.
#pragma once

#include <nlohmann/json.hpp>
#include <optional>
#include <string>

#include "trading/broker.hpp"

namespace cw {

enum class AiAction { Hold, OpenLong, OpenShort, Close, UpdateStops };

const char* actionName(AiAction a);

struct AiDecision {
    AiAction action = AiAction::Hold;
    double confidence = 0;  // 0..1
    double sizeUsdt = 0;    // position notional requested
    int leverage = 1;
    double stopLoss = 0;    // 0 = none
    double takeProfit = 0;  // 0 = none
    std::string reasoning;
};

// Reads the structured decision object Claude returns. Returns nullopt and
// sets `err` when a required field is missing or malformed.
std::optional<AiDecision> parseDecision(const nlohmann::json& obj, std::string* err);

// JSON Schema handed to `claude --json-schema` so the reply is always a
// well-formed decision object.
std::string decisionSchema();

struct RiskLimits {
    double maxPositionUsdt = 500;    // largest notional the autopilot may open
    int maxLeverage = 3;
    double maxRiskPerTradePct = 1.0; // loss at the stop as % of equity
    bool requireStopLoss = true;
    double minConfidence = 0.6;
    int maxTradesPerDay = 6;
    double maxDailyLossPct = 3.0;    // halts the autopilot when reached
    double minRewardRisk = 1.0;      // TP distance / SL distance (0 = off)
    bool allowShorts = true;
};

struct RiskContext {
    double price = 0;
    Instrument ins;
    Account account;
    std::optional<Position> position;  // open position on this symbol, if any
    int tradesToday = 0;
    double dayStartEquity = 0;
};

struct RiskVerdict {
    enum class Kind { NoOp, Rejected, Open, Close, UpdateStops };
    Kind kind = Kind::NoOp;
    std::string reason;       // why, including any size/leverage adjustments
    OrderRequest order;       // for Open
    double stopLoss = 0;      // for UpdateStops
    double takeProfit = 0;
    bool haltAutopilot = false;
};

const char* verdictName(RiskVerdict::Kind k);

RiskVerdict evaluateDecision(const AiDecision& d, const RiskContext& ctx, const RiskLimits& lim);

}  // namespace cw
