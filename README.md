# Candlewick

A native desktop charting and trading terminal for **Bybit**, written in C++20,
with an AI of your choice built in: **Claude** (through the Claude Code CLI) or any
**OpenAI-compatible API** such as Qwen on Alibaba Cloud Model Studio. It includes a
**Strategy Lab** that backtests strategies, lets the AI propose better ones and trades the
best one, plus an optional, risk-limited AI **autopilot**. There is also an **Android app** with the
same engine and a touch interface: see [android/README.md](android/README.md).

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
- Sixteen chart types: **Forecast**, **Odds**, **Compass**, **Tide**, **Pulse** and **Proof** (below), candles, hollow candles, volume candles,
  Heikin Ashi, Renko (ATR or fixed box size, set with **Box...**), OHLC bars, line, step line, area,
  baseline.
- **Full screen** (toolbar button or F11): the chart alone, with the window in full screen. Esc
  leaves.
- The **Forecast chart** (since 0.15.0) draws candles and a line to where price is expected 1 to 8
  bars ahead, inside a band where 8 in 10 closes landed, with a chip on the 4th bar ("+0.21% in 4
  bars"). The line weighs 58 readings at once: trend (Supertrend, PSAR, Ichimoku, ADX, moving
  averages), momentum (RSI, Stochastic RSI, Stochastic, Williams %R, CCI, rate of change), volume
  (OBV, MFI, CMF, VWAP, volume surges), volatility (ATR, Bollinger), the candle's body and wicks,
  **market structure** on two swing sizes (HH, HL, LH, LL, breaks of structure and changes of
  character, drawn as BOS and CHoCH) and **Wyckoff phases** (accumulation, markup, distribution,
  markdown, a strip along the bottom) with their events (Spring, upthrust, sign of strength or
  weakness, selling and buying climax, as tags). Each reading is put in units of the market's own
  noise and given one weight, fitted by ridge regression on 678 Binance USDT perpetuals (delisted
  ones included) over 2020-2023 on 1h, 4h and daily bars together. A faint dotted line shows what
  each past forecast expected 4 bars later, to hold against what came; the summary says the lean
  in a word (UP, DOWN or NO CLEAR LEAN), what weighs now and its record on the market shown.
  **It is not a money machine.** On 2024-2026, which played no part in fitting it, it was right
  about the direction 4 bars ahead 50.5% of the time on 1h bars, 50.6% on 4h and 51.8% on daily
  (its strongest tenth 51.7%, 53.5% and 54.4%). Trading its strongest calls (the top 2%) on the 50
  busiest coins, out after 4 bars, made +0.05% a trade on 1h and +0.11% on 4h after 0.13% costs,
  too little to tell from luck (t 0.7 and 0.6), and lost 0.33% a trade on daily bars. What did
  hold is the band: 79-80% of closes landed inside it on every timeframe. So the Auto Trader's scan
  does not pick it; **Auto-trade** on the chart backtests its strong calls on that market first.
  The whole study is in [docs/forecast-study.md](docs/forecast-study.md).
  Traded like the Echo trader instead (a daily book of the 16 strongest calls, alone or half and
  half with Echo), it looked good on 2023 and then lost out of sample: alone −17% a year on
  2024-2026, and mixed in it cut Echo from 146% to 58% a year; see
  [docs/forecast-book-study.md](docs/forecast-book-study.md), which also measures funding carry.

  ![The Forecast chart on Android: candles with HH/LH/LL swing labels, a dashed CHoCH line and a BOS line, a faint dotted line of past forecasts, the amber distribution strip along the bottom, and a green line 8 bars ahead inside a shaded band with the chip "+0.21% in 4 bars"; above it the summary "UP +0.21% in 4 bars" with Wyckoff, structure and its record](android/docs/forecast-chart.png)

  <sub>The Android Forecast chart in the screenshot test, on the test server's simulated BTCUSDT 1h market (a random walk, so its record there, 47% right, means nothing).</sub>

