# Chart patterns: do wedges, triangles, doubles, heads and shoulders and flags pay? (Not reliably)

**Short answer: all eleven patterns are in the app (0.18.0), drawn on the chart and tradeable as
five built-in strategies, one per family. None of them makes money you can count on.** On 661
Binance perpetuals, the rule each family picked on 2020-2023 made between −0.07R and +0.11R a
trade on 4h bars in 2024-2026, after costs. No result is reliably above zero. Longs lost and
shorts made all of it. On 1h bars they made about nothing. Wedges, doubles and heads and shoulders
did beat the same trades placed at random nearby bars, so their shapes carry a little
information. Triangles and flags did not.

## What was built

Everything is in `src/indicators/patterns.cpp`, the `patterns` indicator. It only uses what was
known at the bar's close. A swing high or low (Swing bars on each side, 5 by default) counts
from the bar that confirms it. A pattern forms at the close that confirms its last swing, then
waits for a close beyond one of its lines. The test `patterns_never_look_ahead` cuts the history at
several places and checks that nothing before the cut changes.

| family | pattern | shape | trades |
|---|---|---|---|
| Wedges | Falling wedge | lower highs and lower lows, the lines closing in | a close above the upper line |
| | Rising wedge | the mirror | a close below the lower line |
| Triangles | Ascending triangle | flat highs, rising lows | a close above the highs |
| | Descending triangle | flat lows, falling highs | a close below the lows |
| | Symmetrical triangle | falling highs, rising lows | the side it breaks |
| Doubles | Double bottom | two lows at the same price after a fall, a high between them (the neckline) | a close above the neckline |
| | Double top | the mirror | a close below the neckline |
| Heads and shoulders | Inverse head and shoulders | three lows, the middle one lowest, the outer two at similar depths | a close above the neckline through the highs between them |
| | Head and shoulders | the mirror | a close below the neckline |
| Flags | Bull flag | a fast rise (the pole), a pullback of at most half of it | a close above the flag's upper line |
| | Bear flag | the mirror | a close below the flag's lower line |

- **Size:** a pattern needs a height of Min height × ATR(14), 2 by default. A flag's pole needs
  twice that. Wedges and triangles must narrow by a fifth or more.
- **Equal:** prices within Equal within × ATR(14), 0.5 by default, count as the same price.
  A triangle's flat side may move less than that over the whole pattern.
- **Clean:** until it breaks out, every close since the pattern's first swing stayed within its
  lines.
- **Ends without a trade:** a close beyond its other line by Equal within × ATR; waiting as long as it took
  to form (at least 2 × Swing bars); or a wedge or triangle that has narrowed to a tenth of its
  starting width.
- **Volume:** with Volume x above 0, the breakout bar must trade that many times the average of
  the 20 bars before it, or the pattern ends.

## How it was judged

- **The app's own backtest engine** (`bt::run`), as in the earlier studies:
  - in at the next open after the signal bar's close;
  - 0.055% fee a side, 0.02% slippage on every fill, plus 0.02 × ATR extra slippage on stop
    fills;
  - one position at a time per market;
  - results in R: the profit after costs divided by the money at risk at the stop. Funding was
    not charged; trades here last hours to days.
- **Data:** 678 Binance USDT-M perpetuals, delisted ones included, 1h bars from 2020 to November
  2026, also built into 4h and daily bars. A trade counted only while its market traded 20M+ USDT
  a day over the last 30 days; 661 markets did at some point.
- **The rules tried:** 48 for each family, and the same for all patterns together:
  - Swing bars 3, 5 or 8;
  - no volume rule, or 1.5 × the average volume;
  - with or without the EMA 200 trend (longs above it, shorts below);
  - stop at 1.5 × ATR, or just beyond the lowest low (highest high) of the last 3 × Swing bars;
  - target at 1.5R or 2.5R.
- **Two controls,** run with the same trend filter, stop and target:
  - **random bars:** every signal moved to a random bar within 30 days, the same side. What the
    pattern earns beyond that is what its timing adds.
  - **plain breakouts:** every signal moved to a random close above the highest high of the
    last 4 × Swing bars (below the lowest low for shorts) within 30 days, the same side. What the
    pattern earns beyond that is what its shape adds over any breakout.
