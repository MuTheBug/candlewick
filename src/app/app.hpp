// The application: owns market data, the active broker, Claude helpers and
// draws the whole UI every frame.
#pragma once

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ai/async_claude.hpp"
#include "ai/autopilot.hpp"
#include "ai/prompt.hpp"
#include "ai/strategy.hpp"
#include "auto/auto_trader.hpp"
#include "auto/echo_trader.hpp"
#include "backtest/lab.hpp"
#include "backtest/scanner.hpp"
#include "backtest/runner.hpp"
#include "app/chart_view.hpp"
#include "app/config.hpp"
#include "app/theme.hpp"
#include "market/market_data.hpp"
#include "trading/broker.hpp"
#include "trading/paper_broker.hpp"
#include "trading/risk_setup.hpp"

struct SDL_Window;

namespace cw {

// One Claude answer shown in the Claude tab.
struct Analysis {
    double time = 0;
    std::string symbol, timeframe, question, text, error;
    Category category = Category::Linear;
    double cost = 0, seconds = 0;
    bool isStrategy = false;
    std::optional<Strategy> strategy;
    bool showOnChart = true;
    int highlight = -1;
    std::string notice;
    nlohmann::json raw;     // Claude's strategy JSON, kept for saving
    bool verified = false;  // examples checked against candles in this session
};

class App {
public:
    App(SDL_Window* window, theme::Fonts fonts);
    ~App();

    void frame();
    void shutdown();
    // Developer hook for screenshots: preselect a sidebar tab / open a window.
    void devSetup(const std::string& tab, const std::string& open);
    const ChartView& chart() const { return chart_; }
    void devAutoStrategy() {
        if (!devStrategyStarted_ && md_.candles().size() >= 300 && md_.currentInstrument() && !md_.bids(1).empty()) {
            devStrategyStarted_ = true;
            startStrategy();
        }
    }
    bool devHasResult() const { return !analyses_.empty(); }
    // Dev: open the Strategy Lab and run it once (built-in strategies only).
    void devAutoLab() {
        showLab_ = true;
        if (!devLabStarted_ && md_.candles().size() >= 300 && md_.currentInstrument()) {
            devLabStarted_ = true;
            labRounds_ = 0;
            startLab();
        }
    }
    bool devLabDone() const { return labResult_.has_value(); }
    // Dev: open the Auto Trader and run one small scan (5 pairs, no AI).
    void devAutoScan() {
        showAuto_ = true;
        if (!devScanStarted_) {
            devScanStarted_ = true;
            cfg_.autoTrade.universe = 5;
            cfg_.autoTrade.aiInScan = false;
            scanner_.start(bybit::endpointsFor(cfg_.env).marketRest, scanSettingsFromConfig(), aiRequest(cfg_), aiName(cfg_));
        }
    }
    bool devScanDone() const { return scanResult_.has_value(); }
    void devFocusExample(int n) { devFocus_ = n; }

private:
    // ---- layout (app.cpp)
    void drawTopBar();
    void drawToolbar();
    void drawSymbolSearch();
    void drawShowMenu();
    void drawIndicatorWindow();
    void drawSettingsWindow();
    void drawModals();
    void periodic();
    void changeSeries(Category cat, const std::string& symbol, int tf);
    void switchEnv(TradeEnv env);
    void collectChartAnnotations(std::vector<PriceLine>& lines, std::vector<ChartMarker>& markers);

    // ---- trading (app_trade.cpp)
    void drawTradeTab();
    void drawBookTab();
    void drawWatchlistTab();
    void drawPositionsTable();
    void drawOrdersTable();
    void drawFillsTable();
    void drawLogTab();
    void submitOrder(const OrderRequest& req);
    void closePosition(const std::string& symbol);
    void cancelOrder(const std::string& symbol, const std::string& id);
    void setStops(const std::string& symbol, double sl, double tp);
    void panicCloseAll();
    void requestRefresh();
    const Instrument* tradeInstrument(const std::string& symbol) const;

    // ---- Claude (app_ai.cpp)
    void drawClaudeTab();
    void drawAutopilotTab();
    void drawAutopilotJournal();
    MarketSnapshot marketSnapshot() const;
    AccountSnapshot accountSnapshot() const;
    void startAnalysis();
    void startStrategy();
    void pollAnalysis();
    void renderMarkdown(const std::string& text);
    void drawStrategyView(Analysis& a);
    bool buildOverlay(StrategyOverlay& out) const;
    void ensureVerified();
    void saveHistory() const;
    void loadHistory();

    // ---- Strategy Lab (app_lab.cpp)
    void drawLabWindow();
    void startLab();
    void pollLab();
    void startRunner();
    bool labMatchesChart() const;
    // The bars the chart shows, for the Strategy Lab: candles, Heikin-Ashi,
    // Renko (with the chart's box) or equal-volume candles (with the chart's
    // volume). Other chart types draw the same candles.
    bt::BarSource chartBarSource() const;
    void appendLabOverlay(StrategyOverlay& o) const;

    // ---- Auto Trader (app_auto.cpp)
    void drawAutoWindow();
    void drawOddsWatch();
    void startAutoTrader();
    void startOddsWatch();  // starts the Odds trader (or applies its settings while it runs)
    void drawGainersWatch();
    void startGainersWatch();  // starts the Gainers trader (or applies its settings while it runs)
    void drawEchoTrader();
    void startEcho();          // starts the Echo trader (or gives it the new budget while it runs)
    void stopAuto(const std::string& reason);
    bt::ScanSettings scanSettingsFromConfig() const;

    // ---- helpers
    void badge(const char* text, ImU32 bg, ImU32 fg = IM_COL32(12, 14, 18, 255));
    ImU32 envColor(TradeEnv e) const;
    static void keepWindowOnScreen();
    // The chart alone (only the toolbar above it), with the window in full screen.
    void setChartFull(bool on);