- The **Odds chart** makes calls that likely come true and says how likely, in big letters:
  **SHORT 60%**, **LONG 58%**, or **NEUTRAL** with the reason. A call is a promise made at a bar's
  close: price touches a target (0.6 of a typical day's move from the entry on 1h bars and longer,
  0.3 on shorter ones; see the farther target below) before a farther stop (0.75 day moves the other
  way by default; see the loss control below). The typical day move is the standard deviation of the
  bar-to-bar moves over the last 7 days, scaled to a day. The chart has no candles. Around each close
  a glow is as bright as the chance that price touches that level within a day, and past the last
  bar the glow shows where price can reach next. Each call is drawn as a green box from its entry to
  its target and a faint red one to its stop, with its chance where it was made. Where it ended, a
  tick means it came true, a cross that the stop came first, and a dash that neither happened
  within 7 days. Each call's chance comes from seven readings in units of the market's own noise:
  the trend over 4 to 30 days, where price sits in its 7-day range, the moves over the last bar, 4
  bars and a day, the volume, and the last day's noise. A model fitted on 2020-2023 turns them into a
  chance, and a side calls when its chance is in the top tenth of the bars. The model was fitted
  with the near target and a stop of 1.5 day moves; the chance shown is measured again for the target
  and stop in use (a closer stop is touched more often, a farther target less often), so on 1h a call
  shows about 60% where the near target showed 74% and the wide stop 87%. Measured out of sample
  (2024-2026), SHORT calls given 58-60% came true 57-64% of the time (with the near target: 72.8%
  where it said 73.3%). One call is shown at a time, and **after a call that lost it rests 48 hours** on that market:
  broken calls come in runs. The reason line says how long the rest has left. It is **strict** like Compass: every candidate call is paper-traded,
  with the target as a resting limit order, the stop as a market order with 0.05% slippage,
  0.055% taker fees, and funding. After 30 answered paper calls a side switches on at an evidence of
  +1 and off at -1; until then SHORT is on and LONG is off. The box above the chart compares its
  record with **chance alone**: how often the same target and stop came true at every bar.
  **Loss control (since 0.11.0).** With the old wide stop (1.5 day moves) most calls came true, but
  one broken call cost about 5.5 kept ones, and on 2024-2026 the losses ate all the wins. It was
  measured on 8 coins (BTC, ETH, SOL, XRP, BNB, DOGE, ADA, LINK; Binance futures 1h; the model fitted
  on 2020-2023, judged on 2024-2026, which played no part in the fitting), one call at a time per
  coin, in R (the loss at the stop), after fees, slippage and funding:

  | Stop, rest after a loss | Came true | 1 loss costs | 2020-2023 | 2024-2026 | Worst run 2024-2026 | Coins ahead |
  |---|---|---|---|---|---|---|
  | Wide 1.5, none (before 0.11.0) | 84% | 5.5 wins | +0.013 R a call | **−0.012 R a call** | −80 R | 2 of 8 |
  | Medium 1.0, 48 h | 79% | 3.8 wins | +0.014 R | +0.004 R | −41 R | 4 of 8 |
  | **Tight 0.75, 48 h (default)** | 75% | 2.9 wins | +0.018 R | **+0.017 R** | −38 R | 5 of 8 |

  The tight stop with the rest was ahead in each unseen year (2024 +0.006 R, 2025 +0.007 R, 2026
  +0.038 R a call; +0.10% a call after fees), on 2,926 calls; it lost on BTC, ETH and BNB. Stops from
  0.75 to 0.9 day moves and rests from 24 to 72 hours did about as well. On 15m bars (5 coins) it made
  +0.029 R a call against +0.019 R with the wide stop, though its worst run there was deeper (−29 R
  against −19 R). Rules that closed trades early all did worse on the unseen years: closing after a
  number of hours, when the chance fell, on a close against the call, or moving the stop to
  break-even. LONG calls stay off until their own record says otherwise. The Odds trader's stop
  setting (tight, medium or wide) and its rest after a loss (off, 24, 48 or 72 h) also set this
  chart, so it shows the calls that trader makes.
  **Farther target (since 0.13.0).** On 1h bars and longer the target is twice as far, 0.6 day moves
  instead of 0.3: fewer calls come true (61% instead of 75%), but a kept call now earns about as much
  as a broken one costs (one loss costs 1.4 wins instead of 2.9), and fees take a smaller share. The
  same 8 coins, tight stop and 48 h rest, replayed the way the app runs (each month's calls from the
  year of bars before it, as the chart and the trader load a year), R a call after costs:

  | Target (1h bars) | Came true | 1 loss costs | 2020-2023 | 2024-2026 | 2024 / 2025 / 2026 | Worst run 2024-2026 | Coins ahead |
  |---|---|---|---|---|---|---|---|
  | Near 0.3 (before 0.13.0) | 75% | 2.7 wins | +0.014 R (3,929 calls) | +0.016 R (2,789) | +0.002 / +0.005 / +0.039 | −47 R | 5 of 8 |
  | 0.45 | 68% | 1.8 wins | +0.025 R | +0.045 R | +0.051 / +0.011 / +0.074 | −38 R | 5 of 8 |
  | **Far 0.6 (default)** | 61% | 1.4 wins | **+0.039 R** (2,558) | **+0.063 R** (1,921) | +0.049 / −0.006 / +0.145 | −45 R | 5 of 8 |
  | 0.9 | 52% | 0.9 wins | +0.067 R | +0.089 R | +0.044 / +0.038 / +0.176 | −43 R | 6 of 8 |

  The settings were chosen on 2020-2023 alone. The test that decided it is the Odds trader as it
  runs: on 678 Binance USDT perpetuals since 2020 (delisted ones included, so no survivor bias),
  the 10 most traded at each hour, 3 trades open at once, the most likely calls first. There the far
  target made +0.075 R a call in 2020-2023 and +0.057 R in 2024-2026, about 33 and 26 R a year,
  against +0.008 R and +0.021 R (5 and 14 R a year) with the near one; it was ahead in every year
  from 2020 to 2026 and its worst run was shorter (24 R against 33 R). Targets of 0.9 and 1.2 made
  more in 2024-2026 but less in 2020-2023, so 0.6 it is. It won at every chance bar from 85% to 88%,
  and on 2h and 4h bars too (4h: +0.021 R a call in 2024-2026 against −0.008 R). On 15m bars it did
  worse (+0.004 R against +0.019 R a call in 2024-2026), so bars shorter than 1h keep the near target;
  on 30m the two were even on 2020-2023. With the farther target the medium stop made +0.045 R a call
  in both periods and the wide one +0.022 R and +0.039 R: no stop loses money any more on 1h, and
  tight stays the default. Filters from other timeframes and the market (trend, tide, RSI, funding,
  the market's own move, volatility) did not help: most turned from good to bad between the two
  periods. More markets and more open trades made more R a year but with much deeper runs (top 50
  with 10 open: −96 R). The whole study: [docs/odds-target-study.md](docs/odds-target-study.md).
  **The edge is thin**: Bybit fills a take-profit as a market order, which costs part of it (on 1h
  +0.055 R a call in 2024-2026 instead of +0.063 R; with the near target most of it), and part of
  the hit rate is chance: with the far target and the tight stop a call has to come true about 57% of
  the time just to break even (74% with the near one). Nothing promises that the next call comes true.

  ![The Odds chart on the desktop: a blue glow around each close, green target boxes and faint red stop boxes for each call, the chance of each call, ticks and crosses where calls ended, and the summary with the call now, the chart's record and chance alone](docs/odds-chart.png)

  <sub>The desktop Odds chart on real BTCUSDT 1h history (Binance futures), shifted in time so that the last bar is today, rendered from its draw lists: the far target (0.6 day moves) with the tight stop, and the chart resting after its last call lost. On this stretch its calls lost after costs (BTC is one of the 3 coins of 8 where it lost on 2024-2026): a market's own record can be negative.</sub>

- The **Compass chart** says one word in big letters, **LONG**, **SHORT** or **NEUTRAL**, with what the
  call has made so far. For every bar it takes the move over the last 4, 7, 14 and 30 days, each
  divided by the market's normal noise over that span (an EWMA of squared returns, known at that
  bar), caps each at 4 and averages them. A call starts when the average passes +0.5 (LONG) or -0.5
  (SHORT) and ends when it falls back through 0. The closes are joined in the color of the call held
  (pearls when zoomed in), arrows mark where calls were made, tags say what each made after fees and
  funding, and lanes from each entry turn green while the call is ahead and red while it is behind.
  It is **strict**: every possible call of each side is also paper-traded, and a side only calls
  while its own paper calls on this market have paid (after 5 finished ones it switches on at an
  evidence of +1 and off at -1; until then LONG is on and SHORT is off, because short calls lost on
  crypto when it was tested). The box above the chart has the call, the chart's record of its calls,
  following them against holding, and a luck check (the same rules on shuffled prices). Measured
  before it was built on 8 coins (Binance futures 2020-2026, 0.06% fees a side, real funding): the
  rule was fixed on 2020-2023 and then run on 2024-2026, which played no part in choosing it. On 1h
  and 4h bars following its calls made about +21% a year on average against about +4% for the same
  rule on shuffled prices (it beat 98% of the shuffles), and on 15m bars (5 coins) +34% against +16%.
  Per coin it was mixed (it lost a little on SOL, and on LINK on 4h), only about one call in three
  won (the wins were about three times the losses), and holding the coins outright made more over
  2024-2026: the calls earn their keep by sitting out the big falls (2022: -17% against -83% for
  holding). Nothing promises that the next call wins.

  ![The Compass chart on the desktop: the closes joined in the color of the call, call arrows, result tags, green and red lanes against each entry, and the summary with the call, its record and the luck check](docs/compass-chart.png)

  <sub>The desktop Compass chart, rendered from its draw lists with simulated market data.</sub>

- The **Tide chart** has no candles: it shows the trend at every time scale at once, with moves no
  bigger than noise grayed out. Each bar's move is divided by the volatility known before it, and
  for 15 time scales from 2 to 256 bars (about half an octave apart) the sum of those moves over
  the span, divided by the square root of its length, is a z-score that is about standard normal on
  pure noise. Each bar is a **Tide bar**: its high-low range with a mark where it closed, gray unless
  the bar's own move from the previous close beat noise, then faint, solid or bright green or red
  like the spectrum (a candle's color only says whether it closed above its open). The closes are
  joined by a line colored by the tide (green when the trend is up at most scales, red when down,
  gray when no move is bigger than noise). Under it a spectrum has one row per time
  scale: gray is noise, faint is leaning (1 to 2: noise does that about a third of the time), solid
  is clear (2 to 3: about 1 time in 22), bright is very clear (3 or more: about 1 time in 370). The
  tide's strength (-1 to +1) is how much the scales from 4 to 128 bars agree, and the tide turns
  when it reaches +-0.6 (another turn the same way waits until it has fallen back inside +-0.3).
  Every turn is paper-traded the same way (next bar's open, out 10 bars later, 0.15% costs) and,
  like the Proof chart, a turn is **strong** only when the earlier turns that had finished before
  it had a clearly positive record. The chart keeps that record next to a luck check (the same
  chart on shuffled bars), hovering a cell reads it, and a plain-words summary says where the tide
  runs. Measured before it was built on EURUSD hourly and Google, S&P 500 and Nasdaq daily: turns
  came about as often on real prices as on shuffled ones (12 to 16 per 1,000 bars, against 15 to
  17), and went the right way over 10 bars 54%, 57%, 48% and 44% of the time; none of that is
  further from a coin flip than chance explains, and no turn earned the strong mark. Read it as a
  clear picture of where a market leans, at which time scales and how sure that is, not as a signal
  that wins.
- **Pulse candles**, a new kind of candle: candles on the market's own clock. An ordinary candle
  lasts a fixed time, so a quiet night gives a row of meaningless dashes and a burst of news is
  crammed into one giant candle. A pulse candle lasts a fixed amount of **price movement** instead:
  it closes at the end of the real candle where the movement since it opened reaches one unit. A
  real candle's movement is its high-low range (Parkinson's variance estimate) plus any gap from the
  previous close, so a candle that went up and back down counts as movement too; the unit is the
  movement of 4 average candles (2 to 8 with **Size...**). Quiet stretches merge into one candle,
  busy ones unfold over several, and every candle carries about the same weight, so shapes compare
  anywhere on the chart. Prices are exact: a pulse candle is whole real candles merged, never split.
  Each candle is drawn solid when its movement went one way and faint when it went back and forth
  (its conviction), and wider when it took more volume than usual to move the price (its effort).
  The forming candle shows how full it is, the crosshair shows how many candles and how much time
  each pulse candle took, and the chart says whether moves on this market tend to continue or reverse
  from one pulse candle to the next, counted on its own history and only claimed when the evidence
  is clear (2 standard errors over at least 50 candles). It also compares itself with ordinary
  candles on the same history. Measured on real histories (EURUSD hourly, Google, S&P 500 and
  Nasdaq daily) against ordinary candles grouped to the same count: candle sizes vary about half as
  much, moves beyond 3 standard deviations are 4 to 14 times rarer (close to what a bell curve
  gives), and calm and wild stretches no longer cluster. What it does not do: conviction and effort
  describe a candle, but on their own they did not predict the next one in those tests.
- The **Proof chart** shows how much evidence is behind what you see. The candles are the real ones,
  faded when they said little and bold when they moved more than usual; a low-lag fair-value line
  (green in an uptrend, red in a downtrend, gray without a trend) runs inside a band of the market's
  usual noise. Five setups in each direction (breakout, pullback, thrust, reversion, trend start)
  are paper-traded every time they fire (next bar's open, 1.5 ATR stop, 2R target, 30 bars at most,
  costs charged), and a signal is marked **strong** only when the same setup had already won
  clearly on this market and timeframe before it fired: only trades finished by then count (no
  look-ahead) and the score is shrunk so a few lucky trades are not enough. Each signal shows its
  past win rate; the chart keeps a record of what its strong signals did afterwards, next to a luck
  check (the same chart on shuffled prices), and a cone shows where price is likely to be over the
  next 12 bars (50% and 90%), calibrated on the market's own past misses, with its measured hit
  rate. A plain-words summary says what the market is doing now.
  In Renko mode the time axis is replaced by one slot per brick, and indicators are computed on the bricks.
- Volume candles come in two forms (set with **Volume...**): time candles whose body width follows
  volume, or **equal-volume candles**, where each candle closes once the same volume (USDT) has
  traded since the previous one: the average candle volume of the loaded history, or a fixed amount.
  Quiet hours merge into one candle, and a busy candle stands on its own (a real candle is never
  split). Like Renko, the time axis then has one slot per candle and indicators use these candles.
- Live updates over Bybit's WebSocket; older history loads automatically as you scroll left.
- Navigation like TradingView: drag to pan, wheel or touchpad scroll to zoom around the cursor,
  horizontal swipe or Shift+wheel to pan, drag or scroll the price axis to scale prices
  (double-click it or press the **Auto** chip to auto-scale again), arrow keys and +/- to pan and
  zoom, End or **Latest >>** to jump to the newest bar, double-click to reset. Crosshair with OHLC
  readout and resizable indicator panes.
- Volume overlay, order book, recent trades, watchlist with 24h change.
- Your positions, stop-loss / take-profit, liquidation estimate, open orders and fills drawn on the chart.
- A **Show...** menu hides anything you do not want to see: volume, legend, grid, crosshair, last
  price, each indicator, positions, fills, AI drawings and backtest trades, the summary box of the
  Odds, Compass, Tide, Pulse and Proof charts, or **Clean chart** in one click.

![The Tide chart on the desktop: Tide bars, gray unless the bar's own move beat noise, under the tide line, turn markers, the plain-words summary with the turns' record against the luck check, and the spectrum of 15 time scales from 2h to 11 days](docs/tide-chart.png)

<sub>The desktop Tide chart, rendered from its draw lists with simulated market data.</sub>

![The Pulse chart on the desktop: solid and faint pulse candles, the forming candle 51% full, and the crosshair showing a pulse candle made of four 1h candles](docs/pulse-chart.png)

<sub>The desktop Pulse chart, rendered from its draw lists with simulated market data.</sub>

**33 indicators** (all parameters editable, any number of copies)
- On the price chart: SMA, EMA, WMA, Hull MA, VWAP (daily), Bollinger Bands, Keltner Channels,
  Donchian Channels, Supertrend, Parabolic SAR, the Proof chart's fair value and noise band, Ichimoku Cloud,
  Fibonacci clusters and MTF support / resistance (both since 0.17.0, below), Chart patterns
  (since 0.18.0, below), Turtle channels and Elliott waves (both since 0.19.0, below).
- In their own pane: Volume, Forecast (the 4-bar forecast in noise units), Tide strength, Compass reading, Odds chances, Gainer odds (the Gainers radar, below), RSI, MACD, Stochastic, Stochastic RSI, ATR, ADX/DMI, CCI,
  OBV, Money Flow Index, Williams %R.

**Trading** (USDT perpetuals, one-way position mode)
- **Paper**: a local simulator with a starting balance you choose. Market and limit orders,
  leverage, stop-loss / take-profit, taker/maker fees, cross-margin liquidation. Saved between runs.
- **Bybit Demo** (`api-demo.bybit.com`), **Testnet** (`api-testnet.bybit.com`) and **Live** with your API keys.
- Order form with size in USDT or coins, % of available margin, leverage, SL/TP presets, reduce-only,
  and an estimate of margin, fees and loss at stop. Live orders ask for confirmation (can be turned off).
- Positions, open orders and trade history tables; close, cancel and edit stops in place.
- **Click a position's symbol** (or tap it on Android) to open its chart with the settings of the
  trader that holds it: the Odds trader's position opens the Odds chart on its timeframe; an Auto
  Trader position opens on the pair's timeframe and bars (Heikin-Ashi, Renko with its fixed box,
  equal-volume or pulse candles, or the Compass, Tide, Proof or Odds chart whose calls it trades),
  with that strategy's backtest trades drawn on the loaded candles and a strip that names the
  strategy and how it did on them.
- "Stop all" button: stops the autopilot, cancels orders and closes every position.
- **When there is nothing to trade with**, the Trade panel says why instead of showing 0.00: an empty
  paper account (**Reset**), an empty Bybit Demo account (**Add 100,000 demo USDT**, Bybit's free demo
  money), Testnet (its faucet), USDT sitting in the Bybit **Funding** wallet, which cannot trade
  (**Move X USDT to trading**: needs the key's Account Transfer permission, or move it in the Bybit
  app). With money in the account but none of it free, it says what Bybit holds it with: open positions
  and orders, ones the app does not list, spot orders, or coins Bybit does not count as margin (named).
  Key errors are spelled out (wrong environment, secret, permission, IP whitelist, clock).
  Isolated-margin accounts are read from the USDT balance, the only margin there.

**Strategy Lab** (toolbar button)
- Backtests 123 built-in strategy variants (moving-average crosses, trend pullbacks, Supertrend,
  Donchian breakouts, RSI and Bollinger reversals, MACD, failed breakouts, bounces off and breakouts
  through Fibonacci clusters and MTF support / resistance, chart pattern breakouts (wedges,
  triangles, double tops and bottoms, heads and shoulders, flags), the Turtle systems and Turtle
  Soup, Elliott wave setups, the Proof chart's strong
  signals, Tide turns (followed, faded, or strong ones only), the Compass and Odds charts' calls, trailing-stop and break-even
  versions...) on up to 10,000 bars of the chart's symbol and timeframe.
- Costs are charged like the exchange would: 0.055% taker fee per side, 0.02% slippage on every
  market fill (0.05% on pairs trading under 100M a day), extra slippage on stop-loss fills in
  proportion to volatility, and Bybit's **real funding history** for the period.
- Conditions can use the bar's UTC `hour` (0-23) and `weekday` (0 Monday .. 6 Sunday), for session
  and weekend effects.
- **Backtests on the bars the chart shows.** On a Renko chart the Lab reads signals on the same
  Renko bricks (same box size); on a Heikin-Ashi chart on Heikin-Ashi candles; on an equal-volume
  candles chart on the same volume candles (same volume per candle); on a Pulse chart on the same
  pulse candles (same size). Indicators, `shift` and `max_bars` then count bricks or those candles.
  Those prices are not real trades (a Heikin-Ashi close is an average, several bricks can form
  inside one candle, and a volume or pulse candle closes at an irregular time), so every order fills
  at a real price: the open of the real candle after the one
  that completed the signal bar, with stops and targets checked on real highs and lows. The luck bar
  is measured on the same kind of bars, and **Trade it** reads its signals on them too. Line, area,
  OHLC-bar, hollow and width-by-volume candles are other drawings of the same candles, so they
  backtest on the candles.
- Stops can trail: `"trail": {"type": "atr", "value": 3, "period": 14}` pulls the stop to 3 x ATR
  behind each close, `"type": "breakeven"` moves it to the entry after `value` R of profit. Running
  strategies move the stop on the exchange the same way.
- Optionally asks your AI, in 1 or 2 rounds, to design strategies that beat the best results. The
  AI writes them in a JSON rule format the engine runs, so its ideas are backtested exactly like
  the built-in ones. In round 2 it sees how its first ideas did and refines them.
- Checks that resist luck. Testing ~100 strategies on one history always finds some that look good
  by chance (on random prices the old 70/30 check passed 1 in 7 strategies). Now:
  1. Strategies are ranked on the **development** part (first 80%) only.
  2. They need 20+ trades, a profit overall and in at least **3 of 4 periods** of that part.
  3. Their edge (the t-statistic of the per-trade results) must beat the **luck bar**: the best edge
     any built-in strategy reaches on 5 shuffled copies of the same prices, where every pattern is
     luck.
  4. Randomly **nudged settings** (indicator lengths, thresholds, stops) must mostly stay
     profitable, so a lucky parameter combination does not pass.
  5. The chosen strategy must also make money on the **holdout** (last 20%), which played no part
     in choosing it. Only then is it **validated**.
  On 20 random-walk price series this let 1 strategy through, against 19 with the old check.
  Expect "no pair passed" often: it means no edge was found, and nothing is traded.
- For the selected strategy: plain-language rules, the verdict of every check, development and
  holdout statistics, equity curve against buy and hold, and every backtest trade drawn on the chart.
- **Trade it**: runs the chosen strategy on the chart's symbol on Paper, Demo, Testnet or Live. The
  same rules are checked on every closed bar (no AI call per bar), and every entry goes through the
  risk manager below. On Live it asks for one confirmation first.
- The backtester reads signals on closed bars and fills at the next bar's open, so it never uses
  future data. When one bar touches both the stop and the target, it counts the stop.

**Auto Trader** (toolbar button, or `--auto` in a terminal)
- Scans the most liquid USDT perpetuals (crypto only by default; or your own list), backtests every
  built-in strategy on each pair with that pair's funding history and the checks above, and picks
  the validated ones. Pairs are backtested in parallel on all CPU cores.
- **Trend rules only, by default** (since 0.20.0). The scan tests only the 55 trend rules, on 4h
  and daily candles, each pair on its better one. These are the EMA crosses, Supertrend flips,
  Donchian breakouts and the Turtle systems.
  - **Why:** in a walk-forward test of the whole library ([docs/tuning-study.md](docs/tuning-study.md)),
    picking each pair's best past strategy out of everything did not pay in the months after.
    The test covered 661 coins, 2020-2026, choosing only from earlier months each time. Results:
    about −0.05R a trade on daily bars and −0.03R on 4h. Of 544 ways of choosing, the best on
    2022-23 made −0.004R a trade on 2024-26.
  - **What held up:** only the trend rules. On the 20 most traded coins: no losing year on 4h bars
    and 6 of 7 up years on daily bars, +0.05 to +0.14R a trade. A small edge, not a large one.
  - **What is left out:** the bar types, the signal charts' calls and the AI's own strategies.
    The AI can still review the pairs with the news.
  - **Switching it off:** use **Trend rules only** in the window or `--all-rules` in the
    terminal. That gives the full search below.
- **Searches hard, honestly** (with **Trend rules only** off). Every pair is tested on 30m, 1h, 2h, 4h, 6h and 12h, and
  on each of them with five kinds of bars: ordinary candles, Heikin-Ashi candles, Renko bricks
  (box = ATR 14 of the history, the chart's default), equal-volume candles (each holds the
  history's average candle volume in USDT, the chart's default) and pulse candles (each holds the
  movement of 4 average candles, the chart's default). The pair trades on the timeframe and bars
  where its best strategy is; a Renko box, a volume per candle or a pulse size stays fixed while it
  is traded (the trading window drops its oldest candles as new ones close; pulse candles built from
  a later start line up with the full history's again within at most 15 candles on the histories
  above, so the recent ones do not change). Every bar type can be switched off in the window (**Bars:**) or in the terminal.
  The charts that make their own calls are searched too, as strategies on every timeframe and bar
  type: the Odds and Compass charts' calls, the Tide chart's turns and the Proof chart's strong signals (the
  window's **Charts:** switches; line, area and the other candle styles draw the same candles, so
  every chart type is covered). Compass calls last days to weeks, so on short timeframes the scan's
  history may hold too few of them to pass the checks. Odds calls need 15m bars or longer. The luck bar is the best
  result the same search reaches on shuffled prices, so searching more does not let more luck
  through: on 150 random-price coins, 6.7% got a "validated" pick with candles alone and 8.0% with
  candles, Heikin-Ashi and Renko together. That also means about 1 pair in 13 can pass by luck, which is what the
  watchdog is for. If fewer pairs trade your minimum turnover than you asked to scan, the minimum
  is lowered (down to 5M USDT a day) to reach the count.
  Searching every timeframe and bar type at once no longer runs the phone out of memory: each pair
  keeps only its 40 best candidates and drops their trade lists, signals are built when a timeframe
  is tested and freed after, and the best one is backtested again in full at the end (10 pairs on
  all 6 timeframes and 5 bar types: about 165 MB instead of over 2 GB, with the same picks).
- **Strategies tailored by the AI.** For the pairs closest to passing that do not pass yet (6 by
  default; chosen on development results only) the AI receives a profile of the pair's development data (trend or mean reversion, volatility, returns by UTC hour
  and weekday, funding, what worked) and designs strategies for it. They are backtested and must
  pass the same checks. The AI never sees the holdout results, so they still work as a final exam. It skips coins listed too recently for the requested history, coins that moved
  more than 60% in the last 7 days (a pump or crash breaks the backtest), and a pair whose returns
  move with an already picked pair (correlation above 0.8), since that would be the same bet twice.
