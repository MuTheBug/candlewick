# Protocol for the sixth search: a loop with a rising bar (written before it was run)

No clean test period is left, so this search does not pretend to have one. All of 2020-07..2026-11 is used, and luck is handled by counting.

A version replaces the current one only if **all** of these hold:
1. Over the whole period: higher Sharpe, and a higher average month at the same worst fall (26%).
2. The same in 2025-01..2026-11 alone, and a higher Sharpe in at least 5 of the 7 calendar years.
3. White's reality check over **every** variant tried in this search (each one is stored): p <= 0.05 for the best one's gain at equal volatility, blocks of 20 days.
4. Still better than the current one at 2x costs, and with neighbouring settings.
5. No setting is taken because it was the best: the middle of the range that works is taken.

1-21 December 2026 is shown at the end but decides nothing. Whatever passes is a better backtest, not a proof: it goes to paper trading first.

## Log: 7 rounds, 93 different variants (`loop.py` stores and counts them, `rounds/` has the scripts)
1. **Protecting shorts.** Closing a short that is up more than 2 of its daily volatilities since the 01:00 trade helps. Smaller short caps, no young / small /
   volatile / funding-paying shorts, or BTC and ETH as the only shorts: worse.
2. **On top of that**: stops on longs, other bands, other risk windows, funding sizing: nothing. Hedging half the market exposure: +0.1 Sharpe, less profit in 2025-26.
3. **Each of 55 signals by year to 2026**: funding signals have faded (funding over 3 days: Sharpe 3.8 in 2021, -0.8 in 2025, 0.3 in 2026). Looked at, not used to choose.
4. **Weight of ranking against trend, coin caps**: less trend is better up to 2024, more trend is better in 2025-26. So no reason to change it.
5. **Grid of cut level x trend weight**: flat, no lucky corner. What 2020-2024 alone would choose made 4.4-5.0% a month in 2025-26, no better than now.
6. **Days that end at 08:00 or 16:00, and all three together** (`clocks.py`, one account hour by hour; matches the daily engine, correlation 0.9999).
7. **Resting orders for the daily trades**: +0.1% a month if filled when the price goes 5 bps through, worse if it takes 20.

## Result: nothing accepted
The best were the short cut with less trend (Sharpe +0.38 at equal volatility) and the short cut alone (+0.24).

| Rule | Short cut at 2 volatilities |
|---|---|
| 1, 2: better over all years, in 2025-26, in 5 of 7 years | yes, 7 of 7 |
| 3: White's reality check, p <= 0.05 | **no, 0.35**. With this many tries +0.70 was needed |
| 4: 2x costs, neighbouring settings | yes |

- A second test that divides each gain by its own noise gives about p 0.01. It was **added after White's test had failed**, so it does not count as a pass.
- The idea came from the November 2026 squeeze, which is inside the data it was judged on. Without its best 5 days the gain in 2025-26 is gone (2.32 against 2.33).
- On the other two clocks the Sharpe gain is only +0.03 and +0.04. **The smaller falls hold on all three clocks; most of the extra profit does not.**

| 2025-01..2026-11 | Average month | Worst month | Worst fall |
|---|---|---|---|
| Day ends 00:00 (the app): now / with the cut | 5.0% / 5.9% | -22% / -9% | -26% / -16% |
| Day ends 08:00 | 4.6% / 4.7% | -21% / -16% | -26% / -21% |
| Day ends 16:00 | 5.2% / 5.4% | -24% / -9% | -30% / -19% |

1-19 December 2026: +2.8% now, +2.6% with the cut. So the cut is insurance against squeezed shorts, not a more profitable strategy.
More rounds on these same years can only raise the bar. What is missing is new data.
