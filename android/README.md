# Candlewick for Android

The Candlewick terminal on your phone: charts, trading, the Strategy Lab and the Auto Trader, with
the same C++ trading engine as the desktop app (backtester, luck checks, risk manager, paper and
Bybit brokers, watchdog) and a native Kotlin + Jetpack Compose interface designed for touch.

![The Pulse chart, how pulse candles work, the Proof chart, a strong signal's record, the Strategy Lab on pulse candles, auto-trading an AI strategy after its backtest](docs/screenshots.png)

<sub>Rendered by the screenshot test with simulated market data.</sub>

> **Read this first.** Candlewick can place real orders with real money. Crypto futures are
> leveraged and volatile, and no backtest or AI can predict markets. Start on **Paper**, then Bybit
> **Demo**. Use API keys with trading permission only (never withdrawals) and only risk money you can
> afford to lose. No warranty.

## What is in it

Five tabs at the bottom, settings behind the gear on the chart:

- **Chart**: every Bybit market, all 13 timeframes and the twelve chart types of the desktop app:
  **pulse candles** and the **Proof chart** (both below), candles, hollow candles, **volume candles**,
  Heikin Ashi, Renko, OHLC bars, line, step line, area and baseline. Volume candles are either time candles whose width follows volume, or
  **equal-volume candles** that close each time the same USDT volume has traded (the average candle
  volume, or an amount you set). All 22 indicators, your position with its stop, target and
  liquidation price drawn on the chart, backtest trades from the Lab and the AI's example trades.
  Drag to scroll (with fling), pinch to zoom, drag the price axis to stretch it, press and hold for a
  crosshair with the bar's prices, double-tap to go back to the latest bar. Older history loads as you
  scroll left; prices update live over Bybit's WebSocket.
- **Markets**: favourites, USDT perpetuals, spot and inverse markets with search and sorting by
  volume, gainers or losers. Tap a star to keep a market in Favourites.
- **Trade**: Paper, Bybit Demo, Testnet and Live accounts. An order ticket with market and limit
  orders, size in USDT with quick percentages, leverage, stop-loss and take-profit presets and the
  margin, fee and loss at the stop shown before you send. Positions with close and edit-stops,
  open orders, your fills and the live order book. Switching to Live, and starting trading with
  real money, is one tap on a clear red button in a confirmation (no typing); Live orders ask for
  confirmation too. **Stop everything** cancels all orders and closes all positions.
- **Lab** (Strategy Lab): backtests about 90 strategies on the chart's market and on the bars the
  chart shows (candles, Heikin-Ashi, Renko bricks, equal-volume or pulse candles), with fees, slippage and
  Bybit's real funding, and the same checks against luck as the desktop app: development periods,
  the luck bar from shuffled prices, nudged settings and the untouched holdout. Optional AI rounds
  propose more strategies. Each result shows its checks, equity curve against buy and hold, rules
  and trades; **Trade it** runs it on the chart's market through your risk limits.
- **Auto** (Auto Trader): scans the most liquid USDT perpetuals on 30m to 12h and on five kinds of
  bars (candles, Heikin-Ashi, Renko, **volume candles** and **pulse candles**; each can be switched off), keeps only
  validated strategies and trades the best pairs, with Kelly-based sizing, portfolio and drawdown
  limits, the watchdog and the three modes (Rules, Rules + AI check, AI decides). It keeps running
  with the screen off: a notification shows what it is doing and has a **Stop** button.
- **Ask AI** (on the chart): an analysis of the chart, or a strategy with past example trades that
  are checked against the real candles and can be drawn on the chart. A suggested strategy has an
  **Auto-trade this strategy** button (see below).

## Pulse candles

A new kind of candle: candles on the market's own clock. Pick **Pulse** in the chart-type menu (it
is first).

An ordinary candle lasts a fixed time, so a quiet night gives a row of meaningless dashes and a burst
of news is crammed into one giant candle. A pulse candle lasts a fixed amount of **price movement**
instead: it closes once the price has moved as much as 4 average candles (2 to 8 in the chart-type
menu). Quiet hours merge into one candle, busy hours unfold over several, and every candle carries
about the same weight, so shapes compare anywhere on the chart. A real candle's movement is its
high-low range plus any gap, so a candle that went up and back down moved too. Prices are exact: a
pulse candle is whole real candles merged, never split.

- **Solid or faint**: solid when the movement inside the candle went one way, faint when it went back
  and forth (its conviction).
- **Wide or narrow**: wide when it took more volume than usual to move the price, narrow when the
  price moved easily (its effort).
- **The forming candle** on the right has a bar under it that fills up; it closes at 100%.
- **Press and hold** a candle to see how many ordinary candles it merged, how long it took, its
  conviction and effort.