- Optionally the AI reviews the whole scan together with the latest **news** (CoinDesk,
  Cointelegraph, Decrypt and Bybit's own listing / delisting / maintenance announcements). It can
  skip pairs, weight them and propose better rules, which are backtested too. Result: a ranked list
  of pairs to trade (**Scan now** shows it without trading).
- Trades the best pairs at once and rescans every N hours, rotating pairs. A rescan runs beside
  trading, so open positions are still managed while it works (a full scan with the AI takes about
  10 minutes). Each pair trades on its own timeframe and bars (signals on its candles, Heikin-Ashi
  candles, Renko bricks, equal-volume candles or pulse candles; orders at market prices). Three modes:
  - **Rules**: each pair's backtested rules decide every trade. No AI while trading.
  - **Rules + AI check**: the rules find the trades; the AI looks at each signal with the chart and
    the news first and may skip or shrink it.
  - **AI decides**: the AI decides for each pair on every bar close, guided by that pair's
    backtested rules and the news.
- **Odds trader** (a trader of its own since 0.9.0, beside the Auto Trader, with its own start and
  stop, settings, caps, log and state file `odds_state_<env>.json`): the Odds chart on many markets
  at once, and their calls traded. Choose the N most traded USDT perpetuals (crypto only, at least
  5M USDT a day; looked up again once a day) or your own list, a timeframe from 15m to 4h (the calls
  were measured on 15m and 1h; on 4h they barely paid), how many trades may be open at once, the
  risk per trade (up to 100% of equity, with a warning above 5%) and the max leverage. At every bar
  close it reads each market's Odds chart. A call made at that close becomes a trade: in at market,
  the call's own target as the take-profit and its own stop as the stop-loss, closed at market after
  7 days if neither is touched, like the chart's calls. With **Join open calls** (on by default) it
  also enters a call made earlier that is still open, while at least 70% of its move to the target
  is left, so a market that shows **SHORT 87%** on its chart is traded without waiting for the next
  call; each call is traded once. When more calls come than there are free trades, new calls go
  before joins and the most likely first. **Caps** (on by default) limit its open risk in total and
  on one side and stop new trades for the day after its daily loss limit; turned off, every call is
  traded at its full risk. It manages only the trades it opened: your own positions and the Auto
  Trader's are left alone, and the Auto Trader leaves its trades alone. It uses no AI, no scan, no
  drawdown scaling and no watchdog. **Stop taking trades** opens nothing new and lets open trades
  run to their target, stop or 7 days, then the trader ends by itself; **Stop now** ends it at once
  (open trades keep their stops on the exchange). **Scan now** reads every market once and lists
  them, open calls first, without trading. Odds calls are mostly SHORT (LONG switches on only where
  LONG calls have paid). On Bybit the take-profit fills as a market order, a little dearer than the
  resting limit order the chart's record counts (0.035% more on each call that comes true).
  **Loss control** (since 0.11.0): its stop is **Tight** (0.75 day moves, the default), **Medium**
  (1.0) or **Wide** (1.5, the stop before 0.11.0), and after a trade loses, that market **rests**
  (no new trade there) for 48 hours by default (off, 24, 48 or 72 h). With the wide stop a broken
  call cost about five kept ones and the losses ate all the wins on 2024-2026; tight with the rest
  made one loss cost about three kept ones and was ahead in each of those years (see the table
  above). Since 0.13.0 its calls on 1h bars and longer aim at the farther target (0.6 day moves),
  which on 678 markets made about 26 R a year in 2024-2026 against 14 R with the near one. A running trader follows a new stop on its next trades; open trades keep theirs. The
  rest shows on the market's line ("resting after a loss until …") and in its log. Nothing promises
  that the next call comes true. In a terminal: `--auto --odds-watch 10` runs it beside the Auto
  Trader (or `--odds-watch-symbols BTCUSDT,ETHUSDT`, `--odds-watch-tf 1h`, `--odds-watch-trades 3`,
  `--odds-watch-risk 0.5`, `--odds-watch-stop tight|medium|wide`, `--odds-watch-rest 48`, and
  `--no-scan` to run only the Odds trader and your own strategies).
  Odds watch slots saved by 0.8.0 move to the Odds trader's state file on the first start.
- **Gainers radar and Gainers trader** (since 0.12.0). Every day some coins top the gainers list
  with +10% or more. To see what came before, the study took the 1h history of every Binance USDT-M
  perpetual since 2020, delisted ones included (678 crypto contracts, so no survivor bias), kept
  the ones listed for 30 days or more and trading 2M USDT a day or more, and compared the hours
  before a +10% day with all the others. What came before (medians, others vs. future gainers):
  hourly swings 1.05% vs. 1.5% and rising over the last day; 24h volume back near its 30-day
  normal (0.75-0.79x vs. 0.95-0.99x); younger contracts (about 490-570 vs. 300-370 days listed);
  busier markets; a
  slight run-up near the top of the week's range. The catch: **the same pattern came before -10%
  days about as often**. It finds coins about to move a lot, not which way. Funding did not help
  (negative funding was followed by more falls, not squeezes).
  The **Gainer odds** indicator (1h; own pane) is that pattern as a model: 16 inputs from 30 days
  of hourly bars (moves, swings, volume against its normal, place in the range, turnover), each in
  10 bins, fitted on 2020-2023 and checked on 2024-2026, which it never saw. It draws the chance
  of +10% within 24 hours (green) and of -10% (red), against the 4.6% of any coin. Its chances
  held up out of sample: when it said 10-20%, 12.3% rose 10%; 20-30%: 18.9%; 30% or more: 26.5%.
  The -10% chance is just as calibrated and usually as high. Coins trading under 2M USDT a day are
  flagged "too quiet" (it was not measured on them).
  The **Gainers trader** (its own tab on Android, a panel in the Auto Trader window, its own state
  file `gainers_state_<env>.json`) reads the radar every hour on the N most traded USDT perpetuals
  (30 by default, up to 100) or your list, and buys each coin whose +10% chance reaches 15%: in at
  market, a stop 0.75 day moves below (a day move: the coin's typical move in a day), a trailing
  stop 1 day move below the best price since, closed at market after 24 hours, and no second trade
  on that coin for 48 hours. No target. After a start it also buys a setup of the latest close
  while the price is within a quarter of a day move of it (with its stop measured from where it
  buys). Trades at once, risk per trade, leverage and caps as in the Odds trader; it runs beside
  the Auto Trader and the Odds trader and none of them trades a coin another holds. What it did on
  the history, with 0.2% costs per trade: **+0.33% a trade on 2020-2023 and +0.18% on 2024-2026,
  39% of trades won, the median trade lost 2.6%**. By year: 2020 +0.30%, 2021 +0.60%, 2022
  -0.11%, 2023 -0.27%, 2024 +0.69%, 2025 +0.20%, 2026 (to date) -0.18%. A few big gainers paid
  for many small losses; without the best 1% of trades it lost. Following breakouts and fading
  them both lost money, and so did shorting the radar's coins (in plain returns). Treat it as a
  thin, lumpy edge that can lose for a year, not a money machine. **Scan now** lists the markets,
  the likeliest first, each with its chances and what it sees ("swings 2.4% an hour, 1.1x the
  month's; 74% up its 7-day range"). An open Gainers trade opens on 1h candles with the radar
  under them. In a terminal: `--auto --gainers 30` (or `--gainers-symbols SOLUSDT,DOGEUSDT`,
  `--gainers-at 15`, `--gainers-trades 3`, `--gainers-risk 0.5`, `--gainers-stop 0.75`,
  `--gainers-trail 1.0`, `--gainers-hold 24`, `--gainers-wait 48`, `--no-scan` to run only the
  traders). The study's scripts are not part of the app; its numbers are in the app beside the
  settings. A later check: those numbers count every setup, crash days with dozens at once
  included; taken in time order with at most 3 trades open it made +0.23% a trade on 2024-2026,
  with 5, -0.27%: both within noise of zero.
- **Echo trader** (since 0.14.0; its own tab on Android, a panel in the Auto Trader window, its own
  state file `echo_state_<env>.json`): echobot 2.0's trend book (below) built into the app, with a
  budget of its own, **200 USDT by default**. Once a day at 00:05 UTC, and as it starts, it reads the
  daily closes of every Bybit USDT perpetual (crypto only: stock, gold and other TradFi perpetuals
  are left out) and keeps the coins with 60 days of history that trade at least 20M USDT a day.
  A coin's trend strength is the average of tanh(2.5 × its 7-, 14-, 28- and 56-day moves, each in
  units of its own volatility); weights are strength × inverse volatility, smoothed over 3, 5 and
  8 days, and the 8 strongest are held, long or short. The whole book is scaled to 80% yearly
  volatility, with at most 3× its money in positions. Coins whose smallest order is over 10% of its
  money are skipped and the next ones held (on 200 USDT that is BTC, and usually ETH and SOL).
  Orders are market orders, reductions first; a position is left alone while it is within 10% (or
  5 USDT) of its target. It keeps its own books: its money is its budget plus what its trades made,
  less fees and funding, so it does not touch the rest of your account. It leaves coins that
  another trader or you hold alone, and none of the other traders take a coin it holds. There are
  no stops. **Stop and close** closes its positions and stops; **Pause** stops and leaves them
  open; **Today's picks** shows what it would hold now without trading; a position opens on daily
  candles. The C++ strategy matches echobot's Python code to 1e-12 on four real windows. What the
  replay of echobot's own code showed (678 Binance perpetuals, delisted ones included, 7 bps a
  side, real funding): **181% a year from April 2020 to November 2026, Sharpe 1.60, worst fall
  −54% from a high** (−75% counting March 2020, and one day there lost 63%). 2025-2026 was held
  out while it was built: 124% a year, Sharpe 1.35, worst fall −54%; 2025 alone made 36%. A 200
  USDT account since 2022 made **about $0.63 a day on average**, $2 or more on 38% of days, and
  lost $2 or more on 37%; its worst day lost $49 and its worst month $75, and a median year ended
  near $337. Making $2 every day from $200 is not something it, or any setting tested, did: the
  settings that averaged $2 a day wiped the account out. Bybit has less volume than Binance, so
  fewer coins pass the volume line. In a terminal: `--auto --echo 200 --no-scan` runs only the
  Echo trader (without `--no-scan` the Auto Trader scans pairs beside it; `--no-echo` turns it off).
  **Lock profit** (since 0.16.0, off by default: Off, Half or All on its tab or panel): at each
  daily rebalance it sets aside part of any new profit and never trades it again, so a later fall
  cannot take it back.
  - All sets aside everything above the budget, so the book keeps trading 200 USDT. Half sets
    aside half of each new profit and lets the rest grow.
  - On a real Bybit account it can also move what it set aside to the Funding wallet. This needs
    the API key's Account Transfer permission.
  - It does not make it earn every day: in the replay half of all days and 4 months in 10 lost.
    From 200 USDT on 2022-01-01 to November 2026, Off ended at $10,711 after a −54% fall. Half
    ended at $2,863 with $1,344 set aside (worst fall −37%). All ended at $1,047 with $850 set
    aside (worst fall −25%).
  - Profit was set aside on about 1 day in 20; see
    [docs/echobot-2-study.md](docs/echobot-2-study.md).
- **Fibonacci clusters and MTF support / resistance** (since 0.17.0): two indicators on the price
  and four built-in strategies, which the Lab backtests on any market (a result can be auto-traded
  from there) and the Auto Trader searches.
  - **Fibonacci clusters**: zones where the retracements (0.382 to 0.786) and extensions (1.272,
    1.618) of at least 4 different swing legs agree. The legs are between swings of 5, 13 and 34
    bars on each side.
  - **MTF support / resistance**: zones where swing highs and lows of the two timeframes above
    the chart's agree (on 1h bars: 4h and 1D; closed candles only).
  - The nearest support (green) and resistance (red) zone are drawn as shaded steps. A **bounce**
    is a rising bar that dips into support and closes back above it; a **breakout** is a rising bar
    that closes above the whole resistance zone (the mirrors for shorts). Each strategy trades with
    the EMA 200 trend.
  - **Measured before they were added, and the levels did not pay by themselves.** The settings
    were chosen on 2020-2023 on 661 Binance perpetuals and judged once on 2024-2026, after costs,
    against the same rules at lines moved 1-3% off.
    - On 1h bars every version lost a little.
    - On 4h bars the best, the Fibonacci breakout, made +0.08R a trade (t = 1.6, not significant),
      the same as at the moved lines.
    - Shorts won and longs lost, at real and moved levels alike, because altcoins fell in those
      years.
    - [docs/levels-study.md](docs/levels-study.md) has the numbers.
- **Chart patterns** (since 0.18.0): one indicator on the price that finds and draws falling and
  rising wedges, ascending, descending and symmetrical triangles, double bottoms and tops, inverse
  and plain heads and shoulders, and bull and bear flags; and five built-in strategies, one per
  family, which the Lab backtests on any market (a result can be auto-traded from there) and the
  Auto Trader searches.
  - Patterns are found on confirmed swing highs and lows (5 bars on each side by default) and
    trade a close out of them, the way the pattern points, with the EMA 200 trend. Each pattern is
    drawn with its lines, a dashed line through its swings and its name: green broke up, red broke
    down, blue is still waiting.
  - **Measured before they were added, and they did not pay reliably.** Each family's settings
    were chosen on 2020-2023 on 661 Binance perpetuals and judged once on 2024-2026, after costs,
    against the same trades at random nearby bars and at plain breakouts.
    - On 4h bars they made between −0.07R (wedges) and +0.11R (heads and shoulders) a trade; no
      t-statistic reached 1.1.
    - On 1h bars they made about nothing.
    - Longs lost and shorts made all of it, because altcoins fell in those years.
    - Wedges, doubles and heads and shoulders beat both controls; triangles and flags did not.
    - [docs/patterns-study.md](docs/patterns-study.md) has the numbers.
- **Tuning study and trend rules only** (since 0.20.0):
  - Every library strategy was run on 661 coins, 2020-2026, and the choosing itself was tested
    walk-forward. Picking each pair's best past strategy, as the Auto Trader's scan did, did not
    pay in the months after.
  - Only the trend rules held up (EMA crosses, Supertrend, Donchian, Turtle on 4h and daily
    bars), at a small +0.05 to +0.14R a trade. The scan now searches only these by default.
  - [docs/tuning-study.md](docs/tuning-study.md) has the numbers.
- **Turtles and Elliott waves** (since 0.19.0): two indicators on the price and 11 built-in
  strategies, which the Lab backtests on any market (a result can be auto-traded from there) and
  the Auto Trader searches.
  - **Turtle channels:** the Turtle traders' System 1 (a close past the 20-bar high or low, out
    at the 10-bar channel), System 1 filtered (skips a breakout after one that would have won,
    then takes the 55-bar one), System 2 (55 / 20), stops at 2 N (ATR 20); and Linda Raschke's
    Turtle Soup and Soup Plus One, which fade false 20-bar breakouts. Drawn: the entry channel
    (green / red) and the exit channel (thin).
  - **Adding units** the Turtle way (one more every N / 2 in profit, the stop raised to 2 N under
    the newest) is a backtest option (`"pyramid"` in a strategy) with its own library strategy.
    The Auto Trader does not search or pin it: it would trade one unit, and that would not match
    the backtest.
  - **Elliott waves:** impulse counts on swing highs and lows that keep Elliott's rules (wave 2
    above the start, wave 3 never the shortest, wave 4 out of wave 1), drawn with their waves
    numbered 1-5 and A-B-C. Four trades: Wave 3 (the close past 1 after 0-1-2), Wave 5 (when 4 is
    confirmed), Five waves done (the close back past 4, against the impulse) and ABC done (the
    close past B after a correction). Each count gives its own stop and target, which a strategy
    can use (`"line"` stops and targets).
  - **Measured before they were added, and they did not pay reliably.** Each rule was chosen on
    2020-2023 on 661 Binance perpetuals (1h, 4h and daily bars) and judged once on 2024-2026,
    after costs, against the same trades at random later bars.
    - Turtles: System 1 −0.05R a trade, filtered −0.03R, System 2 −0.17R, Turtle Soup −0.06R,
      Soup Plus One +0.04R, about what random entries made; 4 units were worse on every bar length.
    - Elliott: Wave 3 +0.06R, Wave 5 +0.19R (172 trades), Five waves done +0.18R (322 trades),
      ABC done −0.12R, any setup +0.07R; no t-statistic reached 1.5. Daily counts beat random
      timing in both periods, but only at t ≈ 1-1.7.
    - Longs lost and shorts made all of it, because altcoins fell in those years.
    - [docs/turtle-elliott-study.md](docs/turtle-elliott-study.md) has the numbers.
