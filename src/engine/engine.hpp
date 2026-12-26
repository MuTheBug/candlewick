// The engine behind the Android app and the VPS server: everything the
// desktop App does except drawing. It owns the settings, market data,
// brokers, Strategy Lab, strategy runner, Auto Trader and AI helpers, and runs
// them on one thread (the "main thread" of the shared core: MainThreadQueue
// callbacks and MarketData updates happen here). The Kotlin UI talks to it
// with small JSON commands (call()) and fetches chart data as one header plus
// one array of numbers (chartFrame()): through JNI on the phone, or over HTTPS
// when the app runs everything on the user's VPS (src/server).
#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "ai/async_claude.hpp"
#include "ai/strategy.hpp"
#include "app/config.hpp"
#include "auto/auto_trader.hpp"
#include "auto/echo_trader.hpp"
#include "backtest/lab.hpp"
#include "backtest/runner.hpp"
#include "backtest/scanner.hpp"
#include "core/task_queue.hpp"
#include "indicators/proof.hpp"
#include "indicators/pulse.hpp"
#include "indicators/tide.hpp"
#include "indicators/compass.hpp"
#include "indicators/odds.hpp"
#include "indicators/forecast.hpp"
#include "market/market_data.hpp"
#include "trading/paper_broker.hpp"
#include "trading/risk_setup.hpp"

namespace cw {

struct ChartFrame {
    std::string header;         // JSON: layout of `data`, indicator lines, overlays
    std::vector<double> data;   // bars and indicator values
};

class Engine {
public:
    static Engine& get();

    // Sets the data folders (app-private storage), loads the settings and
    // starts the engine thread. Safe to call more than once. `platform` is
    // only used in messages ("Android", "server").
    void init(const std::string& filesDir, const std::string& platform = "Android");
    bool started() const { return started_.load(); }

    // The files that make up the user's setup, relative to the init() folder
    // (moved from a phone to the VPS; the server accepts only these).
    static const std::vector<std::string>& setupFiles();
    // The Odds trader's files among them (a server older than 0.9.1 refuses those).
    static bool isOddsSetupFile(const std::string& rel);
    // The Gainers trader's files among them (a server older than 0.12.0 refuses those).
    static bool isGainersSetupFile(const std::string& rel);
    // The Echo trader's files among them (a server older than 0.14.0 refuses those).
    static bool isEchoSetupFile(const std::string& rel);

    // Stops for good (the server shuts down or restarts): trading pauses
    // without forgetting that it was on, so the next start carries on, and
    // settings and work in progress are saved. Open positions keep their stops.
    void shutdown();

    // Runs one command on the engine thread and returns its JSON answer.
    std::string call(const std::string& request);

    // Changes whenever the chart needs to be drawn again (cheap to poll).
    int64_t chartVersion() const { return chartVersion_.load(); }
    ChartFrame chartFrame();

private:
    Engine() = default;
    void loop();
    void runOnEngine(std::function<void()> fn);
    nlohmann::json handle(const nlohmann::json& req);

    // Commands.
    nlohmann::json state();
    nlohmann::json markets(Category cat);
    nlohmann::json book();
    nlohmann::json settingsJson() const;
    void applySettings(const nlohmann::json& j);
    nlohmann::json placeOrder(const nlohmann::json& j);
    nlohmann::json orderResult(const nlohmann::json& j) const;
    nlohmann::json labJson() const;
    nlohmann::json labDetail(int index) const;
    nlohmann::json autoJson() const;
    nlohmann::json analysesJson() const;
    nlohmann::json startLab(const nlohmann::json& j);
    nlohmann::json startRunner(const nlohmann::json& j);
    nlohmann::json startAi(const nlohmann::json& j);

