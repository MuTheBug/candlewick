# Candlewick

A native desktop charting and trading terminal for **Bybit**, written in C++20,
with **Claude** (through the Claude Code CLI) built in for chart analysis and an
optional, risk-limited **autopilot**.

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

**Claude**
- **Ask Claude**: sends the chart (recent candles, key indicators, your own indicators and,
  optionally, your position) and gets back trend, levels, momentum and bull/bear scenarios.
  You can add a question. Answers are kept in the app and appended to `analyses.md`.
- **Claude strategy**: sends everything on screen (candles, indicators, live order book, recent
  trades, funding, your position) and gets back a rule-based strategy for this market, written for
  learners, with 3-6 past example trades **drawn on the chart** like position tools (entry, stop
  zone, target zone, exit), the key levels, the setup right now and suggested indicators.
  Candlewick re-checks every example against the real candles (was the entry price traded, which
  came first, stop or target) and shows the real result next to Claude's claim. One click adds the
  suggested indicators or copies the rules into the autopilot's strategy notes. Results are kept in
  `claude_history.json` across restarts.
- **Autopilot**: on each candle close (or every N minutes) Claude returns one structured decision:
  `hold`, `open_long`, `open_short`, `close` or `update_stops`, with size, leverage, stops,
  confidence and reasoning. Candlewick's **risk manager** then approves, shrinks or rejects it.

## How the autopilot is kept on a leash

Claude never talks to Bybit. It runs as `claude -p` with **every tool disabled**
(`--tools ""`), in `--safe-mode`, in an empty working directory, and can only reply
with JSON that must match a schema. Everything after that is ordinary C++ you can read
in [`src/trading/risk.cpp`](src/trading/risk.cpp):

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
stops on the wrong side of the price, switches off after three failed Claude calls in a row,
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
./build/candlewick --check               # test the Bybit connection and find the Claude CLI
./build/candlewick --decide ETHUSDT 4h   # dry run: what would the autopilot do right now?
```

`--decide` fetches live data, asks Claude for a decision with your configured model, risk
limits and strategy notes, and prints the decision and the risk manager's verdict. It never
places an order.

## Setting up Claude

Install [Claude Code](https://claude.com/claude-code) and log in once (`claude` in a terminal).
Candlewick finds the `claude` binary on your `PATH` (or in `~/.local/bin`); you can set
the path, model and effort under **Settings → Claude**, and use **Test Claude** to check it.
Each analysis or autopilot run is one `claude -p` call billed to your Claude account or API key
like any other Claude Code use.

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
  ai/          Claude CLI runner, prompt builder, autopilot
  app/         UI: chart renderer, panels, settings, theme
tests/         unit tests (indicators, signing, parsing, paper broker, risk, CLI runner)
third_party/   Dear ImGui 1.93.0, ImPlot 1.1, nlohmann/json 3.12.0 (MIT)
```

Network calls run on worker threads and post results back to the UI thread, so the
interface never blocks. The paper simulator does not model funding payments or slippage.

## License

No license has been chosen yet. Third-party code in `third_party/` keeps its own MIT licenses.
