# Raising the Odds chart's profit: the farther target (0.13.0)

The question: can the Odds chart and the Odds trader make more, out of sample? Everything here was
chosen on 2020-2023 and only then checked on 2024-2026 (about 2.95 years), which played no part in
the choice. Results are in R: the loss at the stop, after taker fees (0.055% a side), a maker fee
on the target (0.02%), 0.05% slippage on the stop and the real funding paid or received.

## Data and replay

- **678 Binance USDT-M perpetuals**, 1h bars from 2020 to December 2026, delisted ones included
  (no survivor bias). Every bar where the app's own Odds model (`odds::compute`) gave a call a
  chance of 84% or more was dumped with its race result for several targets and stops: 11.9 million
  rows.
- **The Odds trader as it runs**: each hour, the 10 most traded markets by 24 h turnover; each
  market shows one call at a time and rests 48 h after a loss (whether or not the call was traded);
  the trader takes a shown call only while fewer than 3 are open, the most likely first. SHORT calls
  at a chance of 87.2% or more (the default).
- **The chart alone** on the 8 coins the model was fitted on (BTC, ETH, SOL, XRP, BNB, DOGE, ADA,
  LINK), with the app's code, replayed the way the app runs: each month's calls computed from the
  year of bars before it (the chart and the trader load a year), so each side's on/off switch and
  the rest come from that year only.

## The lever: the target

Odds trader replay (678 markets, 10 most traded, 3 open, SHORT, stop 0.75, rest 48 h):

| Target (day moves) | 2020-2023 R a call | R a year | 2024-2026 R a call | R a year | Kept | Worst run | Years up |
|---|---|---|---|---|---|---|---|
| 0.3 (before 0.13.0) | +0.008 | +5.2 | +0.021 | +14.1 | 76% | 33 R | 5 of 7 |
| 0.45 | +0.040 | +21.2 | +0.049 | +25.8 | 69% | 29 R | 6 of 7 |
| **0.6 (0.13.0)** | **+0.075** | **+33.4** | **+0.057** | **+26.1** | 62% | 24 R | 7 of 7 |
| 0.9 | +0.083 | +29.8 | +0.088 | +33.4 | 53% | 26 R | 6 of 7 |
| 1.2 | +0.086 | +27.0 | +0.110 | +35.4 | 46% | 31 R | 6 of 7 |
| none (stop or 7 days) | +0.120 | +23.0 | +0.170 | +32.8 | 33% | 85 R | 5 of 7 |

0.6 made the most R a year on 2020-2023, so it was chosen. 0.9 and 1.2 made more on 2024-2026,
which could not be known when choosing. No target at all swung far too much (one year −53 R).
At the 0.6 target, stops of 0.5, 1.0 and 1.25 made less than 0.75 in both periods (1.0: +24.8 and
+15.3 R a year), and a 168 h rest made less on 2020-2023 (+26.7 R a year), so the stop and the rest
stay as they were.

Why it works: with the near target a kept call earned about a third of what a broken one cost,
so most of the hit rate was chance and fees took a large share. Twice as far, a kept call earns
about as much as a broken one costs (one loss = 1.4 wins), the chance still beats a coin flip
(61% against a 57% break-even), and the fees are the same in price, so a smaller share of the move.

### Checks

- **Every chance bar** from 85% to 88%: the far target beat the near one in both periods (at 89%
  the two were even).
- **The chart alone, 8 coins, as the app runs** (tight stop, rest 48 h):

  | Target | Kept | 1 loss costs | 2020-2023 | 2024-2026 | 2024 / 2025 / 2026 | Worst run | Coins ahead |
  |---|---|---|---|---|---|---|---|
  | 0.3 | 75% | 2.7 wins | +0.014 R (3,929) | +0.016 R (2,789) | +0.002 / +0.005 / +0.039 | 47 R | 5 of 8 |
  | 0.6 | 61% | 1.4 wins | +0.039 R (2,558) | +0.063 R (1,921) | +0.049 / −0.006 / +0.145 | 45 R | 5 of 8 |

  With medium (1.0) and wide (1.5) stops the far target made +0.045 / +0.045 R and +0.022 /
  +0.039 R a call: no stop loses money with it.
- **With a market-order take-profit** (Bybit fills a take-profit as a market order): +0.055 R a
  call on 2024-2026 with the far target, against +0.004 R with the near one.
- **Other bar lengths** (chart alone, full history; 30m built from 15m, 2h and 4h from 1h):

  | Bars | 0.3: 2020-2023 / 2024-2026 | 0.6: 2020-2023 / 2024-2026 |
  |---|---|---|
  | 15m (5 coins, from 2023) | +0.009 / +0.030 | +0.008 / −0.003 |
  | 30m (5 coins, from 2023) | −0.023 / +0.018 | −0.019 / +0.036 |
  | 1h | +0.018 / +0.018 | +0.052 / +0.055 |
  | 2h | +0.015 / +0.018 | +0.035 / +0.021 |
  | 4h | −0.010 / −0.008 | +0.011 / +0.021 |

  Replayed as the app runs, 15m gave +0.019 R a call on 2024-2026 with the near target and +0.004 R
  with the far one. So the far target is used on **1h bars and longer**; shorter bars keep 0.3
  (30m was even on 2020-2023).

## What did not help

- **Filters** from other timeframes and the market, at the old target: the 1D trend (above or
  below EMA20), the tide on 1D, 4h and 1h, the market's average trend and 7-day move, funding,
  the Gainers chance, volatility thirds, 1D and 4h RSI, distance from the 30-day high. Most turned
  from good on 2020-2023 to bad on 2024-2026 or the other way round. Only "1h tide below zero" was
  better in both (+11.4 and +18.0 R a year against +5.2 and +14.1), one hit in about 25 tries, so
  it was not built.
- **More markets and more open trades** made more R a year, but with much deeper runs and a
  thinner edge per call on 2024-2026 (top 30, 5 open: +0.013 R a call; top 50, 10 open: +0.023 R a
  call with a −96 R run). Top 10 with 5 open did well (+41 R a year on both periods, worst run
  29 R), but with the default caps (2% open risk on one side, 0.5% a trade) only 4 SHORT trades fit
  anyway; that stays the user's choice.
- **LONG calls** lost with every target (−0.035 and −0.052 R a call with the far one): they stay
  off until a market's own record switches them on.

## What changed in the app

- `odds::targetFor(barSeconds)`: 0.6 day moves on 1h bars and longer, 0.3 below. `Settings.targetMoves`
  0 (the default) means that; a value set by hand is used as it is.
- The chance shown is recalibrated for the target as well as the stop (`keptChance`), fitted per
  side on 2020-2023 and checked on 2024-2026: with the far target and the tight stop, SHORT calls
  given 58-60% came true 57-64% of the time.
- The built-in strategy "Odds calls (the chart's target, stop 0.75 day moves)" takes the chart's
  own target for its bars, so backtests and auto-trading a chart match the chart.
- The Odds trader trades each call's own target, so it follows on its own. Server 0.13.0; an older
  server keeps the near target and the Odds tab says so.

Nothing here promises that the next call comes true: 2025 was about flat on the 8 coins, and a run
of broken calls can still wipe out weeks of kept ones.