- **The strip above the chart** says how far one candle moves and whether moves on this market tend
  to continue or reverse from one candle to the next. That is counted on the market's own history
  and only claimed when the evidence is clear (2 standard errors over at least 50 candles).
- **How it works** explains all of this and compares the candles with ordinary candles on the same
  history: how even their sizes are and how often a freak move happens.

Measured on real histories (EURUSD hourly, Google, S&P 500 and Nasdaq daily) against ordinary
candles grouped to the same count: candle sizes vary about half as much, moves beyond 3 standard
deviations are 4 to 14 times rarer (close to what a bell curve gives), and calm and wild stretches
no longer cluster. The Strategy Lab backtests on pulse candles when the chart shows them, and the
Auto Trader searches them too; orders always fill at real prices. Conviction and effort describe a
candle; on their own they did not predict the next one in those tests.

## The Proof chart

A chart type that shows how much evidence there is behind what you see, so strong signals stand
out from noise. Pick **Proof** in the chart-type menu (second, after Pulse). Prices are never changed:

- **Candles** are the real ones, faded when they said little (small, quiet, inside the noise) and
  bold when they moved more than usual.
- **Fair value** is a smooth, low-lag line through the closes: green while the trend is up, red
  while it is down, gray when there is no trend. The **gray band** around it is the market's usual
  noise: a close inside it means little.
- **Signals** are triangles: five setups in each direction (breakout of the noise band, pullback to
  fair value in a trend, thrust candle, stretch back to fair value without a trend, trend start).
  Every time a setup fires it is paper-traded the same way (in at the next bar's open, stop 1.5 ATR,
  target 2R, out after 30 bars at most, fees and slippage charged). A signal is **strong** (solid)
  only when the same setup in the same direction had already won clearly on this market and
  timeframe before it fired. Only trades that had finished by then count, so the chart never looks
  ahead, and the score is shrunk so a few lucky trades are not enough. Hollow means promising: some
  evidence, not enough. The number next to it is its past win rate.
- **Tap a triangle** for its card: how often that setup won before, its average result after
  costs, its evidence score, and what it then did. A recent one has **Trade this signal**, which
  opens the order ticket with its stop-loss and take-profit filled in.
- **The record** at the top: what the strong signals the chart showed did afterwards on this market,
  compared with the **luck check**, the same chart on shuffled prices (the same candles in a random
  order, so no pattern in them is real). On random prices strong signals are rare; when the record
  does not beat luck, do not trust the signals on that market.
- **The cone** on the right: where the price is likely to be over the next 12 bars, 50% of the time
  inside the darker part and 90% inside the whole cone. It is calibrated on this market's own past
  misses, and **How it works** shows how often it actually held the price.
- A plain-words summary says what the market is doing now and what the last strong signal did.

The chart loads about 3,000 bars of history for its evidence. The Strategy Lab and the Auto Trader
can trade its strong signals too (**Proof chart strong signals** strategies, at three evidence
levels), with the same luck checks as every other strategy. Nothing predicts markets: a strong
signal is evidence from the past, not a promise.

## It remembers where you were

Close the app, swipe it away or restart the phone: it opens where you left off.

- The tab, and the screen that was open on it: the order ticket with its choices (market or limit,
  size, leverage, stop-loss and take-profit), Ask AI with your question, an AI strategy's backtest,
  settings or the symbol picker.
- The market, timeframe, chart type and indicators, and where each chart was scrolled and zoomed
  (per market, timeframe and chart type).
- The account you were on (Live included; without a Live key it opens on Paper).
- The Strategy Lab's settings and your idea, its last results (the best 30 in full: checks, equity
  curve, trades) and the one you were looking at. A Lab run that was still going when the app closed
  starts again by itself, once.
- The Auto Trader's last scan, the AI strategy you were backtesting, and trading that was running,
  which keeps going until you stop it (see below).

## AI

There is no Claude Code CLI on a phone, so the app talks to **Claude through the Anthropic API**
with your own API key (create one at platform.claude.com, then Settings > AI > Claude, paste the key
and press Test). Choose the model (Opus 5.5 by default, Sonnet 5.5 or Haiku 5.5) and the effort.
Any OpenAI-compatible provider also works (Qwen on Model Studio, DeepSeek, OpenRouter...). The AI
only ever returns text or JSON; every order goes through the risk manager.

## Auto-trading a strategy from the AI or the Lab

**Auto-trade this strategy** (under a strategy from Ask AI) works in three steps you can watch:

1. The AI rewrites its strategy as rules the engine can run (the same JSON rule format the Strategy
   Lab uses) and says what it had to approximate, such as a judgement call that has no exact rule.
2. Those rules are backtested on 3,000 bars of the chart's market and timeframe with fees, slippage,
   real funding and the Lab's four checks: steady across development periods, above the luck bar from
   shuffled prices, robust to nudged settings, and profitable on the untouched holdout.