- **Multi-timeframe study** (no new indicator). Every indicator and chart reading of the app was
  read on 1h, 4h and daily bars of 678 perpetuals since 2020 and judged on what a trade earns after
  costs and funding, out of sample and with a few trades open at a time. Nothing held up better
  than the existing traders, so nothing was added; [docs/mtf-study.md](docs/mtf-study.md) has the
  numbers. It did find and fix a crash in the Proof chart on markets that sat almost flat.
- **Opening range breakout study** (no new strategy).
  - The breakout of the first 5-60 minutes after 00:00 UTC, the London open or the New York open
    was tested on 5-minute bars of each month's 10 most traded perpetuals: 1,728 variants, chosen
    on 2020-2023 and judged once on 2024-2026, after costs, against random entries.
  - No variant made money after costs in 2024-2026, and the best of 2020-2023 lost −0.07R a trade
    there. Following the New York open's break has a small edge before costs (about +0.04R a trade
    in 2024-2026), but fees, slippage and funding take about 0.11R.
  - [docs/orb-study.md](docs/orb-study.md) has the numbers.
- **Single-coin study** (no new strategy).
  - Strategies were tuned for each coin on its own: 1,258 variants per coin, plus the app's
    library, chosen on that coin's 2020-2023 and judged once on 2024-2026, after costs and
    funding.
  - On 2020-2023 every coin's best looked strong (median +66% a year). On 2024-2026 those picks
    made money on 41% of coins (median −5% a year). One rule for all coins did better than each
    coin's own pick.
  - Bitcoin's pick made +5% a year, the same as holding it.
  - [docs/single-coin-study.md](docs/single-coin-study.md) has the numbers.
