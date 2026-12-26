#include "app/app.hpp"
#include "backtest/library.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <misc/imgui_stdlib.h>

#include <algorithm>
#include <cmath>

#include "bybit/rest.hpp"
#include "core/log.hpp"
#include "core/util.hpp"
#include "indicators/pulse.hpp"
#include "notify/notifier.hpp"
#include "trading/bybit_broker.hpp"

namespace cw {

App::App(SDL_Window* window, theme::Fonts fonts) : window_(window), fonts_(fonts) {
    cfg_ = loadConfig();
    savedConfig_ = serializeConfig(cfg_);
    keys_ = loadKeys();
    cfg_.aiApiKey = keys_.aiKey;
    cfg_.telegramToken = keys_.telegramToken;
    for (auto& [e, k] : keys_.keys) rememberKeys_[e] = !keys_.fromEnvironment[e];

    paper_ = std::make_shared<PaperBroker>(dataDir() + "/paper_account.json", cfg_.paperStartBalance);
    resetBalance_ = paper_->startingBalance();

    md_.setPriceListener([this](const std::string& sym, double px) {
        // Testnet prices differ from mainnet; never feed them to the paper account.
        if (cfg_.env != TradeEnv::Testnet) paper_->onPrice(sym, px);
    });

    TradeEnv startEnv = cfg_.env;
    if (startEnv == TradeEnv::Live) {
        // Never resume on real money silently: start on paper, the user re-selects Live.
        startEnv = TradeEnv::Paper;
        logWarn("started in PAPER mode; select LIVE again in Settings to trade real funds");
    }
    switchEnv(startEnv);
    changeSeries(cfg_.category, cfg_.symbol, cfg_.tfIndex);
    loadHistory();
    logInfo("Candlewick started. Data: " + dataDir() + "  Config: " + configDir());
}

App::~App() = default;

void App::devSetup(const std::string& tab, const std::string& open) {
    devTab_ = tab;
    showSettings_ = open == "settings";
    showIndicators_ = open == "indicators";
    showAuto_ = showAuto_ || open == "auto";
}

void App::shutdown() {
    autopilot_.disable("app closing");
    runner_.stop("app closing");
    stopAuto("app closing");
    stopOdds("app closing");
    stopGainers("app closing");
    stopEcho("app closing");
    saveConfig(cfg_);
    saveKeys(keys_, rememberKeys_);
}

// Floating windows sized while the app window was larger can end up partly
// off screen when the OS shrinks it; pull them back inside.
void App::keepWindowOnScreen() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImVec2 pos = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    ImVec2 maxSize(vp->WorkSize.x, vp->WorkSize.y);
    if (size.x > maxSize.x || size.y > maxSize.y) {
        size = ImVec2(std::min(size.x, maxSize.x), std::min(size.y, maxSize.y));
        ImGui::SetWindowSize(size);
    }
    ImVec2 np(std::clamp(pos.x, vp->WorkPos.x, vp->WorkPos.x + vp->WorkSize.x - size.x),
              std::clamp(pos.y, vp->WorkPos.y, vp->WorkPos.y + vp->WorkSize.y - size.y));
    if (np.x != pos.x || np.y != pos.y) ImGui::SetWindowPos(np);
}

void App::setChartFull(bool on) {
    chartFull_ = on;
    if (window_) SDL_SetWindowFullscreen(window_, on);
}

ImU32 App::envColor(TradeEnv e) const {
    switch (e) {
        case TradeEnv::Paper: return IM_COL32(86, 156, 255, 255);
        case TradeEnv::Demo: return IM_COL32(77, 208, 225, 255);
        case TradeEnv::Testnet: return IM_COL32(255, 183, 77, 255);
        case TradeEnv::Live: return IM_COL32(240, 82, 82, 255);
    }
    return IM_COL32_WHITE;
}

void App::badge(const char* text, ImU32 bg, ImU32 fg) {
    ImVec2 ts = ImGui::CalcTextSize(text);
    ImVec2 p = ImGui::GetCursorScreenPos();
    float padX = 8, padY = 3;
    ImVec2 size(ts.x + padX * 2, ts.y + padY * 2);
    ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), bg, 4);
    ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + padX, p.y + padY), fg, text);
    ImGui::Dummy(size);
}

void App::changeSeries(Category cat, const std::string& symbol, int tf) {
    if (autopilot_.enabled() && (symbol != autopilot_.symbol() || tf != autopilot_.tfIndex())) {
        logWarn("stop the autopilot before switching symbol or timeframe");
        return;
    }
    if (runner_.running() && (symbol != runner_.symbol() || tf != runner_.tfIndex())) {
        logWarn("stop the running strategy (Strategy Lab) before switching symbol or timeframe");
        return;
    }
    cfg_.category = cat;
    cfg_.symbol = symbol;
    cfg_.tfIndex = tf;
    md_.setSeries(cat, symbol, tf);
}

void App::switchEnv(TradeEnv env) {
    autopilot_.disable("trading environment changed");
    runner_.stop("trading environment changed");
    stopAuto("trading environment changed");
    stopOdds("trading environment changed");
    stopGainers("trading environment changed");
    stopEcho("trading environment changed");
    echoLast_.reset();
    cfg_.env = env;
    if (env == TradeEnv::Paper) {
        broker_ = paper_;
    } else {
        broker_ = std::make_shared<BybitBroker>(env, keys_.keys[env]);
        if (!keys_.keys[env].valid())
            logWarn(std::string(envLabel(env)) + ": no API keys yet - add them in Settings");
    }
    md_.setEndpoints(bybit::endpointsFor(env));
    lastRefresh_ = 0;
    requestRefresh();
    logInfo(std::string("trading environment: ") + envLabel(env));
}

void App::openTradeChart(const std::string& symbol) {
    int tf = md_.tfIndex();
    auto& ch = cfg_.chart;
    auto look = [&](const std::unique_ptr<AutoTrader>& t, bool odds) {
        if (!t) return false;
        auto st = t->status();
        for (const auto& s : st.slots) {
            if (s.symbol != symbol) continue;
            tf = s.tfIndex;
            if (odds) {
                ch.type = ChartType::Odds;
                return true;
            }
            const std::string chart = bt::chartSignalOf(s.spec);
            if (chart == "compass") ch.type = ChartType::Compass;
            else if (chart == "tide") ch.type = ChartType::Tide;
            else if (chart == "proof") ch.type = ChartType::Proof;
            else if (chart == "odds") ch.type = ChartType::Odds;
            else if (chart == "forecast") ch.type = ChartType::Forecast;
            else if (s.source.kind == bt::BarSource::Kind::HeikinAshi) ch.type = ChartType::HeikinAshi;
            else if (s.source.kind == bt::BarSource::Kind::Renko) {
                ch.type = ChartType::Renko;
                if (s.source.renkoBox > 0) {
                    ch.renkoUseAtr = false;
                    ch.renkoBox = s.source.renkoBox;
                }
            } else if (s.source.kind == bt::BarSource::Kind::Volume) {
                ch.type = ChartType::VolumeCandles;
                ch.volumeEqual = true;
                if (s.source.barVolume > 0) {
                    ch.volumeUseAverage = false;
                    ch.volumePerCandle = s.source.barVolume;
                }
            } else if (s.source.kind == bt::BarSource::Kind::Pulse) {
                ch.type = ChartType::Pulse;
            } else if (ch.type == ChartType::Renko || ch.type == ChartType::VolumeCandles || ch.type == ChartType::Pulse ||
                       ch.type == ChartType::HeikinAshi || ch.type == ChartType::Proof || ch.type == ChartType::Tide ||
                       ch.type == ChartType::Compass || ch.type == ChartType::Odds || ch.type == ChartType::Forecast) {
                ch.type = ChartType::Candles;
            }
            logInfo(symbol + ": chart as the " + std::string(s.pinned ? "strategy you pinned" : "Auto Trader") + " trades it (" +
                    kTimeframes[static_cast<size_t>(s.tfIndex)].label + (s.source.plain() ? "" : " " + s.source.label()) + ", " +
                    s.spec.name + ")");
            return true;
        }
        return false;
    };
    bool gainersSlot = false;
    if (gainers_)
        for (const auto& s : gainers_->status().slots)
            if (s.symbol == symbol && s.open.active) gainersSlot = true;
    bool echoHolds = false;
    if (echo_)
        for (const auto& h : echo_->status().holdings)
            if (h.symbol == symbol && h.qty != 0) echoHolds = true;
    if (echoHolds) {
        tf = 10;  // it trades daily closes
        static const ChartType candleStyles[] = {ChartType::Candles, ChartType::HollowCandles, ChartType::Bars,
                                                 ChartType::Line, ChartType::StepLine, ChartType::Area, ChartType::Baseline};
        if (std::find(std::begin(candleStyles), std::end(candleStyles), ch.type) == std::end(candleStyles)) ch.type = ChartType::Candles;
        logInfo(symbol + ": chart as the Echo trader trades it (1D, echobot trend book)");
    } else if (gainersSlot) {
        tf = 5;
        ch.type = ChartType::Candles;
        if (std::none_of(ch.indicators.begin(), ch.indicators.end(), [](const ind::Instance& i) { return i.id == "gainers"; }))
            if (const ind::IndicatorDef* d = ind::find("gainers")) ch.indicators.push_back(ind::makeInstance(*d, ch.nextUid++, ind::rgba(70, 200, 120)));
        logInfo(symbol + ": chart as the Gainers trader trades it (1h, Gainers radar)");
    } else if (!look(odds_, true)) {
        look(auto_, false);
    }
    changeSeries(Category::Linear, symbol, tf);
}

