#include "trading/risk.hpp"

#include <algorithm>
#include <cmath>

#include "core/util.hpp"

namespace cw {

using json = nlohmann::json;

const char* actionName(AiAction a) {
    switch (a) {
        case AiAction::Hold: return "hold";
        case AiAction::OpenLong: return "open_long";
        case AiAction::OpenShort: return "open_short";
        case AiAction::Close: return "close";
        case AiAction::UpdateStops: return "update_stops";
    }
    return "?";
}

const char* verdictName(RiskVerdict::Kind k) {
    switch (k) {
        case RiskVerdict::Kind::NoOp: return "no action";
        case RiskVerdict::Kind::Rejected: return "rejected";
        case RiskVerdict::Kind::Open: return "open";
        case RiskVerdict::Kind::Close: return "close";
        case RiskVerdict::Kind::UpdateStops: return "update stops";
    }
    return "?";
}

static double jnum(const json& o, const char* k) {
    auto it = o.find(k);
    if (it == o.end() || it->is_null()) return 0;
    if (it->is_number()) return it->get<double>();
    if (it->is_string()) return toDouble(it->get<std::string>());
    return 0;
}

std::optional<AiDecision> parseDecision(const json& obj, std::string* err) {
    if (!obj.is_object()) {
        if (err) *err = "decision is not a JSON object";
        return std::nullopt;
    }
    std::string action = obj.value("action", std::string());
    AiDecision d;
    if (action == "hold") d.action = AiAction::Hold;
    else if (action == "open_long") d.action = AiAction::OpenLong;
    else if (action == "open_short") d.action = AiAction::OpenShort;
    else if (action == "close") d.action = AiAction::Close;
    else if (action == "update_stops") d.action = AiAction::UpdateStops;
    else {
        if (err) *err = "unknown action '" + action + "'";
        return std::nullopt;
    }
    if (!obj.contains("confidence")) {
        if (err) *err = "missing confidence";
        return std::nullopt;
    }
    d.confidence = std::clamp(jnum(obj, "confidence"), 0.0, 1.0);
    d.sizeUsdt = std::max(0.0, jnum(obj, "size_usdt"));
    d.leverage = std::max(1, static_cast<int>(std::lround(jnum(obj, "leverage"))));
    d.stopLoss = std::max(0.0, jnum(obj, "stop_loss"));
    d.takeProfit = std::max(0.0, jnum(obj, "take_profit"));
    d.reasoning = obj.value("reasoning", std::string());
    return d;
}

std::string decisionSchema() {
    json schema = {
        {"type", "object"},
        {"properties",
         {
             {"action",
              {{"type", "string"},
               {"enum", {"hold", "open_long", "open_short", "close", "update_stops"}},
               {"description", "What to do now."}}},
             {"confidence",
              {{"type", "number"}, {"minimum", 0}, {"maximum", 1}, {"description", "0..1 confidence in this action."}}},
             {"size_usdt",
              {{"type", "number"}, {"minimum", 0}, {"description", "Position notional in USDT for open_*; else 0."}}},
             {"leverage",
              {{"type", "integer"}, {"minimum", 1}, {"maximum", 100}, {"description", "Leverage for open_*; else 1."}}},
             {"stop_loss", {{"type", "number"}, {"minimum", 0}, {"description", "Stop-loss price; 0 = none."}}},
             {"take_profit", {{"type", "number"}, {"minimum", 0}, {"description", "Take-profit price; 0 = none."}}},
             {"reasoning", {{"type", "string"}, {"description", "Short explanation (2-5 sentences)."}}},
         }},
        {"required", {"action", "confidence", "size_usdt", "leverage", "stop_loss", "take_profit", "reasoning"}},
        {"additionalProperties", false},
    };
    return schema.dump();
}

RiskVerdict evaluateDecision(const AiDecision& d, const RiskContext& ctx, const RiskLimits& lim) {
    RiskVerdict v;
    auto reject = [&](std::string why) {
        v.kind = RiskVerdict::Kind::Rejected;
        v.reason = std::move(why);
        return v;
    };
    const int pd = decimalsOf(ctx.ins.tickSizeStr);

    // Daily loss limit: halt the autopilot; still allow closing.
    if (ctx.dayStartEquity > 0 && ctx.account.valid) {
        double lossPct = (ctx.dayStartEquity - ctx.account.equity) / ctx.dayStartEquity * 100.0;
        if (lossPct >= lim.maxDailyLossPct) {
            v.haltAutopilot = true;
            if (d.action != AiAction::Close || !ctx.position) {
                return reject("daily loss limit reached (" + fmt(lossPct, 2) + "% >= " + fmt(lim.maxDailyLossPct, 2) +
                              "%) - autopilot halted");
            }
        }
    }

    if (d.action == AiAction::Hold) {
        v.kind = RiskVerdict::Kind::NoOp;
        v.reason = "hold";
        return v;
    }
    if (d.confidence < lim.minConfidence)
        return reject("confidence " + fmt(d.confidence, 2) + " below minimum " + fmt(lim.minConfidence, 2));
    if (!(ctx.price > 0)) return reject("no market price");

    if (d.action == AiAction::Close) {
        if (!ctx.position) {
            v.kind = RiskVerdict::Kind::NoOp;
            v.reason = "nothing to close";
            return v;
        }
        v.kind = RiskVerdict::Kind::Close;
        v.reason = "close position";
        return v;
    }

    if (d.action == AiAction::UpdateStops) {
        if (!ctx.position) {
            v.kind = RiskVerdict::Kind::NoOp;
            v.reason = "no position to protect";
            return v;
        }
        bool isLong = ctx.position->size > 0;
        if (lim.requireStopLoss && d.stopLoss <= 0) return reject("a stop-loss is required and cannot be removed");
        if (d.stopLoss > 0 && (isLong ? d.stopLoss >= ctx.price : d.stopLoss <= ctx.price))
            return reject("stop-loss " + fmt(d.stopLoss, pd) + " is on the wrong side of price " + fmt(ctx.price, pd));
        if (d.takeProfit > 0 && (isLong ? d.takeProfit <= ctx.price : d.takeProfit >= ctx.price))
            return reject("take-profit " + fmt(d.takeProfit, pd) + " is on the wrong side of price " +
                          fmt(ctx.price, pd));
        v.kind = RiskVerdict::Kind::UpdateStops;
        v.stopLoss = d.stopLoss;
        v.takeProfit = d.takeProfit;
        v.reason = "move stops";
        return v;
    }

    // ---- Opening a position ----
    bool isLong = d.action == AiAction::OpenLong;
    if (!isLong && !lim.allowShorts) return reject("short selling is disabled in risk settings");
    if (ctx.tradesToday >= lim.maxTradesPerDay)
        return reject("max trades per day reached (" + std::to_string(lim.maxTradesPerDay) + ")");
    if (ctx.position) {
        bool posLong = ctx.position->size > 0;
        if (posLong == isLong) return reject("already in a position in that direction (use update_stops)");
        return reject("an opposite position is open; it must be closed first");
    }
    if (!ctx.account.valid) return reject("account state unavailable");

    double sl = d.stopLoss, tp = d.takeProfit;
    if (lim.requireStopLoss && sl <= 0) return reject("no stop-loss given (required)");
    if (sl > 0) {
        if (isLong ? sl >= ctx.price : sl <= ctx.price)
            return reject("stop-loss " + fmt(sl, pd) + " is on the wrong side of price " + fmt(ctx.price, pd));
        double distPct = std::fabs(ctx.price - sl) / ctx.price * 100.0;
        if (distPct < 0.05) return reject("stop-loss too close to price (" + fmt(distPct, 3) + "%)");
        if (distPct > 50) return reject("stop-loss too far from price (" + fmt(distPct, 1) + "%)");
    }
    if (tp > 0) {
        if (isLong ? tp <= ctx.price : tp >= ctx.price)
            return reject("take-profit " + fmt(tp, pd) + " is on the wrong side of price " + fmt(ctx.price, pd));
        if (sl > 0 && lim.minRewardRisk > 0) {
            double rr = std::fabs(tp - ctx.price) / std::fabs(ctx.price - sl);
            if (rr + 1e-9 < lim.minRewardRisk)
                return reject("reward/risk " + fmt(rr, 2) + " below minimum " + fmt(lim.minRewardRisk, 2));
        }
    }

    std::string notes;
    int lev = std::max(1, d.leverage);
    int maxLev = std::max(1, std::min(lim.maxLeverage, static_cast<int>(ctx.ins.maxLeverage)));
    if (lev > maxLev) {
        notes += "leverage " + std::to_string(lev) + "x capped to " + std::to_string(maxLev) + "x; ";
        lev = maxLev;
    }

    double size = d.sizeUsdt;
    if (!(size > 0)) return reject("no position size given");
    if (size > lim.maxPositionUsdt) {
        notes += "size " + fmt(size, 2) + " capped to max position " + fmt(lim.maxPositionUsdt, 2) + "; ";
        size = lim.maxPositionUsdt;
    }
    double byMargin = ctx.account.available * lev * 0.95;
    if (size > byMargin) {
        notes += "size capped to available margin (" + fmt(byMargin, 2) + "); ";
        size = byMargin;
    }
    if (sl > 0 && lim.maxRiskPerTradePct > 0) {
        double riskBudget = ctx.account.equity * lim.maxRiskPerTradePct / 100.0;
        double maxQty = riskBudget / std::fabs(ctx.price - sl);
        double bySl = maxQty * ctx.price;
        if (size > bySl) {
            notes += "size cut to " + fmt(bySl, 2) + " so the stop risks at most " + fmt(lim.maxRiskPerTradePct, 2) +
                     "% of equity; ";
            size = bySl;
        }
    }
    double qty = floorToStep(size / ctx.price, ctx.ins.qtyStep);
    if (qty <= 0 || qty + 1e-12 < ctx.ins.minOrderQty)
        return reject("position too small after risk limits (" + fmt(size, 2) + " USDT; min qty " +
                      fmt(ctx.ins.minOrderQty, 8) + ")");
    if (ctx.ins.minNotional > 0 && qty * ctx.price < ctx.ins.minNotional)
        return reject("order value below exchange minimum of " + fmt(ctx.ins.minNotional, 2) + " USDT");

    v.kind = RiskVerdict::Kind::Open;
    v.order.symbol = ctx.ins.symbol;
    v.order.side = isLong ? Side::Buy : Side::Sell;
    v.order.type = OrderType::Market;
    v.order.qty = qty;
    v.order.stopLoss = sl;
    v.order.takeProfit = tp;
    v.order.leverage = lev;
    v.order.tag = "autopilot";
    v.reason = std::string(isLong ? "open long " : "open short ") + fmt(qty, decimalsOf(ctx.ins.qtyStepStr)) + " (" +
               fmt(qty * ctx.price, 2) + " USDT) at " + std::to_string(lev) + "x" +
               (notes.empty() ? "" : "; " + notes.substr(0, notes.size() - 2));
    return v;
}

}  // namespace cw
