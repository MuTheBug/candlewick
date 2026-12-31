# Candlewick for Android

The Candlewick terminal on your phone: charts, manual trading on Bybit, and one automatic strategy, in a
native Kotlin + Jetpack Compose interface on a C++ engine. It can also run everything on your own VPS,
with the phone as its screen and remote control (below).

![The Strategy tab before it starts, running on Paper, its positions, and what the backtest showed](docs/strategy.png)

<sub>Rendered by the screenshot test. All market data is simulated.</sub>

> **Read this first.** Candlewick can place real orders with real money. Crypto futures are
> leveraged and volatile, and no backtest or AI can predict markets. Start on **Paper**, then Bybit
> **Demo**. Use API keys with trading permission only (never withdrawals) and only risk money you can
> afford to lose. No warranty.

## What is in it

Four tabs at the bottom (Markets, Chart, Trade and Strategy), settings behind the gear on the chart:

- **Chart**: every Bybit market, all 13 timeframes and the sixteen chart types of the desktop app:
  the **Forecast chart**, the **Odds chart**, the **Compass chart**, the **Tide chart**, **pulse candles** and the **Proof chart** (all below), candles, hollow candles,
  **volume candles**, Heikin Ashi, Renko, OHLC bars, line, step line, area and baseline. The
  full-screen button turns any of them into a landscape chart (below). Volume candles are either time candles whose width follows volume, or
  **equal-volume candles** that close each time the same USDT volume has traded (the average candle
  volume, or an amount you set). All 25 indicators, your position with its stop, target and
  liquidation price drawn on the chart.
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
  open orders, your fills and the live order book. **Tap a position** to open its chart. Switching to Live, and starting trading with
  real money, is one tap on a clear red button in a confirmation (no typing); Live orders ask for
  confirmation too. The ticket stays open until the order is filled (or placed, for a limit order) and
  says **Not placed** with the reason when it is refused, for example **insufficient margin**, so an
  order never fails silently. **Stop everything** cancels all orders and closes all positions. When there is
  nothing to trade with, the ticket and the Trade tab say why and offer the fix (see
  [When Buy or Sell says the balance is zero](#when-buy-or-sell-says-the-balance-is-zero)).
- **Strategy** (below): the app's one automatic strategy, on a budget you set.
- **Ask AI** (on the chart): an analysis of the chart, or an answer to your question. It never trades.
  **Settings > AI > Use AI** turns it off.
- **Where you left off**: the app reopens on the tab, sheet or ticket you had open, scrolled where you
  were, with your forms filled in, also after it was closed or the phone restarted.

## The strategy

It holds Bybit's strong USDT perpetuals long and the weak ones short, a few hundred at a time, and decides anew every hour. Two things
say which, and how much:

- **The learned engine** (new in 0.25.0, in place of the two of 0.24.0) forecasts how each coin that trades over $1.5 million a day,
  400 of them at most, will do against the market over the next 8 to 24 hours. Decision trees, small neural networks and a model of
  sudden jumps learned that from years of hourly prices, funding, premium, open interest and the share of accounts that are long.
  Since 0.26.0 the trees and the networks **learn on** in the app and on the server: every fourth hour from what each coin did since.
- **The daily book** ranks the most traded coins once a day by funding, momentum, distance from their highs and lows,
  volatility and where they close in their range, and adds a trend part. It has a fifth of the say.

One optimiser puts them together, with how the coins move together in mind: a position moves only when what is expected of it pays for
the trade, and the whole book is bigger when more is expected of it. **It is ahead of the full hour** (new in 0.30.0): it begins four minutes before it and
its orders go out some two minutes before it, so before everyone who waits for the hour's candle to close. It trades **with limit orders**: one
tick better than the last price, moved every minute, and what has not filled after 15 minutes goes at market.

The engine learned open interest from Binance's numbers. At each decision the app holds Bybit's against them; when they do not look
alike, models that were fitted without them take their place. The Strategy tab says which.

How to use it:

- **Start**: set a budget, look at **Today's picks (no trading)**, then **Start**. It trades on the account you are on
  (Paper, Demo, Testnet or Live) and only touches its own positions and orders. A coin you already hold is left alone.
- **Risk**: Low, Medium, Normal, High, Max or Extreme, which size it to 20%, 30%, 40%, 60%, 80% or 120% yearly volatility.
  At Normal it has at most 5x its money in positions, 25% in one coin and 5% in one short (25% for Bitcoin and Ether; less than 5% when it
  trades more than 100 coins). The other levels are the same book in another size, limits included, up to Max with 10x its money. **Extreme** takes
  half again the risk of Max within the limits of Max, and needs the learned engine. The app asks before it uses High, Max or Extreme.
- **At Max and Extreme**, when the book wants more than 10x its money, every dollar it holds gets a price, so that the
  best positions stay and the weakest go, instead of all of them being cut alike. And with up to $500, what long or short misses because
  Bybit's smallest order is too big is made up by whole smallest orders in the coins that miss the most.
- **Learned engine** (on until you switch it off): off, only the daily book trades, once a day at 01:00 UTC. The first
  time it loads eight months of hourly data for some 500 coins, which takes a few minutes; after that only the new hours.
- **Small budgets**: positions too small for Bybit's smallest order (5 USDT) are pooled into the largest of them, and long and short are
  kept in balance. Under $55 it cannot sell any coin short and holds next to nothing. From $200 on it comes close to the numbers below.
- **Pause** keeps its positions open; its waiting orders are cancelled; **Stop and close its positions** closes them.
- **Month by month**: what it made in each calendar month (UTC), in USDT and percent. A changed budget is not counted as
  profit.
- **Take my stake out** (new in 0.28.0, on until you switch it off): once its trading money has doubled, what you put in is set aside and never traded
  again; on a real account it moves to your Funding wallet. It goes on with what it made. That is an insurance and costs growth: started on any
  day of 2026, $200 at Max had become $1,538 after half a year in the backtest (the middle of all start days), $2,788 with everything left in. The API key needs Bybit's **Account Transfer** permission for the
  move. Without it your stake is set aside all the same, but stays in the trading account until you move it in the Bybit app.
- **Lock profit** sets new profit aside each day (Off, Half or All), and can move it to the Funding wallet.
- **What its orders cost** (new in 0.28.0): fees and worse prices together of the last 30 days, for each $100 traded, next to the 5.4 cents the backtest
  counted. Bybit's own trades of 2025 and 2026 say to expect about 6.6. Watch it in the first weeks: the higher it stays, the further live results stay below the backtest's.
- **When it needs you** (new in 0.28.0), the Strategy tab says why in red and **the phone rings like an alarm clock**: Bybit does not accept the API key, the
  account cannot be read for ten minutes, no order goes through, a rebalance is 90 minutes late, the disk is full, or the emergency stop acted. More under
  [The alarm](#the-alarm).
- **Hedge guard** (new in 0.27.0, on until you switch it off): in a crash Bybit may close winning shorts by force to cover other traders' losses. The
  app and the server look every three seconds; the same share of every long is then closed at market at once, so that the longs do not fall
  alone, and nothing is opened before the next rebalance that is ten minutes away or more.
- **Emergency stop** (new in 0.27.0; off, 30%, 40% or 50%, 40% until you change it): when its money has been that far below its high for five minutes,
  everything is closed and the strategy stays off until you start it. It then measures from what it has. Money that was set aside does not count.
- **No stops.** Its positions have no stop-loss on Bybit, and nothing guards or rebalances them while the app or the server is off. The two safeguards make a
  total loss less likely, not impossible: a crash can be faster than any order. How they were chosen is in [strategy/SAFEGUARDS.md](../strategy/SAFEGUARDS.md).

What the backtest showed, after fees, slippage and funding:

| January 2025 to November 2026 | Average month | Average month in 2026 | Months with a gain | Worst month | Worst fall | Worst day |
|---|---|---|---|---|---|---|
| Low | 13.8% | 10.5% | 22 of 23 | -0.4% | -7% | -6% |
| Medium | 21.2% | 16.0% | 22 of 23 | -0.6% | -10% | -8% |
| **Normal** | **28.9%** | **21.7%** | **22 of 23** | **-0.8%** | **-13%** | **-11%** |
| High | 45.6% | 33.9% | 22 of 23 | -1% | -20% | -17% |
| Max | 72.1% | 47.0% | 22 of 23 | -2% | -25% | -21% |
| **Extreme** | **99.8%** | **69.3%** | **22 of 23** | **-4%** | **-35%** | **-21%** |
| Normal, $200 account | 28.0% | 22.0% | 21 of 23 | -7% | -22% | -20% |
| Normal, $100 account | 23.5% | 18.6% | 19 of 23 | -6% | -34% | -32% |
| Max, $200 account | 65.0% | 39.1% | 22 of 23 | -11% | -27% | -22% |
| Max, $100 account | 68.3% | 50.7% | 21 of 23 | -33% | -47% | -45% |
| Extreme, $200 account | 90.1% | 59.6% | 21 of 23 | -13% | -39% | -24% |
| Extreme, $100 account | 92.3% | 65.4% | 21 of 23 | -30% | -46% | -45% |
| Normal without the learned engine | 5.4% | 3.7% | 16 of 23 | -22% | -26% | -14% |

This is one set of models, those of January 2025, for all 23 months, learning as it goes: what the app does.

Month by month, in percent:

| | Jan | Feb | Mar | Apr | May | Jun | Jul | Aug | Sep | Oct | Nov | Dec |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 2025, Normal | 22 | 21 | 31 | 48 | 83 | 43 | 38 | 37 | 32 | 42 | 8 | 37 |
| 2026, Normal | 32 | 25 | 15 | 41 | 35 | 10 | 51 | 9 | 18 | -1 | 12 | |
| 2025, Max | 46 | 49 | 75 | 159 | 271 | 128 | 134 | 125 | 83 | 115 | 17 | 90 |
| 2026, Max | 77 | 56 | 35 | 93 | 78 | 18 | 128 | 19 | 38 | -2 | 25 | |
| 2025, Extreme | 58 | 63 | 93 | 167 | 354 | 197 | 173 | 200 | 139 | 150 | 16 | 145 |
| 2026, Extreme | 95 | 97 | 39 | 171 | 123 | 22 | 213 | 26 | 60 | -4 | 36 | |

More risk is not a better strategy, only bigger positions, and the months get smaller at every level: from June to November 2026 it made 16% a month
at Normal, 32% at Max and 47% at Extreme.

**Extreme can lose half.** Hour by hour since July 2021 the deepest fall was 15% at Normal, 22% at High, 28% at Max and 40% at Extreme, the last two
in November 2025. With $200 at Extreme it was 43%, and the emergency stop at 40% would have acted twice, in December 2024 and November 2025.
**With $100 it is rougher still**: it can hold so few coins that one of them decided a day. It lost 45% on its worst day at Max and at Extreme, and a third in November 2025.

**It learns on.** Models that stay as they are get old: over the same months those of January 2025 made 12.6% a month, with a fall of -21%.
Learning as they go they made 24.1%, about what new models every month make (24.5%, -13%; all three as 0.29.0 traded). The models in the app are fitted to prices up to
22 December 2026 and learn from there on; a pause of up to 60 days is caught up. That keeps the engine as good as new, it does not make it
better than that. The Strategy tab warns when the models are over two years old (longer was not tested), and when a VPS with a server older than
0.26.0, which does not learn, has models over four months old.

**On Bybit expect somewhat less.** The prices are Binance's history standing in for Bybit's. Bybit's own trades of 1,063 days of single coins say that the same orders
cost 1.1 cents more there for each $100 traded. That takes Max from 72% to 67% a month and Extreme from 100% to 93%; with $200 it takes Max from 65% to 60% (2026: 39% to 37%)
and Extreme from 90% to 84% (2026: 60% to 56%).
Not all coins are on Bybit, and thin ones trade less there than the backtest took for granted. With that and the double fees of its Innovation Zone, $200 would have made
about 18 to 23% a month at Normal, 41 to 52% at Max and 57 to 72% at Extreme; since June 2026 7 to 11%, 18 to 24% and 24 to 36% ([how it was checked](../strategy/CHECKS.md)).

Do not take any of that as a promise. A limit order counts as filled only when the price went past it, but real ones may still fill worse; the engine is the best of some twenty ideas, fourteen of them tested on these
two years, so part of its lead may be luck; and it made less every year (at Normal 76% a month in 2022 and 49% in 2023 and 2024, which it was built on,
36% in 2025, 22% in 2026). The research, with its doubts, is in [strategy/](../strategy/README.md).

**Why sooner is better.** Thousands of programs trade when an hour's candle has closed: in the first half minute after the full hour the price goes 2 cents on every $100 their way, and the app's way too, as it
wants much the same. An order that is there before them is cheaper: by 3.4 cents on every $100 in Bybit's own trades of 2025 and 2026 (4.4 in 2025, 1.3 in 2026). In the one test of this (January 2025 to November 2026) the same engine made 72% instead of 58% a month at Max, with a fall of -25% instead of -24%.

**Without the learned engine** the daily book has a **short guard** (off until you switch it on): once an hour it closes a short that rose more
than twice the coin's normal daily move since the daily rebalance; that coin stays out until the next one. In 2025-26 it raised the average
month from 5.4% to 6.4% and the worst from -22% to -8%, but the rule was picked after looking at those years, and on prices from December 2017 to
June 2020, which it was not picked on, it did not help.

**Updating from 0.29.0**: a strategy that is running goes on, and from its next full hour on trades before it. A VPS needs its server updated too: until then it goes on
as it was, and the app shows what that made.

**Updating from 0.28.0**: a strategy that is running goes on. At Max it takes up the better Max at its next full hour, which trades a part of the book
once. Extreme is used only when you choose it. A VPS needs its server updated too: until then Max goes on as it was there, and the app does not
offer Extreme.

**Updating from 0.27.0**: a strategy that is running goes on, and takes your stake out once its trading money has doubled, unless you switch that off. A VPS
needs its server updated too.

**Updating from 0.25.0**: a strategy that is running goes on, and there is nothing to set. The first time it makes its forecasts of the last 60 days
anew, which takes a minute or a few. The book hardly changes: the models are the same, and have only begun to learn.

**Updating from 0.24 or older**: a strategy that is running takes up the new engine at its next full hour, which trades much of the book once.
Switch the engine off in the Strategy tab if you do not want it. The paper comparison of the short guard is gone. A VPS needs its server updated
too: until then it goes on with the old engines.

**Updating from 0.20.0 or older**: the Auto, Odds, Gainers and Echo traders, the Lab, the risk setup and the
AI's strategies are gone. They do not start again after the update. The Strategy tab lists the positions they left
open, and closes them when you say so.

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
  and the readings that move it most.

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
  ticket with the call's own target and stop).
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
USDT perpetuals since 2020 (delisted ones included), traded as one book (the 10 most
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
  The call that is still on has **Trade this call** (the order ticket, with a wide safety stop).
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
win, and the record in **How it works** tells you how its turns have done on your market.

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
no longer cluster. Orders always fill at real prices. Conviction and effort describe a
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

The chart loads about 3,000 bars of history for its evidence. Nothing predicts markets: a strong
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
- Four rules were tested on them with the EMA 200 trend (the desktop app still has them):
  - **bounce**: a rising bar dips into support and closes back above it;
  - **breakout**: a rising bar closes above the whole resistance zone;
  - shorts are the mirror of each.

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
- Five rules were tested that trade a close out of a pattern, the way it points, with the EMA 200
  trend: one each for wedges, triangles, doubles, heads and shoulders and flags (the desktop app
  still has them).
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
- 11 rules were tested on them (the desktop app still has them): System 1, System 1 filtered, System 2, System 1 filtered with 4 units,
  Turtle Soup, Soup Plus One, and one per Elliott setup plus "any setup".
- **They were measured before they were added, and they did not pay reliably.** On 661 Binance
  perpetuals in 2024-2026, after costs, with settings chosen on 2020-2023:
  - Turtles lost a little on every bar length (System 1 −0.05R a trade, System 2 −0.17R), about
    what random entries lost; adding units made every version worse;
  - Elliott setups made between −0.12R (ABC done) and +0.19R (Wave 5, 172 trades) a trade, none
    reliably above zero, and all of it from shorts.

  The numbers are in [docs/turtle-elliott-study.md](../docs/turtle-elliott-study.md). A VPS older
  than 0.19.0 does not have them, and the list says so with the update command.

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
  size, leverage, stop-loss and take-profit), Ask AI with your question, settings or the symbol picker.
- The market, timeframe, chart type and indicators, and where each chart was scrolled and zoomed
  (per market, timeframe and chart type).
- The account you were on (Live included; without a Live key it opens on Paper).
- The strategy, if it was running: it keeps going until you stop it (see below).

## AI

There is no Claude Code CLI on a phone, so the app talks to **Claude through the Anthropic API**
with your own API key (create one at platform.claude.com, then Settings > AI > Claude, paste the key
and press Test). Choose the model (Opus 5.5 by default, Sonnet 5.5 or Haiku 5.5) and the effort.
Any OpenAI-compatible provider also works (Qwen on Model Studio, DeepSeek, OpenRouter...). The AI
only answers in text; it cannot place orders.

## Tap a position to see its chart

In the **Trade** or **Strategy** tab, tap a position and the **Chart** tab opens on that market. For a position of
the strategy it opens on daily candles, with a strip that says what the strategy aims for there.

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
the chart menu instead of switching to another chart. The strategy needs server 0.21.0; its short guard and
results by month need 0.22.0, limit orders 0.24.0, the engine that trades every hour 0.25.0, models that learn on 0.26.0, the hedge guard and the emergency stop 0.27.0, taking the stake out, the cost of its orders and its own alarm 0.28.0, the better Max and Extreme 0.29.0, trading before the full hour 0.30.0: a server from before goes on as it was, and the app says so. A server older than 0.21.0 still runs the old strategies: the Strategy tab can stop them there, and your setup moves only once the server is updated.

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
the work. It runs the same engine all the time: market data, the strategy and the AI.
The phone becomes its screen and remote control. Closing the app, a dead battery or a phone with no
signal interrupts nothing; the app catches up when it is back.

1. Set up the server with one script: see [server/README.md](../server/README.md). A 1 GB VPS is
   enough. It prints a pairing code and a QR code.
2. In the app, open **Settings > Run on my VPS**, paste the code (or tap **Paste**) and tap
   **Connect**. Or scan the QR code with the phone's camera and open the link.
3. The app shows the server, its version and whether Bybit can be reached from it, and offers to
   move this phone's setup there (settings, API keys and the strategy). If the phone is
   trading, the trading moves too: the phone stops at the moment it hands over, so your account is never traded from two places. The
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

### The alarm

When the server trades and is gone, your positions are on their own. So the phone **rings like an alarm clock, also when it is silent**, when the server
has not answered for five minutes while the phone is online itself (it asks Bybit's public clock, to be sure), and again every hour. While the phone
sleeps it looks about every quarter of an hour, so the alarm can come up to half an hour late. It says when the server answers again.
**Settings > Hear the alarm** plays it, and says so when Android does not let it ring.

- **The server does not answer**: try another network first, some block the server's port. If it stays silent, restart it at your provider; if that takes
  long, close the positions in the Bybit app.
- **Bybit does not accept the API key**: make a new one on Bybit, under API, and put it into the app's Settings. A key that is not tied to an IP address
  ends after three months; the app and the server say so 14, 7, 3 and 1 days before. Tie it to your VPS's address: then it does not end, and nobody
  else can use it.
- With the strategy on the phone itself, a phone without internet does not ring.

A server that is gone cannot send its Telegram alerts either; only the phone notices that.

**Change address** (in the same place) is for a server whose address changed. **Run on this
phone** goes back, and can bring the server's setup and trading with it. The pairing code holds the
access token that controls your trading: keep it private, and see server/README.md for how to make
a new one. The connection is encrypted, and the app accepts only your server's own key.

## Running in the background until you stop it

Once trading starts it keeps going until **you** stop it: **Pause** or **Stop** in the Strategy tab, **Stop
trading** in its notification (its positions stay open), or **Stop everything** in the Trade tab. Switching account (Paper,
Demo...) or resetting the Paper account also stops it. Until then:

- A foreground service with a notification and a partial wake lock keeps it running with the screen
  off and after you swipe the app away.
- The app remembers that trading is on. If Android stops the app (low memory, battery saver), the
  service is restarted by Android, and a keep-alive alarm checks every 15 minutes; after a **phone
  restart** or an **app update** it starts again by itself. The strategy restores its
  positions from its saved state, on the same account (Live included, since you started it there), and
  the log says that it resumed.
- When you start trading, the app asks for the notification permission and for Android's battery
  exemption ("Allow running in the background", also in Settings > Background trading). Allow both.
  Some phones (Xiaomi, Huawei, Oppo, Vivo, Samsung with battery saver) also need Candlewick allowed
  to "Autostart" or set to "Unrestricted" in their own battery settings.

Nothing can survive **Force stop** in Android's app settings or uninstalling the app; open the app
again to resume. Stops you set on your own positions sit on the exchange (Demo, Testnet, Live), so they still
work if the phone is off; the Paper account is simulated inside the app, so its stops only trigger while the app
runs. The strategy's positions have no stops, and nothing guards them meanwhile.

## Your keys and data

Bybit keys, the AI key and the Telegram token are stored in the app's private storage, which other
apps cannot read, and are excluded from cloud backups and device transfers. Settings, the paper
account, the strategy's state (`flow_state_<env>.json`), the AI history and what the app
remembers about where you were (`engine_session.json` and the screens' state) live there too. Uninstalling the app deletes them.

When everything runs on your VPS, the setup you moved there (API keys included) lives in the
server's data folder, readable only by its service. The phone keeps its own copy, which it uses again
if you go back to running on the phone. The pairing (address, access token and the server's key) is
kept in the app's private storage, also excluded from backups.

## How it is built

```
android/app/src/main/
  cpp/           the Android side of the C++ engine
    jni_bridge.cpp  the Kotlin entry points into the engine (../src/engine: what the desktop App
                    does, without drawing: settings, market data, brokers, the strategy, AI; one thread, JSON commands; the VPS server runs it too)
    http_android.cpp, ws_android.cpp   net/http.hpp and net/ws_client.hpp through OkHttp
    claude_cli_android.cpp             no Claude Code CLI on Android
  java/com/candlewick/app/
    core/          Native (JNI), NativeHttp, NativeWs, Repo (state and commands), models,
                   Remote and Vps (the VPS client: pinned HTTPS, chart changes, retried commands)
    ui/            Compose screens: chart (a custom canvas), markets, trade, strategy, AI, settings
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
