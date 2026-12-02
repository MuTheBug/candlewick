# Candlewick for Android

The Candlewick terminal on your phone: charts, trading, the Strategy Lab and the Auto Trader, with
the same C++ trading engine as the desktop app (backtester, luck checks, risk manager, paper and
Bybit brokers, watchdog) and a native Kotlin + Jetpack Compose interface designed for touch.

![Equal-volume candles chart with a position, order ticket, Strategy Lab result, Auto Trader and markets](docs/screenshots.png)

<sub>Rendered by the screenshot test with simulated market data.</sub>

> **Read this first.** Candlewick can place real orders with real money. Crypto futures are
> leveraged and volatile, and no backtest or AI can predict markets. Start on **Paper**, then Bybit
> **Demo**. Use API keys with trading permission only (never withdrawals) and only risk money you can
> afford to lose. No warranty.

## What is in it

Five tabs at the bottom, settings behind the gear on the chart:

- **Chart**: every Bybit market, all 13 timeframes and the ten chart types of the desktop app:
  candles, hollow candles, **volume candles**, Heikin Ashi, Renko, OHLC bars, line, step line, area
  and baseline. Volume candles are either time candles whose width follows volume, or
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
  open orders, your fills and the live order book. Live orders ask for confirmation; switching to
  Live needs you to type LIVE. **Stop everything** cancels all orders and closes all positions.
- **Lab** (Strategy Lab): backtests about 90 strategies on the chart's market and on the bars the
  chart shows (candles, Heikin-Ashi, Renko bricks or equal-volume candles), with fees, slippage and
  Bybit's real funding, and the same checks against luck as the desktop app: development periods,
  the luck bar from shuffled prices, nudged settings and the untouched holdout. Optional AI rounds
  propose more strategies. Each result shows its checks, equity curve against buy and hold, rules
  and trades; **Trade it** runs it on the chart's market through your risk limits.
- **Auto** (Auto Trader): scans the most liquid USDT perpetuals on 30m to 12h and on four kinds of
  bars (candles, Heikin-Ashi, Renko and **volume candles**; each can be switched off), keeps only
  validated strategies and trades the best pairs, with Kelly-based sizing, portfolio and drawdown
  limits, the watchdog and the three modes (Rules, Rules + AI check, AI decides). It keeps running
  with the screen off: a notification shows what it is doing and has a **Stop** button.
- **Ask AI** (on the chart): an analysis of the chart, or a strategy with past example trades that
  are checked against the real candles and can be drawn on the chart.

## AI

There is no Claude Code CLI on a phone, so the app talks to **Claude through the Anthropic API**
with your own API key (create one at platform.claude.com, then Settings > AI > Claude, paste the key
and press Test). Choose the model (Opus 5.5 by default, Sonnet 5.5 or Haiku 5.5) and the effort.
Any OpenAI-compatible provider also works (Qwen on Model Studio, DeepSeek, OpenRouter...). The AI
only ever returns text or JSON; every order goes through the risk manager.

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

## Running in the background

While the Auto Trader or a Lab strategy is trading, the app keeps a foreground service with a
notification and a partial wake lock, so Android lets it run with the screen off. Allow notifications
when asked. Some phones still stop background apps to save battery: in Android's settings, set
Candlewick's battery use to **Unrestricted**. On Bybit accounts (Demo, Testnet, Live) every position's
stop-loss and take-profit sit on the exchange, so they still work if the phone is off; the Paper
account is simulated inside the app, so its stops only trigger while the app runs.

## Your keys and data

Bybit keys, the AI key and the Telegram token are stored in the app's private storage, which other
apps cannot read, and are excluded from cloud backups and device transfers. Settings, the paper
account, the Auto Trader's state (`auto_state_<env>.json`) and the AI history live there too.
Uninstalling the app deletes them.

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