- **Choose, then test once:** each family's rule was chosen on 4h bars in 2020-2023 only, by the
  t-statistic of the monthly totals (so the many coins moving together on one day do not count
  as separate evidence). The chosen rules were then judged once on 2024-2026, on 1h, 4h and daily
  bars. Trades worse than −3R or better than +10R were capped there. These were glitches in the
  data, such as a coin's price scale changing, about 1 trade in 10,000.

## Chosen on 2020-2023

All on 4h bars and with the EMA 200 trend:

| family | swing | volume | stop | target | R a trade | t | random bars | plain breakouts |
|---|---|---|---|---|---|---|---|---|
| Wedges | 5 | 1.5x | swing | 2.5R | +0.308 | 2.4 | −0.122 | −0.194 |
| Triangles | 8 | 1.5x | 1.5 × ATR | 2.5R | +0.131 | 1.6 | +0.178 | −0.202 |
| Doubles | 8 | 1.5x | 1.5 × ATR | 2.5R | +0.216 | 2.3 | +0.029 | −0.194 |
| Heads and shoulders | 5 | 1.5x | swing | 2.5R | +0.216 | 2.0 | +0.034 | −0.182 |
| Flags | 8 | 1.5x | swing | 1.5R | +0.138 | 1.9 | +0.064 | +0.049 |

Each was the best of 48. The best of 48 tries looks better than it is, so these numbers say
little on their own; the test below is what counts.

## The test: 2024-2026, once

R a trade after costs, the number of trades, the t-statistic of the monthly totals, and the two
controls.

| strategy | bars | trades | R a trade | t | random bars | plain breakouts | longs | shorts |
|---|---|---|---|---|---|---|---|---|
| Wedges | 1h | 1,950 | −0.045 | −0.9 | −0.059 | −0.055 | −0.162 | +0.060 |
| | 4h | 440 | −0.069 | −0.6 | −0.047 | −0.161 | −0.219 | +0.118 |
| | 1D | 31 | +0.215 | +0.4 | −0.327 | −0.488 | +0.084 | +0.592 |
| Triangles | 1h | 3,972 | −0.024 | −0.5 | +0.008 | −0.058 | −0.065 | +0.008 |
| | 4h | 835 | +0.038 | +0.3 | +0.087 | −0.216 | −0.266 | +0.282 |
| | 1D | 80 | +0.093 | +0.5 | +0.003 | −0.520 | −0.471 | +0.602 |
| Doubles | 1h | 2,774 | −0.008 | −0.1 | −0.021 | −0.063 | −0.060 | +0.028 |
| | 4h | 538 | +0.037 | +0.3 | +0.042 | −0.134 | −0.080 | +0.146 |
| | 1D | 52 | +0.192 | +0.7 | +0.258 | −0.659 | −0.302 | +0.813 |
| Heads and shoulders | 1h | 1,908 | +0.047 | +0.8 | −0.076 | −0.038 | −0.123 | +0.190 |
| | 4h | 449 | +0.106 | +0.8 | +0.044 | −0.066 | −0.233 | +0.317 |
| | 1D | 37 | +0.300 | +1.0 | +0.058 | −0.180 | +0.744 | +0.086 |
| Flags | 1h | 5,501 | −0.014 | −0.3 | −0.014 | +0.018 | −0.150 | +0.059 |
| | 4h | 1,358 | +0.011 | +0.2 | +0.155 | +0.144 | −0.130 | +0.054 |
| | 1D | 122 | +0.206 | +0.8 | +0.219 | +0.312 | −0.008 | +0.225 |

- **No t-statistic reaches 2; none even reaches 1.1.** The best, heads and shoulders on 4h bars,
  made +0.106R a trade (t = 0.8).
- **The wedge rule that did best in 2020-2023 lost in 2024-2026** (−0.069R on 4h). It was the
  biggest winner of the first period, and on only 339 trades. That is what picking the best of
  48 looks like. The plainer wedge rule (Swing 5, no volume rule, swing stop, 1.5R) made
  +0.027R on 4h in 2024-2026; it was not the one chosen, so it does not count as a result.