void App::pollRiskSetup() {
    const double now = monoSeconds();
    if (!riskTuner_.busy() && now - riskCheckAt_ < 3) return;
    riskCheckAt_ = now;
    if (!cfg_.riskSetup.on && !riskTuner_.busy()) return;
    RiskInputs in;
    in.env = cfg_.env;
    Account a = broker_->account();
    if (a.valid) {
        in.equity = a.equity;
        in.available = a.available;
    }
    in.openPositions = static_cast<int>(broker_->positions().size());
    in.everyCoin = cfg_.autoTrade.rules == bt::ScanRules::EveryCoin;
    in.autoRunning = auto_ && auto_->running();
    in.oddsRunning = odds_ && odds_->running();
    if (in.autoRunning) {
        auto st = auto_->status();
        in.drawdownPct = st.drawdownPct;
        if (st.dayStartEquity > 0 && in.equity > 0) in.todayPnlPct = (in.equity / st.dayStartEquity - 1.0) * 100.0;
    }
    if (!riskTuner_.tick(cfg_, in)) return;
    // The settings changed: the running traders follow at once.
    if (auto_ && auto_->running()) auto_->setLimits(cfg_);
    if (odds_ && odds_->running()) odds_->setWatch(cfg_.autoTrade.watch);
    const auto& R = cfg_.riskSetup;
    logInfo(std::string("Risk setup (") + riskModeName(R.mode) + ", by " + R.lastBy + "): " + R.lastReason);
}

void App::periodic() {
    double now = monoSeconds();
    pollRiskSetup();
    if (broker_->env() != TradeEnv::Paper && now - lastRefresh_ > 3.0) requestRefresh();
    if (now - lastSave_ > 5.0) {
        lastSave_ = now;
        std::string s = serializeConfig(cfg_);
        if (s != savedConfig_) {
            saveConfig(cfg_);
            savedConfig_ = s;
        }
    }
    if (now - lastTitle_ > 1.0 && window_) {
        lastTitle_ = now;
        std::string title = "Candlewick - " + md_.symbol();
        double px = md_.lastPrice();
        if (px > 0) {
            const Instrument* ins = md_.currentInstrument();
            title += " " + fmt(px, ins ? decimalsOf(ins->tickSizeStr) : 2);
        }
        title += std::string("  [") + envLabel(cfg_.env) + "]";
        SDL_SetWindowTitle(window_, title.c_str());
    }
}

void App::requestRefresh() {
    lastRefresh_ = monoSeconds();
    if (broker_->env() == TradeEnv::Paper) return;
    if (refreshing_->exchange(true)) return;
    auto b = broker_;
    auto flag = refreshing_;
    exec_.post([b, flag] {
        b->refresh();
        flag->store(false);
    });
}

void App::collectChartAnnotations(std::vector<PriceLine>& lines, std::vector<ChartMarker>& markers) {
    if (md_.category() != Category::Linear) return;
    const std::string& sym = md_.symbol();
    int pd = 2;
    if (const Instrument* ins = md_.currentInstrument()) pd = decimalsOf(ins->tickSizeStr);
    if (cfg_.chart.showFills)
        for (const auto& f : broker_->fills())
            if (f.symbol == sym) markers.push_back({f.time, f.price, f.side == Side::Buy});
    if (!cfg_.chart.showPositions) return;
    for (const auto& p : broker_->positionsFor(sym)) {
        std::string lbl = std::string(p.size > 0 ? "LONG " : "SHORT ") + fmt(std::fabs(p.size), 4) + "  PnL " +
                          (p.upnl >= 0 ? "+" : "") + fmt(p.upnl, 2);
        lines.push_back({p.entry, p.upnl >= 0 ? theme::kUp : theme::kDown, lbl});
        if (p.stopLoss > 0) lines.push_back({p.stopLoss, IM_COL32(255, 120, 120, 255), "SL " + fmt(p.stopLoss, pd)});
        if (p.takeProfit > 0) lines.push_back({p.takeProfit, IM_COL32(120, 230, 170, 255), "TP " + fmt(p.takeProfit, pd)});
        if (p.liqPrice > 0) lines.push_back({p.liqPrice, IM_COL32(255, 152, 0, 255), "LIQ " + fmt(p.liqPrice, pd)});
    }
    for (const auto& o : broker_->openOrders()) {
        if (o.symbol != sym || o.price <= 0) continue;
        lines.push_back({o.price, theme::kWarn,
                         std::string(o.side == Side::Buy ? "BUY " : "SELL ") + fmt(o.qty - o.filled, 4) +
                             (o.reduceOnly ? " (reduce)" : "")});
    }
}

// ---------------------------------------------------------------------------
// Frame
// ---------------------------------------------------------------------------

void App::frame() {
    MainThreadQueue::get().drain();
    md_.update();
    periodic();
    autopilot_.tick({md_, broker_, exec_, cfg_});
    runner_.tick({md_, broker_, exec_, cfg_});
    pollAnalysis();
    pollLab();

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::Begin("##root", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                     ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar(2);

    // F11: the chart alone, full screen; Esc leaves it (unless a popup or a text field has the key).
    if (ImGui::IsKeyPressed(ImGuiKey_F11, false)) setChartFull(!chartFull_);
    else if (chartFull_ && ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::GetIO().WantTextInput &&
             !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
        setChartFull(false);

    if (!chartFull_) drawTopBar();
    drawToolbar();

    auto drawChart = [&](ImVec2 size) {
        ImGui::BeginChild("##chartArea", size, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        std::vector<PriceLine> lines;
        std::vector<ChartMarker> markers;
        collectChartAnnotations(lines, markers);
        ensureVerified();
        StrategyOverlay overlay;
        bool hasOverlay = buildOverlay(overlay);
        size_t aiTrades = overlay.trades.size();
        appendLabOverlay(overlay);
        hasOverlay = hasOverlay || overlay.trades.size() > aiTrades;
        chart_.setOddsExits(cfg_.autoTrade.watch.stopMoves, cfg_.autoTrade.watch.pauseHours);
        chart_.draw(md_, cfg_.chart, lines, markers, hasOverlay ? &overlay : nullptr);
        ImGui::EndChild();
    };
    if (chartFull_) {
        drawChart(ImGui::GetContentRegionAvail());
        drawSymbolSearch();
        ImGui::End();
        drawIndicatorWindow();
        drawLabWindow();
        drawAutoWindow();
        drawSettingsWindow();
        drawModals();
        return;
    }

    ImVec2 avail = ImGui::GetContentRegionAvail();
    if (bottomHeight_ < 0) bottomHeight_ = std::clamp(avail.y * 0.22f, 120.0f, 260.0f);
    if (sideWidth_ < 0) sideWidth_ = std::clamp(avail.x * 0.3f, 280.0f, 430.0f);
    sideWidth_ = std::clamp(sideWidth_, 260.0f, std::max(260.0f, avail.x * 0.55f));
    bottomHeight_ = std::clamp(bottomHeight_, 110.0f, std::max(110.0f, avail.y * 0.6f));
    float mainH = avail.y - bottomHeight_ - 6;

    drawChart(ImVec2(avail.x - sideWidth_ - 6, mainH));
    ImGui::SameLine(0, 0);
    ImGui::BeginGroup();
    {
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##vsplit", ImVec2(6, mainH));
        bool active = ImGui::IsItemActive();
        if (ImGui::IsItemHovered() || active) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        if (active) sideWidth_ -= ImGui::GetIO().MouseDelta.x;
        if (active || ImGui::IsItemHovered())
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x + 2, p.y), ImVec2(p.x + 4, p.y + mainH),
                                                      active ? theme::kAccent : IM_COL32(80, 90, 110, 255));
    }
    ImGui::EndGroup();
    ImGui::SameLine(0, 0);

    ImGui::BeginChild("##side", ImVec2(sideWidth_, mainH), ImGuiChildFlags_Borders);
    auto tabFlag = [&](const char* name) {
        return devFrames_ < 3 && devTab_ == name ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
    };
    ++devFrames_;
    if (ImGui::BeginTabBar("##sidetabs")) {
        if (ImGui::BeginTabItem("Trade", nullptr, tabFlag("trade"))) {
            drawTradeTab();
            ImGui::EndTabItem();
        }
        std::string aiTab = aiName(cfg_) + "###aitab";
        if (ImGui::BeginTabItem(aiTab.c_str(), nullptr, tabFlag("claude"))) {
            drawClaudeTab();
            ImGui::EndTabItem();
        }
        std::string apLabel = autopilot_.enabled() ? "Autopilot ON###ap" : "Autopilot###ap";
        if (autopilot_.enabled()) ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(theme::kUp));
        bool apOpen = ImGui::BeginTabItem(apLabel.c_str(), nullptr, tabFlag("autopilot"));
        if (autopilot_.enabled()) ImGui::PopStyleColor();
        if (apOpen) {
            drawAutopilotTab();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Book", nullptr, tabFlag("book"))) {
            drawBookTab();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Watchlist", nullptr, tabFlag("watchlist"))) {
            drawWatchlistTab();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::EndChild();

    {
        ImVec2 p = ImGui::GetCursorScreenPos();
        float w = ImGui::GetContentRegionAvail().x;
        ImGui::InvisibleButton("##hsplit", ImVec2(w, 6));
        bool active = ImGui::IsItemActive();
        if (ImGui::IsItemHovered() || active) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        if (active) bottomHeight_ -= ImGui::GetIO().MouseDelta.y;
        if (active || ImGui::IsItemHovered())
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y + 2), ImVec2(p.x + w, p.y + 4),
                                                      active ? theme::kAccent : IM_COL32(80, 90, 110, 255));
    }

    ImGui::BeginChild("##bottom", ImVec2(0, 0), ImGuiChildFlags_Borders);
    if (ImGui::BeginTabBar("##bottomtabs")) {
        auto positions = broker_->positions();
        auto orders = broker_->openOrders();
        std::string posLabel = "Positions (" + std::to_string(positions.size()) + ")###pos";
        std::string ordLabel = "Open orders (" + std::to_string(orders.size()) + ")###ord";
        if (ImGui::BeginTabItem(posLabel.c_str())) {
            drawPositionsTable();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(ordLabel.c_str())) {
            drawOrdersTable();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Trade history")) {
            drawFillsTable();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Autopilot journal")) {
            drawAutopilotJournal();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Log")) {
            drawLogTab();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::EndChild();

    drawSymbolSearch();
    ImGui::End();

    drawIndicatorWindow();
    drawLabWindow();
    drawAutoWindow();
    drawSettingsWindow();
    drawModals();
}

// ---------------------------------------------------------------------------
// Top bar & toolbar
// ---------------------------------------------------------------------------

void App::drawTopBar() {
    ImGui::PushFont(fonts_.bold, 0.0f);
    ImGui::TextColored(theme::v4(theme::kAccent), "Candlewick");
    ImGui::PopFont();
    ImGui::SameLine(0, 18);

    bool locked = autopilot_.enabled() || runner_.running();
    ImGui::BeginDisabled(locked);
    ImGui::SetNextItemWidth(170);
    int cat = static_cast<int>(cfg_.category);
    const char* cats[] = {"Spot", "USDT Perpetual", "Inverse"};
    if (ImGui::Combo("##cat", &cat, cats, 3)) {
        Category c = static_cast<Category>(cat);
        std::string sym = cfg_.symbol;
        if (c == Category::Inverse && sym.size() > 4 && sym.substr(sym.size() - 4) == "USDT")
            sym = sym.substr(0, sym.size() - 1);  // BTCUSDT -> BTCUSD
        else if (c != Category::Inverse && sym.size() > 3 && sym.substr(sym.size() - 3) == "USD")
            sym += "T";
        changeSeries(c, sym, cfg_.tfIndex);
    }
    ImGui::SameLine();
    ImGui::PushFont(fonts_.bold, 0.0f);
    std::string symBtn = md_.symbol() + "  v";
    if (ImGui::Button(symBtn.c_str())) {
        openSymbolSearch_ = true;
        symbolQuery_.clear();
    }
    ImGui::PopFont();
    ImGui::EndDisabled();
    if (locked && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Stop the autopilot / running strategy to change symbol");

    // Ticker strip.
    const Ticker& t = md_.ticker();
    const Instrument* ins = md_.currentInstrument();
    int pd = ins ? decimalsOf(ins->tickSizeStr) : 2;
    double last = md_.lastPrice();
    ImGui::SameLine(0, 16);
    ImU32 chgCol = t.change24hPct >= 0 ? theme::kUp : theme::kDown;
    ImGui::PushFont(fonts_.bold, ImGui::GetFontSize() * 1.15f);
    ImGui::TextColored(theme::v4(chgCol), "%s", last > 0 ? fmt(last, pd).c_str() : "-");
    ImGui::PopFont();
    // Right-hand group width, so the stats can stop before running into it.
    const char* envName = envLabel(cfg_.env);
    float rightGroup = ImGui::CalcTextSize(envName).x + ImGui::CalcTextSize("Settings").x + 90;
    float limitX = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x - rightGroup;
    bool full = false;
    auto stat = [&](const char* name, const std::string& value, ImU32 col = theme::kText) {
        float w = ImGui::CalcTextSize(name).x + 5 + ImGui::CalcTextSize(value.c_str()).x;
        if (full || ImGui::GetItemRectMax().x + 16 + w > limitX) {
            full = true;
            return;
        }
        ImGui::SameLine(0, 16);
        ImGui::BeginGroup();
        ImGui::TextDisabled("%s", name);
        ImGui::SameLine(0, 5);
        ImGui::TextColored(theme::v4(col), "%s", value.c_str());
        ImGui::EndGroup();
    };
    if (t.high24h > 0) {
        stat("24h", (t.change24hPct >= 0 ? "+" : "") + fmt(t.change24hPct, 2) + "%", chgCol);
        stat("High", fmt(t.high24h, pd));
        stat("Low", fmt(t.low24h, pd));
        stat("Turnover", fmtCompact(t.turnover24h));
        if (md_.category() != Category::Spot && t.fundingRate != 0) {
            stat("Funding", fmt(t.fundingRate * 100, 4) + "%", t.fundingRate >= 0 ? theme::kUp : theme::kDown);
        }
        if (t.mark > 0) stat("Mark", fmt(t.mark, pd));
    }

    // Right side: environment, stream status, settings.
    float right = ImGui::GetWindowContentRegionMax().x;
    const char* env = envLabel(cfg_.env);
    float envW = ImGui::CalcTextSize(env).x + 16;
    float settingsW = ImGui::CalcTextSize("Settings").x + ImGui::GetStyle().FramePadding.x * 2;
    float x = right - envW - settingsW - 40;
    ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 10, x));
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = ImGui::GetFrameHeight();
    ImU32 dot = md_.wsConnected() ? theme::kUp : theme::kDown;
    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + 6, p.y + h / 2), 4.5f, dot);
    ImGui::Dummy(ImVec2(14, h));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Market stream: %s", md_.wsStatus().c_str());
    ImGui::SameLine(0, 6);
    badge(env, envColor(cfg_.env));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Trading environment (change it in Settings)");
    ImGui::SameLine(0, 8);
    if (ImGui::Button("Settings")) showSettings_ = !showSettings_;
}

