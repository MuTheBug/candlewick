// Candlewick - a desktop crypto charting and trading terminal for Bybit,
// with Claude (via the Claude Code CLI) for analysis and an optional
// risk-limited autopilot.
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>
#include <implot.h>

#include <unistd.h>

#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>

#include "app/app.hpp"
#include "app/config.hpp"
#include "ai/claude_cli.hpp"
#include "ai/prompt.hpp"
#include "auto/auto_trader.hpp"
#include "auto/echo_trader.hpp"
#include "notify/notifier.hpp"
#include "backtest/lab.hpp"
#include "backtest/scanner.hpp"
#include "trading/bybit_broker.hpp"
#include "app/theme.hpp"
#include "bybit/rest.hpp"
#include "core/log.hpp"
#include "core/util.hpp"
#include "net/http.hpp"
#include "trading/paper_broker.hpp"
#include "trading/risk.hpp"

namespace {

constexpr const char* kVersion = "0.1.0";

// Headless smoke test: checks that Bybit market data and the Claude CLI are reachable.
int runCheck() {
    using namespace cw;
    std::printf("Candlewick %s connectivity check\n", kVersion);
    bybit::Rest rest(bybit::endpointsFor(TradeEnv::Paper).marketRest);
    std::string err;
    auto bars = rest.klines(Category::Linear, "BTCUSDT", "60", 0, 5, &err);
    if (bars.empty()) {
        std::printf("  Bybit market data: FAILED (%s)\n", err.c_str());
    } else {
        std::printf("  Bybit market data: OK - BTCUSDT 1h last close %s at %s UTC\n", fmt(bars.back().c, 2).c_str(),
                    fmtTime(bars.back().t, false).c_str());
    }
    auto ins = rest.instruments(Category::Linear, &err);
    std::printf("  Instruments (USDT perpetual): %zu%s\n", ins.size(), ins.empty() ? (" - " + err).c_str() : "");
    std::string claude = findClaude("claude");
    std::printf("  Claude CLI: %s\n", claude.empty() ? "NOT FOUND" : claude.c_str());
    return bars.empty() ? 1 : 0;
}

// ---- Terminal auto trading ----------------------------------------------------

std::atomic<bool> g_stopRequested{false};
extern "C" void onStopSignal(int) { g_stopRequested = true; }

struct AutoArgs {
    cw::TradeEnv env = cw::TradeEnv::Paper;
    double balance = 0;
    bool yesLive = false;
    bool scanOnly = false;
    bool resumePaused = false;
    bool resetHighWater = false;
    bool testAlert = false;
    std::string error;
};

// Applies --flags on top of the saved settings.
AutoArgs parseAutoArgs(int argc, char** argv, int from, cw::Config& cfg) {
    using namespace cw;
    AutoArgs a;
    auto& t = cfg.autoTrade;
    auto& l = cfg.autopilot.limits;
    for (int i = from; i < argc; ++i) {
        std::string k = argv[i];
        auto val = [&]() -> std::string {
            if (i + 1 >= argc) {
                a.error = k + " needs a value";
                return "";
            }
            return argv[++i];
        };
        if (k == "--env") {
            std::string v = toUpper(val());
            if (v == "PAPER") a.env = TradeEnv::Paper;
            else if (v == "DEMO") a.env = TradeEnv::Demo;
            else if (v == "TESTNET") a.env = TradeEnv::Testnet;
            else if (v == "LIVE") a.env = TradeEnv::Live;
            else a.error = "--env must be paper, demo, testnet or live";
        } else if (k == "--mode") {
            std::string v = val();
            if (v == "rules") t.mode = AutoMode::Rules;
            else if (v == "ai-check") t.mode = AutoMode::RulesAiCheck;
            else if (v == "ai") t.mode = AutoMode::AiDecides;
            else a.error = "--mode must be rules, ai-check or ai";
        } else if (k == "--tf") {
            std::string v = val();
            int found = -1;
            for (int j = 3; j <= 10; ++j)
                if (v == kTimeframes[static_cast<size_t>(j)].label) found = j;
            if (found < 0) a.error = "--tf must be one of 15m 30m 1h 2h 4h 6h 12h 1D";
            else {
                t.tfIndex = found;
                t.allTimeframes = false;  // one timeframe asked for
            }
        } else if (k == "--all-timeframes") {
            t.allTimeframes = true;
        } else if (k == "--all-rules") {
            t.rules = bt::ScanRules::All;
        } else if (k == "--trend-rules") {
            t.rules = bt::ScanRules::Trend;
        } else if (k == "--every-coin") {
            t.rules = bt::ScanRules::EveryCoin;
        } else if (k == "--tailor") {
            t.tailorPairs = std::clamp(std::atoi(val().c_str()), 0, 20);
            if (t.tailorPairs > 0) t.aiInScan = true;
        } else if (k == "--no-fill") {
            t.fillUniverse = false;
        } else if (k == "--candles-only") {
            t.searchHeikinAshi = t.searchRenko = t.searchVolume = t.searchPulse = false;
        } else if (k == "--no-renko") {
            t.searchRenko = false;
        } else if (k == "--no-heikin-ashi") {
            t.searchHeikinAshi = false;
        } else if (k == "--no-volume-candles") {
            t.searchVolume = false;
        } else if (k == "--no-pulse-candles") {
            t.searchPulse = false;
        } else if (k == "--pairs") t.pairs = std::clamp(std::atoi(val().c_str()), 1, 20);
        else if (k == "--universe") t.universe = std::clamp(std::atoi(val().c_str()), 1, 100);
        else if (k == "--bars") t.bars = std::clamp(std::atoi(val().c_str()), 1000, 20000);
        else if (k == "--min-turnover") t.minTurnoverMillions = std::max(0.0, std::atof(val().c_str()));
        else if (k == "--symbols") t.symbols = val();
        else if (k == "--rescan") t.rescanHours = std::clamp(std::atof(val().c_str()), 1.0, 720.0);
        else if (k == "--no-news") t.useNews = false;
        else if (k == "--include-tradfi") t.cryptoOnly = false;
        else if (k == "--no-ai-scan") t.aiInScan = false;
        else if (k == "--ai-scan") t.aiInScan = true;
        else if (k == "--sizing") {
            std::string v = val();
            t.sizing = v == "aggressive" ? 2 : v == "balanced" ? 1 : 0;
        } else if (k == "--risk") l.maxRiskPerTradePct = std::clamp(std::atof(val().c_str()), 0.05, 10.0);
        else if (k == "--leverage") l.maxLeverage = std::clamp(std::atoi(val().c_str()), 1, 50);
        else if (k == "--daily-loss") l.maxDailyLossPct = std::clamp(std::atof(val().c_str()), 0.1, 100.0);
        else if (k == "--total-risk") t.maxTotalRiskPct = std::clamp(std::atof(val().c_str()), 0.1, 50.0);
        else if (k == "--side-risk") t.maxSameSideRiskPct = std::clamp(std::atof(val().c_str()), 0.1, 50.0);
        else if (k == "--drawdown-stop") {
            t.ddStopPct = std::clamp(std::atof(val().c_str()), 1.0, 99.0);
            t.ddQuarterPct = std::min(t.ddQuarterPct, t.ddStopPct);
            t.ddHalfPct = std::min(t.ddHalfPct, t.ddQuarterPct);
        } else if (k == "--odds-watch") {
            t.watch.on = true;
            t.watch.count = std::clamp(std::atoi(val().c_str()), 1, 50);
            t.watch.list.clear();
        } else if (k == "--odds-watch-symbols") {
            t.watch.on = true;
            t.watch.list = val();
            if (oddswatch::parseList(t.watch.list).empty()) a.error = "--odds-watch-symbols needs symbols, like BTCUSDT,ETHUSDT";
        } else if (k == "--odds-watch-tf") {
            std::string v = val();
            int found = -1;
            for (int j = oddswatch::kMinTf; j <= oddswatch::kMaxTf; ++j)
                if (v == kTimeframes[static_cast<size_t>(j)].label) found = j;
            if (found < 0) a.error = "--odds-watch-tf must be one of 15m 30m 1h 2h 4h";
            else t.watch.tfIndex = found;
        } else if (k == "--odds-watch-trades") t.watch.maxTrades = std::clamp(std::atoi(val().c_str()), 1, 20);
        else if (k == "--odds-watch-risk") t.watch.riskPct = std::clamp(std::atof(val().c_str()), 0.05, 100.0);
        else if (k == "--odds-watch-stop") {
            const std::string v = val();
            if (v == "tight") t.watch.stopMoves = odds::kStopTight;
            else if (v == "medium") t.watch.stopMoves = odds::kStopMedium;
            else if (v == "wide") t.watch.stopMoves = odds::kStopWide;
            else a.error = "--odds-watch-stop must be tight (0.75 day moves), medium (1.0) or wide (1.5)";
        } else if (k == "--odds-watch-rest") t.watch.pauseHours = std::clamp(std::atof(val().c_str()), 0.0, 168.0);
        else if (k == "--no-odds-watch") t.watch.on = false;
        else if (k == "--gainers") {
            t.gainers.on = true;
            t.gainers.count = std::clamp(std::atoi(val().c_str()), 1, 100);
            t.gainers.list.clear();
        } else if (k == "--gainers-symbols") {
            t.gainers.on = true;
            t.gainers.list = val();
            if (oddswatch::parseList(t.gainers.list).empty()) a.error = "--gainers-symbols needs symbols, like SOLUSDT,DOGEUSDT";
        } else if (k == "--gainers-at") t.gainers.minChance = std::clamp(std::atof(val().c_str()), 5.0, 40.0) / 100.0;
        else if (k == "--gainers-trades") t.gainers.maxTrades = std::clamp(std::atoi(val().c_str()), 1, 20);
        else if (k == "--gainers-risk") t.gainers.riskPct = std::clamp(std::atof(val().c_str()), 0.05, 100.0);
        else if (k == "--gainers-stop") t.gainers.stopMoves = std::clamp(std::atof(val().c_str()), 0.5, 2.0);
        else if (k == "--gainers-trail") t.gainers.trailMoves = std::clamp(std::atof(val().c_str()), 0.0, 3.0);
        else if (k == "--gainers-hold") t.gainers.holdHours = std::clamp(std::atoi(val().c_str()), 1, 168);
        else if (k == "--gainers-wait") t.gainers.pauseHours = std::clamp(std::atof(val().c_str()), 0.0, 168.0);
        else if (k == "--no-gainers") t.gainers.on = false;
        else if (k == "--echo") {
            cfg.echo.on = true;
            cfg.echo.budget = std::clamp(std::atof(val().c_str()), 10.0, 1e9);
        } else if (k == "--no-echo") cfg.echo.on = false;
        else if (k == "--echo-flow") cfg.echo.flow = val() != "off";
        else if (k == "--no-scan") t.scanPairs = false;
        else if (k == "--no-watchdog") t.watchdog = false;
        else if (k == "--resume-paused") a.resumePaused = true;
        else if (k == "--reset-high-water") a.resetHighWater = true;
        else if (k == "--telegram-chat") cfg.alerts.telegramChatId = val();
        else if (k == "--test-alert") a.testAlert = true;
        else if (k == "--balance") a.balance = std::max(10.0, std::atof(val().c_str()));
        else if (k == "--yes-live") a.yesLive = true;
        else a.error = "unknown option " + k;
        if (!a.error.empty()) break;
    }
    return a;
}

void printScan(const cw::bt::ScanResult& r, const std::string& ai) {
    using namespace cw;
    for (const auto& w : r.warnings) std::printf("note: %s\n", w.c_str());
    if (r.everyCoin) {
        std::printf("\n%-16s %16s %8s %12s   (the rule on its last %d days)\n", "coin", "M USDT a day", "trades", "R a trade", bt::kEveryCoinBars * 4 / 24);
        for (const auto& p : r.pairs) {
            const auto& all = p.best.result.all;
            std::printf("%-16s %16s %8d %+12.2f%s\n", p.symbol.c_str(), fmt(p.dayTurnover / 1e6, 0).c_str(), all.trades, all.avgR,
                        p.picked ? "" : ("   left out: " + p.skipReason).c_str());
        }
        std::printf("\n%zu coins to trade, %s%% risk a trade\n", r.picks.size(), r.pairs.empty() ? "-" : fmt(r.pairs.front().riskPct, 2).c_str());
        return;
    }
    std::printf("\n%-14s %-16s %-46s %6s %8s %6s %6s %8s %6s %6s\n", "pair", "tf / bars", "best strategy (development data)", "trades",
                "dev", "t", "luck", "holdout", "valid", "risk");
    for (const auto& p : r.pairs) {
        const auto& res = p.best.result;
        std::printf("%s%-13s %-16.16s %-46.46s %6d %+7.1f%% %6.2f %6.2f %+7.1f%% %6s %5.2f%%\n", p.picked ? "*" : " ", p.symbol.c_str(),
                    (std::string(kTimeframes[static_cast<size_t>(p.tfIndex)].label) + (p.source.plain() ? "" : " " + p.source.shortLabel())).c_str(), (std::string(p.best.round > 0 ? "[AI] " : "") + p.best.spec.name).c_str(),
                    res.train.trades, res.train.netPct, res.train.tStat, res.luckThreshold, res.test.netPct,
                    res.validated ? "yes" : "no", p.riskPct);
        std::printf("               %s\n", res.verdict.c_str());
        if (!p.skipReason.empty()) std::printf("               not picked: %s\n", p.skipReason.c_str());
        if (!p.aiReason.empty())
            std::printf("               %s %s: %s\n", ai.c_str(), p.aiKeep ? "trade" : "skip", p.aiReason.substr(0, 160).c_str());
    }
    std::printf("\n* = picked to trade");
    if (!r.picks.empty()) {
        std::printf(":");
        for (const auto& s : r.picks) std::printf(" %s", s.c_str());
    }
    std::printf("\n");
    if (!r.aiNotes.empty()) std::printf("\n%s's notes:\n%s\n", ai.c_str(), r.aiNotes.c_str());
}

int runAuto(int argc, char** argv, int from, bool scanOnly) {
    using namespace cw;
    Config cfg = loadConfig();
    KeyStore keys = loadKeys();
    cfg.aiApiKey = keys.aiKey;
    cfg.telegramToken = keys.telegramToken;
    AutoArgs args = parseAutoArgs(argc, argv, from, cfg);
    if (!args.error.empty()) {
        std::fprintf(stderr, "%s\n", args.error.c_str());
        return 2;
    }
    const auto& t = cfg.autoTrade;
    const auto& l = cfg.autopilot.limits;
    std::printf("Candlewick %s\n", scanOnly ? "pair scan" : ("auto trader on " + std::string(envLabel(args.env))).c_str());
    const std::string markets = t.symbols.empty() ? "top " + std::to_string(t.universe) + " pairs with turnover >= " + fmt(t.minTurnoverMillions, 0) + "M"
                                                  : "symbols " + t.symbols;
    if (t.rules == bt::ScanRules::EveryCoin)
        std::printf("  one rule on every coin, 4h: %s\n"
                    "    on %s%s, %s%% risk a trade\n"
                    "    (--trend-rules or --all-rules make a scan pick the pairs instead)\n",
                    bt::kHiLoStrategy, t.symbols.empty() ? ("the " + std::to_string(t.universe) + " most traded coins of the last 30 days").c_str() : markets.c_str(),
                    t.cryptoOnly ? " (crypto only)" : "", fmt(l.maxRiskPerTradePct, 2).c_str());
    else
        std::printf("  timeframe %s, %s%s, %d pairs, news %s, AI %s (%s)\n",
                    t.allTimeframes ? (t.rules == bt::ScanRules::Trend ? "4h and 1D (each pair on its best)" : "30m-12h (each pair on its best)")
                                    : kTimeframes[static_cast<size_t>(t.tfIndex)].label,
                    markets.c_str(), t.cryptoOnly ? " (crypto only)" : "", t.pairs, t.useNews ? "on" : "off",
                    t.aiInScan || (!scanOnly && t.mode != AutoMode::Rules) ? "on" : "off", aiName(cfg).c_str());
    if (t.rules == bt::ScanRules::Trend)
        std::printf("  strategies searched: the trend rules on candles (EMA crosses, Supertrend, Donchian, Turtle;\n"
                    "    --all-rules searches everything, which did not pay in the walk-forward test)\n");
    else if (t.rules == bt::ScanRules::All)
        std::printf("  bars searched: candles%s%s%s%s\n", t.searchHeikinAshi ? ", Heikin-Ashi" : "", t.searchRenko ? ", Renko (box = ATR 14)" : "",
                    t.searchVolume ? ", volume candles (average candle volume)" : "",
                    t.searchPulse ? ", pulse candles (4 average candles of movement)" : "");
    if (!scanOnly) std::printf("  mode: %s\n", autoModeName(t.mode));
    if (scanOnly) {
        bt::ScanSettings s = scanSettingsFrom(cfg);
        std::string last;
        auto r = bt::runScan(bybit::endpointsFor(TradeEnv::Paper).marketRest, s, aiRequest(cfg), aiName(cfg), nullptr,
                             [&](const std::string& st, float) {
                                 if (st != last) std::fprintf(stderr, "  %s\n", (last = st).c_str());
                             });
        if (!r.error.empty()) {
            std::printf("%s\n", r.error.c_str());
            return 1;
        }
        printScan(r, aiName(cfg));
        return 0;
    }

    std::printf("  risk: max %s%% per trade (%s Kelly), max %s%% open across pairs (%s%% per side), max leverage %dx, daily loss stop %s%%\n",
                fmt(l.maxRiskPerTradePct, 2).c_str(), t.sizing == 2 ? "full" : t.sizing == 1 ? "1/2" : "1/4",
                fmt(t.maxTotalRiskPct, 2).c_str(), fmt(t.maxSameSideRiskPct, 2).c_str(), l.maxLeverage,
                fmt(l.maxDailyLossPct, 2).c_str());
    if (t.watch.on)
        std::printf("  Odds trader (separate): %s on %s, at most %d trades at once, %s%% risk each%s\n",
                    t.watch.list.empty() ? ("the " + std::to_string(t.watch.count) + " most traded USDT perpetuals").c_str()
                                         : t.watch.list.c_str(),
                    kTimeframes[static_cast<size_t>(t.watch.tfIndex)].label, t.watch.maxTrades, fmt(t.watch.riskPct, 2).c_str(),
                    t.scanPairs ? "" : " (no pair scanning)");
    else if (!t.scanPairs && !t.gainers.on)
        std::printf("  no pair scanning: only the strategies you pinned in the app\n");
    if (t.gainers.on)
        std::printf("  Gainers trader (separate): %s on 1h, buys at a +10%% chance of %s%%, stop %s / trailing %s day moves, out after %d h, "
                    "at most %d trades at once, %s%% risk each\n",
                    t.gainers.list.empty() ? ("the " + std::to_string(t.gainers.count) + " most traded USDT perpetuals").c_str()
                                           : t.gainers.list.c_str(),
                    fmt(t.gainers.minChance * 100, 0).c_str(), fmt(t.gainers.stopMoves, 2).c_str(), fmt(t.gainers.trailMoves, 2).c_str(),
                    t.gainers.holdHours, t.gainers.maxTrades, fmt(t.gainers.riskPct, 2).c_str());
    if (cfg.echo.on)
        std::printf("  Echo trader (separate): echobot's daily trend book%s on a budget of %s USDT (%s%% target volatility, %s, "
                    "rebalanced daily at 00:%02d UTC)\n",
                    cfg.echo.flow ? " and the order-flow book" : "", fmt(cfg.echo.budget, 2).c_str(), fmt(cfg.echo.targetVol * 100, 0).c_str(),
                    cfg.echo.flow ? "40 to 50 coins" : (std::to_string(cfg.echo.topN) + " coins").c_str(), cfg.echo.rebalanceMinute);
    std::printf("  drawdown from the high: risk x0.5 at %s%%, x0.25 at %s%%, no new trades at %s%%; watchdog %s; Telegram %s\n",
                fmt(t.ddHalfPct, 0).c_str(), fmt(t.ddQuarterPct, 0).c_str(), fmt(t.ddStopPct, 0).c_str(),
                t.watchdog ? "on" : "off",
                !cfg.telegramToken.empty() && !cfg.alerts.telegramChatId.empty() ? "on" : "off");
    std::shared_ptr<Broker> broker;
    if (args.env == TradeEnv::Paper) {
        auto paper = std::make_shared<PaperBroker>(dataDir() + "/paper_auto.json",
                                                   args.balance > 0 ? args.balance : cfg.paperStartBalance);
        if (args.balance > 0 && std::fabs(paper->startingBalance() - args.balance) > 1e-6) paper->reset(args.balance);
        broker = paper;
        std::printf("  paper account %s/paper_auto.json (start %s USDT)\n", dataDir().c_str(),
                    fmt(paper->startingBalance(), 2).c_str());
    } else {
        const auto& k = keys.keys[args.env];
        if (!k.valid()) {
            std::fprintf(stderr, "No %s API key. Save one in the app (Settings > Trading, tick Remember) or set "
                                 "CANDLEWICK_%s_API_KEY and CANDLEWICK_%s_API_SECRET.\n",
                         envLabel(args.env), toUpper(envKeyName(args.env)).c_str(), toUpper(envKeyName(args.env)).c_str());
            return 2;
        }
        broker = std::make_shared<BybitBroker>(args.env, k);
        broker->refresh();
        Account a = broker->account();
        if (!a.valid) {
            std::fprintf(stderr, "Could not read the %s account: %s\n", envLabel(args.env), a.error.c_str());
            return 1;
        }
        std::printf("  account: equity %s USDT, available %s USDT\n", fmt(a.equity, 2).c_str(), fmt(a.available, 2).c_str());
    }
    if (args.env == TradeEnv::Live) {
        std::printf("\n  !! LIVE: this trades REAL money on your Bybit account, by itself, until you stop it.\n"
                    "  !! Backtests do not guarantee profits and leverage magnifies losses.\n");
        if (!args.yesLive) {
            if (!isatty(0)) {
                std::fprintf(stderr, "Refusing to start LIVE without a terminal; add --yes-live if you really mean it.\n");
                return 2;
            }
            std::printf("  Press Enter to start, Ctrl+C to cancel: ");
            std::fflush(stdout);
            char line[64] = {0};
            if (!std::fgets(line, sizeof(line), stdin)) {
                std::printf("Not started.\n");
                return 1;
            }
        }
    }
    std::signal(SIGINT, onStopSignal);
    std::signal(SIGTERM, onStopSignal);
    if (args.testAlert) {
        Notifier n(cfg.telegramToken, cfg.alerts.telegramChatId);
        std::string err = n.sendNow("test alert from the terminal");
        std::printf("Telegram test: %s\n", err.empty() ? "sent" : err.c_str());
        if (!err.empty()) return 1;
    }
    auto claims = std::make_shared<SymbolClaims>();
    AutoTrader at(broker, bybit::endpointsFor(args.env).marketRest, cfg, TraderRole::Auto, claims);
    if (args.resumePaused) at.resumePair("*");
    if (args.resetHighWater) at.resetHighWater();
    at.setLogSink([](const std::string& line) {
        std::printf("%s\n", line.c_str());
        std::fflush(stdout);
    });
    // The Odds trader runs beside it, on its own.
    std::unique_ptr<AutoTrader> odds;
    if (t.watch.on) {
        odds = std::make_unique<AutoTrader>(broker, bybit::endpointsFor(args.env).marketRest, cfg, TraderRole::Odds, claims);
        odds->setLogSink([](const std::string& line) {
            std::printf("[odds] %s\n", line.c_str());
            std::fflush(stdout);
        });
    }
    // So does the Gainers trader.
    std::unique_ptr<AutoTrader> gainers;
    if (t.gainers.on) {
        gainers = std::make_unique<AutoTrader>(broker, bybit::endpointsFor(args.env).marketRest, cfg, TraderRole::Gainers, claims);
        gainers->setLogSink([](const std::string& line) {
            std::printf("[gainers] %s\n", line.c_str());
            std::fflush(stdout);
        });
    }
    // And the Echo trader.
    std::unique_ptr<EchoTrader> echoT;
    if (cfg.echo.on) {
        echoT = std::make_unique<EchoTrader>(broker, bybit::endpointsFor(args.env).marketRest, cfg, claims);
        echoT->setLogSink([](const std::string& line) {
            std::printf("[echo] %s\n", line.c_str());
            std::fflush(stdout);
        });
    }
    std::printf("Running. Press Ctrl+C to stop (positions keep their stop-loss / take-profit on the exchange).\n\n");
    if (t.scanPairs || (!t.watch.on && !t.gainers.on && !cfg.echo.on)) at.start();
    if (odds) odds->start();
    if (gainers) gainers->start();
    if (echoT) echoT->start();
    double lastReport = monoSeconds();
    while (!g_stopRequested && (at.running() || (odds && odds->running()) || (gainers && gainers->running()) || (echoT && echoT->running()))) {
        SDL_Delay(500);
        if (monoSeconds() - lastReport > 900) {
            lastReport = monoSeconds();
            AutoStatus st = at.status();
            std::string pos;
            for (const auto& p : broker->positions())
                pos += " " + p.symbol + (p.size > 0 ? " long " : " short ") + (p.upnl >= 0 ? "+" : "") + fmt(p.upnl, 2);
            int paused = 0;
            for (const auto& s : st.slots) paused += s.paused ? 1 : 0;
            std::printf("%s  status: %s | equity %s | drawdown %s%% (risk x%s)%s | trades today %d | paused pairs %d | positions:%s\n",
                        fmtTime(nowSeconds(), true, true).c_str(), st.phase.c_str(), fmt(st.account.equity, 2).c_str(),
                        fmt(st.drawdownPct, 1).c_str(), fmt(st.riskScale, 2).c_str(), st.drawdownStop ? " STOPPED" : "",
                        st.tradesToday, paused, pos.empty() ? " none" : pos.c_str());
            std::fflush(stdout);
        }
    }
    std::printf("\nStopping...\n");
    at.stop();
    if (odds) odds->stop();
    if (gainers) gainers->stop();
    if (echoT) echoT->stop();
    return 0;
}

// Headless Strategy Lab: backtest the built-in strategies (and optionally the
// AI's proposals) and print the leaderboard. Never places an order.
int runBacktest(const std::string& symbol, const std::string& tfLabel, int bars, int rounds, const cw::bt::BarSource& source) {
    using namespace cw;
    Config cfg = loadConfig();
    {
        KeyStore ks = loadKeys();
        cfg.aiApiKey = ks.aiKey;
        cfg.telegramToken = ks.telegramToken;
    }
    int tf = -1;
    for (size_t i = 0; i < kTimeframes.size(); ++i)
        if (tfLabel == kTimeframes[i].label || tfLabel == kTimeframes[i].api) tf = static_cast<int>(i);
    if (tf < 0) {
        std::fprintf(stderr, "unknown timeframe '%s'\n", tfLabel.c_str());
        return 2;
    }
    bt::LabRequest req;
    req.marketRest = bybit::endpointsFor(TradeEnv::Paper).marketRest;
    req.category = Category::Linear;
    req.symbol = symbol;
    req.tf = kTimeframes[static_cast<size_t>(tf)];
    req.bars = bars;
    req.aiRounds = rounds;
    req.source = source;
    req.ai = aiRequest(cfg);
    req.aiName = aiName(cfg);
    req.snapshot.symbol = symbol;
    req.snapshot.tf = req.tf;
    bybit::Rest rest(req.marketRest);
    std::string err;
    for (auto& ins : rest.instruments(Category::Linear, &err))
        if (ins.symbol == symbol) req.snapshot.ins = ins;
    bt::Lab lab;
    lab.start(req);
    std::string last;
    while (lab.busy()) {
        std::string st = lab.status();
        if (st != last) std::fprintf(stderr, "  %s\n", (last = st).c_str());
        SDL_Delay(100);
    }
    auto res = lab.take();
    if (!res) return 1;
    if (!res->error.empty()) {
        std::printf("%s\n", res->error.c_str());
        return 1;
    }
    for (const auto& w : res->warnings) std::printf("warning: %s\n", w.c_str());
    std::printf("%s %s: %zu bars %s .. %s UTC; buy & hold %+.1f%% (development %+.1f%%, holdout %+.1f%%)\n", symbol.c_str(),
                req.tf.label, res->candles.size(), fmtTime(res->candles.front().t, false).c_str(),
                fmtTime(res->candles.back().t, false).c_str(), res->buyHoldPct, res->buyHoldTrainPct, res->buyHoldTestPct);
    std::printf("%d built-in + %d AI strategies tested. Luck bar (shuffled prices): t=%.2f. Funding %s.\n",
                res->libraryCount, res->aiCount, res->luckThreshold, res->fundingIncluded ? "included" : "not available");
    if (!res->source.plain())
        std::printf("Signals read on %zu %s; orders fill at real prices.\n", res->signalBars, res->source.label().c_str());
    std::printf("Top 10, ranked on the development data only:\n");
    std::printf("  %-56s %6s %8s %6s %8s %7s  %s\n", "strategy", "trades", "dev", "t", "holdout", "maxDD", "checks");
    for (size_t i = 0; i < res->entries.size() && i < 10; ++i) {
        const auto& e = res->entries[i];
        std::printf("  %-56.56s %6d %+7.1f%% %6.2f %+7.1f%% %6.1f%%  %s\n", e.spec.name.c_str(), e.result.train.trades,
                    e.result.train.netPct, e.result.train.tStat, e.result.test.netPct, e.result.all.maxDrawdownPct,
                    e.result.verdict.c_str());
    }
    if (!res->aiNotes.empty()) std::printf("\n%s notes:\n%s\n", req.aiName.c_str(), res->aiNotes.c_str());
    if (res->aiTokens || res->aiCost > 0) std::printf("AI usage: $%.4f, %ld tokens\n", res->aiCost, res->aiTokens);
    return 0;
}

// Headless dry run of one autopilot cycle: fetch data, ask Claude, run the
// risk manager, print everything. Never places an order.
int runDecide(const std::string& symbol, const std::string& tfLabel) {
    using namespace cw;
    Config cfg = loadConfig();
    int tf = -1;
    for (size_t i = 0; i < kTimeframes.size(); ++i)
        if (tfLabel == kTimeframes[i].label || tfLabel == kTimeframes[i].api) tf = static_cast<int>(i);
    if (tf < 0) {
        std::fprintf(stderr, "unknown timeframe '%s' (use 1m 3m 5m 15m 30m 1h 2h 4h 6h 12h 1D 1W 1M)\n", tfLabel.c_str());
        return 2;
    }
    bybit::Rest rest(bybit::endpointsFor(TradeEnv::Paper).marketRest);
    std::string err;
    MarketSnapshot m;
    m.category = Category::Linear;
    m.symbol = symbol;
    m.tf = kTimeframes[static_cast<size_t>(tf)];
    m.candles = rest.klines(Category::Linear, symbol, m.tf.api, 0, 1000, &err);
    if (m.candles.size() < 60) {
        std::fprintf(stderr, "not enough candles for %s: %s\n", symbol.c_str(), err.c_str());
        return 1;
    }
    bool found = false;
    for (auto& ins : rest.instruments(Category::Linear, &err))
        if (ins.symbol == symbol) {
            m.ins = ins;
            found = true;
        }
    if (!found) {
        std::fprintf(stderr, "%s is not a trading USDT perpetual\n", symbol.c_str());
        return 1;
    }
    for (auto& t : rest.tickers(Category::Linear, &err))
        if (t.symbol == symbol) m.ticker = t;
    m.chartIndicators = cfg.chart.indicators;

    PaperBroker paper("", cfg.paperStartBalance);  // fresh, unsaved account
    paper.onPrice(symbol, m.ticker.last > 0 ? m.ticker.last : m.candles.back().c);
    AccountSnapshot a;
    a.env = TradeEnv::Paper;
    a.account = paper.account();

    {
        KeyStore ks = loadKeys();
        cfg.aiApiKey = ks.aiKey;
        cfg.telegramToken = ks.telegramToken;
    }
    ClaudeRequest req = aiRequest(cfg);
    req.systemPrompt = autopilotSystemPrompt();
    req.jsonSchema = decisionSchema();
    req.prompt = buildAutopilotPrompt(m, a, cfg.autopilot.limits, {}, cfg.claude.candlesInPrompt,
                                      cfg.claude.extraInstructions);
    std::printf("Dry run: %s %s, fresh paper account %s USDT, %s model %s, prompt %zu chars\nAsking...\n",
                symbol.c_str(), m.tf.label, fmt(a.account.equity, 2).c_str(), aiName(cfg).c_str(),
                req.model.empty() ? "(default)" : req.model.c_str(), req.prompt.size());
    ClaudeResult res = runClaude(req);
    if (!res.ok) {
        std::printf("AI request failed: %s\n", res.error.c_str());
        return 1;
    }
    std::printf("Answered in %.1f s (cost $%s, tokens %ld in / %ld out):\n%s\n", res.durationSec,
                fmt(res.costUsd, 4).c_str(), res.inputTokens, res.outputTokens, res.structured.dump(2).c_str());
    std::string perr;
    auto d = parseDecision(res.structured, &perr);
    if (!d) {
        std::printf("Unusable decision: %s\n", perr.c_str());
        return 1;
    }
    RiskContext ctx;
    ctx.price = m.ticker.last > 0 ? m.ticker.last : m.candles.back().c;
    ctx.ins = m.ins;
    ctx.account = a.account;
    ctx.dayStartEquity = a.account.equity;
    RiskVerdict v = evaluateDecision(*d, ctx, cfg.autopilot.limits);
    std::printf("Risk manager: %s - %s\n(dry run: no order was placed)\n", verdictName(v.kind), v.reason.c_str());
    return 0;
}

// Writes the current framebuffer as a binary PPM (used by --screenshot).
bool saveFramebuffer(const std::string& path, int w, int h) {
    std::vector<unsigned char> px(static_cast<size_t>(w) * h * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px.data());
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    std::fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = h - 1; y >= 0; --y) std::fwrite(px.data() + static_cast<size_t>(y) * w * 3, 1, static_cast<size_t>(w) * 3, f);
    std::fclose(f);
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    std::signal(SIGPIPE, SIG_IGN);  // a closed pipe to the Claude CLI must not kill the app
    std::string screenshotPath, devTab, devOpen, inputTest;
    bool autoStrategy = false, autoLab = false, autoScan = false;
    int winW = 0, winH = 0;  // dev: fixed window size instead of maximized
    int focusExample = -1;
    double screenshotAfter = 8.0;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--screenshot") && i + 1 < argc) {
            screenshotPath = argv[++i];
            continue;
        }
        if (!std::strcmp(argv[i], "--decide") && i + 1 < argc) {
            std::string sym = cw::toUpper(argv[i + 1]);
            std::string tf = i + 2 < argc ? argv[i + 2] : "1h";
            cw::httpGlobalInit();
            int rc = runDecide(sym, tf);
            cw::httpGlobalCleanup();
            return rc;
        }
        if (!std::strcmp(argv[i], "--input-test") && i + 1 < argc) {
            inputTest = argv[++i];  // file prefix for before/pan/zoom screenshots
            continue;
        }
        if (!std::strcmp(argv[i], "--focus-example") && i + 1 < argc) {
            focusExample = std::atoi(argv[++i]);  // dev: select example N of the latest saved strategy
            continue;
        }
        if (!std::strcmp(argv[i], "--window") && i + 1 < argc) {
            std::sscanf(argv[++i], "%dx%d", &winW, &winH);
            continue;
        }
        if (!std::strcmp(argv[i], "--auto-scan")) {
            autoScan = true;  // dev: open the Auto Trader and scan 5 pairs; --screenshot fires 3 s after
            continue;
        }
        if (!std::strcmp(argv[i], "--auto-lab")) {
            autoLab = true;  // dev: run the Strategy Lab once; --screenshot fires 3 s after it finishes
            continue;
        }
        if (!std::strcmp(argv[i], "--auto-strategy")) {
            autoStrategy = true;  // dev: ask for a strategy once data is in; --screenshot fires 3 s after the answer
            continue;
        }
        if (!std::strcmp(argv[i], "--auto") || !std::strcmp(argv[i], "--scan")) {
            bool scanOnly = !std::strcmp(argv[i], "--scan");
            cw::httpGlobalInit();
            cw::Log::get().setFile(cw::dataDir() + "/candlewick.log");
            int rc = runAuto(argc, argv, i + 1, scanOnly);
            cw::httpGlobalCleanup();
            return rc;
        }
        if (!std::strcmp(argv[i], "--backtest") && i + 2 < argc) {
            std::string sym = cw::toUpper(argv[i + 1]);
            std::string tf = argv[i + 2];
            int bars = 3000, rounds = 0;
            cw::bt::BarSource src;
            std::vector<std::string> nums;
            for (int k = i + 3; k < argc; ++k) {
                std::string a = argv[k];
                if (a == "--renko") {
                    src.kind = cw::bt::BarSource::Kind::Renko;
                    if (k + 1 < argc && argv[k + 1][0] != '-') src.renkoBox = std::atof(argv[++k]);  // 0 = ATR(14)
                } else if (a == "--heikin-ashi") {
                    src.kind = cw::bt::BarSource::Kind::HeikinAshi;
                } else if (a == "--volume-candles") {
                    src.kind = cw::bt::BarSource::Kind::Volume;
                    if (k + 1 < argc && argv[k + 1][0] != '-') src.barVolume = std::atof(argv[++k]);  // 0 = average
                } else if (a == "--pulse-candles") {
                    src.kind = cw::bt::BarSource::Kind::Pulse;  // 4 average candles of movement
                } else {
                    nums.push_back(a);
                }
            }
            if (!nums.empty()) bars = std::atoi(nums[0].c_str());
            if (nums.size() > 1) rounds = std::atoi(nums[1].c_str());
            cw::httpGlobalInit();
            int rc = runBacktest(sym, tf, std::max(300, bars), std::clamp(rounds, 0, 3), src);
            cw::httpGlobalCleanup();
            return rc;
        }
        if (!std::strcmp(argv[i], "--tab") && i + 1 < argc) {
            devTab = argv[++i];
            continue;
        }
        if (!std::strcmp(argv[i], "--open") && i + 1 < argc) {
            devOpen = argv[++i];
            continue;
        }
        if (!std::strcmp(argv[i], "--screenshot-after") && i + 1 < argc) {
            screenshotAfter = std::atof(argv[++i]);
            continue;
        }
        if (!std::strcmp(argv[i], "--version")) {
            std::printf("candlewick %s\n", kVersion);
            return 0;
        }
        if (!std::strcmp(argv[i], "--help") || !std::strcmp(argv[i], "-h")) {
            std::printf("usage: candlewick [options]\n"
                        "  --check                 test Bybit connectivity and find the Claude CLI, then exit\n"
                        "  --backtest SYMBOL TF [BARS] [AI_ROUNDS]\n"
                        "                          Strategy Lab without the window: backtest the built-in strategies\n"
                        "                          (and AI proposals if AI_ROUNDS > 0) and print the best;\n"
                        "                          add --renko [BOX] (0 or none = ATR 14), --heikin-ashi or\n"
                        "                          --volume-candles [VOLUME] (USDT per candle; 0 or none = average candle) or\n"
                        "                          --pulse-candles (each moves as much as 4 average candles)\n"
                        "                          to read signals on those bars, as the Strategy Lab does for such charts\n"
                        "  --scan [options]        backtest the most liquid pairs and suggest which to trade\n"
                        "  --auto [options]        trade automatically from the terminal until Ctrl+C\n"
                        "      --env paper|demo|testnet|live   --mode rules|ai-check|ai\n"
                        "      --every-coin (default: the Gann HiLo turn with the Ichimoku cloud on each of the --universe 20\n"
                        "      most traded coins, 4h, see docs/methods-study.md), or let a scan pick the pairs out of\n"
                        "      --trend-rules (the 55 trend rules, see docs/tuning-study.md) or --all-rules (every strategy,\n"
                        "      bar type and chart call, which did not pay)\n"
                        "      --all-timeframes (4h and 1D, each pair on its best; 30m-12h with --all-rules) or --tf 4h (one)\n"
                        "      --tailor 6 (AI designs strategies for the 6 most promising pairs; 0 = off) --no-fill\n"
                        "      --candles-only / --no-renko / --no-heikin-ashi / --no-volume-candles / --no-pulse-candles\n"
                        "                          (bar types searched; default: all five)\n"
                        "      --pairs 3 --universe 20 --min-turnover 50 --symbols BTCUSDT,ETHUSDT --bars 4000\n"
                        "      --no-news --no-ai-scan --include-tradfi --rescan 24 --sizing conservative|balanced|aggressive\n"
                        "      --risk 1 --leverage 3 --daily-loss 3 --total-risk 3 --side-risk 2 --drawdown-stop 20\n"
                        "      --balance 10000 (paper) --yes-live --no-watchdog --resume-paused --reset-high-water\n"
                        "      --odds-watch 10 (trade new Odds calls on the 10 most traded USDT perpetuals)\n"
                        "        or --odds-watch-symbols BTCUSDT,ETHUSDT; --odds-watch-tf 1h (15m-4h) --odds-watch-trades 3\n"
                        "        (open at once) --odds-watch-risk 0.5 (%% of equity at each stop); --no-odds-watch\n"
                        "        --odds-watch-stop tight|medium|wide (0.75, 1.0 or 1.5 day moves; default tight)\n"
                        "        --odds-watch-rest 48 (hours a market rests after a losing trade; 0: no rest)\n"
                        "      --gainers 30 (buy the Gainers radar's setups on the 30 most traded USDT perpetuals, 1h)\n"
                        "        or --gainers-symbols SOLUSDT,DOGEUSDT; --gainers-at 15 (%% chance of +10%% in 24 h to buy at)\n"
                        "        --gainers-trades 3 --gainers-risk 0.5 --gainers-stop 0.75 --gainers-trail 1.0 (day moves)\n"
                        "        --gainers-hold 24 (hours) --gainers-wait 48 (hours before a coin's next trade); --no-gainers\n"
                        "      --echo 200 (trade echobot's daily trend book with a budget of 200 USDT); --no-echo\n"
                        "        --echo-flow on|off (the order-flow book beside it, from Binance's daily volumes; default on)\n"
                        "      --no-scan (no pair scanning: the Odds watch and the strategies you pinned only)\n"
                        "      --telegram-chat ID --test-alert   (bot token: CANDLEWICK_TELEGRAM_TOKEN or the app's Alerts settings)\n"
                        "      (defaults come from the app's Auto Trader settings)\n"
                        "  --decide SYMBOL [TF]    dry-run one autopilot decision (e.g. --decide ETHUSDT 4h);\n"
                        "                          asks the AI and runs the risk checks, never places an order\n"
                        "  --version               print the version\n"
                        "Developer options (screenshots):\n"
                        "  --screenshot FILE.ppm [--screenshot-after SECONDS]\n"
                        "  --tab trade|claude|autopilot|book|watchlist   --open settings|indicators|auto\n"
                        "  --input-test PREFIX     scripted drag/zoom/swipe with screenshots\n"
                        "  --auto-strategy         ask the AI for a strategy once data is loaded\n"
                        "  --auto-lab / --auto-scan   run the Strategy Lab / a 5-pair scan once\n"
                        "  --window WxH            fixed window size instead of maximized\n");
            return 0;
        }
        if (!std::strcmp(argv[i], "--check")) {
            cw::httpGlobalInit();
            int rc = runCheck();
            cw::httpGlobalCleanup();
            return rc;
        }
    }

    cw::httpGlobalInit();
    cw::Log::get().setFile(cw::dataDir() + "/candlewick.log");

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 4);

    SDL_WindowFlags flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                            (winW > 0 ? 0 : SDL_WINDOW_MAXIMIZED);
    SDL_Window* window = SDL_CreateWindow("Candlewick", winW > 0 ? winW : 1440, winH > 0 ? winH : 900, flags);
    if (!window) {
        // Retry without multisampling (not every driver offers it).
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);
        window = SDL_CreateWindow("Candlewick", 1440, 900, flags);
    }
    if (!window) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GLContext gl = SDL_GL_CreateContext(window);
    if (!gl) {
        std::fprintf(stderr, "SDL_GL_CreateContext failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_MakeCurrent(window, gl);
    SDL_GL_SetSwapInterval(1);
    SDL_ShowWindow(window);
    // Where the OS already renders at high pixel density (Wayland, macOS) the
    // UI is scaled by the framebuffer; elsewhere (X11, Windows) scale it here.
    float density = SDL_GetWindowPixelDensity(window);
    float scale = SDL_GetWindowDisplayScale(window) / (density > 0 ? density : 1.0f);
    if (!(scale > 0.5f && scale < 4.0f)) scale = 1.0f;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    static std::string iniPath = cw::dataDir() + "/imgui.ini";
    io.IniFilename = iniPath.c_str();
    // Double-click in a chart resets the view (handled by the chart);
    // ImPlot's own "fit to data" moves to the middle button.
    ImPlot::GetInputMap().Fit = ImGuiMouseButton_Middle;
    // The chart handles the wheel itself (smooth touchpad zoom, price-axis
    // scaling), so ImPlot's fixed-step wheel zoom is switched off.
    ImPlot::GetInputMap().ZoomRate = 0.0f;

    cw::Config bootCfg = cw::loadConfig();
    cw::theme::Fonts fonts = cw::theme::setup(bootCfg.fontSize, scale);

    ImGui_ImplSDL3_InitForOpenGL(window, gl);
    ImGui_ImplOpenGL3_Init(nullptr);

    {
        cw::App app(window, fonts);
        app.devSetup(devTab, devOpen);
        if (focusExample >= 0) app.devFocusExample(focusExample);
        double strategyDoneAt = 0;
        bool done = false;
        double started = cw::monoSeconds();
        while (!done) {
            SDL_Event ev;
            while (SDL_PollEvent(&ev)) {
                ImGui_ImplSDL3_ProcessEvent(&ev);
                if (ev.type == SDL_EVENT_QUIT) done = true;
                if (ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && ev.window.windowID == SDL_GetWindowID(window))
                    done = true;
            }
            if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) {
                cw::MainThreadQueue::get().drain();
                SDL_Delay(50);
                continue;
            }
            // Developer input test: drag the chart left, then wheel-zoom, with
            // screenshots and the chart's x-range printed at each stage.
            double shotAt = -1;
            std::string shotName;
            if (!inputTest.empty()) {
                static int stage = 0;
                double t = cw::monoSeconds() - started;
                float cx = io.DisplaySize.x * 0.30f, cy = io.DisplaySize.y * 0.45f;
                auto report = [&](const char* what) {
                    auto [a, b] = app.chart().viewRange();
                    std::printf("%-7s x-range %.1f .. %.1f (span %.1f)  %.0f fps  renko box %.4f\n", what, a, b, b - a,
                                io.Framerate, app.chart().renkoBox());
                };
                if (stage == 0 && t > 9.0) { report("before"); shotAt = 0; shotName = "before"; io.AddMousePosEvent(cx, cy); stage = 1; }
                else if (stage == 1 && t > 9.3) { io.AddMouseButtonEvent(0, true); stage = 2; }
                else if (stage == 2 && t < 10.3) { io.AddMousePosEvent(cx + static_cast<float>(t - 9.3) * 250.0f, cy); }
                else if (stage == 2) { io.AddMouseButtonEvent(0, false); stage = 3; }
                else if (stage == 3 && t > 10.6) { report("drag"); shotAt = 0; shotName = "drag"; io.AddMousePosEvent(cx, cy); stage = 4; }
                else if (stage == 4 && t < 10.9) { io.AddMouseWheelEvent(0, 0.25f); }   // touchpad-like small steps
                else if (stage == 4 && t > 11.2) { report("wheel"); stage = 5; }
                else if (stage == 5 && t < 11.5) { io.AddMouseWheelEvent(0.5f, 0); }   // horizontal swipe
                else if (stage == 5 && t > 11.8) { report("swipe"); shotAt = 0; shotName = "swipe"; stage = 6; }
                else if (stage == 6) done = true;
            }
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplSDL3_NewFrame();
            ImGui::NewFrame();
            app.frame();
            if (autoScan) {
                app.devAutoScan();
                if (strategyDoneAt == 0 && app.devScanDone()) strategyDoneAt = cw::monoSeconds();
            }
            if (autoLab) {
                app.devAutoLab();
                if (strategyDoneAt == 0 && app.devLabDone()) strategyDoneAt = cw::monoSeconds();
            }
            if (autoStrategy) {
                app.devAutoStrategy();
                if (strategyDoneAt == 0 && app.devHasResult()) strategyDoneAt = cw::monoSeconds();
            }
            ImGui::Render();
            glViewport(0, 0, static_cast<int>(io.DisplaySize.x * io.DisplayFramebufferScale.x),
                       static_cast<int>(io.DisplaySize.y * io.DisplayFramebufferScale.y));
            glClearColor(0.05f, 0.06f, 0.08f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            if (shotAt == 0) {
                int fw = static_cast<int>(io.DisplaySize.x * io.DisplayFramebufferScale.x);
                int fh = static_cast<int>(io.DisplaySize.y * io.DisplayFramebufferScale.y);
                saveFramebuffer(inputTest + "_" + shotName + ".ppm", fw, fh);
            }
            bool shotDue = (autoStrategy || autoLab || autoScan) ? strategyDoneAt > 0 && cw::monoSeconds() - strategyDoneAt > 3.0
                                        : cw::monoSeconds() - started > screenshotAfter;
            if (!screenshotPath.empty() && shotDue) {
                int fw = static_cast<int>(io.DisplaySize.x * io.DisplayFramebufferScale.x);
                int fh = static_cast<int>(io.DisplaySize.y * io.DisplayFramebufferScale.y);
                std::printf("screenshot %s: %s\n", saveFramebuffer(screenshotPath, fw, fh) ? "saved" : "FAILED",
                            screenshotPath.c_str());
                done = true;
            }
            SDL_GL_SwapWindow(window);
        }
        app.shutdown();
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    SDL_GL_DestroyContext(gl);
    SDL_DestroyWindow(window);
    SDL_Quit();
    cw::httpGlobalCleanup();
    return 0;
}