- **Risk setup** (since 0.10.0, off by default): one choice of how much risk to take sets every
  risk setting for the balance you have. **Conservative**, **Balanced**, **Aggressive** or
  **Gambler** decides the Auto Trader's risk per trade, Kelly fraction, pairs at once, max
  leverage, open-risk caps, position size cap, daily loss limit, trades per day and drawdown steps,
  and the Odds trader's risk per trade, trades at once, leverage, caps and daily loss limit. Each
  mode has bounds no setting may leave (risk per trade and max leverage: Conservative 0.1-0.5% at
  1-3x, Balanced 0.5-1% at 2-10x, Aggressive 1-3% at 5-25x, Gambler 5-20% at 20-100x). With AI on, the AI
  chooses inside those bounds from the balance, the free margin, open trades, the drawdown and
  today's result, and says why; with AI off, without a key or when the AI fails, built-in rules
  choose: the middle of the mode, fitted to the balance (a small balance gets fewer pairs and
  trades at once and the risk the exchange's minimum order needs; a large one less leverage and a
  smaller position cap). It sets them again when the balance moves 20%, once a day, and when the
  mode or the account changes, and passes them to running traders at once. While it is on, the
  settings it decides are shown, not edited; turned off, they stay as it left them. Gambler can
  lose most of the balance in a few trades: use it only with money you can lose.