- **Longs lost and shorts won in 2024-2026 on 1h and 4h bars, for every family.** Altcoins fell
  in those years, and the EMA 200 filter put the shorts on the falling ones. A different market
  would turn that around.
- **Daily bars look better, but on 31 to 122 trades in three years,** and for doubles and flags
  the random bars did as well.

### Do the shapes add anything?

Averaged over all 48 rules of each family on 4h bars, R a trade:

| family | 2020-23 pattern | random bars | plain breakouts | 2024-26 pattern | random bars | plain breakouts |
|---|---|---|---|---|---|---|
| Wedges | +0.110 | −0.084 | −0.168 | −0.009 | −0.096 | −0.148 |
| Triangles | +0.024 | +0.050 | −0.050 | +0.032 | +0.021 | −0.047 |
| Doubles | +0.051 | +0.006 | −0.104 | +0.067 | +0.027 | −0.062 |
| Heads and shoulders | +0.075 | +0.001 | −0.122 | +0.075 | −0.019 | −0.105 |
| Flags | +0.019 | +0.081 | +0.031 | +0.015 | +0.089 | +0.099 |
| all patterns | +0.036 | +0.035 | −0.062 | +0.030 | +0.028 | −0.014 |

- **Wedges, doubles and heads and shoulders beat both controls in both periods,** by 0.04 to
  0.28R a trade. Their timing is better than random and better than a breakout without the
  shape. For wedges that edge only lifts a losing trade to about zero.
- **Triangles about matched random bars (they did beat plain breakouts, which lost), and flags
  did worse than random bars and plain breakouts.** A flag breakout is a breakout after a fast move; trading any bar near it did as
  well.
- **On 1h bars every family's average was about zero or below,** −0.058 to +0.014R a trade in
  2024-2026.
- **On one market** the 4h strategies trade 0 to 5 times a year. In 2024-2026, at 1% risk a
  trade, each ended between −6% and +4% over the three years on BTC, ETH and SOL. That spread is
  what noise looks like at these trade counts.

## What is in the app

- **Indicator:** **Chart patterns** (Swing bars 5, Min height ATR 2, Equal within ATR 0.5,
  Volume x 0), on the price, on desktop and Android. Each pattern is drawn from its first swing
  to where it broke out or ended: its two lines (doubles and heads and shoulders: the neckline),
  a dashed line through its swings, and its name. Green broke up, red broke down, blue is still
  waiting. The hidden lines can be used in strategies:
  - Signal: +1 / −1 on a breakout up / down of any pattern;
  - Wedges, Triangles, Doubles, Head and shoulders, Flags: the same for one family;
  - Upper line and Lower line: the newest waiting pattern's lines;
  - Pattern: the kind that broke out on this bar (1 to 11, in the table's order).
- **Strategies** (in the Strategy Lab, which backtests them on any market and timeframe with its
  usual checks; a result can be auto-traded from there, and the Auto Trader searches them too):
  - Wedge breakout in EMA 200 trend (swing 5, volume 1.5x, swing stop, 2.5R)
  - Triangle breakout in EMA 200 trend (swing 8, volume 1.5x, stop 1.5xATR, 2.5R)
  - Double top / bottom breakout in EMA 200 trend (swing 8, volume 1.5x, stop 1.5xATR, 2.5R)
  - Head and shoulders breakout in EMA 200 trend (swing 5, volume 1.5x, swing stop, 2.5R)
  - Flag breakout in EMA 200 trend (swing 8, volume 1.5x, swing stop, 1.5R)
- **A VPS server older than 0.18.0** does not know the indicator. The app says so on the
  indicator sheet and shows the update command.
- **Treat a good backtest of these with care.** On one market they trade a few times a year, so a
  good-looking result there is mostly luck. Across hundreds of markets the best of them made about
  0.1R a trade, and not reliably.

## Reproduce it

`tools/patterns-study/` has the harness and the scripts; its README has the commands:

1. Build the 1h panel with `tools/echobot-backtest/panel.py`, as for the earlier studies.
2. Build the app (`make`).
3. Build the harness: `patterns_backtest.cpp` is compiled against the app's objects and runs every
   rule and both controls through `bt::run`.
4. Run `analyse.py` and `chosen.py` on its output.
