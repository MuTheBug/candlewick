# Fibonacci clusters and multi-timeframe support / resistance: do the levels pay? (Not by themselves)

**Short answer: both are in the app (0.17.0) as indicators and as four built-in strategies, and
neither level adds anything you can measure.** On 661 Binance perpetuals, a bounce or breakout at a
Fibonacci cluster or at higher-timeframe support / resistance earned the same as the same rule
traded at lines moved 1-3% away from the real levels. On 1h bars every version lost a little after
costs. On 4h and daily bars the versions that trade with the EMA 200 trend made a small profit in
2024-2026, and so did the moved lines. The profit comes from trading with the trend and, in
2024-2026, from shorting falling altcoins. The levels add nothing to it.

## What was built

Both are in `src/indicators/levels.cpp`. Each only uses what was known at the bar's close: a swing
counts from the bar that confirms it, and a higher-timeframe candle counts only once it has closed.
The test `levels_never_look_ahead` cuts the history at four places and checks that nothing before
the cut changes.

- **Fibonacci clusters** (`fibcluster`):
  - swings at three sizes: 5, 13 and 34 bars on each side;
  - for each size, the last 3 legs between alternating swing highs and lows;
  - from each leg, the retracements 0.382, 0.5, 0.618 and 0.786, and the extensions 1.272 and 1.618;
  - levels within 0.25 × ATR(14) of each other form a zone, and a zone needs levels from at least
    4 different legs (a leg found at two sizes counts once).
- **MTF support / resistance** (`mtfsr`):
  - the two timeframes above the chart's: 15m reads 1h and 4h, 1h reads 4h and 1D, 4h reads 1D
    and 1W, 1D reads 1W and the month;
  - swing highs and lows there, 2 candles on each side, the last 8 of each;
  - a swing weighs 1 on the nearer timeframe and 2 on the farther;
  - levels within 0.25 × the nearer timeframe's ATR(14) form a zone, and a zone needs a weight
    of 3: both timeframes agree, or three swings of the nearer one.
- **Both:**
  - the nearest zone below the close is support (green) and the nearest above is resistance (red);
    a broken zone changes role;
  - **Bounce**: a rising bar dips into the support zone and closes back above it (the mirror at
    resistance);
  - **Breakout**: a rising bar closes above the whole resistance zone (the mirror below support).

## How it was judged

- **The app's own backtest engine** (`bt::run`):
  - in at the next open after the signal bar's close;
  - 0.055% fee a side, 0.02% slippage on every fill, plus 0.02 × ATR extra slippage on stop
    fills;
  - one position at a time per market;
  - results in R: the profit after costs divided by the money at risk at the stop. Funding was
    not charged; trades here last hours to days.
- **Data:** 678 Binance USDT-M perpetuals, delisted ones included, 1h bars from 2020 to November
  2026, also built into 4h and daily bars. A trade counted only while its market traded 20M+ USDT
  a day over the last 30 days; 661 markets did at some point.
- **The rules tried:** 24 for each level setting:
  - bounce or breakout;
  - with or without the EMA 200 trend;
  - stop at 1 × ATR, 1.5 × ATR, or beyond the last 3 bars;
  - target at 1.5R or 2.5R.

  That was done for five level settings: Fibonacci clusters of 3 or 4 legs, and MTF zones of
  weight 2, 3 or 4.
- **The placebo:** every rule was run again with each level moved by a fixed random 1-3%, up or
  down. Those lines have the same density in the wrong places. Whatever the real levels earn
  beyond them is what the levels add.
- **Choose, then test once:** settings were chosen on 2020-2023 only, by the t-statistic of the
  monthly totals (so the many coins moving together on one day do not count as separate
  evidence). Then the chosen ones were judged once on 2024-2026. Trades worse than −3R or better
  than +10R were capped there. These were glitches in the data, such as a coin's price scale
  changing, and fewer than 1 trade in 10,000.

## Chosen on 2020-2023

On 4h bars:
- **Fibonacci, bounce:** 4 legs, with the EMA 200 trend, stop 1.5 × ATR, target 2.5R
  (+0.084R a trade, t = 2.2).
- **Fibonacci, breakout:** the same settings (+0.150R a trade, t = 4.2, the best of all 240 rules).
- **MTF, bounce:** weight 3, with the trend, stop 1.5 × ATR, 2.5R (+0.013R, t = 0.3: nothing
  better was found).