- Sizing from your real balance: every loop reads the account (equity, positions). Risk per trade is
  a fraction of the Kelly size from the pair's backtest (1/4, 1/2 or full Kelly), always capped by
  your max risk per trade, by the max open risk across all pairs and by the max position size; it
  uses only as much leverage as a position needs, up to your max. After the daily loss limit it
  opens nothing new until 00:00 UTC. Every order goes through the same risk manager as the autopilot.
  No sizing method guarantees profit: full Kelly maximises growth only if the backtest edge is real,
  and it is usually smaller live, so the default is 1/4 Kelly.
- Portfolio limits: open risk is capped across all pairs (3%) and per side (2%: most coins follow
  Bitcoin, so three longs are close to one bet). A stop moved past the entry counts as no risk.
  The **Caps** switch turns these caps and the daily loss limit off (then only the risk per trade
  and the max position size limit a trade). Risk per trade, the caps and the daily loss limit can
  each be set up to 100% of equity; above 5% a trade the window warns that a few losses in a row
  can wipe out most of the account.
- **Use AI** (Settings > AI, on by default): turned off, nothing uses the AI: no Ask, no AI rounds
  in the Lab, no autopilot, scans without the AI's review, and the Auto Trader trades by its rules
  (the AI modes wait until AI is on again). Auto-trading a chart's own calls needs no AI and still works.
