# Candlewick for Android

The Candlewick terminal on your phone: charts, trading, the Strategy Lab and the Auto Trader, with
the same C++ trading engine as the desktop app (backtester, luck checks, risk manager, paper and
Bybit brokers, watchdog) and a native Kotlin + Jetpack Compose interface designed for touch.

![Equal-volume candles chart, an AI strategy, auto-trading it after its backtest, the Auto tab with your strategy, a Strategy Lab result](docs/screenshots.png)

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
  are checked against the real candles and can be drawn on the chart. A suggested strategy has an
  **Auto-trade this strategy** button (see below).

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
