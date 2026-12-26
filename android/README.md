# Candlewick for Android

The Candlewick terminal on your phone: charts, trading, the Strategy Lab and the Auto Trader, with
the same C++ trading engine as the desktop app (backtester, luck checks, risk manager, paper and
Bybit brokers, watchdog) and a native Kotlin + Jetpack Compose interface designed for touch. It can
also run everything on your own VPS, with the phone as its screen and remote control (below).

![The Odds chart on BTCUSDT 1h: NEUTRAL, LONG 53% and SHORT 57% against the 56% and 59% a call needs, and its record (31 calls, 52% came true); how it works, with the 0.6 day-move target and the stop a little farther at 0.75; the Odds trader's loss control with the tight stop (about 3 in 5 calls come true, a loss costs about 1.4 kept ones, +0.039 R a call in 2020-2023 and +0.063 R in 2024-2026 on 1h); the Odds trader running on Paper; and its watched markets with the log line "target 0.60 and stop 0.75 day moves"](docs/screenshots.png)

<sub>Rendered by the screenshot test. All market data is simulated.</sub>

> **Read this first.** Candlewick can place real orders with real money. Crypto futures are
> leveraged and volatile, and no backtest or AI can predict markets. Start on **Paper**, then Bybit
> **Demo**. Use API keys with trading permission only (never withdrawals) and only risk money you can
> afford to lose. No warranty.

## What is in it

Eight tabs at the bottom (Markets, Chart, Trade, Lab, Auto, Odds, Gainers and Echo), settings behind the gear on the chart:

- **Chart**: every Bybit market, all 13 timeframes and the sixteen chart types of the desktop app:
  the **Forecast chart**, the **Odds chart**, the **Compass chart**, the **Tide chart**, **pulse candles** and the **Proof chart** (all below), candles, hollow candles,
  **volume candles**, Heikin Ashi, Renko, OHLC bars, line, step line, area and baseline. The
  full-screen button turns any of them into a landscape chart (below). Volume candles are either time candles whose width follows volume, or
  **equal-volume candles** that close each time the same USDT volume has traded (the average candle
  volume, or an amount you set). All 25 indicators, your position with its stop, target and
  liquidation price drawn on the chart, backtest trades from the Lab and the AI's example trades.
  Drag to scroll (with fling), pinch to zoom, drag the price axis to stretch it, press and hold for a
  crosshair with the bar's prices, double-tap to go back to the latest bar. Older history loads as you
  scroll left; prices update live over Bybit's WebSocket. The eye button next to **Ask AI** hides
  the summary box above the chart and the text on the chart (touching the chart still shows the
  prices); the box's own × hides it too.
- **Markets**: favourites, USDT perpetuals, spot and inverse markets with search and sorting by
  volume, gainers or losers. Tap a star to keep a market in Favourites.
- **Trade**: Paper, Bybit Demo, Testnet and Live accounts. An order ticket with market and limit
  orders, size in USDT with quick percentages, leverage, stop-loss and take-profit presets and the
  margin, fee and loss at the stop shown before you send. Positions with close and edit-stops,
  open orders, your fills and the live order book. **Tap a position** to open its chart with the
  settings of the trader that holds it (see [Tap a position to see its strategy](#tap-a-position-to-see-its-strategy)). Switching to Live, and starting trading with
  real money, is one tap on a clear red button in a confirmation (no typing); Live orders ask for
  confirmation too. The ticket stays open until the order is filled (or placed, for a limit order) and
  says **Not placed** with the reason when it is refused, for example **insufficient margin**, so an
  order never fails silently. **Stop everything** cancels all orders and closes all positions. When there is
  nothing to trade with, the ticket and the Trade tab say why and offer the fix (see
  [When Buy or Sell says the balance is zero](#when-buy-or-sell-says-the-balance-is-zero)).
- **Lab** (Strategy Lab): backtests about 120 strategies on the chart's market and on the bars the
  chart shows (candles, Heikin-Ashi, Renko bricks, equal-volume or pulse candles), with fees, slippage and
  Bybit's real funding, and the same checks against luck as the desktop app: development periods,
  the luck bar from shuffled prices, nudged settings and the untouched holdout. Optional AI rounds
  propose more strategies. Each result shows its checks, equity curve against buy and hold, rules
  and trades; **Trade it** runs it on the chart's market through your risk limits.
- **Auto** (Auto Trader): scans the most liquid USDT perpetuals. By default it searches only the
  **trend rules** on 4h and daily candles, the one group that held up when the choice itself was
  tested (below). With **Trend rules only** off, it searches everything: 30m to 12h, five kinds of
  bars (candles, Heikin-Ashi, Renko, **volume candles** and **pulse candles**), and the calls of
  the four charts that make their own (**Odds**, **Compass**, **Tide** and **Proof**). Each of
  those can be switched off. It keeps only validated strategies and trades the best pairs, with Kelly-based sizing, portfolio and drawdown
  limits, the watchdog and the three modes (Rules, Rules + AI check, AI decides). It keeps running
  with the screen off: a notification shows what it is doing and has a **Stop** button. **Caps**
  switches its open-risk caps and daily loss limit on or off, and risk per trade goes up to 100%
  (with a warning above 5%). The **Risk setup** at the top of the tab sets all of that for you
  (below). Searching every timeframe and bar type at once no longer runs the phone out of memory.
- **Odds** (the Odds trader, below): a trader of its own that reads the Odds chart of many markets and
  trades their calls, with its own start and stop, risk, caps and log.
- **Gainers** (the Gainers trader, below): a trader of its own that reads the Gainers radar (the
  chance of a +10% day, from what came before past gainers) on many markets and buys the likeliest,
  with a stop, a trailing stop and a 24-hour limit.
- **Echo** (the Echo trader, below): echobot's daily trend book on a budget of its own (200 USDT by
  default): up to 8 coins long or short, sized to 80% yearly volatility, rebalanced every day at
  00:05 UTC.
- **Ask AI** (on the chart): an analysis of the chart, or a strategy with past example trades that
  are checked against the real candles and can be drawn on the chart. A suggested strategy has an
  **Auto-trade this strategy** button (see below). **Settings > AI > Use AI** turns every AI feature
  off: Ask AI and the Lab's AI rounds disappear, and the Auto Trader trades by its rules.
- **Where you left off**: the app reopens on the tab, sheet or ticket you had open, scrolled where you
  were, with your forms filled in, also after it was closed or the phone restarted.

## The Forecast chart

![The Forecast chart: candles with swing labels (HH, LH, LL), a dashed CHoCH line and a BOS line, the amber distribution strip along the bottom, a faint dotted line of past forecasts, and a green line 8 bars ahead inside a shaded band with the chip "+0.21% in 4 bars"; above it UP +0.21% in 4 bars, Wyckoff distribution, lower highs and lows, last break up (CHoCH), ends higher 55%, and its record](docs/forecast-chart.png)

Candles, and a line to where price is expected 1 to 8 bars ahead. Pick **Forecast** in the
chart-type menu (it is first; a VPS older than 0.15.0 offers the update command instead).

- **The line ahead** starts at the last closed candle. The dot on the 4th bar carries a chip with
  the move expected ("+0.21% in 4 bars"); the shaded band is where 8 in 10 closes landed in testing.
  Green leans up, red leans down, grey means the readings cancel out.
- **Market structure**: HH, HL, LH and LL label each swing high or low against the one before;
  dashed lines run from a swing to the close that broke it, **BOS** with the trend and **CHoCH**
  against it.
- **Wyckoff**: the strip along the bottom is the phase (blue accumulation, green markup, amber
  distribution, red markdown); tags mark Spring, UT (upthrust), SOS and SOW (signs of strength and
  weakness) and the SC and BC climaxes. Tap a tag for what it means.
- **What came of it**: a faint dotted line shows what each past forecast expected 4 bars later.
  Touching a candle shows its phase, the forecast made at its close and what was expected there.
- **The summary** above the chart: UP, DOWN or NO CLEAR LEAN with the move expected, the Wyckoff
  phase and structure now, the chance it ends higher, its record on this market, and **How it
  works**: what weighs now by group (trend, momentum, volume, volatility, candle, structure, Wyckoff)
  and the readings that move it most. **Auto-trade** backtests its strong calls on this market first.

The weights come from 58 readings fitted on 678 Binance coins over 2020-2023. On 2024-2026 it was
right about the direction 4 bars ahead 50.5% (1h), 50.6% (4h) and 51.8% (daily) of the time: about
a coin toss, and its strong calls did not pay after costs. The band held (79-80% of closes inside).
Treat the line as a map of what the indicators say together, not as a promise.
[docs/forecast-study.md](../docs/forecast-study.md) has the study.

## The Odds chart

Calls that likely come true, with how likely, in big letters above the chart: **SHORT 60%**,
**LONG 58%**, or **NEUTRAL** with the reason. Pick **Odds** in the chart-type menu.

![The Odds chart on the desktop: a blue glow around each close, green target boxes and faint red stop boxes, the chance of each call, ticks and crosses where calls ended, and the summary with the call now, the chart's record and chance alone](../docs/odds-chart.png)

A call is one promise, made at a bar's close: **price touches the target before the stop**. The target
is 0.6 of a typical day's move from the entry on 1h bars and longer (0.3 on shorter ones), the stop is
farther (0.75 day moves the other way with the default tight stop), so most calls are answered within a
day. The typical day move is how much the price moved bar to bar over
the last 7 days, scaled to a day.

- **No candles.** Around each close, a glow is as bright as the chance that price touches that level
  within a day. Past the last bar, the glow shows where price can reach next.
- **Each call**: a green box from its entry to its target, a faint red box to its stop, and its chance
  (such as **60%**) where it was made. Where it ended: **✓** the target came first, **✗** the stop
  came first, **–** neither within 7 days. The call that is still open has its word at the right edge,
  by its target, such as **SHORT 60%**.
- **Tap a chance or a mark** for the call's card: when and where it was made, its target and stop, how
  long it took and what it made after fees and funding. The open call has **Trade this call** (the order
  ticket with the call's own target and stop), and the box above the chart has **Auto-trade** (below).
- **The box above the chart**: the call now with its chance and its target and stop (or why it is
  NEUTRAL), then the chart's record on this market: how many calls came true, the average call after
  costs, and **by chance**, how often the same call came true at any bar. Press and hold the chart to
  read the chance of each side at any bar.

**Its chance.** Seven readings, all in units of the market's own noise: the trend over 4 to 30 days,
where price sits in its 7-day range, the moves over the last bar, 4 bars and a day, the last bar's volume
against its average, and the last day's noise against the week's. A model fitted on 2020 to 2023 turns
them into a chance; a side calls when its chance is in the top tenth of the bars. The model was fitted
with the near target and a stop of 1.5 day moves, and the chance shown is measured again for the target
and stop in use: a closer stop is touched more often and a farther target less often, so on 1h a call
shows about 60% where the near target showed 74% and the wide stop 87% (out of sample, SHORT calls given
58-60% came true 57-64% of the time). One call is shown at a time,
the chart never looks ahead, and **after a call that lost it rests 48 hours** on that market (the reason
line says how long is left): broken calls come in runs.

**Strict.** Every candidate call of each side is also traded on paper: in at the close, the target as a
resting limit order, the stop as a market order with slippage, taker fees and funding. After 30 answered
paper calls a side switches on when their evidence (average over standard error) reaches +1 and off at
-1. Until then SHORT is on and LONG is off, because LONG calls lost money after fees when it was tested.

**Why the stop is tight (0.11.0).** With the old wide stop (1.5 day moves) most calls came true, but one
broken call cost about 5.5 kept ones, and on 2024-2026 the losses ate all the wins. Measured on 8 coins
(BTC, ETH, SOL, BNB, XRP, DOGE, ADA, LINK; Binance futures 1h bars; the chances fitted on 2020 to 2023 and
judged on 2024 to 2026, which played no part in fitting them), one call at a time per coin, in R (the loss
at the stop), after fees, slippage and funding:

| Stop, rest after a loss | Came true | 1 loss costs | 2024-2026 | Worst run | Coins ahead |
|---|---|---|---|---|---|
| Wide 1.5, none (before 0.11.0) | 84% | 5.5 wins | **−0.012 R a call** | −80 R | 2 of 8 |
| Medium 1.0, 48 h | 79% | 3.8 wins | +0.004 R | −41 R | 4 of 8 |
| **Tight 0.75, 48 h (default)** | 75% | 2.9 wins | **+0.017 R** | −38 R | 5 of 8 |

Tight with the rest was ahead in 2020-2023 (+0.018 R) and in each unseen year: 2024 +0.006 R, 2025
+0.007 R, 2026 +0.038 R a call (+0.10% a call after fees, 2,926 calls); it lost on BTC, ETH and BNB. On
15m bars (5 coins) it made +0.029 R a call against +0.019 R with the wide stop, with a deeper worst run
(−29 R against −19 R). Closing trades early (after some hours, when the chance fell, on a close against
the call, or at break-even) did worse on the unseen years every time. The stop and the rest are the Odds
trader's settings (**Odds** tab, **How it trades**, **Loss control**) and the chart follows them.

**Why the target is farther (0.13.0).** On 1h bars and longer the target is 0.6 day moves instead of
0.3: fewer calls come true (61% instead of 75%), but one broken call now costs about 1.4 kept ones
instead of 2.9. The same 8 coins with the tight stop and the 48 h rest, replayed the way the app runs
(each month's calls from the year of bars before it):

| Target (1h bars) | Came true | 1 loss costs | 2020-2023 | 2024-2026 | Worst run | Coins ahead |
|---|---|---|---|---|---|---|
| Near 0.3 (before 0.13.0) | 75% | 2.7 wins | +0.014 R | +0.016 R | −47 R | 5 of 8 |
| **Far 0.6 (default)** | 61% | 1.4 wins | **+0.039 R** | **+0.063 R** | −45 R | 5 of 8 |

It was ahead in 2024 (+0.049 R) and 2026 (+0.145 R) and about flat in 2025 (−0.006 R). On 678 Binance
USDT perpetuals since 2020 (delisted ones included), traded the way the Odds trader runs (the 10 most
traded at each hour, 3 trades open), it made about 26 R a year in 2024-2026 against 14 R with the near
target, ahead in every year from 2020 to 2026, with a shorter worst run (24 R against 33 R). It was chosen
on 2020-2023 alone: farther targets (0.9, 1.2) made more in 2024-2026 but less in 2020-2023. On 15m bars
it did worse (+0.004 R against +0.019 R a call), so bars shorter than 1h keep the near target.

**Be careful.** Part of the hit rate is chance: with the far target and the tight stop a call has to come
true about 57% of the time just to break even (74% with the near target, 85% with the near target and the
wide stop). The edge is thin: Bybit fills a take-profit as a market order, which costs part of it (about
an eighth on 1h, most of it with the near target), and a run of broken
calls can wipe out weeks of kept ones. It needs a 15m chart or longer. Nothing promises that the next
call comes true.

## The Compass chart

One word, in big letters above the chart: **LONG**, **SHORT** or **NEUTRAL**, with what the call has
made so far. Pick **Compass** in the chart-type menu (second, after Odds).

![The Compass chart on the desktop: a pearl path colored by the call, call arrows, result tags, green and red lanes against each entry, and the summary with the call, its record and the luck check](../docs/compass-chart.png)

- **The path** joins the closes in the color of the call held then: green LONG, red SHORT, gray
  NEUTRAL. Zoom in and each close is a **pearl**.
- **▲ or ▼** marks where a call was made, a square where it ended, and the tag says what it made after
  fees and funding. The call that is still on has a solid tag, such as **LONG +4.1%**.
- **The lanes**: from each call's dashed entry line, green while the call is ahead, red while it is
  behind.
- **Tap an arrow** for the call's card: when and where it was made, when it ended and what it made.
  The call that is still on has **Trade this call** (the order ticket, with a wide safety stop) and
  the box above the chart has **Auto-trade** (below).
- **The box above the chart**: the call, its result so far and how long it has been on (or why it is
  NEUTRAL), then the chart's record on this market: how many calls, how many won, the average call
  after costs, and following the calls against holding. **How it works** has the rest.

**The rule.** For every bar, the move over the last 4, 7, 14 and 30 days, each divided by the market's
normal noise over that span, averaged. A call starts when the average passes +0.5 (LONG) or -0.5
(SHORT) and ends when it falls back through 0. Each call is made at a close with only what was known
then; the bar that is still forming never starts or ends one.

**Strict.** Every possible call of each side is also traded on paper, with fees and funding. A side
only calls while its own paper calls on this market have paid: after 5 finished ones it switches on
when their evidence (average over standard error) reaches +1 and off at -1. Until then LONG is on and
SHORT is off, because short calls lost money on crypto when the rule was tested. The chart loads up to
a year of history for this record. **How it works** shows both sides' paper records and the **luck
check**: the same rules on the same moves in a random order, where no trend is real.

**What it did before it was built.** On 8 coins (BTC, ETH, SOL, BNB, XRP, DOGE, ADA, LINK; Binance
futures, 0.06% fees a side and the real funding) the rule was fixed on 2020 to 2023 and then run on
2024 to 2026, which played no part in choosing it. Following its calls on 1h and 4h bars made about
+21% a year on average, against about +4% for the same rule on shuffled prices (it beat 98% of the
shuffles); on 15m bars (5 coins) +34% against +16%. Per coin it was mixed: it lost a little on SOL,
and on LINK on 4h bars. Only about one call in three won; the wins were about three times the size
of the losses. Holding the coins outright made more over 2024 to 2026: the calls earn their keep by
sitting out the big falls (in 2022 they lost 17% while holding lost 83%).

**Be careful.** That is no promise that the next call wins, or that following them pays on your
market: check the record in **How it works**, and the luck check next to it, before trusting it.
1m and 3m charts do not have the months of history it needs. Read NEUTRAL as "no clear trend", not
as a reason to trade the other way.

## The Tide chart

A chart with no candles. Pick **Tide** in the chart-type menu (third, after Odds and Compass).

A candle chart gives every wiggle the same weight, and a moving average or a trend line looks at one
time scale chosen in advance. Tide asks one question for every bar and every time scale from 2 to
256 bars at once: was the move over that span bigger than noise? What is left is where the market
is really heading, at which time scales, and how sure that is.

- **Tide bars** instead of candles: each bar is its high-low range with a bright mark where it
  closed, **gray unless the bar's own move beat noise**, then faint, solid or bright green or red
  (leaning, clear, very clear: the spectrum's scale below). A candle's color only says whether it
  closed above its open; a Tide bar says whether its move meant anything.
- **The line** joins the closes, colored by the tide: green while the trend is up at most time
  scales, red while it is down, gray while the moves are no bigger than noise.
- **The spectrum** under it has one row per time scale (15 of them, about half an octave apart):
  the last 2 bars at the top, the last 256 at the bottom. The labels on the right say how long each
  one is; on 1h that is 2 hours to 11 days. Each cell is the move over that span, measured in noise
  units. Dark cells are noise. Faint color is leaning (1 to 2 units: noise alone does that about a
  third of the time). Solid is clear (2 to 3 units: about 1 time in 22). Bright is very clear (3 or
  more: about 1 time in 370).
- **The top row** is the tide's strength, from -1 to +1: how much the scales from 4 to 128 bars agree.
- **A ring on the line is a turn.** The tide turns up when nearly all of those scales agree the
  trend is up (strength +0.6), and down at -0.6. A solid ring is strong: earlier turns the same way
  had already done clearly well on this chart.
- **Tap a ring** for that turn's card: how the turns before it did and what this one did over the
  next 10 bars. A turn from the last few bars has **Trade this turn**, which opens the order ticket
  with a stop of about two typical 10-bar moves.
- **Press and hold** to read any bar: its close and the tide's strength, and, with your finger on a
  row of the spectrum, the move over that span and how often noise alone does that.
- **The strip above the chart** says in plain words which way the tide runs now, where the move is
  beyond noise and when the last turn was, with the turns' record on this market.
- **How it works** has the full record: every turn is traded on paper the same way (in at the next
  bar's open, out 10 bars later, 0.15% costs charged), for all turns, up, down and strong ones, next
  to the **luck check**: the same chart on the same bars in a random order, where no trend is real.

Each bar's move is measured against the volatility known before it, so a calm week and a wild one
read alike, and nothing on the chart uses a later bar. The bar that is still forming is drawn but
never makes a turn.

**How good are the turns?** Tide was measured before it was built, on real histories (EURUSD hourly;
Google, the S&P 500 and the Nasdaq daily). Turns came about as often on real prices as on shuffled
ones (12 to 16 per 1,000 bars, against 15 to 17). After 10 bars they had gone the right way 54% of
the time on EURUSD, 57% on Google, 48% on the S&P 500 and 44% on the Nasdaq: none of these is
further from a coin flip than chance explains, and no turn earned the strong mark on any of them.
Other detectors tried on the way (change-point detection, time-series momentum, moving-average
crossings and a vote of all of them) did no better after costs. So read Tide as a clear picture of
which way a market leans, at which time scales and how sure that is. It does not make the next turn
win, and the record in **How it works** tells you how its turns have done on your market. The
Strategy Lab and the Auto Trader can test and trade the turns (**Tide turns** strategies, followed,
faded or strong only), with the same luck checks as every other strategy.

## Pulse candles

A new kind of candle: candles on the market's own clock. Pick **Pulse** in the chart-type menu
(fourth, after Odds, Compass and Tide).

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
out from noise. Pick **Proof** in the chart-type menu (fourth, after Pulse). Prices are never changed:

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

## Fibonacci clusters and MTF support / resistance

![Fibonacci clusters on simulated BTCUSDT 1h candles: the nearest resistance zone above the price as a red shaded step and the nearest support zone below it as a green one, each jumping to a new level as swings complete](docs/fib-clusters.png)

Two indicators on the price (since 0.17.0; **Indicators**, then **Add on the price**). Each draws
the nearest **support** zone below the close (green) and the nearest **resistance** zone above it
(red) as shaded steps. A zone that price breaks through changes role.

- **Fibonacci clusters**: where the retracements (0.382, 0.5, 0.618, 0.786) and extensions
  (1.272, 1.618) of at least 4 different swing legs agree, within a quarter of a typical bar's range
  (ATR). The legs are between swings of 5, 13 and 34 bars on each side.
- **MTF support / resistance**: where swing highs and lows of the two timeframes above the chart's
  agree. On 15m those are 1h and 4h, on 1h 4h and 1D, on 4h 1D and 1W, on 1D 1W and the month. It
  uses closed candles only. Both timeframes must agree, or three swings of the nearer one.
- Zones more than 6 ATR from the close are not drawn: price cannot reach them in a bar or two, and
  they would squash the candles.
- **More** under a description in the indicator list opens all of it, including how the indicator
  did when measured. That works for every indicator.
- Four built-in strategies trade them with the EMA 200 trend:
  - **bounce**: a rising bar dips into support and closes back above it;
  - **breakout**: a rising bar closes above the whole resistance zone;
  - shorts are the mirror of each.

  The Strategy Lab backtests them on any market (**Trade it** auto-trades a result), and the Auto
  Trader searches them.
- **They were measured before they were added, and the levels did not pay by themselves.** On 661
  Binance perpetuals in 2024-2026, after costs, they earned what the same rules earned at lines
  moved 1-3% off:
  - on 1h bars every version lost a little;
  - on 4h bars the best made +0.08R a trade, not significantly more than nothing.

  The numbers are in [docs/levels-study.md](../docs/levels-study.md). A VPS older than 0.17.0 does
  not have them, and the list says so with the update command.

![MTF support / resistance on simulated BTCUSDT 1h candles: zones from the 4h and daily swings, flatter and farther apart than the Fibonacci zones](docs/mtf-levels.png)

## Chart patterns

![Chart patterns on simulated BTCUSDT 4h candles: falling wedges, symmetrical triangles and a bear flag, each drawn with its two lines, a dashed line through its swings and its name, green where it broke up, red where it broke down, blue while it waits](docs/chart-patterns.png)

One indicator on the price (since 0.18.0; **Indicators**, then **Add on the price**, then
**Chart patterns**) finds eleven classic patterns on swing highs and lows:

- **Wedges**: falling (bullish) and rising (bearish).
- **Triangles**: ascending (bullish), descending (bearish) and symmetrical (either way).
- **Doubles**: double bottom (bullish) and double top (bearish).
- **Heads and shoulders**: inverse (bullish) and plain (bearish).
- **Flags**: bull and bear, after a fast move.

Each pattern is drawn from its first swing to where it broke out or ended: its two lines (for
doubles and heads and shoulders, the neckline), a dashed line through its swings, and its name.
**Green** broke out up, **red** broke out down, **blue** is still waiting for a breakout. Names show
while the text on the chart is shown (the eye button) or while you hold the crosshair, and only on
patterns wide enough to read.

- **Swing bars** (5): how many bars on each side make a swing high or low. Bigger finds fewer,
  larger patterns.
- **Min height ATR** (2): the smallest pattern, in typical bar ranges (ATR).
- **Equal within ATR** (0.5): how close two prices must be to count as equal (double tops, flat
  triangle sides).
- **Volume x** (0): above 0, a breakout bar must trade that many times its 20-bar average volume.
- Five built-in strategies trade a close out of a pattern, the way it points, with the EMA 200
  trend: one each for wedges, triangles, doubles, heads and shoulders and flags. The Strategy Lab
  backtests them on any market (**Trade it** auto-trades a result), and the Auto Trader searches
  them.
- **They were measured before they were added, and they did not pay reliably.** On 661 Binance
  perpetuals in 2024-2026, after costs:
  - on 4h bars they made between −0.07R (wedges) and +0.11R (heads and shoulders) a trade, none
    reliably above zero, and all of it from shorts;
  - on 1h bars they made about nothing;
  - wedges, doubles and heads and shoulders did better than the same trades at random nearby bars;
    triangles and flags did not.

  The numbers are in [docs/patterns-study.md](../docs/patterns-study.md). A VPS older than 0.18.0
  does not have the indicator, and the list says so with the update command.

## Turtles and Elliott waves

![Turtle channels and Elliott wave counts on simulated BTCUSDT 4h candles in a fall: the 20-bar entry channel in green and red, the 10-bar exit channel in thin lines, and red down-counts drawn through their swings, numbered 1 and 2, one named Wave 3 (short) where it sold](docs/turtle-elliott.png)

Two indicators on the price (since 0.19.0; **Indicators**, then **Add on the price**):

- **Turtle channels**: the Turtle traders' rules from 1983, and Linda Raschke's Turtle Soup.
  - **Entry bars** (20): the green line is the highest high and the red line the lowest low of
    that many bars before. System 1 buys a close above the green line and sells a close below
    the red one.
  - **Exit bars** (10): the thin lines. A long ends on a close below the lower one, a short above
    the upper one.
  - **Failsafe bars** (55): System 1 filtered skips a breakout when the last one would have won,
    and takes the 55-bar breakout instead.
  - **N bars** (20): N is the ATR of that many bars; the stop is 2 N.
  - **Turtle Soup** buys a new 20-bar low that closes back above the old low (it fades the
    breakout). **Soup Plus One** waits a bar.
- **Elliott waves**: wave counts on swing highs and lows that keep Elliott's rules, drawn through
  their swings and numbered 1-5 and A-B-C (green for impulses up, red for down), named at their
  end ("Wave 3 (long)", "5 waves up", ...). Names show while the chart's text is shown or while you
  hold the crosshair.
  - **Swing bars** (5): bars on each side of a swing high or low.
  - **Min wave ATR** (2): the smallest wave 1, in typical bar ranges.
  - Four trades: **Wave 3** (a close past 1 after 0-1-2), **Wave 5** (when 4 is confirmed),
    **Five waves done** (a close back past 4, against the impulse) and **ABC done** (a close past
    B after a correction). Each count's own stop and target are used.
- 11 built-in strategies: System 1, System 1 filtered, System 2, System 1 filtered with 4 units,
  Turtle Soup, Soup Plus One, and one per Elliott setup plus "any setup". The Strategy Lab
  backtests them on any market (**Trade it** auto-trades a result), and the Auto Trader searches
  them. The 4-unit one is for backtests only: the Auto Trader neither searches nor trades it,
  because live trading would hold one unit and not match its backtest.
- **They were measured before they were added, and they did not pay reliably.** On 661 Binance
  perpetuals in 2024-2026, after costs, with settings chosen on 2020-2023:
  - Turtles lost a little on every bar length (System 1 −0.05R a trade, System 2 −0.17R), about
    what random entries lost; adding units made every version worse;
  - Elliott setups made between −0.12R (ABC done) and +0.19R (Wave 5, 172 trades) a trade, none
    reliably above zero, and all of it from shorts.

  The numbers are in [docs/turtle-elliott-study.md](../docs/turtle-elliott-study.md). A VPS older
  than 0.19.0 does not have them, and the list says so with the update command.

## Trend rules only (the Auto Trader's default)

<img src="docs/trend-rules.png" width="300" align="right">

Since 0.20.0 the Auto Trader's scan tests only the 55 **trend rules**, on 4h and daily candles.
These are the EMA crosses, Supertrend flips, Donchian breakouts and the Turtle systems. Each
pair trades on whichever of the two bar lengths gives its best trend rule. Turn **Trend rules
only** off in **How it trades** to search everything again.

**Why:**

- Every library strategy was run on 661 Binance perpetuals, 2020-2026, on daily, 4h and 1h bars,
  after costs.
- Then the choosing itself was tested walk-forward. Each month, strategies were picked from
  earlier months only and traded the month after.
- Picking each pair's best past strategy out of everything, as the scan used to, did not pay in
  the months after: about −0.05R a trade on daily bars and −0.03R on 4h. Of 544 ways of
  choosing, the best on 2022-23 made −0.004R a trade on 2024-26.
- Only the trend rules kept making money. On the 20 most traded coins, 4h bars had no losing
  year and daily bars had 6 of 7 up years, at +0.05 to +0.14R a trade.

**This is a small edge, not a large one.** With 3 pairs at 1% risk, it is roughly 5-8% a year
before funding. The AI can still review the pairs with the news, but it designs no strategies
in this mode. A VPS older than 0.20.0 keeps the old search, and the screen says so with the
update command. The numbers are in [docs/tuning-study.md](../docs/tuning-study.md).
<br clear="right">

## Full screen and landscape

![The Tide chart in full screen, in landscape](docs/fullscreen.png)

Tap the full-screen button in the chart's header (next to the gear). The chart fills the whole
screen: the tabs and Android's status and navigation bars go away (swipe from an edge to see them
for a moment), the phone turns to landscape, and the screen stays on while you watch. Every chart
type works this way, with your indicators and the same gestures.

A slim bar on top keeps what you need: the market (tap to change it) and its price, the
timeframes, the chart type, **Buy** and **Sell** (they open the order ticket), and a button that
turns the chart back to portrait if you prefer it upright, full screen still. Back, or the button at
the top left, leaves full screen. Close the app in full screen and it opens in full screen again.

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

## Auto-trading a strategy from the AI, the Lab or a chart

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
pairs). The Strategy Lab's **Trade it** pins its strategy the same way.

**Auto-trade** in the box above the **Odds**, **Compass**, **Tide** and **Proof** charts does the same with the
chart's own calls on that market and timeframe: the Odds chart's calls (each with its target and stop),
the Compass chart's calls (LONG, SHORT or out), the Tide chart's strong turns or the Proof chart's strong
signals. There is no AI step: the calls are backtested with the same costs and four checks (Odds and
Compass on two years of bars, because each side is switched by its own record; they need a 15m chart or
longer), and once you start it they are traded on as much history as the backtest used, so
the live calls are the chart's calls. For the other chart types the Strategy Lab backtests every
built-in strategy on their bars, and the Auto tab's switches say which bars and charts the scan
searches. The Auto tab lists them under
**Your strategies**, each with **Stop this strategy**; an open position then keeps its stop and is
managed until it closes.

## The Odds trader

The **Odds** tab is the Odds trader: a trader of its own, separate from the Auto Trader, that watches
many markets with the Odds chart and trades their calls by itself. It has its own **Start**, its own
settings and caps, its own log and its own saved state, and it can run with or without the Auto
Trader. It uses no AI. **How it trades** (tap it to change) says what it is set to:

- **Markets**: the N most traded USDT perpetuals (crypto only, at least 5M USDT a day; looked up
  again once a day), or **My list** (type the symbols, like `BTCUSDT, ETHUSDT, SOLUSDT`).
- **Timeframe**: 15m, 30m, 1h, 2h or 4h. The calls were measured on 15m and 1h bars; on 4h they
  barely paid.
- **Trades at once**, **Risk per trade** (the loss at a trade's stop, % of equity, from 0.1% up to
  100%, with a red warning above 5%) and **Max leverage** (1x to 100x; a trade uses only as much as
  it needs, and the exchange's limit applies).
- **Join open calls** (on by default): also enters a call made earlier that is still open, while at
  least 70% of its move to the target is left. A market whose chart shows **SHORT 87%** is then
  traded now instead of at its next call. Off, it trades only calls made at the latest close.
- **Caps** (on by default): its open risk across all its trades, its open risk on one side, and a
  daily loss limit after which it opens nothing new until 00:00 UTC (each up to 100%). Off, every
  call is traded at its full risk however many are open, and losing days do not stop it; the tab
  shows **CAPS OFF**.
- **Loss control** (since 0.11.0): the **Stop** is **Tight** (0.75 day moves, the default),
  **Medium** (1.0) or **Wide** (1.5, the stop before 0.11.0), and **Rest a market after a loss** is
  **Off**, **24 h**, **48 h** (the default) or **72 h**. With the wide stop one broken call cost about
  five kept ones and on 2024-2026 history the losses ate all the wins; tight with the 48 h rest made a
  loss cost about three kept ones and was ahead in each of those years (the table under the Odds chart
  above). Since 0.13.0 the calls on 1h bars and longer aim at a target twice as far (0.6 day moves),
  where a loss costs about 1.4 kept ones; the note under the stop says what each stop did with it. After a trade loses, its market shows **resting after a loss until …** and gets no new
  trade until then; the log says so too. The Odds chart uses the same stop and rest. The risk setup
  leaves these two alone.

![The Odds trader's loss control: the stop (Tight, Medium or Wide) and the rest after a loss, with what each did on past data](docs/odds-loss-control.png)

**Scan now (no trading)** reads every market's Odds chart once and lists them: the markets with a
call open now first (the most likely first, with its target, stop and when it was made), then the
rest, each with its call now (**SHORT 87%**, **LONG 86%** or **NEUTRAL**) and how many of its calls
came true.

**Start the Odds trader** runs it in the background or on your VPS until you stop it, also after the
app closes or the phone restarts. At every bar close it reads each market. A call becomes a trade:
in at market, the call's own target as the take-profit and its own stop as the stop-loss, closed at
market after 7 days if neither is touched, like the chart's calls. It never holds more than your
**Trades at once**; when more calls come than there is room for, new calls go before joins and the
most likely first, and each call is traded once. The tab shows its trades open, its open risk and
today's trades, **Watched markets** lists each market with its call now, its chances (L for LONG,
S for SHORT), its trade and its live record, and **Log** says what it did and why it skipped a call.

- **Stop taking trades**: no new trades; open ones keep their target and stop and are managed until
  they close (7 days at most), then it stops by itself. **Take trades again** undoes it.
- **Stop now**: it stops at once. Open trades keep their target and stop on the exchange, but nothing
  closes them after 7 days while it is off.

It manages only the trades it opened: your own positions and the Auto Trader's are left alone, and
the Auto Trader leaves its trades alone. Changes to its settings apply to the running trader at
once. Odds calls are mostly SHORT (LONG switches on only on markets where LONG calls have paid), so
with the caps on they share one side, and the settings say how many trades fit. On Bybit the
take-profit fills as a market order, a little dearer than the resting limit order the chart's record
counts; with the far target on 1h that costs about an eighth of the edge (+0.055 R instead of +0.063 R
a call on 2024-2026, mixed per coin). Nothing promises that the next call comes true. An Odds watch started with
0.8.0 carries on as the Odds trader. On a VPS the Odds tab needs server 0.9.0 or later (0.9.1 to move
it there with your setup, 0.11.0 for the loss control, 0.13.0 for the farther target on 1h; an older one
trades with the wide stop or the near target and the tab says so); it offers the update command when the
server is older.

## The Gainers trader

Every day some coins top the gainers list with +10% or more. The study behind this tab went through
the hourly history of every Binance USDT-M perpetual since 2020, delisted ones included (678
contracts), and compared the hours before a +10% day with all the others:

- hourly swings were bigger (1.5% an hour against 1.05%) and rising over the last day;
- 24h volume was back near its 30-day normal (0.95-0.99x, against 0.75-0.79x for the rest);
- the coins were younger (about 300-370 days listed, against 490-570) and busier;
- slightly more often they had run up and stood near the top of their week's range.

The same signs came before **-10%** days about as often: they mark coins about to move a lot, not
which way. Funding did not help.

The **Gainer odds** indicator (Indicators, in its own pane, on 1h bars) is that pattern as a model
fitted on 2020-2023: the chance of +10% within 24 hours in green and of -10% in red, with a line at
the 4.6% of any coin. On 2024-2026, which it never saw, its chances held: when it said 10-20%,
12.3% rose 10%; 20-30%: 18.9%; 30% or more: 26.5%. Coins trading under 2M USDT a day are marked too
quiet.

The **Gainers** tab is the Gainers trader, separate from the Auto Trader and the Odds trader, with its
own **Start**, settings, caps, log and saved state. Every hour it reads the radar on the N most traded
USDT perpetuals (30 by default) or **My list**, and buys each coin whose +10% chance reaches **15%**:
at market, a stop **0.75 day moves** below (a day move: the coin's typical move in a day), a
**trailing stop** 1 day move below the best price since, and out at market after **24 h** if neither
stop is hit. No target. A coin then waits **48 h** before its next trade. Right after a start it also
buys a setup of the latest close, if the price is still within a quarter of a day move of that close.
**How it trades** changes the markets, the buy line (10-30%), the stop, the trailing stop, the hold,
the wait, trades at once, risk per trade, leverage and caps; values other than the tested ones are
shown in orange, with a note that the measured results do not apply to them.

**What the history showed** (tap it) gives the honest record, with 0.2% costs a trade: **+0.33% a
trade on 2020-2023 and +0.18% on 2024-2026, 39% of trades won, and the median trade lost 2.6%.** By
year: 2020 +0.30%, 2021 +0.60%, 2022 -0.11%, 2023 -0.27%, 2024 +0.69%, 2025 +0.20%, 2026 so far
-0.18%. A few big gainers paid for many small losses; without the best 1% of trades it lost. Expect
long runs of small losses, and years that lose.

**Scan now (no trading)** lists the markets, the likeliest first, each with its +10% and -10% chances,
its day move and what the radar sees ("swings 2.38% an hour, 1.1x the month's; 74% up its 7-day
range"). **Watched markets** shows the running trader's markets, its trades (**IN LONG**) and why a
setup was not bought. **Stop taking trades** lets open trades run to their stops or 24 hours; **Stop
now** stops at once (open trades keep their stop on the exchange, but the trailing stop and the time
limit stop too). Tapping its position on the Trade tab opens 1h candles with the Gainer odds pane.
On a VPS the tab needs server 0.12.0 or later and offers the update command when it is older.

![The Gainers trader's record: how often +10% came for each chance the radar gave, and its average trade by year](docs/gainers-record.png)

## The Echo trader

![The Echo trader on paper: 200 USDT, eight positions long and short, its money, fees and next rebalance](docs/echo-trader.png)

The **Echo** tab runs the strategy of echobot 2.0 (the Python bot in `echobot/`) inside the app, on a
**budget** you choose (**200 USDT** by default; 100, 200, 500 and 1,000 are one tap). It is separate
from the Auto, Odds and Gainers traders and keeps its own books: its money is the budget plus what
its trades made, less fees and funding, and it never sizes on the rest of your account.

Every day at **00:05 UTC**, and right after **Start**, it reads the daily closes of every Bybit USDT
perpetual (crypto only) and keeps the coins with 60 days of history that trade at least 20M USDT a
day. A coin's trend strength is the average of tanh(2.5 × its 7-, 14-, 28- and 56-day moves, each
in units of its own volatility); the weights are strength × inverse volatility, smoothed over a few
days, and the **8 strongest** are held, **long or short**. The book is scaled to **80% yearly
volatility** with at most **3×** its money in positions. A coin whose smallest order is over 10% of
its money is skipped (on 200 USDT: BTC, and usually ETH and SOL) and the next one held. It trades
with market orders, reductions first, and leaves a position alone while it is within 10% (or 5 USDT)
of its target. Coins that you or another trader hold are left out, and the other traders leave its
coins alone.

**There are no stops.** **Stop and close its positions** closes everything it holds and stops;
**Pause** stops it and leaves the positions open (start it again to carry on, or **Close its
positions** later). **Rebalance now** trades to today's targets at once. **Today's picks (no
trading)** shows what it would hold now for the budget in the box. The panel shows its money, profit,
cash, fees and funding paid, the fall from its high and the next rebalance; **Its positions** shows
each coin's value against its target (tap one for its daily chart), then a chart of its money and its
log. A new budget while it runs moves its money by the difference at once; the positions follow at
the next rebalance. It keeps running in the background, or on your VPS (server 0.14.0 or later; an
older server has no Echo trader, so the tab offers the update command).

![The Lock profit panel on paper with All chosen: it keeps trading $200 and sets aside what it makes above that](docs/echo-lock.png)

**Lock profit** (since 0.16.0; **Off** by default, **Half** or **All**) sets part of each new profit
aside at the daily rebalance. Money set aside is never traded again, so a later fall cannot take it
back.
- **All** sets aside everything above the budget, so it keeps trading 200 USDT.
- **Half** sets aside half of each new profit and lets the other half grow.
- The panel shows what it has set aside, what it trades, and the last amount set aside and when.
- On Live or Testnet, **Move it to the Funding wallet** also moves what it set aside out of Unified
  Trading, where no order can use it. The API key needs the Account Transfer permission; if the
  move fails, the money stays in the account, still never traded.
- It does not make every day a winner: in the replay half of all days and 4 months in 10 lost.
- From 200 USDT in 2022 to November 2026, Off ended at $10,711 after a −54% fall. Half ended at
  $2,863 with $1,344 set aside (worst fall −37%). All ended at $1,047 with $850 set aside (worst
  fall −25%).
- A VPS server older than 0.16.0 has no profit lock, so the panel offers the update command.

**What the replay showed** (tap it) is echobot's own code replayed on 678 Binance perpetuals,
delisted ones included, with 7 bps a side and real funding: **181% a year from April 2020 to November
2026, Sharpe 1.60, worst fall −54% from a high** (−75% counting March 2020, when one day lost 63%).
2025-2026 was held out while the strategy was chosen: **124% a year, Sharpe 1.35**, worst fall −54%;
2025 alone made 36%. A 200 USDT account since 2022 made **about $0.63 a day on average**, $2 or more
on 38% of days (and lost $2 or more on 37%); its worst day lost $49, its worst month $75, and a median
year ended near $337. $2 every day from $200 is not something it, or any setting tested, did.

## Risk setup

![The risk setup in the Auto tab: on, Aggressive chosen of the four modes, set by the built-in rules for the paper balance, with the reason and the settings it changed](docs/risk-setup.png)

At the top of the **Auto** tab, **Decide every risk setting for me** lets one choice set every risk
setting for the balance you have: **Conservative**, **Balanced**, **Aggressive** or **Gambler**.
The mode decides the Auto Trader's risk per trade, Kelly fraction, pairs at once, max leverage,
open-risk caps, position size cap, daily loss limit, trades per day and drawdown steps, and the Odds
trader's risk per trade, trades at once, leverage, caps and daily loss limit. Each mode has bounds
no setting may leave:

| Mode | Risk per trade | Max leverage | Built-in rules choose (for 10,000 USDT) |
|---|---|---|---|
| Conservative | 0.1-0.5% | 1-3x | 0.3% a trade, 3x, 2 pairs at once |
| Balanced | 0.5-1% | 2-10x | 0.75%, 5x, 3 pairs |
| Aggressive | 1-3% | 5-25x | 2%, 20x, 5 pairs |
| Gambler | 5-20% | 20-100x | 8%, 50x, 8 pairs |

With AI on, **Let the AI choose inside the mode** has the AI pick each setting inside those bounds
from your balance, free margin, open trades, drawdown and today's result, and say why. With AI off,
without a key or when the AI fails, built-in rules choose: the middle of the mode fitted to the
balance (a small balance trades fewer pairs at once with the risk the exchange's minimum order
needs; a large one uses less leverage and a smaller position cap). The box under the modes says who
set what, when, for which balance and why, and lists every change and every setting with its bounds.

It sets them again when the balance moves 20%, once a day, when you change the mode and when you
switch accounts, and running traders take the new settings at once. **Set it again now** does it at
once. While it is on, the settings it decides are shown in the Auto tab, the Odds tab and Settings >
Risk limits but cannot be edited; turn it off to set them yourself (they stay as it left them).
Gambler can lose most of the balance in a few trades: use it only with money you can lose. On a VPS
it needs server 0.10.0 or later.

## Tap a position to see its strategy

![A position on a market the Odds trader trades, tapped in the Trade tab: the Chart tab opens on that market with the Odds chart on the Odds trader's 1h and a strip naming the Odds trader](docs/trade-opens-its-chart.png)

In the **Trade** tab, tap a position (the chart icon next to the symbol) and the **Chart** tab opens
on that market with the settings of the trader that holds it. A position of the Odds trader opens the
Odds chart on the Odds trader's timeframe. A position of the Auto Trader, or one of your pinned
strategies, opens on the timeframe and bars that strategy trades: candles, Heikin-Ashi, Renko with
the box it keeps, equal-volume or pulse candles, or the Compass, Tide, Proof or Odds chart whose
calls it trades. A strip above the chart names the trader and the strategy and says how the strategy
did on the loaded bars, whose backtest trades are drawn on the chart; tap it for the scan's verdict,
and its × to go back to your own chart. A position no trader holds opens its market's chart as
before.

## When Buy or Sell says the balance is zero

The order ticket shows **available 0.00 USDT** when the account you are on has nothing it can trade
with. It now says why, with a button where one fix exists:

- **Paper**: the paper account was spent. **Reset** starts it again with fresh paper money.
- **Bybit Demo**: Demo accounts start empty. **Add 100,000 demo USDT** asks Bybit for demo money
  (free; Demo keys are made inside Bybit's Demo trading).
- **Testnet**: get free test USDT from the faucet on testnet.bybit.com.
- **Live, money in the Funding wallet**: Bybit puts deposits in the Funding wallet, which cannot
  trade. **Move X USDT to trading** transfers it to the Unified Trading account. The API key needs
  the Account Transfer permission for that; without it, move it in the Bybit app (Assets, Transfer,
  from Funding to Unified Trading).
- **Live, nothing anywhere**: deposit USDT on Bybit, then move it to Unified Trading.
- **Key problems** are spelled out instead of a code: a key from the wrong environment (Demo keys
  only work on Demo), a secret that does not match, a key without trading permission, **an IP
  whitelist that does not include this phone, or your VPS when everything runs there** (add the
  VPS's IP to the key on Bybit), the clock, or a blocked region.
- **Money in the account, none of it free**: the app says what Bybit holds it with, using Bybit's own
  numbers: your open positions and orders (**All your margin is in use**, only when something is open),
  margin for positions or orders the app does not list (USDC or inverse contracts, options, orders
  made in the Bybit app), open **spot orders**, or **coins Bybit does not count as margin** (their
  Collateral switch is off, or they cannot be collateral; it names them, largest first). When none of
  that explains it, it shows the account's total and what is available.
- **On a VPS with an older server**: an older server reads some balances wrong, so the app asks you to
  update it first (below).

Isolated-margin accounts are read from the USDT balance, the only margin there.

**When the VPS server is older than the app**, the bar at the top says so, and Settings > Run on my VPS
shows the command that updates it (`cd candlewick && git pull && sudo sh server/install.sh`), with a
copy button. Until then, charts the server does not have yet (Compass needs 0.6.0, Odds 0.7.0) say "update VPS" in
the chart menu instead of switching to another chart, the Odds tab needs 0.9.0, the risk setup 0.10.0, the Odds loss control 0.11.0 and its farther target 0.13.0. Server 0.9.1 also
takes the Odds trader over when the setup moves there (and hands it back), puts it in the VPS
notification's status line, and stops it with the notification's **Stop trading on the VPS**.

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

## Run everything on your VPS

With slow or patchy mobile internet, or a phone that cannot stay on, let your own Linux server do
the work. It runs the same engine all the time: market data, the Auto Trader, the Lab and the AI.
The phone becomes its screen and remote control. Closing the app, a dead battery or a phone with no
signal interrupts nothing; the app catches up when it is back.

1. Set up the server with one script: see [server/README.md](../server/README.md). A 1 GB VPS is
   enough. It prints a pairing code and a QR code.
2. In the app, open **Settings > Run on my VPS**, paste the code (or tap **Paste**) and tap
   **Connect**. Or scan the QR code with the phone's camera and open the link.
3. The app shows the server, its version and whether Bybit can be reached from it, and offers to
   move this phone's setup there (settings, API keys, strategies and Lab results). If the phone is
   trading, the trading moves too, the Odds trader included (server 0.9.1 or later; an older server
   cannot take it, so it stops on the phone and you start it on the server after updating it): the
   phone stops at the moment it hands over, so your account is never traded from two places. The
   app then restarts on the server.

From then on, a line at the top of the screen (and a **VPS** chip) says whether the server is
online. Every screen works as before, and every command runs on the server. It is built for slow
connections: the chart travels as small changes (a price tick is a few hundred bytes), the app
holds one quiet connection that the server answers only when something changes, and a command sent
again after a dropped connection runs only once. **Settings > Run on my VPS** shows the data used.

While paired, a small notification keeps one light connection to the server, so its trades,
problems and daily summaries reach you as notifications even with the app closed. While the server
trades, that notification has a **Stop trading on the VPS** button. If the phone is off, the server
keeps trading and the alerts wait for it (the last 200). For alerts that reach you anywhere, also
set up Telegram alerts: the server then sends them itself.

**Change address** (in the same place) is for a server whose address changed. **Run on this
phone** goes back, and can bring the server's setup and trading with it. The pairing code holds the
access token that controls your trading: keep it private, and see server/README.md for how to make
a new one. The connection is encrypted, and the app accepts only your server's own key.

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

When everything runs on your VPS, the setup you moved there (API keys included) lives in the
server's data folder, readable only by its service. The phone keeps its own copy, which it uses again
if you go back to running on the phone. The pairing (address, access token and the server's key) is
kept in the app's private storage, also excluded from backups.

## How it is built

```
android/app/src/main/
  cpp/           the Android side of the C++ engine
    jni_bridge.cpp  the Kotlin entry points into the engine (../src/engine: what the desktop App
                    does, without drawing: settings, market data, brokers, Strategy Lab, strategy
                    runner, Auto Trader, AI; one thread, JSON commands; the VPS server runs it too)
    http_android.cpp, ws_android.cpp   net/http.hpp and net/ws_client.hpp through OkHttp
    claude_cli_android.cpp             no Claude Code CLI on Android
  java/com/candlewick/app/
    core/          Native (JNI), NativeHttp, NativeWs, Repo (state and commands), models,
                   Remote and Vps (the VPS client: pinned HTTPS, chart changes, retried commands)
    ui/            Compose screens: chart (a custom canvas), markets, trade, lab, auto, AI, settings
    service/       the foreground service that keeps trading alive (or listens to your VPS)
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

Without `-PhostNative` the test is skipped. The VPS test pairs with a real `candlewick-server`:
run `make server` in the repository's root and add `-PcwServer=$PWD/../build/candlewick-server`
(without it, that test is skipped).