- Drawdown guard: measured from the highest equity it has seen, risk per trade is halved at 5%
  down, quartered at 10%, and at 20% it opens nothing new until you press **Reset high-water mark**
  (levels configurable).
- **Watchdog**: every closed trade is scored in R and compared with what the pair's backtest
  called normal. A pair is paused after clearly more losses in a row (more than the backtest's worst
  + 2, or x1.5), a deeper drawdown in R than the backtest ever had (x1.5 or + 3R), or a losing
  average over 15+ live trades. A paused pair still manages its open position; **Resume** it in the
  window, `--resume-paused` in the terminal, or let a rescan give it a different strategy.
- Every managed position must have a stop on the exchange: one found without a stop (after a
  restart, or set by hand) gets the strategy's stop at the next bar.
- **Is the AI worth it?** Every rule signal is also followed bar by bar on paper. In *Rules + AI
  check* the window shows what the rules alone made on those signals and what they made with the
  AI's skips and size cuts; in *AI decides* it compares the AI's own closed trades with the rules
  followed on paper. Both in R, so the numbers do not depend on position size.
- **Restart-safe**: pairs, open trades, live records, pauses, the high-water mark, today's counters
  and the AI score are saved to `auto_state_<env>.json`. After a restart it carries on with the same
  pairs until the next scan is due, adopts positions it finds on the exchange for its pairs, scores
  trades that closed while it was off when the fills are still available, and leaves positions on
  other symbols alone.
- **Telegram alerts** (optional, Settings > Alerts): entries and exits, pauses, the daily loss
  limit, the drawdown stop, failed orders and a daily summary.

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

The Auto Trader sizes the position cap from your equity, and allows at least two new trades a day
per pair it trades. The Odds chart's calls, as a strategy or in the Odds trader, skip the
reward/risk minimum: their target is nearer than their stop by design (before 0.8.0 that
minimum quietly refused every Odds trade in the Auto Trader). The Odds trader uses its own risk per
trade, max leverage and caps instead of these limits. Risk per trade and the daily loss limit go up
to 100% of equity.

It also refuses to pyramid or flip (an opposite position must be closed first), refuses
stops on the wrong side of the price, switches off after three failed AI calls in a row,
and stops if you change the chart's symbol or timeframe. On a Live account it asks for one
confirmation that lists its limits, and the app always starts in Paper mode. Every decision, risk verdict and
execution result is written to `journal.jsonl`.

## Android

The `android/` folder holds Candlewick for Android: charts (all sixteen chart types, including
the Forecast, Odds, Compass and Tide charts, pulse candles, the Proof chart and equal-volume candles, in full
screen and landscape if you like), Paper / Demo / Testnet / Live trading, the Strategy Lab and
the Auto Trader, the Odds trader (many markets' Odds calls traded automatically, a set number
at once, in a tab of its own), the Gainers trader (buys the coins the Gainers radar finds likely
to rise 10% in a day, in a tab of its own) and the Echo trader (echobot's daily trend book on a
budget of its own, 200 USDT by default, in a tab of its own) running in the background, the risk setup's four modes, a tap on a
position to open its chart with its strategy, built on the same C++ engine as this app
with a Kotlin + Jetpack Compose interface. It opens where you left off, also after the phone
restarts: the tab, the sheet or ticket that was open, how far each screen was scrolled, your forms,
each chart's position, the Lab's results and a Lab run that was interrupted. Claude is used through the Anthropic API with your key, since the Claude Code CLI
does not run on phones. A strategy the AI suggests can be auto-traded: it is turned into rules,
backtested with the Lab's checks, then pinned in the Auto Trader, which keeps trading in the
background (also after a restart) until you stop it. Or everything runs on your own VPS, with the
phone as its screen (below). Build and install steps are in [android/README.md](android/README.md).

## Run it on your VPS

`candlewick-server` runs the same engine on your own Linux server, all the time: market data, the Auto Trader,
the Lab and the AI. The Android app becomes its screen and remote control. Closing the app or losing signal then
interrupts nothing. The connection is built for slow mobile internet: the chart travels as small changes
(about 300 bytes for a price tick, instead of 112 KB for the whole chart). The app keeps a light connection
that shows the server's trades and alerts as notifications.