void App::drawToolbar() {
    // Continue on the same line if the next item fits, otherwise wrap.
    float rightX = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    const ImGuiStyle& st = ImGui::GetStyle();
    auto flow = [&](float width, float spacing) {
        if (ImGui::GetItemRectMax().x + spacing + width <= rightX) ImGui::SameLine(0, spacing);
    };
    auto buttonW = [&](const char* label) { return ImGui::CalcTextSize(label, nullptr, true).x + st.FramePadding.x * 2; };
    auto checkW = [&](const char* label) {
        return ImGui::GetFrameHeight() + st.ItemInnerSpacing.x + ImGui::CalcTextSize(label, nullptr, true).x;
    };
    bool locked = autopilot_.enabled();
    ImGui::BeginDisabled(locked);
    for (int i = 0; i < static_cast<int>(kTimeframes.size()); ++i) {
        if (i) flow(buttonW(kTimeframes[static_cast<size_t>(i)].label), 3);
        bool sel = i == md_.tfIndex();
        if (sel) ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(IM_COL32(58, 92, 150, 255)));
        if (ImGui::Button(kTimeframes[static_cast<size_t>(i)].label, ImVec2(0, 0)) && !sel)
            changeSeries(md_.category(), md_.symbol(), i);
        if (sel) ImGui::PopStyleColor();
    }
    ImGui::EndDisabled();
    flow(160, 16);
    ImGui::SetNextItemWidth(160);
    int type = static_cast<int>(cfg_.chart.type);
    if (ImGui::BeginCombo("##ctype", chartTypeName(cfg_.chart.type))) {
        for (ChartType t : chartTypeMenu()) {
            if (ImGui::Selectable(chartTypeName(t), static_cast<int>(t) == type)) cfg_.chart.type = t;
            if (ImGui::IsItemHovered()) {
                if (t == ChartType::VolumeCandles)
                    ImGui::SetTooltip("Candle width follows the bar's volume; with Volume... > Equal volume,\n"
                                      "each candle closes after the same volume has traded");
                if (t == ChartType::Renko) ImGui::SetTooltip("Fixed-size bricks that ignore time; set the box with Box...");
                if (t == ChartType::Pulse)
                    ImGui::SetTooltip("Candles on the market's own clock: each one closes once the price has\n"
                                      "moved a fixed amount, so every candle carries the same weight. Quiet hours\n"
                                      "merge into one candle and a burst of news unfolds over several");
                if (t == ChartType::Tide)
                    ImGui::SetTooltip("Tide bars instead of candles: each bar's range and close, gray unless its\n"
                                      "own move beat noise. A line colored by the tide runs through the closes,\n"
                                      "and under it one row per time scale shows whether the move over that\n"
                                      "span was bigger than noise (gray: it was not)");
                if (t == ChartType::Compass)
                    ImGui::SetTooltip("LONG, SHORT or NEUTRAL, and what its calls made. A pearl at every close in\n"
                                      "the color of the call; each call's lane fills green or red against its entry.\n"
                                      "It follows the trend over 4 to 30 days, and a side only calls while its own\n"
                                      "past calls on this market paid (after fees and funding)");
                if (t == ChartType::Forecast)
                    ImGui::SetTooltip("Candles with their swings (HH, HL, LH, LL), the breaks of a swing (BOS, CHoCH)\n"
                                      "and the Wyckoff phase and events drawn on them, and a line to where 58 weighted\n"
                                      "readings expect the price 1 to 8 bars ahead, inside the band where 8 in 10\n"
                                      "closes landed. Measured on 2024-2026 it called the direction right 50.5-52%%\n"
                                      "of the time: about a coin toss. The band held");
                if (t == ChartType::Odds)
                    ImGui::SetTooltip("Calls that likely come true: price touches a near target before a farther\n"
                                      "stop. A glow shows where price could reach within a day of each bar; each\n"
                                      "call is a box from its target (green) to its stop (red) with how it ended.\n"
                                      "It also shows how often the same call came true at every bar (chance)\n"
                                      "and what its calls made after fees. Its stop and its rest after a loss are\n"
                                      "the Odds trader's (tight 0.75 day moves and 48 h unless you change them)");
                if (t == ChartType::Proof)
                    ImGui::SetTooltip("Real candles read by evidence: fair value, a noise band, the trend state,\n"
                                      "candles faded by how little they say, signals graded by their own\n"
                                      "walk-forward record on this market, and a calibrated price cone");
            }
        }
        ImGui::EndCombo();
    }
    if (cfg_.chart.type == ChartType::Renko) {
        flow(buttonW("Box..."), st.ItemSpacing.x);
        if (ImGui::Button("Box...")) ImGui::OpenPopup("##renkobox");
        if (ImGui::BeginPopup("##renkobox")) {
            auto& c = cfg_.chart;
            ImGui::TextDisabled("Renko box size");
            if (ImGui::RadioButton("ATR", c.renkoUseAtr)) c.renkoUseAtr = true;
            ImGui::SameLine(110);
            ImGui::SetNextItemWidth(130);
            if (ImGui::InputInt("length", &c.renkoAtrLength)) c.renkoAtrLength = std::clamp(c.renkoAtrLength, 1, 500);
            if (ImGui::RadioButton("Fixed", !c.renkoUseAtr)) {
                c.renkoUseAtr = false;
                if (c.renkoBox <= 0) c.renkoBox = chart_.renkoBox();
            }
            ImGui::SameLine(110);
            ImGui::SetNextItemWidth(130);
            if (ImGui::InputDouble("price step", &c.renkoBox, 0, 0, "%.8g")) c.renkoBox = std::max(0.0, c.renkoBox);
            int pd = md_.currentInstrument() ? decimalsOf(md_.currentInstrument()->tickSizeStr) : 2;
            ImGui::TextDisabled("Box in use: %s", fmt(chart_.renkoBox(), pd).c_str());
            ImGui::TextDisabled("A brick forms when the close moves one box;\na reversal needs two boxes.");
            ImGui::EndPopup();
        }
    }
    if (cfg_.chart.type == ChartType::Pulse) {
        flow(buttonW("Size..."), st.ItemSpacing.x);
        if (ImGui::Button("Size...")) ImGui::OpenPopup("##pulsesize");
        if (ImGui::BeginPopup("##pulsesize")) {
            auto& c = cfg_.chart;
            ImGui::TextDisabled("One pulse candle moves as much as");
            for (double v : {2.0, 3.0, 4.0, 6.0, 8.0}) {
                std::string label = fmt(v, 0) + " average candles" + (v == pulse::kDefaultSize ? " (default)" : "");
                if (ImGui::RadioButton(label.c_str(), c.pulseSize == v)) c.pulseSize = v;
            }
            ImGui::TextDisabled("In use: about %s%% of the price per candle", fmt(pulse::unitPct(chart_.pulseUnit()), 2).c_str());
            ImGui::TextDisabled("Smaller: more, finer candles. Larger: fewer, calmer ones.\n"
                                "The Strategy Lab backtests on these candles and the\n"
                                "Auto Trader can trade on them.");
            ImGui::EndPopup();
        }
    }
    if (cfg_.chart.type == ChartType::VolumeCandles) {
        flow(buttonW("Volume..."), st.ItemSpacing.x);
        if (ImGui::Button("Volume...")) ImGui::OpenPopup("##volcandles");
        if (ImGui::BeginPopup("##volcandles")) {
            auto& c = cfg_.chart;
            ImGui::TextDisabled("Each volume candle is");
            if (ImGui::RadioButton("One time period (width = volume)", !c.volumeEqual)) c.volumeEqual = false;
            if (ImGui::RadioButton("Equal volume (closes after a fixed volume)", c.volumeEqual)) c.volumeEqual = true;
            if (c.volumeEqual) {
                ImGui::Indent();
                if (ImGui::RadioButton("Average candle volume", c.volumeUseAverage)) c.volumeUseAverage = true;
                if (ImGui::RadioButton("Fixed", !c.volumeUseAverage)) {
                    c.volumeUseAverage = false;
                    if (c.volumePerCandle <= 0) c.volumePerCandle = chart_.barVolume();
                }
                ImGui::SameLine();
                ImGui::SetNextItemWidth(150);
                if (ImGui::InputDouble("USDT", &c.volumePerCandle, 0, 0, "%.6g")) c.volumePerCandle = std::max(0.0, c.volumePerCandle);
                ImGui::TextDisabled("Volume in use: %s", fmtCompact(chart_.barVolume()).c_str());
                ImGui::Unindent();
                ImGui::TextDisabled("Quiet hours merge into one candle; a busy candle stands\n"
                                    "alone. The Strategy Lab backtests on these candles and the\n"
                                    "Auto Trader can trade on them.");
            }
            ImGui::EndPopup();
        }
    }
    std::string indLabel = "Indicators (" + std::to_string(cfg_.chart.indicators.size()) + ")";
    flow(buttonW(indLabel.c_str()), st.ItemSpacing.x);
    if (ImGui::Button(indLabel.c_str())) showIndicators_ = !showIndicators_;
    flow(buttonW("Show..."), st.ItemSpacing.x);
    if (ImGui::Button("Show...")) ImGui::OpenPopup("##showmenu");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Choose what is drawn on the chart");
    drawShowMenu();
    flow(checkW("Auto-scale"), 14);
    ImGui::Checkbox("Auto-scale", &cfg_.chart.autoScale);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Fit the price axis to the visible bars.\nTurn off to zoom the price axis with the mouse wheel.");
    flow(buttonW("Reset view"), st.ItemSpacing.x);
    if (ImGui::Button("Reset view")) chart_.resetView();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Or double-click the chart");
    const char* fullLabel = chartFull_ ? "Leave full screen" : "Full screen";
    flow(buttonW(fullLabel), st.ItemSpacing.x);
    if (ImGui::Button(fullLabel)) setChartFull(!chartFull_);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip(chartFull_ ? "Back to the panels (F11 or Esc)" : "The chart alone, filling the screen (F11; Esc leaves)");
    std::string askText = !cfg_.aiEnabled ? std::string("AI is off") : analyst_.busy() ? aiName(cfg_) + " is working..." : "Ask " + aiName(cfg_);
    const char* askLabel = askText.c_str();
    flow(buttonW(askLabel), 14);
    ImGui::BeginDisabled(analyst_.busy() || !cfg_.aiEnabled);
    if (ImGui::Button(askLabel)) startAnalysis();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Send this chart to %s for an analysis", aiName(cfg_).c_str());
    ImGui::EndDisabled();
    const char* labLabel = runner_.running() ? "Strategy Lab (trading)" : lab_.busy() ? "Strategy Lab (working)" : "Strategy Lab";
    flow(buttonW(labLabel), st.ItemSpacing.x);
    ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(runner_.running() ? IM_COL32(40, 120, 90, 255) : IM_COL32(88, 60, 140, 255)));
    if (ImGui::Button(labLabel)) showLab_ = !showLab_;
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Backtest strategies on this market, let the AI propose better ones, and trade the best");
    bool autoOn = (auto_ && auto_->running()) || (odds_ && odds_->running()) || (gainers_ && gainers_->running()) ||
                  (echo_ && echo_->running());
    const char* autoLabel = autoOn ? "Auto Trader (running)" : "Auto Trader";
    flow(buttonW(autoLabel), st.ItemSpacing.x);
    ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(autoOn ? IM_COL32(40, 120, 90, 255) : IM_COL32(60, 70, 120, 255)));
    if (ImGui::Button(autoLabel)) showAuto_ = !showAuto_;
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Scan many pairs, pick the best and trade them automatically");
    if (md_.loading()) {
        ImGui::SameLine(0, 12);
        ImGui::TextDisabled("loading...");
    }
    if (!md_.error().empty()) {
        ImGui::SameLine(0, 12);
        ImGui::TextColored(theme::v4(theme::kDown), "%s", md_.error().c_str());
    }
}