    // Same behaviour as the desktop App.
    void switchEnv(TradeEnv env);
    void changeSeries(Category cat, const std::string& symbol, int tf);
    void requestRefresh();
    void periodic();
    void pollLab();
    void pollAi();
    void stopAuto(const std::string& reason);
    // Starts (or restarts) the Auto Trader and remembers to keep it running
    // across app restarts until the user stops it.
    void startAuto(bool scanPairs);
    void forgetKeepRunning();  // the user stopped trading
    void resumeIfWanted();     // at start: carry on trading if it was running
    nlohmann::json pinStrategy(AutoSlot slot);
    // AI strategy -> rules -> backtest -> pinned in the Auto Trader.
    nlohmann::json aiTradePrepare(int index);
    nlohmann::json aiTradeJson();
    nlohmann::json aiTradeStart(const nlohmann::json& j);
    nlohmann::json chartTradePrepare();
    nlohmann::json labPin(const nlohmann::json& j);
    // The Odds trader: the Odds chart on many markets, a trade on each call; a trader of
    // its own beside the Auto Trader (its own start and stop, state, log and limits).
    nlohmann::json oddsWatchStart(const nlohmann::json& j);
    nlohmann::json oddsWatchStop();     // no new trades; open ones are managed until they close
    nlohmann::json oddsStopNow();       // stops at once; open trades keep their target and stop
    nlohmann::json oddsJson() const;
    void startOdds();
    void stopOdds(const std::string& reason);
    void forgetOddsKeepRunning();
    void resumeOddsIfWanted(bool legacy);
    void setWatchSettings(const nlohmann::json& a);
    // The Gainers trader: the Gainers radar on many markets' 1h bars, a buy on each setup; a
    // trader of its own like the Odds trader.
    nlohmann::json gainersStart(const nlohmann::json& j);
    nlohmann::json gainersStop();       // no new trades; open ones are managed until they close
    nlohmann::json gainersStopNow();    // stops at once; open trades keep their stop
    nlohmann::json gainersJson() const;
    void startGainers();
    void stopGainers(const std::string& reason);
    void forgetGainersKeepRunning();
    void resumeGainersIfWanted();
    void setGainersSettings(const nlohmann::json& a);
    // The Echo trader: echobot's daily trend book on a budget of its own (auto/echo_trader.hpp).
    nlohmann::json echoStart(const nlohmann::json& j);
    nlohmann::json echoStop();     // closes its positions, then stops
    nlohmann::json echoPause();    // stops at once; its positions stay open (no stops)
    nlohmann::json echoJson() const;
    void startEcho();
    void stopEcho(const std::string& reason);
    void forgetEchoKeepRunning();
    void resumeEchoIfWanted();
    void setEchoSettings(const nlohmann::json& a);
    // Before a trader starts, the trades in the other traders' saved states are theirs.
    void claimSaved(TraderRole except);
    void pushLimits();  // risk settings to the running traders
    // Risk setup: every risk setting from one mode and the balance (AI or rules).
    RiskInputs riskInputs() const;
    void pollRiskSetup();
    nlohmann::json riskSetupJson() const;
    nlohmann::json setRiskSetup(const nlohmann::json& j);
    // A trade's chart: its symbol, timeframe and bars as the trader that holds it trades
    // them, with that strategy's trades drawn on it.
    nlohmann::json openTradeChart(const std::string& symbol);
    void updateTradeChartTrades(const std::vector<Candle>& c);
    double defaultRiskPct(const bt::Result& r) const;
    void stopAll();
    MarketSnapshot marketSnapshot() const;
    AccountSnapshot accountSnapshot() const;
    const Instrument* tradeInstrument(const std::string& symbol) const;
    bt::BarSource chartBarSource() const;
    bool labMatchesChart() const;
    void saveAiHistory() const;
    void loadAiHistory();
    // What you were doing, kept across restarts: the Lab result, the last
    // scan, the AI strategy's backtest and what was selected.
    void loadSavedWork();
    void saveLabResult() const;
    void saveAiTradeJob();
    void saveSessionIfChanged();
    nlohmann::json scanJson(const bt::ScanResult& scan) const;
    nlohmann::json exportSetup(bool withOdds, bool withGainers, bool withEcho);
    void notice(const std::string& text, bool ok = true);

    // Chart (computed on the engine thread).
    void rebuildChart();
    std::string chartKey() const;

    std::atomic<bool> started_{false}, quit_{false};
    std::string platform_ = "Android";
    std::string filesDir_;
    // Words for messages: "the app" / "this phone" on Android, "the server" / "this server" on a VPS.
    std::string appWord() const { return platform_ == "server" ? "the server" : "the app"; }
    std::string deviceWord() const { return platform_ == "server" ? "this server" : "this phone"; }
    std::thread th_;
    std::mutex qmu_;
    std::condition_variable qcv_;
    std::deque<std::function<void()>> queue_;

    Config cfg_;
    std::string savedConfig_;
    KeyStore keys_;
    std::map<TradeEnv, bool> rememberKeys_;
    std::unique_ptr<MarketData> md_;
    std::shared_ptr<PaperBroker> paper_;
    std::shared_ptr<Broker> broker_;
    std::unique_ptr<Worker> exec_;
    std::shared_ptr<std::atomic<bool>> refreshing_ = std::make_shared<std::atomic<bool>>(false);
    double lastRefresh_ = 0, lastSave_ = 0, lastOverlayCheck_ = 0;

    // Messages for the UI (shown once).
    std::string notice_;
    bool noticeOk_ = true;
    int64_t noticeId_ = 0;
    // Manual orders by ticket, so the order sheet can show whether one filled or why not.
    struct OrderOutcome {
        bool done = false, ok = false;
        std::string message;
    };
    std::map<int64_t, OrderOutcome> orders_;
    int64_t nextTicket_ = 1;
    std::shared_ptr<std::string> keyTest_ = std::make_shared<std::string>();
    std::shared_ptr<std::string> aiTest_ = std::make_shared<std::string>();
    std::shared_ptr<std::string> alertTest_ = std::make_shared<std::string>();
    AsyncClaude aiTester_;
    RiskTuner riskTuner_;
    double riskCheckAt_ = 0;

