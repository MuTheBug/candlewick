// User settings (saved to ~/.config/candlewick/config.json) and API keys
// (saved separately to ~/.config/candlewick/keys.json with 0600 permissions,
// only if the user ticks "remember"). Environment variables override stored
// keys:  CANDLEWICK_LIVE_API_KEY / CANDLEWICK_LIVE_API_SECRET, and the same
// with TESTNET or DEMO in place of LIVE.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "ai/claude_cli.hpp"
#include "bybit/rest.hpp"
#include "core/types.hpp"
#include "indicators/indicators.hpp"
#include "trading/risk.hpp"

namespace cw {

// New types go at the end so saved configs keep their meaning.
enum class ChartType { Candles, HollowCandles, HeikinAshi, Bars, Line, StepLine, Area, Baseline, VolumeCandles, Renko, Proof, Pulse, Tide, Compass, Odds, Forecast, Count };
const char* chartTypeName(ChartType t);
// Menu order (groups the candle-style types together).
const std::vector<ChartType>& chartTypeMenu();

struct ChartSettings {
    ChartType type = ChartType::Candles;
    bool showVolume = true;
    bool autoScale = true;
    bool localTime = true;
    bool showPositions = true;   // positions, stops, orders
    // Layers the "Show" menu can hide.
    bool showLegend = true;
    bool showSummary = true;        // Odds, Compass, Tide, Pulse and Proof: the box with what the chart says and its record
    bool showGrid = true;
    bool showCrosshair = true;
    bool showLastPrice = true;
    bool showFills = true;          // buy/sell arrows for your fills
    bool showAiLevels = true;       // AI strategy: key levels
    bool showAiTrades = true;       // AI strategy: example trades
    bool showAiSetup = true;        // AI strategy: setup to the right of the last bar
    bool showBacktestTrades = true; // Strategy Lab: trades of the selected backtest
    // Renko box: ATR of the loaded candles (default) or a fixed price step.
    bool renkoUseAtr = true;
    int renkoAtrLength = 14;
    double renkoBox = 0;
    // Volume candles: drawn as time candles whose width follows volume
    // (default), or as equal-volume candles, each closing after the same
    // volume has traded: the average candle volume, or a fixed amount.
    bool volumeEqual = false;
    bool volumeUseAverage = true;
    double volumePerCandle = 0;  // quote currency (USDT)
    // Pulse candles: each one moves as much as this many average candles.
    double pulseSize = 4;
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

// "Your own AI": any OpenAI-compatible chat completions API.
struct ApiSettings {
    std::string name = "Qwen";
    // Alibaba Cloud Model Studio Token Plan, Singapore (keys start with sk-sp-).
    std::string baseUrl = "https://token-plan.ap-southeast-1.maas.aliyuncs.com/compatible-mode/v1";
    std::string model = "qwen4-max";
    int jsonMode = 1;        // 0 = prompt only, 1 = json_object, 2 = json_schema
    std::string extraBody;   // extra JSON merged into each request, e.g. {"temperature":0.3}
};

enum class Cadence { OnCandleClose, EveryNMinutes };

// Multi-pair automatic trading (Auto Trader window and `--auto`).
enum class AutoMode { Rules, RulesAiCheck, AiDecides };
const char* autoModeName(AutoMode m);

// The Odds watch: the Odds chart on many USDT perpetuals at once. At every bar close it
// reads each of them, and when one makes a call it opens that call as a trade (the call's
// own target and stop, closed after 7 days at the latest), at most `maxTrades` at a time,
// the most likely calls first.
struct OddsWatchSettings {
    bool on = false;              // watching and trading now (kept across restarts)
    int count = 10;               // the most traded USDT perpetuals (when `list` is empty)
    std::string list;             // or these symbols (comma separated)
    int tfIndex = 5;              // their timeframe, 15m to 4h (1h; it was measured on 15m and 1h)
    int maxTrades = 3;            // trades open at once
    double riskPct = 0.5;         // loss at a trade's stop, % of equity (up to 100)
    int maxLeverage = 10;         // at most this leverage (the exchange's own limit applies too)
    bool joinOpen = true;         // also enter calls still open, while most of their reward is left
    // Caps (off: none of these apply).
    bool capsOn = true;
    double maxTotalRiskPct = 3.0;  // open risk of all its trades, % of equity
    double maxSideRiskPct = 2.0;   // open risk on one side (all longs or all shorts)
    double dailyLossPct = 5.0;     // no new trades for the rest of the UTC day after losing this much
    // How its calls end, also on the Odds chart: the stop in typical day moves (0.75 tight,
    // 1.0 medium, 1.5 wide as before 0.11.0) and the rest on a market after a call that lost.
    double stopMoves = 0.75;
    double pauseHours = 48;        // 0: no rest
    // The Gainers trader (which uses these settings too, for its own markets): it buys when a
    // market's chance of +10% in 24 h is at least `minChance`, trails its stop `trailMoves` day
    // moves below the best price since (0: no trailing), and closes after `holdHours`. Its
    // `stopMoves` is the first stop and `pauseHours` the wait before a market's next trade.
    double minChance = 0.15;
    double trailMoves = 1.0;
    int holdHours = 24;
    bool operator==(const OddsWatchSettings&) const = default;
};

// The Gainers trader's settings as measured: 30 most traded markets on 1h, a buy at a 15%
// chance of +10% in 24 h, stop 0.75 day moves, trailing 1 day move, out after 24 h, and no
// second trade on a market within 48 h of its last.
inline OddsWatchSettings gainersDefaults() {
    OddsWatchSettings g;
    g.count = 30;
    g.tfIndex = 5;
    g.joinOpen = false;
    return g;
}

struct AutoSettings {
    AutoMode mode = AutoMode::Rules;
    int tfIndex = 5;                  // 1h (15m .. 1D allowed)
    int bars = 4000;                  // history per pair for the backtests
    int universe = 20;                // liquid pairs to scan
    double minTurnoverMillions = 50;  // 24h turnover filter
    std::string symbols;              // optional comma list; overrides the universe filter
    int pairs = 3;                    // pairs traded at once
    bool aiInScan = true;             // the AI reviews the scan (and news) and may propose rules
    bool useNews = true;              // headlines for the AI
    bool cryptoOnly = true;           // skip TradFi perpetuals (gold, stocks)
    double rescanHours = 24;          // re-run the scan and rotate pairs
    int sizing = 0;                   // 0 = 1/4 Kelly, 1 = 1/2 Kelly, 2 = full Kelly (always capped)
    double maxTotalRiskPct = 3.0;     // open risk across all pairs, % of equity
    double maxPositionPctEquity = 200; // notional per position, % of equity
    double maxSameSideRiskPct = 2.0;  // open risk on one side (all longs or all shorts), % of equity
    // Drawdown from the account's high-water mark: risk is halved, then
    // quartered, and at the last level no new trades are opened until you
    // reset the mark.
    double ddHalfPct = 5, ddQuarterPct = 10, ddStopPct = 20;
    bool watchdog = true;             // pause a pair whose live results break from its backtest
    // How hard the scan searches.
    // Trend rules only (EMA crosses, Supertrend, Donchian, Turtle) on 4h and daily candles:
    // in a walk-forward test of the whole library (docs/tuning-study.md), picking each pair's
    // best past strategy out of everything did not pay in the months after; only the trend
    // rules on 4h and daily bars kept making money (on the 20 most traded coins: no losing year
    // on 4h, 6 of 7 on daily). On: the bar types, the charts' calls and the AI's tailored rules are not searched.
    bool trendOnly = true;
    bool allTimeframes = true;        // test 30m, 1h, 2h, 4h, 6h and 12h (trend rules: 4h and 1D), each pair on its best one
    int tailorPairs = 6;              // the AI designs strategies for this many promising pairs (0 = off)
    bool fillUniverse = true;         // lower the turnover minimum (down to 5M) to reach "pairs to scan"
    bool searchHeikinAshi = true;     // also read signals on Heikin-Ashi candles
    bool searchRenko = true;          // also read signals on Renko bricks (box = ATR 14)
    bool searchVolume = true;         // also read signals on equal-volume candles (average candle volume)
    bool searchPulse = true;          // also read signals on pulse candles (4 average candles of movement)
    bool searchCompass = true;        // also try the Compass chart's calls as a strategy
    bool searchTide = true;           // also try the Tide chart's turns as strategies
    bool searchProof = true;          // also try the Proof chart's signals as strategies
    bool searchOdds = true;           // also try the Odds chart's calls as a strategy
    bool scanPairs = true;            // find pairs by scanning; off = trade only the strategies you pinned
    // Caps on or off: the open-risk caps above and the daily loss limit (off: none of them apply).
    bool capsOn = true;
    // The Odds trader's settings (it trades on its own, beside the Auto Trader; kept here
    // so settings from before it was separate carry over).
    OddsWatchSettings watch;
    OddsWatchSettings gainers = gainersDefaults();  // the Gainers trader's
};

// The Echo trader: echobot 2.0.1's daily trend book (see auto/echo.hpp) on a budget of
// its own. The strategy settings are echobot's defaults; only the budget is meant to change.
struct EchoSettings {
    bool on = false;            // trading now (kept across restarts)
    double budget = 200;        // USDT it trades with; its book is sized on this plus what it made or lost
    double targetVol = 0.80;    // yearly volatility the book aims at
    int topN = 8;               // coins held
    double maxGross = 3.0;      // positions at most this many times its money
    int leverage = 5;           // exchange leverage on its markets (margin), not its exposure; the Flow strategy sets its own
    double band = 0.10;         // a position is resized only when it is this far from its target
    double minOrder = 5;        // USDT, or the market's own minimum when higher
    double maxLotPct = 0.10;    // coins whose smallest order is above this share of its money are skipped
    double minDollarVolM = 20;  // 30-day median daily volume, million USDT
    int rebalanceMinute = 5;    // minutes after 00:00 UTC (with the learned engine: a few minutes before every full hour)
    // Profit lock: at each daily rebalance (the first of the UTC day) this share of any new profit (its trading money
    // above its mark, which starts at the budget) is set aside and never traded again.
    // 0 is off, 0.5 sets aside half of each new profit, 1 all of it (it then trades the budget).
    double lockShare = 0;
    bool lockToFunding = false;  // on a real Bybit account, also move what it sets aside to the Funding wallet
    // The stake out: once its trading money has doubled, what you put in (the budget) is set aside, and moved to the
    // Funding wallet on a real Bybit account. From then on it trades with profit only.
    bool stakeOut = false;
    // The learned engine (the Flow strategy; auto/learned.hpp) beside the daily book, rebalanced every hour.
    // Without it the daily book trades alone, once a day.
    bool learned = false;
    // Short guard (the Flow strategy without its learned engine): at each full hour a short that is up more than
    // twice its daily volatility since the daily rebalance is closed, and stays out until the next one.
    bool shortGuard = false;
    // Hedge guard: when the exchange closes a part of one side by force (in a crash it closes winning shorts to cover
    // other traders' losses), the same share of the other side is closed at market at once.
    bool hedgeGuard = false;
    // Emergency stop: when its money has been this far below its high for five minutes, everything is closed and it
    // stops until it is started again. 0 is off, 0.4 is 40%.
    double stopAt = 0;
    bool operator==(const EchoSettings&) const = default;
};

// The Flow strategy (auto/flow.hpp) trades with the same settings; only its values differ.
inline EchoSettings flowDefaults() {
    EchoSettings s;
    s.targetVol = 0.40;
    s.maxGross = 3.0;
    s.band = 0.20;
    s.minDollarVolM = 10;
    s.rebalanceMinute = 60;  // 01:00 UTC, as it was tested
    s.learned = true;
    s.hedgeGuard = true;
    s.stopAt = 0.40;
    s.stakeOut = true;
    return s;
}

// Optional Telegram alerts. The bot token is a secret and lives with the
// other keys (keys.json or CANDLEWICK_TELEGRAM_TOKEN), not in config.json.
struct AlertSettings {
    std::string telegramChatId;
    bool trades = true;    // entries and exits
    bool problems = true;  // pauses, halts, failed orders, scan errors
    bool daily = true;     // a summary when the UTC day ends
};
double kellyFractionFor(int sizing);

// Risk setup: one choice (how much risk) sets every risk setting of the Auto Trader,
// the Odds trader and the risk limits from the balance. The AI decides inside the
// mode's bounds when it is on; built-in rules decide otherwise (or if the AI fails).
enum class RiskMode { Conservative, Balanced, Aggressive, Gambler };

struct RiskSetupSettings {
    bool on = false;
    RiskMode mode = RiskMode::Balanced;
    bool useAi = true;            // the AI chooses inside the mode's bounds (when the AI is on)
    double retuneMovePct = 20;    // set again when the balance moves this much
    double retuneHours = 24;      // and at least this often
    // The last setup, kept across restarts.
    double lastAt = 0;            // unix seconds
    double lastEquity = 0;
    int lastEnv = -1;
    int lastMode = -1;
    std::string lastBy;           // "rules" or the AI's name
    std::string lastReason;
    std::vector<std::string> lastChanges;
};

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
    bool aiEnabled = true;   // off: no AI anywhere (no AI answers, no AI in scans or trading)
    float fontSize = 17.0f;
    ChartSettings chart;
    bool useApi = false;     // false = Claude Code CLI, true = the API provider below
    ApiSettings api;
    std::string aiApiKey;    // runtime only, never written to config.json
    ClaudeSettings claude;
    AutopilotSettings autopilot;
    AutoSettings autoTrade;
    RiskSetupSettings riskSetup;
    AlertSettings alerts;
    EchoSettings echo;
    EchoSettings flow = flowDefaults();  // the app's and the server's strategy
    std::string telegramToken;  // runtime only, never written to config.json
};

// Display name of the AI in use ("Claude" or e.g. "Qwen").
std::string aiName(const Config& cfg);
// A request pre-filled with the chosen provider, model, timeout and budget.
ClaudeRequest aiRequest(const Config& cfg);

Config loadConfig();
void saveConfig(const Config& cfg);
std::string serializeConfig(const Config& cfg);

struct KeyStore {
    std::map<TradeEnv, bybit::ApiKeys> keys;
    std::map<TradeEnv, bool> fromEnvironment;
    // API key for the "your own AI" provider. Environment variables
    // CANDLEWICK_AI_API_KEY or DASHSCOPE_API_KEY take priority.
    std::string aiKey;
    bool aiKeyFromEnvironment = false;
    bool rememberAiKey = true;
    std::string telegramToken;  // CANDLEWICK_TELEGRAM_TOKEN takes priority
    bool telegramFromEnvironment = false;
};

KeyStore loadKeys();
// Writes only the environments listed in `persist`; others are removed from disk.
void saveKeys(const KeyStore& ks, const std::map<TradeEnv, bool>& persist);

std::string envKeyName(TradeEnv e);  // "live", "testnet", "demo"

}  // namespace cw
