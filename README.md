# Candlewick

A native desktop charting and trading terminal for **Bybit**, written in C++20,
with an AI of your choice built in: **Claude** (through the Claude Code CLI) or any
**OpenAI-compatible API** such as Qwen on Alibaba Cloud Model Studio. It includes a
**Strategy Lab** that backtests strategies, lets the AI propose better ones and trades the
best one, plus an optional, risk-limited AI **autopilot**.

> **Read this first.** Candlewick can place real orders with real money. Crypto
> futures are leveraged and volatile, and an AI model cannot predict markets
> reliably: it can be wrong many times in a row. Start in **Paper** mode, then
> Bybit **Demo** or **Testnet**. If you ever use **Live**, use an API key with
> trading permission only (never withdrawals), restrict it to your IP, and only
> risk money you can afford to lose. This software comes with no warranty.

## Features

**Charts**
- Every Bybit market: Spot, USDT perpetuals and inverse contracts, with symbol search.
- All 13 Bybit timeframes: 1m, 3m, 5m, 15m, 30m, 1h, 2h, 4h, 6h, 12h, 1D, 1W, 1M.
- Ten chart types: candles, hollow candles, volume candles (body width follows volume), Heikin Ashi,
  Renko (ATR or fixed box size, set with **Box...**), OHLC bars, line, step line, area, baseline.
  In Renko mode the time axis is replaced by one slot per brick, and indicators are computed on the bricks.
- Live updates over Bybit's WebSocket; older history loads automatically as you scroll left.
- Navigation like TradingView: drag to pan, wheel or touchpad scroll to zoom around the cursor,
  horizontal swipe or Shift+wheel to pan, drag or scroll the price axis to scale prices
  (double-click it or press the **Auto** chip to auto-scale again), arrow keys and +/- to pan and
  zoom, End or **Latest >>** to jump to the newest bar, double-click to reset. Crosshair with OHLC
  readout and resizable indicator panes.
- Volume overlay, order book, recent trades, watchlist with 24h change.
- Your positions, stop-loss / take-profit, liquidation estimate, open orders and fills drawn on the chart.
- A **Show...** menu hides anything you do not want to see: volume, legend, grid, crosshair, last
  price, each indicator, positions, fills, AI drawings and backtest trades, or **Clean chart** in
  one click.

**22 indicators** (all parameters editable, any number of copies)
- On the price chart: SMA, EMA, WMA, Hull MA, VWAP (daily), Bollinger Bands, Keltner Channels,
  Donchian Channels, Supertrend, Parabolic SAR, Ichimoku Cloud.
- In their own pane: Volume, RSI, MACD, Stochastic, Stochastic RSI, ATR, ADX/DMI, CCI, OBV,
  Money Flow Index, Williams %R.

**Trading** (USDT perpetuals, one-way position mode)
- **Paper**: a local simulator with a starting balance you choose. Market and limit orders,
  leverage, stop-loss / take-profit, taker/maker fees, cross-margin liquidation. Saved between runs.
- **Bybit Demo** (`api-demo.bybit.com`), **Testnet** (`api-testnet.bybit.com`) and **Live** with your API keys.
- Order form with size in USDT or coins, % of available margin, leverage, SL/TP presets, reduce-only,
  and an estimate of margin, fees and loss at stop. Live orders ask for confirmation (can be turned off).
- Positions, open orders and trade history tables; close, cancel and edit stops in place.
- "Stop all" button: stops the autopilot, cancels orders and closes every position.

**Strategy Lab** (toolbar button)
- Backtests about 80 built-in strategy variants (moving-average crosses, trend pullbacks,
  Supertrend, Donchian breakouts, RSI and Bollinger reversals, MACD, failed breakouts...) on up to
  10,000 bars of the chart's symbol and timeframe, with fees and slippage.
- Optionally asks your AI, in 1 or 2 rounds, to design strategies that beat the best results. The
  AI writes them in a JSON rule format the engine runs, so its ideas are backtested exactly like
  the built-in ones. In round 2 it sees how its first ideas did and refines them.
