// The engine behind the Android app and the VPS server: everything the
// Kotlin app needs except drawing. It owns the settings, market data,
// brokers, the strategy (auto/flow.hpp) and the AI's answers, and runs them on one thread (the "main thread" of the shared core: MainThreadQueue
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
#include "ai/prompt.hpp"
#include "app/config.hpp"
#include "auto/echo_trader.hpp"
#include "backtest/bars.hpp"
#include "core/task_queue.hpp"
#include "indicators/proof.hpp"
#include "indicators/pulse.hpp"
#include "indicators/tide.hpp"
#include "indicators/compass.hpp"
#include "indicators/odds.hpp"
#include "indicators/forecast.hpp"
#include "market/market_data.hpp"
#include "trading/paper_broker.hpp"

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
    nlohmann::json analysesJson() const;
    nlohmann::json startAi(const nlohmann::json& j);

    // Same behaviour as the desktop App.
    void switchEnv(TradeEnv env);
    void changeSeries(Category cat, const std::string& symbol, int tf);
    void requestRefresh();
    void periodic();
    void pollAi();
    // The strategy: a daily long/short book on a budget of its own (auto/flow_trader.hpp).
    nlohmann::json strategyStart(const nlohmann::json& j);
    nlohmann::json strategyStop();     // closes its positions, then stops
    nlohmann::json strategyPause();    // stops at once; its positions stay open (no stops)
    nlohmann::json strategyJson() const;
    std::unique_ptr<EchoTrader> makeStrategy();
    void startStrategy();
    void stopStrategy(const std::string& reason);
    void forgetStrategyRunning();
    void resumeStrategyIfWanted();
    void setStrategySettings(const nlohmann::json& a);
    // The paper comparison: the strategy with and without its short guard, on paper accounts of their own.
    void startCompare();
    void stopCompare(bool forget);        // their results stay; `forget`: they do not start again by themselves
    nlohmann::json compareJson() const;
    // Positions left open by the strategies the app had before 0.21.0.
    void migrateOldStrategies();
    std::vector<Position> openOldPositions() const;
    void pruneOldPositions();
    nlohmann::json oldPositionsJson() const;
    nlohmann::json closeOldPositions();
    // A trade's chart: its symbol, on the strategy's daily candles when the strategy holds it.
    nlohmann::json openTradeChart(const std::string& symbol);
    void stopAll();
    MarketSnapshot marketSnapshot() const;
    AccountSnapshot accountSnapshot() const;
    const Instrument* tradeInstrument(const std::string& symbol) const;
    bt::BarSource chartBarSource() const;
    void saveAiHistory() const;
    void loadAiHistory();
    nlohmann::json exportSetup();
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

    // AI answers.
    struct Analysis {
        double time = 0;
        std::string symbol, timeframe, question, text, error;
        double seconds = 0;
        long tokens = 0;
    };
    AsyncClaude analyst_;
    std::vector<Analysis> analyses_;
    // The chart opened from a position.
    struct TradeChart {
        bool on = false;
        std::string symbol;
        int tfIndex = 5;
        std::string role;     // "Strategy", or empty for your own trade
        std::string name, summary;
    } tradeChart_;
    std::string pendingQuestion_, pendingSymbol_, pendingTf_;

    std::unique_ptr<EchoTrader> strategy_;
    std::optional<EchoStatus> strategyLast_;
    bool strategyOn_ = false;  // flow_keep_running.json exists: it stays on until the user stops it
    double lastRestart_ = 0;
    std::unique_ptr<EchoTrader> compare_[2];  // without, with the short guard
    bool compareOn_ = false;                  // compare_keep_running.json exists
    double lastCompareRestart_ = 0;
    EchoPreview preview_;      // today's picks without trading
    nlohmann::json oldPositions_ = nlohmann::json::object();  // account -> symbols of the removed strategies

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