3. You see the result (rules, checks, equity curve against buy and hold), pick the risk per trade and
   press **Auto-trade**. A strategy that failed the checks can still be traded, with a warning.

The strategy is then **pinned** in the Auto Trader: it trades that market on every closed bar, in
the background, with the Auto Trader's sizing, portfolio limits, drawdown guard and watchdog. Scans
never replace a pinned strategy. If the Auto Trader was not running, it starts with scanning off and
trades only your strategies (switch **Find pairs by scanning** on in the Auto tab to add scanned
pairs). The Strategy Lab's **Trade it** pins its strategy the same way. The Auto tab lists them under
**Your strategies**, each with **Stop this strategy**; an open position then keeps its stop and is
managed until it closes.

## Install

Needs Android 9 or newer (arm64, 32-bit ARM and x86_64 builds are included).

Build it with Android Studio (open the `android/` folder) or from a terminal with the Android SDK
and NDK 27 installed:

```sh
cd android
./gradlew assembleRelease     # app/build/outputs/apk/release/app-release.apk
```

The release APK is signed with the debug key so it installs directly
(`adb install app/build/outputs/apk/release/app-release.apk`, or copy it to the phone). Use your own
signing key before publishing it anywhere.

## Running in the background until you stop it

Once trading starts it keeps going until **you** stop it: **Stop trading** in the Auto tab, **Stop
trading** in its notification, or **Stop everything** in the Trade tab. Switching account (Paper,
Demo...) or resetting the Paper account also stops it. Until then:

- A foreground service with a notification and a partial wake lock keeps it running with the screen
  off and after you swipe the app away.
- The app remembers that trading is on. If Android stops the app (low memory, battery saver), the
  service is restarted by Android, and a keep-alive alarm checks every 15 minutes; after a **phone
  restart** or an **app update** it starts again by itself. The Auto Trader restores its pairs, your
  pinned strategies and its open trades from its saved state, on the same account (Live included,
  since you started it there), and tells you in the app and the log that it resumed.
- If the Auto Trader stops because of an error, it is started again a minute later.
- When you start trading, the app asks for the notification permission and for Android's battery
  exemption ("Allow running in the background", also in Settings > Background trading). Allow both.
  Some phones (Xiaomi, Huawei, Oppo, Vivo, Samsung with battery saver) also need Candlewick allowed
  to "Autostart" or set to "Unrestricted" in their own battery settings.

Nothing can survive **Force stop** in Android's app settings or uninstalling the app; open the app
again to resume. On Bybit accounts (Demo, Testnet, Live) every position's
stop-loss and take-profit sit on the exchange, so they still work if the phone is off; the Paper
account is simulated inside the app, so its stops only trigger while the app runs.

## Your keys and data

Bybit keys, the AI key and the Telegram token are stored in the app's private storage, which other
apps cannot read, and are excluded from cloud backups and device transfers. Settings, the paper
account, the Auto Trader's state (`auto_state_<env>.json`), the AI history and what the app
remembers about where you were (`lab_result.json`, `scan_last.json`, `ai_trade.json`,
`engine_session.json` and the screens' state) live there too. Uninstalling the app deletes them.

## How it is built

```
android/app/src/main/
  cpp/           the Android side of the C++ engine
    engine.*        what the desktop App does, without drawing: settings, market data, brokers,
                    Strategy Lab, strategy runner, Auto Trader, AI; one thread, JSON commands
    jni_bridge.cpp  the Kotlin entry points
    http_android.cpp, ws_android.cpp   net/http.hpp and net/ws_client.hpp through OkHttp
    claude_cli_android.cpp             no Claude Code CLI on Android
  java/com/candlewick/app/
    core/          Native (JNI), NativeHttp, NativeWs, Repo (state and commands), models
    ui/            Compose screens: chart (a custom canvas), markets, trade, lab, auto, AI, settings
    service/       the foreground service that keeps trading alive
```

The shared core in `../src` is compiled with the NDK (`cpp/CMakeLists.txt`); only the transports
change (OkHttp instead of libcurl, a portable HMAC-SHA256 instead of OpenSSL). The C++ unit tests of
the desktop build cover the engine, including the portable signing code.

**Screenshots without a phone.** `app/src/test/.../ScreensTest.kt` renders every screen on your
computer with Robolectric, running the real engine through the real JNI and OkHttp code. It needs a
desktop build of the engine and market data; `tools/fake_bybit.py` simulates Bybit's public API:

```sh
python3 tools/fake_bybit.py &
tools/build-host-engine.sh
./gradlew testDebugUnitTest -PhostNative=$PWD/build/host-engine   # images in app/screens/
```

Without `-PhostNative` the test is skipped.