    SDL_Window* window_;
    theme::Fonts fonts_;
    Config cfg_;
    std::string savedConfig_;
    KeyStore keys_;
    std::map<TradeEnv, bool> rememberKeys_;

    MarketData md_;
    ChartView chart_;
    std::shared_ptr<PaperBroker> paper_;
    std::shared_ptr<Broker> broker_;
    Autopilot autopilot_;
    AsyncClaude analyst_;

    // Claude results: chart analyses and strategy suggestions.
    std::vector<Analysis> analyses_;
    int analysisShown_ = -1;
    std::string question_;
    bool includeAccount_ = true;
    std::string pendingQuestion_, pendingSymbol_, pendingTf_;
    bool pendingStrategy_ = false;
    Category pendingCategory_ = Category::Linear;
    std::vector<Candle> pendingCandles_;  // candles the strategy examples are checked against
    double pendingTfSeconds_ = 3600;

    // Order form.
    struct OrderForm {
        int side = 0;  // 0 buy, 1 sell
        int type = 0;  // 0 market, 1 limit
        bool sizeInUsdt = true;
        double size = 100;
        double price = 0;
        int leverage = 5;
        bool useSl = true, useTp = false;
        double sl = 0, tp = 0;
        bool reduceOnly = false;
        std::string message;
        bool messageOk = true;
        std::string symbol;  // form values belong to this symbol
    } form_;
    OrderRequest pendingOrder_;
    bool confirmOrderOpen_ = false;

    // Stops editor.
    std::string stopsSymbol_;
    double stopsSl_ = 0, stopsTp_ = 0;
    bool stopsOpen_ = false;

    // UI state.
    float sideWidth_ = -1;     // set from the window width on the first frame
    float bottomHeight_ = -1;  // set from the window height on the first frame
    bool showSettings_ = false;
    bool showIndicators_ = false;
    bool chartFull_ = false;  // the chart alone, filling the screen (F11)
    bool openSymbolSearch_ = false;
    std::string symbolQuery_;
    std::string newWatch_;
    TradeEnv pendingEnv_ = TradeEnv::Paper;
    bool confirmLiveOpen_ = false;
    bool armAutopilotOpen_ = false;
    bool panicOpen_ = false;
    bool resetPaperOpen_ = false;
    double resetBalance_ = 10000;
    std::string keyEdit_, secretEdit_;
    TradeEnv keyEnv_ = TradeEnv::Testnet;
    std::string keyTestResult_;
    std::string claudeTestResult_;
    std::string aiKeyEdit_;
    std::string telegramTokenEdit_;
    std::shared_ptr<std::string> telegramTestResult_ = std::make_shared<std::string>();
    AsyncClaude claudeTester_;
    std::string devTab_;
    int devFrames_ = 0;
    bool devStrategyStarted_ = false;
    int devFocus_ = -1;
    bool devLabStarted_ = false;
    bool devScanStarted_ = false;

    std::shared_ptr<std::atomic<bool>> refreshing_ = std::make_shared<std::atomic<bool>>(false);
    double lastRefresh_ = 0;
    double lastSave_ = 0;
    double lastTitle_ = 0;

    // Strategy Lab and the strategy runner.
    bt::Lab lab_;
    std::optional<bt::LabResult> labResult_;
    std::vector<double> labTimes_;
    int labSelected_ = 0;
    int labBars_ = 3000;
    int labRounds_ = 1;
    std::string labIdea_;
    std::string labNotice_;
    bool showLab_ = false;
    bool armRunnerOpen_ = false;
    bool runnerEnterNow_ = false;
    bt::Runner runner_;

    // Auto Trader.
    std::unique_ptr<AutoTrader> auto_;
    AutoStatus autoLast_;  // last status after stopping, still shown
    std::unique_ptr<AutoTrader> odds_;  // the Odds trader, beside the Auto Trader
    AutoStatus oddsLast_;
    std::shared_ptr<SymbolClaims> claims_ = std::make_shared<SymbolClaims>();
    void stopOdds(const std::string& reason);
    std::unique_ptr<AutoTrader> gainers_;  // the Gainers trader: buys the Gainers radar's setups
    AutoStatus gainersLast_;
    void stopGainers(const std::string& reason);
    std::unique_ptr<EchoTrader> echo_;  // the Echo trader: echobot's daily trend book on a budget
    std::optional<EchoStatus> echoLast_;
    EchoPreview echoPreview_;
    bool armEchoOpen_ = false;
    void stopEcho(const std::string& reason);
    bt::Scanner scanner_;
    // Risk setup: every risk setting from one mode and the balance (AI or rules).
    RiskTuner riskTuner_;
    double riskCheckAt_ = 0;
    void pollRiskSetup();
    // A position's chart on the timeframe and bars of the trader that holds it.
    void openTradeChart(const std::string& symbol);
    void drawRiskSetup();
    std::optional<bt::ScanResult> scanResult_;
    bool showAuto_ = false;
    bool armAutoOpen_ = false;
    // The Odds watch: its one-off scan, the symbols being typed, the LIVE confirmation.
    oddswatch::Scanner oddsScan_;
    std::string watchListEdit_;
    bool watchUseList_ = false;
    bool watchListLoaded_ = false;
    bool armWatchOpen_ = false;
    // The Gainers trader's scan, symbols and LIVE confirmation.
    oddswatch::Scanner gainersScan_;
    std::string gainersListEdit_;
    bool gainersUseList_ = false;
    bool gainersListLoaded_ = false;
    bool armGainersOpen_ = false;

    // Declared last: destroyed first, so queued jobs finish before the
    // objects they reference go away.
    Worker exec_{"exec"};
};

}  // namespace cw