- Honest ranking: the history is split into a training part (first 70%) and an unseen test part
  (last 30%). A strategy is **validated** only if it made money in both with enough trades, and the
  ranking uses the weaker of the two periods, so a lucky fit to the past does not win.
- For the selected strategy: plain-language rules, train/test statistics, equity curve against buy
  and hold, the trade list, and every backtest trade drawn on the chart.
- **Trade it**: runs the chosen strategy on the chart's symbol on Paper, Demo, Testnet or Live. The
  same rules are checked on every closed bar (no AI call per bar), and every entry goes through the
  risk manager below. Live needs a typed confirmation.
- The backtester reads signals on closed bars and fills at the next bar's open, so it never uses
  future data. When one bar touches both the stop and the target, it counts the stop.

**Auto Trader** (toolbar button, or `--auto` in a terminal)
- Scans the most liquid USDT perpetuals (crypto only by default; or your own list), backtests every
  built-in strategy on each pair and keeps the validated ones.
- Optionally the AI reviews the whole scan together with the latest **news** (CoinDesk,
  Cointelegraph, Decrypt and Bybit's own listing / delisting / maintenance announcements). It can
  skip pairs, weight them and propose better rules, which are backtested too. Result: a ranked list
  of pairs to trade (**Scan now** shows it without trading).
- Trades the best pairs at once and rescans every N hours, rotating pairs. Three modes:
  - **Rules**: each pair's backtested rules decide every trade. No AI while trading.
  - **Rules + AI check**: the rules find the trades; the AI looks at each signal with the chart and
    the news first and may skip or shrink it.
  - **AI decides**: the AI decides for each pair on every bar close, guided by that pair's
    backtested rules and the news.
- Sizing from your real balance: every loop reads the account (equity, positions). Risk per trade is
  a fraction of the Kelly size from the pair's backtest (1/4, 1/2 or full Kelly), always capped by
  your max risk per trade, by the max open risk across all pairs and by the max position size; it
  uses only as much leverage as a position needs, up to your max. After the daily loss limit it
  opens nothing new until 00:00 UTC. Every order goes through the same risk manager as the autopilot.
  No sizing method guarantees profit: full Kelly maximises growth only if the backtest edge is real,
  and it is usually smaller live, so the default is 1/4 Kelly.

**AI** (Claude or your own provider)
- **Ask**: sends the chart (recent candles, key indicators, your own indicators and,
  optionally, your position) and gets back trend, levels, momentum and bull/bear scenarios.
  You can add a question. Answers are kept in the app and appended to `analyses.md`.
- **Suggest strategy + examples** (AI tab): sends everything on screen (candles, indicators, live order book, recent
  trades, funding, your position) and gets back a rule-based strategy for this market, written for
  learners, with 3-6 past example trades **drawn on the chart** like position tools (entry, stop
  zone, target zone, exit), the key levels, the setup right now and suggested indicators.
  Candlewick re-checks every example against the real candles (was the entry price traded, which
  came first, stop or target) and shows the real result next to the AI's claim. One click adds the
  suggested indicators or copies the rules into the autopilot's strategy notes. Results are kept in
  `claude_history.json` across restarts.
- **Autopilot**: on each candle close (or every N minutes) the AI returns one structured decision:
  `hold`, `open_long`, `open_short`, `close` or `update_stops`, with size, leverage, stops,
  confidence and reasoning. Candlewick's **risk manager** then approves, shrinks or rejects it.

## How the autopilot is kept on a leash

The AI never talks to Bybit. Claude runs as `claude -p` with **every tool disabled**
(`--tools ""`), in `--safe-mode`, in an empty working directory; API providers only receive
a chat request. Either way the AI can only reply with JSON that must match a schema.
Everything after that is ordinary C++ you can read in
[`src/trading/risk.cpp`](src/trading/risk.cpp). The same limits apply to strategies started
from the Strategy Lab:

| Rule | Default |
|---|---|
| Max position size | 500 USDT |
| Max leverage | 3x |
| Max loss at the stop per trade | 1% of equity (size is reduced to fit) |
| Stop-loss required on every new position | yes |
| Minimum reward/risk | 1.0 |
| Minimum confidence | 0.6 |
| Max new trades per day | 6 |
| Daily loss limit | 3%, then the autopilot switches itself off |

It also refuses to pyramid or flip (an opposite position must be closed first), refuses
stops on the wrong side of the price, switches off after three failed AI calls in a row,
and stops if you change the chart's symbol or timeframe. On a Live account you must type the
symbol to arm it, and the app always starts in Paper mode. Every decision, risk verdict and
execution result is written to `journal.jsonl`.

## Building

Requirements: a C++20 compiler (GCC 11+ or Clang 14+), `pkg-config`, **SDL3**, **libcurl ≥ 8.11**
built with WebSocket support (`curl --version` lists `ws wss`), **OpenSSL**, and OpenGL 3.
Dear ImGui, ImPlot and nlohmann/json are vendored in `third_party/`.

```sh
# Arch Linux
sudo pacman -S --needed base-devel sdl3 curl openssl mesa
# Debian / Ubuntu (24.10+ for SDL3)
sudo apt install build-essential pkg-config libsdl3-dev libcurl4-openssl-dev libssl-dev libgl-dev
```

Then either:

```sh
make -j"$(nproc)"     # builds build/candlewick and build/candlewick_tests
make test             # runs the unit tests (no network needed)
./build/candlewick
```

or with CMake:

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build
```

Command-line helpers (no window):

```sh
./build/candlewick --check                     # test the Bybit connection and find the Claude CLI
./build/candlewick --backtest BTCUSDT 1h 3000  # Strategy Lab leaderboard (add 1 for an AI round)
./build/candlewick --decide ETHUSDT 4h         # dry run: what would the autopilot do right now?
./build/candlewick --scan --tf 1h --pairs 3    # suggest the best pairs to trade (no trading)
./build/candlewick --auto --env paper --mode rules --tf 1h --pairs 3   # trade until Ctrl+C
```

`--auto` keeps running and does everything by itself: scan, backtest, pick, trade, rescan. Its
options (`candlewick --help`) default to the Auto Trader settings saved by the app:
`--env paper|demo|testnet|live`, `--mode rules|ai-check|ai`, `--tf 15m..1D`, `--pairs`,
`--universe`, `--min-turnover`, `--symbols BTCUSDT,ETHUSDT`, `--no-news`, `--no-ai-scan`,
`--include-tradfi`, `--rescan HOURS`, `--sizing conservative|balanced|aggressive`, `--risk`,
`--leverage`, `--daily-loss`, `--total-risk`, `--balance` (paper). Paper trading from the terminal
uses its own account file, `paper_auto.json`. Ctrl+C stops it; open positions keep their stop-loss
and take-profit on the exchange. For `--env live` it asks you to type `LIVE`; when it runs without a
terminal (for example as a service) it refuses unless you add `--yes-live`.

To keep it running after you log out, use `tmux`/`screen`, or a systemd user service such as
`~/.config/systemd/user/candlewick.service`:

```ini
[Unit]
Description=Candlewick auto trader
After=network-online.target

[Service]
ExecStart=%h/Desktop/candlewick/build/candlewick --auto --env paper --mode rules --tf 1h
Restart=on-failure
RestartSec=60

[Install]
WantedBy=default.target
```

then `systemctl --user enable --now candlewick` and `journalctl --user -u candlewick -f` to watch it.

`--decide` fetches live data, asks the AI for a decision with your configured model, risk
limits and strategy notes, and prints the decision and the risk manager's verdict. It never
places an order.

## Choosing the AI

Open **Settings → AI** and pick one:

- **Claude**: install [Claude Code](https://claude.com/claude-code) and log in once (`claude` in a
  terminal). Candlewick finds the `claude` binary on your `PATH` (or in `~/.local/bin`). Each
  request is one `claude -p` call billed to your Claude account like any other Claude Code use.
- **Your own AI**: any OpenAI-compatible chat completions API. Presets fill in the base URL:
  - Qwen, Alibaba Cloud Model Studio **Token Plan, Singapore**:
    `https://token-plan.ap-southeast-1.maas.aliyuncs.com/compatible-mode/v1`
    (Token Plan keys start with `sk-sp-` and only work with this URL)
  - Qwen, Model Studio pay-as-you-go, Singapore: `https://dashscope-intl.aliyuncs.com/compatible-mode/v1`
  - DeepSeek, OpenRouter, or a local Ollama / LM Studio server

  Enter the model name exactly as your provider's console shows it, paste the API key and press
  **Test**: it checks that a valid JSON reply comes back. The key is kept in memory, or in
  `~/.config/candlewick/keys.json` (0600) if you tick *Remember*; `CANDLEWICK_AI_API_KEY` or
  `DASHSCOPE_API_KEY` in the environment also work. If your provider rejects `response_format`,
  set *Structured replies* to "Ask in the prompt only". *Extra JSON* is merged into every request
  (for example `{"temperature": 0.3}`).

## Setting up Bybit keys

1. Create an API key: bybit.com → Account → API (for Demo Trading, switch to demo mode first;
   for testnet use testnet.bybit.com).
2. Give it **Contract → Orders/Positions** permission. Do **not** enable withdrawals.
3. In Candlewick: **Settings → Trading → Bybit API keys**, choose the environment, paste key and
   secret, and press **Save keys**, then **Test connection**.

Keys are kept in memory unless you tick *Remember on this computer*; then they are written to
`~/.config/candlewick/keys.json` with `0600` permissions (not encrypted). You can instead set
environment variables, which take priority and are never written to disk:

```sh
export CANDLEWICK_LIVE_API_KEY=...    CANDLEWICK_LIVE_API_SECRET=...
export CANDLEWICK_TESTNET_API_KEY=... CANDLEWICK_TESTNET_API_SECRET=...
export CANDLEWICK_DEMO_API_KEY=...    CANDLEWICK_DEMO_API_SECRET=...
```

Your Bybit account must be a Unified Trading Account using one-way position mode (the default).

## Files

| Path | Contents |
|---|---|
| `~/.config/candlewick/config.json` | Settings, indicators, watchlist, risk limits |
| `~/.config/candlewick/keys.json` | API keys, only if you chose to remember them |
| `~/.local/share/candlewick/paper_account.json` | Paper balance, positions, history |
| `~/.local/share/candlewick/paper_auto.json` | Paper account used by `--auto` in the terminal |
| `~/.local/share/candlewick/journal.jsonl` | Every autopilot decision and outcome |
| `~/.local/share/candlewick/analyses.md` | Every Claude analysis and strategy (readable text) |
| `~/.local/share/candlewick/claude_history.json` | Claude results reopened by the app |
| `~/.local/share/candlewick/candlewick.log` | Application log |

## Code layout

```
src/
  core/        small utilities, logging, worker threads
  net/         libcurl HTTP + WebSocket client, HMAC-SHA256 signing
  bybit/       Bybit V5 REST client and JSON parsers
  market/      candle history, live stream, order book, tickers
  indicators/  indicator math and the indicator registry
  trading/     Broker interface, paper simulator, Bybit broker, risk manager
  ai/          Claude CLI runner, OpenAI-compatible client, prompts, autopilot, AI strategies
  backtest/    strategy rule format, backtest engine, built-in library, Strategy Lab, runner, scanner
  auto/        Auto Trader (multi-pair scanning and trading, used by the window and --auto)
  news/        RSS and Bybit announcement news for the AI
  app/         UI: chart renderer, panels, settings, theme
tests/         unit tests (indicators, signing, parsing, paper broker, risk, CLI runner)
third_party/   Dear ImGui 1.93.0, ImPlot 1.1, nlohmann/json 3.12.0 (MIT)
```

Network calls run on worker threads and post results back to the UI thread, so the
interface never blocks. The paper simulator does not model funding payments or slippage.

## License

No license has been chosen yet. Third-party code in `third_party/` keeps its own MIT licenses.