- **MTF, breakout:** weight 3, with the trend, stop beyond the last 3 bars, 2.5R (+0.085R,
  t = 1.9).

The placebo of each earned most of that already in 2020-2023: +0.067, +0.118, +0.029 and +0.052R.

## The test: 2024-2026, once

R a trade after costs, the number of trades, and the t-statistic of the monthly totals. "Moved" is
the same rule at lines moved 1-3% off.

| strategy | bars | trades | R a trade | t | moved: R a trade | longs | shorts |
|---|---|---|---|---|---|---|---|
| Fibonacci bounce | 1h | 54,456 | −0.022 | −1.7 | −0.027 | −0.116 | +0.054 |
| | 4h | 11,672 | +0.036 | +0.7 | +0.030 | −0.092 | +0.146 |
| | 1D | 1,706 | +0.084 | +0.8 | +0.062 | −0.157 | +0.271 |
| Fibonacci breakout | 1h | 53,451 | −0.005 | −0.3 | −0.005 | −0.092 | +0.064 |
| | 4h | 11,170 | +0.081 | +1.6 | +0.082 | −0.044 | +0.180 |
| | 1D | 1,598 | +0.072 | +0.7 | +0.105 | −0.168 | +0.222 |
| MTF bounce | 1h | 70,560 | −0.026 | −1.4 | −0.019 | −0.125 | +0.053 |
| | 4h | 12,458 | +0.012 | +0.2 | +0.018 | −0.109 | +0.103 |
| | 1D | 1,816 | +0.055 | +0.5 | +0.028 | −0.222 | +0.298 |
| MTF breakout | 1h | 37,401 | +0.016 | +0.6 | +0.018 | −0.091 | +0.105 |
| | 4h | 6,321 | +0.034 | +0.5 | +0.070 | −0.068 | +0.114 |
| | 1D | 997 | +0.119 | +1.1 | +0.054 | −0.180 | +0.453 |

- **No t-statistic reaches 2.** The best, the Fibonacci breakout on 4h bars, made +0.081R a trade
  (t = 1.6). Its moved-lines twin made +0.082R.
- **Over all 120 rules on each bar length, real minus moved averaged 0.000 to +0.010R a trade.**
  That held in both periods. Being near a Fibonacci cluster or a higher-timeframe level made no
  difference.
- **Longs lost and shorts won in 2024-2026 everywhere,** at real and moved levels alike. Altcoins
  fell in those years, and the EMA 200 filter put the shorts on the falling ones. A different
  market would turn that around.
- **On one market** the 4h strategies trade 15 to 35 times a year. In 2024-2026, at 1% risk a
  trade, they ended between −15% and +17% over the three years on BTC, ETH and SOL. That spread is
  what noise looks like at these trade counts.

## What is in the app

- **Indicators:** **Fibonacci clusters** (Min legs 4, Zone ATR 0.25, Legs per size 3) and
  **MTF support / resistance** (Min weight 3, Zone ATR 0.25, Swings kept 8). They are on the price,
  on desktop and Android. The nearest support and resistance zones are drawn as shaded steps
  within 6 ATR of the close. Hidden lines (Bounce, Breakout, Support / Resistance strength) can be
  used in strategies, and they see every zone, near or far.
- **Strategies** (in the Strategy Lab, which backtests them on any market and timeframe with its
  usual checks; a result can be auto-traded from there, and the Auto Trader searches them too):
  - Fibonacci cluster bounce in EMA 200 trend (4 legs, stop 1.5xATR, 2.5R)
  - Fibonacci cluster breakout in EMA 200 trend (4 legs, stop 1.5xATR, 2.5R)
  - MTF support bounce in EMA 200 trend (weight 3, stop 1.5xATR, 2.5R)
  - MTF resistance breakout in EMA 200 trend (weight 3, swing stop, 2.5R)
- **Treat a good backtest of these with care.** Across hundreds of markets they did no better than
  the same rules at random lines. A market where one looks good is most likely one where trading
  with the trend happened to pay.

## Reproduce it

`tools/levels-study/` has the harness and the scripts:

1. Build the 1h panel with `tools/echobot-backtest/panel.py`, as for the earlier studies.
2. Build the app (`make`).
3. Build the harness: `levels_backtest.cpp` is compiled against the app's objects and runs every
   rule and its placebo through `bt::run`.
4. Run `analyse.py`, `by_kind.py` and `chosen.py` on its output.