    // AI answers.
    struct Analysis {
        double time = 0;
        std::string symbol, timeframe, question, text, error;
        double seconds = 0;
        long tokens = 0;
        bool isStrategy = false;
        std::optional<Strategy> strategy;
        nlohmann::json raw;
    };
    AsyncClaude analyst_;
    std::vector<Analysis> analyses_;
    int aiShown_ = -1;  // drawn on the chart (-1 = none)
    // The strategy of the trade opened from the Trade tab, drawn on its chart.
    struct TradeChart {
        bool on = false;
        std::string symbol;
        int tfIndex = 5;
        std::string role;      // "Auto Trader", "Your strategy", "Odds trader"
        std::string name;      // the strategy
        std::string bars;      // "Renko 12.5", "" for candles
        std::string verdict;
        std::optional<bt::Spec> spec;  // none for the Odds trader (the Odds chart shows its calls)
        std::string cacheKey;  // the candles its trades were computed on
        nlohmann::json trades = nlohmann::json::array();
        std::string summary;
    } tradeChart_;
    std::string pendingQuestion_, pendingSymbol_, pendingTf_;
    bool pendingStrategy_ = false;
    std::vector<Candle> pendingCandles_;
    double pendingTfSeconds_ = 3600;

    // Strategy Lab, runner, Auto Trader.
    bt::Lab lab_;
    std::optional<bt::LabResult> labResult_;
    int labSelected_ = 0;
    std::string labNotice_;
    bt::Runner runner_;
    std::unique_ptr<AutoTrader> auto_;
    std::optional<AutoStatus> autoLast_;
    std::unique_ptr<AutoTrader> odds_;  // the Odds trader
    std::optional<AutoStatus> oddsLast_;
    std::shared_ptr<SymbolClaims> claims_ = std::make_shared<SymbolClaims>();
    bool oddsKeepRunning_ = false;  // odds_keep_running.json exists
    double lastOddsRestart_ = 0;
    std::unique_ptr<AutoTrader> gainers_;  // the Gainers trader
    std::optional<AutoStatus> gainersLast_;
    bool gainersKeepRunning_ = false;  // gainers_keep_running.json exists
    double lastGainersRestart_ = 0;
    oddswatch::Scanner gainersScan_;  // the Gainers scan: many markets' radar read once, no trading
    std::unique_ptr<EchoTrader> echo_;  // the Echo trader
    std::optional<EchoStatus> echoLast_;
    bool echoKeepRunning_ = false;  // echo_keep_running.json exists
    double lastEchoRestart_ = 0;
    EchoPreview echoPreview_;  // today's picks without trading
    bt::Scanner scanner_;
    oddswatch::Scanner oddsScan_;  // the Odds scan: many markets read once, no trading
    std::optional<bt::ScanResult> scanResult_;
    bool keepRunning_ = false;   // keep_running.json exists
    bool autoScanPairs_ = true;  // the running Auto Trader also finds pairs by scanning
    bool resumed_ = false;       // trading was resumed after the app restarted
    double resumedAt_ = 0;
    double lastAutoRestart_ = 0;

    // Auto-trading an AI-suggested strategy: its rules and their backtest.
    struct AiTradeJob {
        std::thread th;
        std::atomic<bool> busy{false}, cancel{false};
        std::mutex mu;
        std::string status, error, notes;
        int analysis = -1;
        std::string chart;   // "Compass", "Tide" or "Proof": it trades that chart's calls ("": an AI answer)
        int bars = 3000;     // bars of history it is backtested and traded on
        std::string symbol;
        int tfIndex = 5;
        std::optional<bt::StrategyTest> test;
        bool started = false;
        std::atomic<bool> dirty{false};  // changed since it was last saved
    } aiTrade_;
    nlohmann::json scanCache_;     // the last scan as the UI shows it, kept across restarts
    nlohmann::json labRestart_;    // a Lab run the app was closed during: started again once the chart has loaded
    double labRestartSince_ = 0;
    std::string savedSession_;

    // Chart cache.
    mutable std::mutex chartMu_;
    ChartFrame frame_;
    std::string frameKey_;
    std::atomic<int64_t> chartVersion_{1};
    uint64_t overlayHash_ = 0;
    double renkoBox_ = 0, barVolume_ = 0;
    std::string renkoKey_, volumeKey_;
    double pulseUnit_ = 0, pulseSizeUsed_ = 0;  // pulse candles: movement in one, and the size it came from
    std::string pulseKey_;                       // series + size the unit was computed for
    pulse::Quality pulseQuality_;                // pulse vs ordinary candles on this history
    std::string pulseQualityKey_;
    proof::Luck proofLuck_;        // the Proof chart's rules on shuffled prices
    std::string proofLuckKey_;     // series and bar count it was computed for
    tide::Luck tideLuck_;          // the Tide chart's turns on shuffled prices
    std::string tideLuckKey_;
    compass::Luck compassLuck_;    // the Compass chart's calls on shuffled prices
    std::string compassLuckKey_;
    forecast::Output forecast_;    // the Forecast chart, worked out once per closed bar
    std::string forecastKey_;
    std::map<int, nlohmann::json> otherTickers_;  // markets of categories the chart is not on
};

}  // namespace cw