Setting it up takes three commands on the VPS (`sudo sh server/install.sh` builds the server, installs it
as a service and prints a pairing code). After that, pairing takes one paste in the app. The guide, with
security and firewall notes, is in [server/README.md](server/README.md).

## echobot 2.0 (separate Python bot)

`echobot/` is a standalone Python bot for Binance or Bybit USDT perpetuals, controlled
from Telegram. The app does not need it: its strategy also runs inside Candlewick as the
**Echo trader** (above). It holds the 8 coins with the strongest
volatility-adjusted trend, long and short, rebalanced daily and scaled to a volatility
target. It was rebuilt from echobot 1.1.1 after an independent backtest.

In a replay of the bot's own code on 678 Binance perpetuals (delisted ones included,
7 bps a side, real funding), it made 181% a year from April 2020 to November 2026, with a
Sharpe of 1.60 and a worst drawdown of −54% (echobot 2.0.2, which fixed a sizing bug on
delisted coins; 2.0.1 measured 182% and 1.61). 2025-2026 was held out during design and
made 124% a year with a Sharpe of 1.35. One day in March 2020 lost 63%. Leveraged
futures can lose everything. On a $200 account it averaged about $0.60 a day at first,
and made at least $2 in 54% of months and 91% of years.

The study: [docs/echobot-2-study.md](docs/echobot-2-study.md). Setup:
[echobot/INSTALL.md](echobot/INSTALL.md).

## Building

Requirements: a C++20 compiler (GCC 11+ or Clang 14+), `pkg-config`, **SDL3**, **libcurl**, **OpenSSL 3**,
and OpenGL 3. Live prices use libcurl's WebSocket support when it has it (`curl --version` lists `ws wss`);
otherwise a built-in WebSocket client takes over.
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
./build/candlewick --backtest BTCUSDT 1h 4000  # Strategy Lab leaderboard (add 1 for an AI round;
                                               # --renko [BOX], --heikin-ashi,
                                               # --volume-candles [USDT] or
                                               # --pulse-candles for those bars)
./build/candlewick --decide ETHUSDT 4h         # dry run: what would the autopilot do right now?
./build/candlewick --scan --tf 1h --pairs 3    # suggest the best pairs to trade (no trading)
./build/candlewick --auto --env paper --mode rules --tf 1h --pairs 3   # trade until Ctrl+C
```

`--auto` keeps running and does everything by itself: scan, backtest, pick, trade, rescan. Its
options (`candlewick --help`) default to the Auto Trader settings saved by the app:
`--env paper|demo|testnet|live`, `--mode rules|ai-check|ai`, `--tf 15m..1D` (one timeframe), `--pairs`,
`--universe`, `--min-turnover`, `--symbols BTCUSDT,ETHUSDT`, `--no-news`, `--no-ai-scan`,
`--include-tradfi`, `--rescan HOURS`, `--sizing conservative|balanced|aggressive`, `--risk`,
`--all-timeframes`, `--tailor N`, `--no-fill`, `--candles-only`, `--no-renko`, `--no-heikin-ashi`, `--no-volume-candles`, `--no-pulse-candles`,
`--leverage`, `--daily-loss`, `--total-risk`, `--side-risk`, `--drawdown-stop`, `--no-watchdog`,
`--resume-paused`, `--reset-high-water`, `--telegram-chat ID`, `--test-alert`, `--balance` (paper).
The Telegram bot token comes from the app's Alerts settings or `CANDLEWICK_TELEGRAM_TOKEN`. Paper trading from the terminal
uses its own account file, `paper_auto.json`. Ctrl+C stops it; open positions keep their stop-loss
and take-profit on the exchange. For `--env live` it asks you to press Enter to confirm; when it runs without a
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

- **Claude through the API**: Settings > AI > Your own AI, preset *Claude - Anthropic API*, and an
  API key from platform.claude.com, then pick the model and effort there. Requests go to the
  Messages API, with structured outputs for JSON replies.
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
Deposits land in the **Funding** wallet, which cannot trade: move USDT to Unified Trading (the app's
**Move to trading** button does it if the key has the Account Transfer permission). If you restrict
the key to IP addresses, include the machine that trades: your computer, or your VPS when the server
runs there.

Where `api.bybit.com` is blocked, market data (charts, tickers, history) can come from Bybit's
alternative domain: `export CANDLEWICK_BYBIT_REST=https://api.bytick.com` and
`CANDLEWICK_BYBIT_WS=wss://stream.bytick.com/v5/public/`. Orders always go to `api.bybit.com`.

## Files

| Path | Contents |
|---|---|
| `~/.config/candlewick/config.json` | Settings, indicators, watchlist, risk limits |
| `~/.config/candlewick/keys.json` | API keys and the Telegram bot token, only if you chose to remember them |
| `~/.local/share/candlewick/paper_account.json` | Paper balance, positions, history |
| `~/.local/share/candlewick/paper_auto.json` | Paper account used by `--auto` in the terminal |
| `~/.local/share/candlewick/auto_state_<env>.json` | Auto Trader pairs, open trades, live records, pauses, high-water mark |
| `~/.local/share/candlewick/odds_state_<env>.json` | The Odds trader's markets, open trades and records |
| `~/.local/share/candlewick/gainers_state_<env>.json` | The Gainers trader's markets, open trades, records and waits |
| `~/.local/share/candlewick/echo_state_<env>.json` | The Echo trader's money, positions, targets, fees, funding and log |
| `~/.local/share/candlewick/echo_keep_running.json` | Present while the Echo trader should run (it resumes after a restart) |
| `~/.local/share/candlewick/journal.jsonl` | Every autopilot decision and outcome |
| `~/.local/share/candlewick/analyses.md` | Every Claude analysis and strategy (readable text) |
| `~/.local/share/candlewick/claude_history.json` | Claude results reopened by the app |
| `~/.local/share/candlewick/candlewick.log` | Application log |

## Code layout

```
src/
  core/        small utilities, logging, worker threads
  net/         libcurl HTTP, WebSocket client (libcurl or built in), HMAC-SHA256 signing
  bybit/       Bybit V5 REST client and JSON parsers
  market/      candle history, live stream, order book, tickers
  indicators/  indicator math and the indicator registry; the chart engines (Proof, Pulse, Tide,
               Compass, Odds, Forecast with its fitted weights in forecast_model.hpp, Gainers),
               Fibonacci clusters and MTF support / resistance (levels.cpp), chart patterns
               (patterns.cpp), Turtle channels (turtle.cpp), Elliott waves (elliott.cpp)
  trading/     Broker interface, paper simulator, Bybit broker, risk manager
  ai/          Claude CLI runner, OpenAI-compatible client, prompts, autopilot, AI strategies
  backtest/    strategy rule format, backtest engine, built-in library, Strategy Lab, runner, scanner
  auto/        Auto Trader (multi-pair scanning and trading, used by the window and --auto),
               the Odds and Gainers watches, the Echo trader (echobot's trend book),
               watchdog, drawdown guard and shadow trades
  notify/      optional Telegram alerts, and the alert feed the VPS server sends to phones
  engine/      the JSON command engine shared by the Android app and the VPS server
  server/      candlewick-server: HTTPS API, pairing, chart deltas (built with `make server`)
  news/        RSS and Bybit announcement news for the AI
  app/         UI: chart renderer, panels, settings, theme
tests/         unit tests (indicators, signing, parsing, paper broker, risk, CLI runner, Claude API
               client, backtest validation, watchdog, state)
android/       the Android app: the same core compiled with the NDK, a JNI engine and a Compose UI
server/        install script and guide for running candlewick-server on a VPS
third_party/   Dear ImGui 1.93.0, ImPlot 1.1, nlohmann/json 3.12.0 (MIT)
```

Network calls run on worker threads and post results back to the UI thread, so the
interface never blocks. The paper simulator does not model funding payments or slippage (the
backtester does).

## License

No license has been chosen yet. Third-party code in `third_party/` keeps its own MIT licenses.
