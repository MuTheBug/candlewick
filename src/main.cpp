// Candlewick - a desktop crypto charting and trading terminal for Bybit,
// with Claude (via the Claude Code CLI) for analysis and an optional
// risk-limited autopilot.
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>
#include <implot.h>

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

    ClaudeRequest req;
    req.cliPath = cfg.claude.cliPath;
    req.model = cfg.claude.model;
    req.effort = cfg.claude.effort;
    req.timeoutSec = cfg.claude.timeoutSec;
    req.maxBudgetUsd = cfg.claude.maxBudgetUsd;
    req.systemPrompt = autopilotSystemPrompt();
    req.jsonSchema = decisionSchema();
    req.prompt = buildAutopilotPrompt(m, a, cfg.autopilot.limits, {}, cfg.claude.candlesInPrompt,
                                      cfg.claude.extraInstructions);
    std::printf("Dry run: %s %s, fresh paper account %s USDT, model %s, prompt %zu chars\nAsking Claude...\n",
                symbol.c_str(), m.tf.label, fmt(a.account.equity, 2).c_str(),
                req.model.empty() ? "(default)" : req.model.c_str(), req.prompt.size());
    ClaudeResult res = runClaude(req);
    if (!res.ok) {
        std::printf("Claude failed: %s\n", res.error.c_str());
        return 1;
    }
    std::printf("Claude answered in %.1f s (cost $%s):\n%s\n", res.durationSec, fmt(res.costUsd, 4).c_str(),
                res.structured.dump(2).c_str());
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
    bool autoStrategy = false;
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
        if (!std::strcmp(argv[i], "--auto-strategy")) {
            autoStrategy = true;  // dev: ask for a strategy once data is in; --screenshot fires 3 s after the answer
            continue;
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
                        "  --decide SYMBOL [TF]    dry-run one autopilot decision (e.g. --decide ETHUSDT 4h);\n"
                        "                          asks Claude and runs the risk checks, never places an order\n"
                        "  --version               print the version\n"
                        "Developer options (screenshots):\n"
                        "  --screenshot FILE.ppm [--screenshot-after SECONDS]\n"
                        "  --tab trade|claude|autopilot|book|watchlist   --open settings|indicators\n"
                        "  --input-test PREFIX     scripted drag/zoom/swipe with screenshots\n"
                        "  --auto-strategy         ask Claude for a strategy once data is loaded\n");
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

    SDL_WindowFlags flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN |
                            SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_MAXIMIZED;
    SDL_Window* window = SDL_CreateWindow("Candlewick", 1440, 900, flags);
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
            bool shotDue = autoStrategy ? strategyDoneAt > 0 && cw::monoSeconds() - strategyDoneAt > 3.0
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
