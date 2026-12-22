# Protocol for the sixth search: a loop with a rising bar (written before it was run)

No clean test period is left, so this search does not pretend to have one. All of 2020-07..2026-11 is used, and luck is handled by counting.

A version replaces the current one only if **all** of these hold:
1. Over the whole period: higher Sharpe, and a higher average month at the same worst fall (26%).
2. The same in 2025-01..2026-11 alone, and a higher Sharpe in at least 5 of the 7 calendar years.
3. White's reality check over **every** variant tried in this search (each one is stored): p <= 0.05 for the best one's gain at equal volatility, blocks of 20 days.
4. Still better than the current one at 2x costs, and with neighbouring settings.
5. No setting is taken because it was the best: the middle of the range that works is taken.

1-21 December 2026 is shown at the end but decides nothing. Whatever passes is a better backtest, not a proof: it goes to paper trading first.