void App::drawShowMenu() {
    if (!ImGui::BeginPopup("##showmenu")) return;
    auto& c = cfg_.chart;
    if (ImGui::Button("Show everything")) {
        c.showVolume = c.showLegend = c.showSummary = c.showGrid = c.showCrosshair = c.showLastPrice = true;
        c.showPositions = c.showFills = c.showAiLevels = c.showAiTrades = c.showAiSetup = c.showBacktestTrades = true;
        for (auto& in : c.indicators) in.visible = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Clean chart (candles only)")) {
        c.showVolume = c.showLegend = c.showSummary = c.showGrid = c.showLastPrice = false;
        c.showPositions = c.showFills = c.showAiLevels = c.showAiTrades = c.showAiSetup = c.showBacktestTrades = false;
        for (auto& in : c.indicators) in.visible = false;
    }
    ImGui::SeparatorText("Chart");
    ImGui::Checkbox("Volume bars", &c.showVolume);
    ImGui::Checkbox("Legend (OHLC, readings and indicator values)", &c.showLegend);
    ImGui::Checkbox("Chart summary (Compass, Tide, Pulse, Proof: what it says, its record)", &c.showSummary);
    ImGui::Checkbox("Grid lines", &c.showGrid);
    ImGui::Checkbox("Crosshair", &c.showCrosshair);
    ImGui::Checkbox("Last price line", &c.showLastPrice);
    ImGui::Checkbox("Times in local time (off = UTC)", &c.localTime);
    ImGui::SeparatorText("Trading");
    ImGui::Checkbox("Positions, stops and open orders", &c.showPositions);
    ImGui::Checkbox("My fills (buy/sell arrows)", &c.showFills);
    ImGui::SeparatorText("AI and Strategy Lab");
    ImGui::Checkbox("AI strategy: key levels", &c.showAiLevels);
    ImGui::Checkbox("AI strategy: example trades", &c.showAiTrades);
    ImGui::Checkbox("AI strategy: current setup", &c.showAiSetup);
    ImGui::Checkbox("Strategy Lab: backtest trades", &c.showBacktestTrades);
    if (!c.indicators.empty()) {
        ImGui::SeparatorText("Indicators");
        for (auto& in : c.indicators) {
            ImGui::PushID(in.uid);
            ImGui::Checkbox(ind::label(in).c_str(), &in.visible);
            ImGui::PopID();
        }
    }
    ImGui::EndPopup();
}

