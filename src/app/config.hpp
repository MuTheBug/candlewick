// User settings (saved to ~/.config/candlewick/config.json) and API keys
// (saved separately to ~/.config/candlewick/keys.json with 0600 permissions,
// only if the user ticks "remember"). Environment variables override stored
// keys:  CANDLEWICK_LIVE_API_KEY / CANDLEWICK_LIVE_API_SECRET, and the same
// with TESTNET or DEMO in place of LIVE.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "bybit/rest.hpp"
#include "core/types.hpp"
#include "indicators/indicators.hpp"
#include "trading/risk.hpp"

namespace cw {

// New types go at the end so saved configs keep their meaning.
enum class ChartType { Candles, HollowCandles, HeikinAshi, Bars, Line, StepLine, Area, Baseline, VolumeCandles, Renko, Count };
const char* chartTypeName(ChartType t);
// Menu order (groups the candle-style types together).
const std::vector<ChartType>& chartTypeMenu();

struct ChartSettings {
    ChartType type = ChartType::Candles;
    bool showVolume = true;
    bool autoScale = true;
    bool localTime = true;
    bool showPositions = true;
    // Renko box: ATR of the loaded candles (default) or a fixed price step.
    bool renkoUseAtr = true;
    int renkoAtrLength = 14;
    double renkoBox = 0;
    std::vector<ind::Instance> indicators;
    int nextUid = 1;
};

struct ClaudeSettings {
    std::string cliPath = "claude";
    std::string model = "claude-opus-5-5";
    std::string effort = "high";
    int candlesInPrompt = 150;
    int timeoutSec = 300;
    double maxBudgetUsd = 1.0;   // per call; 0 = no limit
    std::string extraInstructions;  // appended to the autopilot prompt (your strategy notes)
};

enum class Cadence { OnCandleClose, EveryNMinutes };

struct AutopilotSettings {
    Cadence cadence = Cadence::OnCandleClose;
    int everyMinutes = 15;
    RiskLimits limits;
};

struct Config {
    Category category = Category::Linear;
    std::string symbol = "BTCUSDT";
    int tfIndex = 5;  // 1h
    TradeEnv env = TradeEnv::Paper;
    double paperStartBalance = 10000;
    std::vector<std::string> watchlist = {"BTCUSDT", "ETHUSDT", "SOLUSDT", "XRPUSDT", "DOGEUSDT", "BNBUSDT"};
    bool confirmRealOrders = true;
    float fontSize = 17.0f;
    ChartSettings chart;
    ClaudeSettings claude;
    AutopilotSettings autopilot;
};

Config loadConfig();
void saveConfig(const Config& cfg);
std::string serializeConfig(const Config& cfg);

struct KeyStore {
    std::map<TradeEnv, bybit::ApiKeys> keys;
    std::map<TradeEnv, bool> fromEnvironment;
};

KeyStore loadKeys();
// Writes only the environments listed in `persist`; others are removed from disk.
void saveKeys(const KeyStore& ks, const std::map<TradeEnv, bool>& persist);

std::string envKeyName(TradeEnv e);  // "live", "testnet", "demo"

}  // namespace cw
