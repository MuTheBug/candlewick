// Risk setup: one choice of how much risk to take (Conservative, Balanced,
// Aggressive or Gambler) sets every risk setting of the Auto Trader, the Odds
// trader and the risk limits for the balance the account has now.
//
// Each mode has bounds no setting may leave. The AI chooses inside them when it
// is on; otherwise, or when it fails, built-in rules choose (the middle of the
// mode, fitted to the balance). It is set again when the balance moves a lot,
// at least once a day, and when the mode or the account changes.
#pragma once

#include <atomic>
#include <mutex>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "app/config.hpp"

namespace cw {

const char* riskModeKey(RiskMode m);   // "conservative", "balanced", "aggressive", "gambler"
const char* riskModeName(RiskMode m);  // "Conservative" ...
std::optional<RiskMode> riskModeFrom(const std::string& key);
std::string riskModeBlurb(RiskMode m);  // one sentence for the screen

// Every setting the risk setup decides (whole numbers are rounded when applied).
struct RiskPlan {
    // Auto Trader and the risk limits.
    double riskPerTradePct = 1;        // loss at the stop, % of the balance (Kelly sizing is capped here)
    double sizing = 0;                 // 0 = 1/4 Kelly, 1 = 1/2 Kelly, 2 = full Kelly
    double pairs = 3;                  // pairs traded at once
    double maxLeverage = 5;
    double maxTotalRiskPct = 3;        // open risk of all its trades
    double maxSideRiskPct = 2;         // open risk on one side
    double maxPositionPctEquity = 200; // size of one position, % of the balance
    double dailyLossPct = 3;           // no new trades for the rest of the UTC day after this loss
    double maxTradesPerDay = 6;
    double ddHalfPct = 5, ddQuarterPct = 10, ddStopPct = 20;  // drawdown steps from the high-water mark
    // Odds trader.
    double oddsRiskPct = 0.5;
    double oddsMaxTrades = 3;
    double oddsMaxLeverage = 10;
    double oddsTotalRiskPct = 3;
    double oddsSideRiskPct = 2;
    double oddsDailyLossPct = 5;
    std::string by;      // "rules" or the AI's name
    std::string reason;  // why, in a sentence or three
};

struct RiskField {
    const char* key;
    const char* label;
    double RiskPlan::*member;
    bool whole;        // a count or leverage
    const char* unit;  // "%", "x" or ""
};
const std::vector<RiskField>& riskFields();

struct RiskBounds {
    RiskPlan lo, mid, hi;
};
const RiskBounds& riskBounds(RiskMode m);

// What the setup looks at.
struct RiskInputs {
    TradeEnv env = TradeEnv::Paper;
    double equity = 0;          // the balance with open trades marked to market
    double available = 0;       // free margin
    int openPositions = 0;
    double drawdownPct = 0;     // Auto Trader, from its high-water mark
    double todayPnlPct = 0;
    bool autoRunning = false, oddsRunning = false;
    double minOrderUsdt = 5;    // the exchange's smallest order value on most markets
    bool everyCoin = false;     // the Auto Trader trades one rule on every big coin (its sizing and pairs settings are not used)
};

// The built-in rules: the middle of the mode, fitted to the balance.
RiskPlan rulesPlan(RiskMode m, const RiskInputs& in);
// Into the mode's bounds, whole numbers rounded, and consistent (one side never
// above the total, drawdown steps in order).
RiskPlan clampPlan(RiskPlan p, RiskMode m);
// The settings in force now.
RiskPlan currentPlan(const Config& cfg);
// Writes the plan into the settings (risk caps on).
void applyPlan(const RiskPlan& p, Config& cfg, double equity = 0);
// "Risk per trade 1% -> 0.75%" for every setting that changes.
std::vector<std::string> planChanges(const RiskPlan& before, const RiskPlan& after);
std::string fieldValue(const RiskField& f, double v);
nlohmann::json planJson(const RiskPlan& p);

// The AI's part.
std::string riskSystemPrompt();
std::string riskPrompt(RiskMode m, const RiskInputs& in, const RiskPlan& rules);
std::string riskSchema();
// The AI's answer; a missing or unusable value keeps the rules' value.
RiskPlan planFromAi(const nlohmann::json& j, RiskMode m, const RiskPlan& rules, const std::string& aiName);

// Decides when to set the risk again and runs the AI in the background. Call
// tick() every few seconds with the settings and the account; it returns true
// when it changed the settings (the caller passes them to running traders and saves).
class RiskTuner {
public:
    ~RiskTuner();
    bool busy() const { return busy_.load(); }
    // Why the next setup will happen, or what it is doing now.
    std::string status() const;
    void requestNow() { forced_ = true; }
    // A plan is due: never set, the mode or account changed, the balance moved, or a day passed.
    static bool due(const RiskSetupSettings& r, const RiskInputs& in, double now);
    bool tick(Config& cfg, const RiskInputs& in);
    // Applies a plan and records it (for tests and the hosts).
    static void record(Config& cfg, const RiskInputs& in, const RiskPlan& plan);

private:
    std::thread th_;
    std::atomic<bool> busy_{false}, forced_{false}, cancel_{false};
    mutable std::mutex mu_;
    std::optional<ClaudeResult> result_;
    RiskPlan pendingRules_;
    RiskInputs pendingInputs_;
    RiskMode pendingMode_ = RiskMode::Balanced;
    std::string aiName_;
    std::string status_;
};

}  // namespace cw