void App::drawSymbolSearch() {
    if (openSymbolSearch_) {
        ImGui::OpenPopup("##symsearch");
        openSymbolSearch_ = false;
    }
    ImGui::SetNextWindowSize(ImVec2(460, 520), ImGuiCond_Appearing);
    if (!ImGui::BeginPopup("##symsearch")) return;
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(-1);
    bool enter = ImGui::InputTextWithHint("##q", "Search symbol, e.g. SOL", &symbolQuery_,
                                          ImGuiInputTextFlags_EnterReturnsTrue);
    std::string q = toUpper(trim(symbolQuery_));
    const auto& list = md_.instruments(md_.category());
    if (list.empty()) ImGui::TextDisabled("Loading instruments...");
    ImGui::BeginChild("##symlist", ImVec2(0, 0));
    if (ImGui::BeginTable("##syms", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY)) {
        ImGui::TableSetupColumn("Symbol", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Last", ImGuiTableColumnFlags_WidthFixed, 110);
        ImGui::TableSetupColumn("24h", ImGuiTableColumnFlags_WidthFixed, 70);
        ImGui::TableHeadersRow();
        int shown = 0;
        std::string first;
        // Exact and prefix matches first, then substring matches.
        for (int pass = 0; pass < 2; ++pass) {
            for (const auto& ins : list) {
                bool prefix = ins.symbol.rfind(q, 0) == 0;
                bool match = q.empty() || (pass == 0 ? prefix : (!prefix && ins.symbol.find(q) != std::string::npos));
                if (!match || (q.empty() && pass == 1)) continue;
                if (++shown > 300) break;
                if (first.empty()) first = ins.symbol;
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (ImGui::Selectable(ins.symbol.c_str(), ins.symbol == md_.symbol(),
                                      ImGuiSelectableFlags_SpanAllColumns)) {
                    changeSeries(md_.category(), ins.symbol, md_.tfIndex());
                    ImGui::CloseCurrentPopup();
                }
                const Ticker* tk = md_.tickerFor(md_.category(), ins.symbol);
                ImGui::TableNextColumn();
                if (tk) ImGui::TextUnformatted(fmt(tk->last, decimalsOf(ins.tickSizeStr)).c_str());
                ImGui::TableNextColumn();
                if (tk)
                    ImGui::TextColored(theme::v4(tk->change24hPct >= 0 ? theme::kUp : theme::kDown), "%+.2f%%",
                                       tk->change24hPct);
            }
        }
        ImGui::EndTable();
        if (enter && !first.empty()) {
            changeSeries(md_.category(), first, md_.tfIndex());
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndChild();
    ImGui::EndPopup();
}

// ---------------------------------------------------------------------------
// Indicators window
// ---------------------------------------------------------------------------

void App::drawIndicatorWindow() {
    if (!showIndicators_) return;
    ImVec2 vs = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowSize(ImVec2(std::min(560.0f, vs.x * 0.95f), std::min(600.0f, vs.y * 0.9f)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    if (!ImGui::Begin("Indicators", &showIndicators_)) {
        ImGui::End();
        return;
    }
    keepWindowOnScreen();
    static const uint32_t palette[] = {
        ind::rgba(255, 183, 77), ind::rgba(100, 181, 246), ind::rgba(179, 136, 255), ind::rgba(77, 208, 225),
        ind::rgba(240, 98, 146), ind::rgba(174, 213, 129), ind::rgba(255, 241, 118), ind::rgba(161, 136, 127),
    };
    ImGui::TextDisabled("On the chart");
    int removeUid = -1;
    for (auto& in : cfg_.chart.indicators) {
        const ind::IndicatorDef* def = ind::find(in.id);
        if (!def) continue;
        ImGui::PushID(in.uid);
        ImVec4 col = theme::v4(in.color);
        if (ImGui::ColorEdit4("##c", &col.x, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel))
            in.color = ImGui::ColorConvertFloat4ToU32(col);
        ImGui::SameLine();
        ImGui::Checkbox("##v", &in.visible);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Show / hide");
        ImGui::SameLine();
        bool open = ImGui::TreeNodeEx("##node", ImGuiTreeNodeFlags_SpanAvailWidth, "%s", ind::label(in).c_str());
        ImGui::SameLine(ImGui::GetContentRegionMax().x - 30);
        if (ImGui::SmallButton("x")) removeUid = in.uid;
        if (open) {
            ImGui::TextWrapped("%s", def->description);
            for (size_t i = 0; i < def->params.size() && i < in.params.size(); ++i) {
                const auto& ps = def->params[i];
                ImGui::SetNextItemWidth(160);
                if (ps.integer) {
                    int v = static_cast<int>(std::lround(in.params[i]));
                    if (ImGui::InputInt(ps.name, &v))
                        in.params[i] = std::clamp(static_cast<double>(v), ps.min, ps.max);
                } else {
                    double v = in.params[i];
                    if (ImGui::InputDouble(ps.name, &v, 0.01, 0.1, "%.3f"))
                        in.params[i] = std::clamp(v, ps.min, ps.max);
                }
            }
            if (def->params.empty()) ImGui::TextDisabled("No parameters");
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    if (removeUid >= 0) {
        auto& v = cfg_.chart.indicators;
        v.erase(std::remove_if(v.begin(), v.end(), [&](const ind::Instance& x) { return x.uid == removeUid; }), v.end());
    }
    if (cfg_.chart.indicators.empty()) ImGui::TextDisabled("None yet - add one below.");
    ImGui::Separator();
    ImGui::TextDisabled("Add (click)");
    auto addList = [&](ind::Pane pane, const char* title) {
        ImGui::SeparatorText(title);
        for (const auto& def : ind::registry()) {
            if (def.pane != pane) continue;
            if (ImGui::Selectable(def.name)) {
                uint32_t c = palette[static_cast<size_t>(cfg_.chart.nextUid) % std::size(palette)];
                cfg_.chart.indicators.push_back(ind::makeInstance(def, cfg_.chart.nextUid++, c));
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", def.description);
        }
    };
    addList(ind::Pane::Overlay, "On the price chart");
    addList(ind::Pane::Separate, "In their own pane");
    ImGui::End();
}

// ---------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------

void App::drawSettingsWindow() {
    if (!showSettings_) return;
    ImVec2 vs = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowSize(ImVec2(std::min(660.0f, vs.x * 0.95f), std::min(720.0f, vs.y * 0.9f)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    if (!ImGui::Begin("Settings", &showSettings_)) {
        ImGui::End();
        return;
    }
    keepWindowOnScreen();
    if (ImGui::BeginTabBar("##settabs")) {
        if (ImGui::BeginTabItem("Trading")) {
            ImGui::SeparatorText("Environment");
            const TradeEnv envs[] = {TradeEnv::Paper, TradeEnv::Demo, TradeEnv::Testnet, TradeEnv::Live};
            const char* desc[] = {
                "Simulated locally with a balance you choose. No account needed.",
                "Bybit demo trading (api-demo.bybit.com): real prices, demo funds. Needs demo API keys.",
                "Bybit testnet (api-testnet.bybit.com): separate test market and test funds.",
                "Your real Bybit account. Orders use REAL money.",
            };
            for (int i = 0; i < 4; ++i) {
                ImGui::PushID(i);
                bool sel = cfg_.env == envs[i];
                ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(envColor(envs[i])));
                if (ImGui::RadioButton(envLabel(envs[i]), sel) && !sel) {
                    if (envs[i] == TradeEnv::Live) {
                        pendingEnv_ = TradeEnv::Live;
                        confirmLiveOpen_ = true;
                    } else {
                        switchEnv(envs[i]);
                    }
                }
                ImGui::PopStyleColor();
                ImGui::SameLine(150);
                ImGui::TextWrapped("%s", desc[i]);
                ImGui::PopID();
            }
            ImGui::Checkbox("Ask for confirmation before every LIVE order", &cfg_.confirmRealOrders);

            ImGui::SeparatorText("Paper account");
            ImGui::Text("Starting balance: %s USDT", fmt(paper_->startingBalance(), 2).c_str());
            ImGui::SetNextItemWidth(180);
            ImGui::InputDouble("New balance (USDT)", &resetBalance_, 100, 1000, "%.2f");
            ImGui::SameLine();
            if (ImGui::Button("Reset paper account")) resetPaperOpen_ = true;

            ImGui::SeparatorText("Bybit API keys");
            ImGui::TextWrapped(
                "Create keys at bybit.com > API (or in Demo Trading / testnet.bybit.com for those environments). "
                "Give them Contract trading permission only. NEVER enable withdrawals, and restrict the key to "
                "your IP address if you can.");
            const TradeEnv keyEnvs[] = {TradeEnv::Demo, TradeEnv::Testnet, TradeEnv::Live};
            ImGui::SetNextItemWidth(180);
            if (ImGui::BeginCombo("Keys for", envLabel(keyEnv_))) {
                for (TradeEnv e : keyEnvs)
                    if (ImGui::Selectable(envLabel(e), e == keyEnv_)) {
                        keyEnv_ = e;
                        keyEdit_.clear();
                        secretEdit_.clear();
                        keyTestResult_.clear();
                    }
                ImGui::EndCombo();
            }
            const auto& cur = keys_.keys[keyEnv_];
            if (keys_.fromEnvironment[keyEnv_]) {
                ImGui::TextColored(theme::v4(theme::kUp), "Using keys from environment variables (CANDLEWICK_%s_API_KEY).",
                                   toUpper(envKeyName(keyEnv_)).c_str());
            } else if (cur.valid()) {
                ImGui::TextColored(theme::v4(theme::kUp), "Key set: %s...%s", cur.key.substr(0, 4).c_str(),
                                   cur.key.size() > 4 ? cur.key.substr(cur.key.size() - 3).c_str() : "");
            } else {
                ImGui::TextDisabled("No key stored for %s.", envLabel(keyEnv_));
            }
            ImGui::SetNextItemWidth(-1);
            ImGui::InputTextWithHint("##key", "API key", &keyEdit_);
            ImGui::SetNextItemWidth(-1);
            ImGui::InputTextWithHint("##secret", "API secret", &secretEdit_, ImGuiInputTextFlags_Password);
            bool remember = rememberKeys_[keyEnv_];
            if (ImGui::Checkbox("Remember on this computer", &remember)) rememberKeys_[keyEnv_] = remember;
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Stored in %s/keys.json (permissions 0600, not encrypted).\n"
                                  "Leave unticked to keep keys in memory for this session only.",
                                  configDir().c_str());
            if (ImGui::Button("Save keys")) {
                if (!trim(keyEdit_).empty() && !trim(secretEdit_).empty()) {
                    keys_.keys[keyEnv_] = {trim(keyEdit_), trim(secretEdit_)};
                    keys_.fromEnvironment[keyEnv_] = false;
                    saveKeys(keys_, rememberKeys_);
                    keyEdit_.clear();
                    secretEdit_.clear();
                    keyTestResult_ = "Saved.";
                    if (cfg_.env == keyEnv_) switchEnv(keyEnv_);
                } else {
                    keyTestResult_ = "Enter both the key and the secret.";
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Forget keys")) {
                keys_.keys.erase(keyEnv_);
                keys_.fromEnvironment.erase(keyEnv_);
                saveKeys(keys_, rememberKeys_);
                keyTestResult_ = "Removed.";
                if (cfg_.env == keyEnv_) switchEnv(keyEnv_);
            }
            ImGui::SameLine();
            if (ImGui::Button("Test connection")) {
                keyTestResult_ = "Testing...";
                TradeEnv e = keyEnv_;
                auto k = keys_.keys[e];
                exec_.post([this, e, k] {
                    BybitBroker b(e, k);
                    b.refresh();
                    Account a = b.account();
                    std::string msg = a.error.empty() && a.valid
                                          ? "OK - equity " + fmt(a.equity, 2) + " USD"
                                          : "Failed: " + (a.error.empty() ? std::string("no account data") : a.error);
                    postToMain([this, msg] { keyTestResult_ = msg; });
                });
            }
            if (!keyTestResult_.empty()) ImGui::TextWrapped("%s", keyTestResult_.c_str());
            ImGui::TextDisabled("Orders use one-way position mode on USDT perpetuals (Bybit's default).");
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("AI")) {
            ImGui::Checkbox("Use AI", &cfg_.aiEnabled);
            ImGui::SameLine();
            ImGui::TextDisabled(cfg_.aiEnabled ? "(off: no AI anywhere: Ask, the autopilot, AI checks in scans and trading)"
                                               : "AI is OFF: nothing is sent to an AI; scans and the Auto Trader use the rules alone");
            ImGui::Separator();
            ImGui::TextWrapped("Which AI reads the chart for Ask, the Strategy Lab and the autopilot:");
            if (ImGui::RadioButton("Claude, through the Claude Code CLI on this computer", !cfg_.useApi)) cfg_.useApi = false;
            if (ImGui::RadioButton("Your own AI: any OpenAI-compatible API (Qwen, DeepSeek, OpenRouter, Ollama...)",
                                   cfg_.useApi))
                cfg_.useApi = true;
            ImGui::Separator();
            if (!cfg_.useApi) {
                ImGui::TextWrapped(
                    "Uses your existing Claude login. Claude runs with every tool disabled: it only reads the "
                    "market data Candlewick sends and replies.");
                std::string found = findClaude(cfg_.claude.cliPath);
                ImGui::SetNextItemWidth(320);
                ImGui::InputText("CLI path", &cfg_.claude.cliPath);
                ImGui::SameLine();
                if (found.empty()) ImGui::TextColored(theme::v4(theme::kDown), "not found");
                else ImGui::TextColored(theme::v4(theme::kUp), "found");
                if (!found.empty()) ImGui::TextDisabled("%s", found.c_str());
                static const char* models[] = {"claude-opus-5-5", "claude-sonnet-5-5", "claude-haiku-5-5",
                                               "claude-fable-5-2"};
                ImGui::SetNextItemWidth(320);
                if (ImGui::BeginCombo("Model", cfg_.claude.model.empty() ? "(CLI default)" : cfg_.claude.model.c_str())) {
                    if (ImGui::Selectable("(CLI default)", cfg_.claude.model.empty())) cfg_.claude.model.clear();
                    for (const char* m : models)
                        if (ImGui::Selectable(m, cfg_.claude.model == m)) cfg_.claude.model = m;
                    ImGui::EndCombo();
                }
                ImGui::SetNextItemWidth(320);
                ImGui::InputText("Custom model id", &cfg_.claude.model);
                static const char* efforts[] = {"", "low", "medium", "high", "xhigh", "max"};
                ImGui::SetNextItemWidth(320);
                if (ImGui::BeginCombo("Effort", cfg_.claude.effort.empty() ? "(default)" : cfg_.claude.effort.c_str())) {
                    for (const char* e : efforts)
                        if (ImGui::Selectable(*e ? e : "(default)", cfg_.claude.effort == e)) cfg_.claude.effort = e;
                    ImGui::EndCombo();
                }
                ImGui::SetNextItemWidth(320);
                ImGui::InputDouble("Max $ per call (0 = none)", &cfg_.claude.maxBudgetUsd, 0.1, 1.0, "%.2f");
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Passed to claude --max-budget-usd. Relevant for API-key billing.");
            } else {
                struct Preset {
                    const char* label;
                    const char* name;
                    const char* url;
                    const char* model;
                };
                static const Preset presets[] = {
                    {"Claude - Anthropic API (API key)", "Claude", "https://api.anthropic.com/v1", "claude-opus-5-5"},
                    {"Qwen - Model Studio Token Plan, Singapore", "Qwen",
                     "https://token-plan.ap-southeast-1.maas.aliyuncs.com/compatible-mode/v1", "qwen4-max"},
                    {"Qwen - Model Studio pay-as-you-go, Singapore", "Qwen",
                     "https://dashscope-intl.aliyuncs.com/compatible-mode/v1", "qwen4-max"},
                    {"DeepSeek", "DeepSeek", "https://api.deepseek.com/v1", "deepseek-chat"},
                    {"OpenRouter", "OpenRouter", "https://openrouter.ai/api/v1", ""},
                    {"Ollama on this computer", "Ollama", "http://localhost:11434/v1", ""},
                };
                ImGui::SetNextItemWidth(380);
                if (ImGui::BeginCombo("Preset", "Fill in from a preset...")) {
                    for (const auto& pr : presets) {
                        if (ImGui::Selectable(pr.label)) {
                            cfg_.api.name = pr.name;
                            cfg_.api.baseUrl = pr.url;
                            cfg_.api.model = pr.model;
                        }
                    }
                    ImGui::EndCombo();
                }
                ImGui::SetNextItemWidth(380);
                ImGui::InputText("Name", &cfg_.api.name);
                ImGui::SetNextItemWidth(-140);
                ImGui::InputText("Base URL", &cfg_.api.baseUrl);
                ImGui::SetNextItemWidth(380);
                ImGui::InputText("Model", &cfg_.api.model);
                if (isAnthropicApi(cfg_.api.baseUrl)) {
                    static const char* apiEfforts[] = {"low", "medium", "high", "xhigh", "max"};
                    ImGui::SetNextItemWidth(380);
                    if (ImGui::BeginCombo("Effort##api", cfg_.claude.effort.empty() ? "high" : cfg_.claude.effort.c_str())) {
                        for (const char* e : apiEfforts)
                            if (ImGui::Selectable(e, cfg_.claude.effort == e)) cfg_.claude.effort = e;
                        ImGui::EndCombo();
                    }
                }
                ImGui::TextDisabled(
                    "Claude API: an API key from platform.claude.com (models claude-opus-5-5, claude-sonnet-5-5...).\n"
                    "Qwen Token Plan: keys start with sk-sp- and only work with the token-plan base URL.\n"
                    "Copy the exact base URL and model name from Model Studio > My Subscriptions.");

                if (keys_.aiKeyFromEnvironment) {
                    ImGui::TextColored(theme::v4(theme::kUp), "API key comes from an environment variable.");
                } else if (!keys_.aiKey.empty()) {
                    std::string k = keys_.aiKey;
                    ImGui::TextColored(theme::v4(theme::kUp), "API key set: %s...%s", k.substr(0, std::min<size_t>(5, k.size())).c_str(),
                                       k.size() > 8 ? k.substr(k.size() - 3).c_str() : "");
                } else {
                    ImGui::TextColored(theme::v4(theme::kWarn), "No API key yet.");
                }
                ImGui::SetNextItemWidth(-140);
                ImGui::InputTextWithHint("##aikey", "API key", &aiKeyEdit_, ImGuiInputTextFlags_Password);
                ImGui::SameLine();
                if (ImGui::Button("Save key")) {
                    if (!trim(aiKeyEdit_).empty()) {
                        keys_.aiKey = trim(aiKeyEdit_);
                        keys_.aiKeyFromEnvironment = false;
                        cfg_.aiApiKey = keys_.aiKey;
                        saveKeys(keys_, rememberKeys_);
                        aiKeyEdit_.clear();
                    }
                }
                ImGui::Checkbox("Remember the key on this computer", &keys_.rememberAiKey);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Stored in %s/keys.json (permissions 0600, not encrypted).\n"
                                      "Or set CANDLEWICK_AI_API_KEY / DASHSCOPE_API_KEY instead.",
                                      configDir().c_str());
                ImGui::SameLine();
                if (ImGui::SmallButton("Forget key")) {
                    keys_.aiKey.clear();
                    cfg_.aiApiKey.clear();
                    saveKeys(keys_, rememberKeys_);
                }
                static const char* jsonModes[] = {"Ask in the prompt only", "JSON mode (json_object)",
                                                  "Strict schema (json_schema)"};
                ImGui::SetNextItemWidth(380);
                ImGui::Combo("Structured replies", &cfg_.api.jsonMode, jsonModes, 3);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("How decisions and strategies are requested as JSON.\n"
                                      "JSON mode works with Qwen and most providers; use 'prompt only' if the\n"
                                      "provider rejects response_format.");
                ImGui::SetNextItemWidth(-140);
                ImGui::InputTextWithHint("Extra JSON", "e.g. {\"temperature\": 0.3}", &cfg_.api.extraBody);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Merged into every request body. Example for Qwen hybrid-thinking models:\n"
                                      "{\"enable_thinking\": false}");
            }
            ImGui::Separator();
            ImGui::SetNextItemWidth(320);
            ImGui::SliderInt("Candles sent", &cfg_.claude.candlesInPrompt, 30, 500);
            ImGui::SetNextItemWidth(320);
            ImGui::SliderInt("Timeout (s)", &cfg_.claude.timeoutSec, 30, 900);

            ImGui::BeginDisabled(claudeTester_.busy());
            std::string testLabel = claudeTester_.busy() ? "Testing..." : "Test " + aiName(cfg_);
            if (ImGui::Button(testLabel.c_str())) {
                ClaudeRequest r = aiRequest(cfg_);
                if (!cfg_.useApi) r.effort = "low";
                r.timeoutSec = 120;
                r.systemPrompt = "You are a connection test.";
                r.prompt = "Set reply to exactly: Candlewick connection OK";
                r.jsonSchema = R"({"type":"object","properties":{"reply":{"type":"string"}},"required":["reply"],"additionalProperties":false})";
                claudeTester_.start(r);
                claudeTestResult_.clear();
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Sends a tiny request and checks that a JSON reply comes back");
            if (auto res = claudeTester_.take()) {
                if (res->ok && res->structured.is_object())
                    claudeTestResult_ = "OK: \"" + res->structured.value("reply", std::string("?")) + "\" in " +
                                        fmt(res->durationSec, 1) + " s" +
                                        (res->inputTokens ? ", " + std::to_string(res->inputTokens + res->outputTokens) + " tokens" : "");
                else
                    claudeTestResult_ = "Failed: " + (res->error.empty() ? std::string("no JSON in the reply") : res->error);
            }
            if (!claudeTestResult_.empty()) ImGui::TextWrapped("%s", claudeTestResult_.c_str());
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Alerts")) {
            ImGui::TextWrapped(
                "The Auto Trader can message you on Telegram: entries and exits, pauses, the daily loss limit, the "
                "drawdown stop, failed orders, and a summary when each UTC day ends. Create a bot with @BotFather, "
                "send it any message, then find your chat id (for example with @userinfobot).");
            if (keys_.telegramFromEnvironment) {
                ImGui::TextColored(theme::v4(theme::kUp), "Bot token comes from CANDLEWICK_TELEGRAM_TOKEN.");
            } else if (!keys_.telegramToken.empty()) {
                const std::string& k = keys_.telegramToken;
                ImGui::TextColored(theme::v4(theme::kUp), "Bot token set: %s...%s", k.substr(0, std::min<size_t>(4, k.size())).c_str(),
                                   k.size() > 8 ? k.substr(k.size() - 3).c_str() : "");
            } else {
                ImGui::TextColored(theme::v4(theme::kWarn), "No bot token yet: alerts are off.");
            }
            ImGui::SetNextItemWidth(-140);
            ImGui::InputTextWithHint("##tgtoken", "Bot token from @BotFather", &telegramTokenEdit_, ImGuiInputTextFlags_Password);
            ImGui::SameLine();
            if (ImGui::Button("Save token") && !trim(telegramTokenEdit_).empty()) {
                keys_.telegramToken = trim(telegramTokenEdit_);
                keys_.telegramFromEnvironment = false;
                cfg_.telegramToken = keys_.telegramToken;
                saveKeys(keys_, rememberKeys_);
                telegramTokenEdit_.clear();
            }
            if (!keys_.telegramToken.empty() && !keys_.telegramFromEnvironment) {
                if (ImGui::SmallButton("Forget token")) {
                    keys_.telegramToken.clear();
                    cfg_.telegramToken.clear();
                    saveKeys(keys_, rememberKeys_);
                }
                ImGui::SameLine();
                ImGui::TextDisabled("Stored in %s/keys.json (permissions 0600).", configDir().c_str());
            }
            ImGui::SetNextItemWidth(260);
            ImGui::InputTextWithHint("Chat id", "e.g. 123456789", &cfg_.alerts.telegramChatId);
            ImGui::Checkbox("Trades", &cfg_.alerts.trades);
            ImGui::SameLine(0, 24);
            ImGui::Checkbox("Problems (pauses, halts, failures)", &cfg_.alerts.problems);
            ImGui::SameLine(0, 24);
            ImGui::Checkbox("Daily summary", &cfg_.alerts.daily);
            if (ImGui::Button("Send a test message")) {
                *telegramTestResult_ = "sending...";
                std::string token = cfg_.telegramToken, chat = cfg_.alerts.telegramChatId;
                auto out = telegramTestResult_;
                exec_.post([token, chat, out] {
                    Notifier n(token, chat);
                    std::string err = n.sendNow("test message - alerts work");
                    std::string msg = err.empty() ? "sent - check Telegram" : "failed: " + err;
                    postToMain([out, msg] { *out = msg; });  // the UI thread owns the text
                });
            }
            ImGui::SameLine();
            ImGui::TextDisabled("%s", telegramTestResult_->c_str());
            ImGui::TextDisabled("Changes apply the next time the Auto Trader starts.");
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Display")) {
            ImGui::SetNextItemWidth(200);
            ImGui::SliderFloat("Font size (restart)", &cfg_.fontSize, 13.0f, 24.0f, "%.0f px");
            ImGui::Checkbox("Show times in local time (off = UTC)", &cfg_.chart.localTime);
            ImGui::TextDisabled("Data folder: %s", dataDir().c_str());
            ImGui::TextDisabled("Config folder: %s", configDir().c_str());
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

// ---------------------------------------------------------------------------
// Modals
// ---------------------------------------------------------------------------

void App::drawModals() {
    if (confirmLiveOpen_) {
        ImGui::OpenPopup("Switch to LIVE trading?");
        confirmLiveOpen_ = false;
    }
    if (armAutopilotOpen_) {
        ImGui::OpenPopup("Start autopilot with REAL money?");
        armAutopilotOpen_ = false;
    }
    if (armRunnerOpen_) {
        ImGui::OpenPopup("Trade this strategy with REAL money?");
        armRunnerOpen_ = false;
    }
    if (armAutoOpen_) {
        ImGui::OpenPopup("Start the Auto Trader with REAL money?");
        armAutoOpen_ = false;
    }
    if (armWatchOpen_) {
        ImGui::OpenPopup("Start the Odds trader with REAL money?");
        armWatchOpen_ = false;
    }
    if (armGainersOpen_) {
        ImGui::OpenPopup("Start the Gainers trader with REAL money?");
        armGainersOpen_ = false;
    }
    if (armEchoOpen_) {
        ImGui::OpenPopup("Start the Echo trader with REAL money?");
        armEchoOpen_ = false;
    }
    if (confirmOrderOpen_) {
        ImGui::OpenPopup("Confirm LIVE order");
        confirmOrderOpen_ = false;
    }
    if (panicOpen_) {
        ImGui::OpenPopup("Stop everything?");
        panicOpen_ = false;
    }
    if (resetPaperOpen_) {
        ImGui::OpenPopup("Reset paper account?");
        resetPaperOpen_ = false;
    }
    if (stopsOpen_) {
        ImGui::OpenPopup("Edit stops");
        stopsOpen_ = false;
    }
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();

    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(560, 0));
    if (ImGui::BeginPopupModal("Switch to LIVE trading?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextColored(theme::v4(theme::kDown), "LIVE mode places orders with real money on your Bybit account.");
        ImGui::TextWrapped(
            "Leveraged futures can lose more than you expect, quickly. Test your setup in Paper, Demo or Testnet "
            "first. Use an API key without withdrawal permission.");
        if (!keys_.keys[TradeEnv::Live].valid()) ImGui::TextColored(theme::v4(theme::kWarn), "No LIVE API key set yet.");
        if (ImGui::Button("Switch to LIVE", ImVec2(160, 0))) {
            switchEnv(TradeEnv::Live);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(600, 0));
    if (ImGui::BeginPopupModal("Start autopilot with REAL money?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const auto& l = cfg_.autopilot.limits;
        ImGui::TextColored(theme::v4(theme::kDown), "%s will open and close positions on your LIVE account.",
                           aiName(cfg_).c_str());
        ImGui::TextWrapped(
            "An AI model cannot predict markets reliably and can be wrong many times in a row. Only risk money you "
            "can afford to lose. The limits below are enforced by Candlewick, not by the AI:");
        ImGui::BulletText("Symbol %s, timeframe %s", md_.symbol().c_str(), md_.timeframe().label);
        ImGui::BulletText("Max position %s USDT, max leverage %dx", fmt(l.maxPositionUsdt, 2).c_str(), l.maxLeverage);
        ImGui::BulletText("Max loss per trade %s%% of equity, stop-loss %s", fmt(l.maxRiskPerTradePct, 2).c_str(),
                          l.requireStopLoss ? "required" : "optional");
        ImGui::BulletText("Max %d trades/day, halt after %s%% daily loss", l.maxTradesPerDay,
                          fmt(l.maxDailyLossPct, 2).c_str());
        if (ImGui::Button("Start LIVE autopilot", ImVec2(200, 0))) {
            runner_.stop("the AI autopilot took over");
            stopAuto("the AI autopilot took over");
            autopilot_.enable(md_, broker_->account().equity);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(600, 0));
    if (ImGui::BeginPopupModal("Trade this strategy with REAL money?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const auto& l = cfg_.autopilot.limits;
        ImGui::TextColored(theme::v4(theme::kDown), "Candlewick will open and close positions on your LIVE account.");
        ImGui::TextWrapped(
            "A good backtest does not guarantee future profits: markets change, and a strategy that worked on "
            "the past can lose. Only risk money you can afford to lose. These limits still apply:");
        ImGui::BulletText("Symbol %s, timeframe %s", md_.symbol().c_str(), md_.timeframe().label);
        ImGui::BulletText("Max position %s USDT, max leverage %dx", fmt(l.maxPositionUsdt, 2).c_str(), l.maxLeverage);
        ImGui::BulletText("Max loss per trade %s%% of equity", fmt(l.maxRiskPerTradePct, 2).c_str());
        ImGui::BulletText("Max %d trades/day, stop after %s%% daily loss", l.maxTradesPerDay, fmt(l.maxDailyLossPct, 2).c_str());
        if (ImGui::Button("Start LIVE trading", ImVec2(200, 0))) {
            startRunner();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(620, 0));
    if (ImGui::BeginPopupModal("Start the Auto Trader with REAL money?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const auto& l = cfg_.autopilot.limits;
        const auto& a = cfg_.autoTrade;
        const bool every = a.rules == bt::ScanRules::EveryCoin;
        ImGui::TextColored(theme::v4(theme::kDown), "%s", every ? "The Auto Trader will trade your LIVE account by itself."
                                                               : "The Auto Trader will pick pairs and trade your LIVE account by itself.");
        ImGui::TextWrapped(
            "It keeps going until you stop it. Backtests do not guarantee profits, markets change, and leverage "
            "magnifies losses. Only risk money you can afford to lose. Limits that apply:");
        if (every)
            ImGui::BulletText("One rule on %s, 4h, %s", a.symbols.empty() ? ("the " + std::to_string(a.universe) + " most traded coins").c_str() : "your list of coins",
                              autoModeName(a.mode));
        else
            ImGui::BulletText("%s, %d pairs at once, %s",
                              !a.allTimeframes ? kTimeframes[static_cast<size_t>(a.tfIndex)].label : a.rules == bt::ScanRules::Trend ? "4h or 1D" : "30m to 12h",
                              a.pairs, autoModeName(a.mode));
        ImGui::BulletText("Max %s%% of equity at risk per trade, %s%% across all pairs, leverage up to %dx",
                          fmt(l.maxRiskPerTradePct, 2).c_str(), fmt(a.maxTotalRiskPct, 2).c_str(), l.maxLeverage);
        ImGui::BulletText("No new trades for the day after a %s%% loss", fmt(l.maxDailyLossPct, 2).c_str());
        if (ImGui::Button("Start LIVE auto trading", ImVec2(240, 0))) {
            startAutoTrader();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Start the Odds trader with REAL money?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const auto& w = cfg_.autoTrade.watch;
        ImGui::TextColored(theme::v4(theme::kDown), "The Odds trader will trade your LIVE account by itself.");
        ImGui::TextWrapped(
            "Every new Odds call on the markets it watches becomes a trade, until you stop it. A call's target is nearer than "
            "its stop: more calls come true than not, and a broken one costs more than a kept one earns. Only risk money you "
            "can afford to lose. Limits that apply:");
        ImGui::BulletText("target %s and stop %s day moves (%s), %s",
                          fmt(odds::targetFor(kTimeframes[static_cast<size_t>(std::clamp(w.tfIndex, 0, 12))].seconds), 2).c_str(),
                          fmt(w.stopMoves, 2).c_str(), odds::stopName(w.stopMoves).c_str(),
                          w.pauseHours > 0 ? ("a market rests " + fmt(w.pauseHours, 0) + " h after a loss").c_str()
                                           : "no rest after a loss");
        ImGui::BulletText("%s on %s, at most %d trades at once", w.list.empty() ? ("the " + std::to_string(w.count) + " most traded USDT perpetuals").c_str()
                                                                               : w.list.c_str(),
                          kTimeframes[static_cast<size_t>(w.tfIndex)].label, w.maxTrades);
        ImGui::BulletText("%s%% of equity at risk per trade, leverage up to %dx", fmt(w.riskPct, 2).c_str(), w.maxLeverage);
        if (w.capsOn) {
            ImGui::BulletText("Open risk at most %s%% in total, %s%% on one side", fmt(w.maxTotalRiskPct, 2).c_str(),
                              fmt(w.maxSideRiskPct, 2).c_str());
            ImGui::BulletText("No new trades for the day after a %s%% loss", fmt(w.dailyLossPct, 2).c_str());
        } else {
            ImGui::TextColored(theme::v4(theme::kDown), "Caps are OFF: no limit on open risk and no daily loss limit.");
        }
        if (ImGui::Button("Start the Odds trader with real money", ImVec2(300, 0))) {
            startOddsWatch();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Start the Gainers trader with REAL money?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const auto& g = cfg_.autoTrade.gainers;
        ImGui::TextColored(theme::v4(theme::kDown), "The Gainers trader will trade your LIVE account by itself.");
        ImGui::TextWrapped(
            "Every coin whose +10%% chance reaches the level below is bought, until you stop it. Most of these trades lose a "
            "little (the median trade lost 2.6%% in tests); the few that become gainers pay for them, and some years lost overall. "
            "Only risk money you can afford to lose. Limits that apply:");
        ImGui::BulletText("buys at a +10%% chance of %s%% or more, stop %s day moves, trailing stop %s day moves, out after %d h",
                          fmt(g.minChance * 100, 0).c_str(), fmt(g.stopMoves, 2).c_str(), fmt(g.trailMoves, 2).c_str(), g.holdHours);
        ImGui::BulletText("%s, at most %d trades at once, a coin waits %s h before its next trade",
                          g.list.empty() ? ("the " + std::to_string(g.count) + " most traded USDT perpetuals").c_str() : g.list.c_str(),
                          g.maxTrades, fmt(g.pauseHours, 0).c_str());
        ImGui::BulletText("%s%% of equity at risk per trade, leverage up to %dx", fmt(g.riskPct, 2).c_str(), g.maxLeverage);
        if (g.capsOn) {
            ImGui::BulletText("Open risk at most %s%% in total, %s%% on one side", fmt(g.maxTotalRiskPct, 2).c_str(),
                              fmt(g.maxSideRiskPct, 2).c_str());
            ImGui::BulletText("No new trades for the day after a %s%% loss", fmt(g.dailyLossPct, 2).c_str());
        } else {
            ImGui::TextColored(theme::v4(theme::kDown), "Caps are OFF: no limit on open risk and no daily loss limit.");
        }
        if (ImGui::Button("Start the Gainers trader with real money", ImVec2(320, 0))) {
            startGainersWatch();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Start the Echo trader with REAL money?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const auto& e = cfg_.echo;
        ImGui::TextColored(theme::v4(theme::kDown), "The Echo trader will trade your LIVE account by itself.");
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34);
        ImGui::TextWrapped(
            "It opens long and short positions on %s at once, up to %s times its budget in total, with no stops, and moves "
            "them once a day. In echobot's replay it fell 54%% from a high in 2025-26 and lost 63%% in one day in March 2020%s. Only "
            "risk money you can afford to lose.",
            e.flow ? "40 to 50 coins" : ("up to " + std::to_string(e.topN) + " coins").c_str(), fmt(e.maxGross, 0).c_str(),
            e.flow ? "; with order flow its worst fall was 45%" : "");
        ImGui::PopTextWrapPos();
        ImGui::BulletText("budget %s USDT; it sizes on that plus what it made or lost", fmt(e.budget, 2).c_str());
        ImGui::BulletText("%s%% target volatility, rebalanced every day at 00:%02d UTC, leverage %dx on its markets",
                          fmt(e.targetVol * 100, 0).c_str(), e.rebalanceMinute, e.leverage);
        if (ImGui::Button("Start the Echo trader with real money", ImVec2(320, 0))) {
            startEcho();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Confirm LIVE order", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const auto& o = pendingOrder_;
        const Instrument* ins = tradeInstrument(o.symbol);
        int pd = ins ? decimalsOf(ins->tickSizeStr) : 2;
        ImGui::TextColored(theme::v4(theme::kDown), "Real-money order on Bybit");
        ImGui::Text("%s %s %s %s", o.type == OrderType::Market ? "MARKET" : "LIMIT", sideApi(o.side),
                    fmt(o.qty, 6).c_str(), o.symbol.c_str());
        if (o.type == OrderType::Limit) ImGui::Text("Price: %s", fmt(o.price, pd).c_str());
        if (o.leverage > 0) ImGui::Text("Leverage: %dx", o.leverage);
        ImGui::Text("Stop-loss: %s   Take-profit: %s", o.stopLoss > 0 ? fmt(o.stopLoss, pd).c_str() : "none",
                    o.takeProfit > 0 ? fmt(o.takeProfit, pd).c_str() : "none");
        if (o.reduceOnly) ImGui::Text("Reduce-only");
        ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(o.side == Side::Buy ? theme::kUp : theme::kDown));
        if (ImGui::Button("Send order", ImVec2(160, 0))) {
            OrderRequest req = pendingOrder_;
            ImGui::CloseCurrentPopup();
            auto b = broker_;
            const Instrument* i2 = tradeInstrument(req.symbol);
            if (i2) {
                Instrument insCopy = *i2;
                form_.message = "sending...";
                exec_.post([this, b, req, insCopy] {
                    ActionResult r = b->placeOrder(req, insCopy);
                    b->refresh();
                    postToMain([this, r] {
                        form_.message = r.message;
                        form_.messageOk = r.ok;
                    });
                });
            }
        }
        ImGui::PopStyleColor();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Stop everything?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("This stops the autopilot, cancels every open order and closes every");
        ImGui::Text("position at market on the %s account.", envLabel(cfg_.env));
        ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(theme::kDown));
        if (ImGui::Button("Stop & close all", ImVec2(180, 0))) {
            panicCloseAll();
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Reset paper account?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Close all paper positions, clear history and set the balance to %s USDT?",
                    fmt(resetBalance_, 2).c_str());
        if (ImGui::Button("Reset", ImVec2(140, 0))) {
            if (resetBalance_ < 1) resetBalance_ = 1;
            if (cfg_.env == TradeEnv::Paper) autopilot_.disable("paper account reset");
            paper_->reset(resetBalance_);
            cfg_.paperStartBalance = resetBalance_;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Edit stops", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const Instrument* ins = tradeInstrument(stopsSymbol_);
        int pd = ins ? decimalsOf(ins->tickSizeStr) : 2;
        char f[16];
        std::snprintf(f, sizeof(f), "%%.%df", pd);
        ImGui::Text("%s", stopsSymbol_.c_str());
        ImGui::SetNextItemWidth(200);
        ImGui::InputDouble("Stop-loss (0 = none)", &stopsSl_, 0, 0, f);
        ImGui::SetNextItemWidth(200);
        ImGui::InputDouble("Take-profit (0 = none)", &stopsTp_, 0, 0, f);
        if (ImGui::Button("Apply", ImVec2(140, 0))) {
            setStops(stopsSymbol_, stopsSl_, stopsTp_);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

}  // namespace cw
