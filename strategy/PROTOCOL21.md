# Twenty-first search: classic indicators and Wyckoff's phases
Asked for on 25 December 2026 ("Can we Add any benefit or profit by adding indicators or wyckoff market phases theory into action."). Written before any result.

**What is known.** The models read 87 things already, and searches 14 and 15 offered them some 150 more. Many are indicators under other names: the place in the range of 1 to 90 days (Stochastic, Williams %R, Donchian), hours since the high and low (Aroon), turnover against usual, money flow, rises against falls (RSI), ranges against moves (choppiness), price against what was paid (VWAP), volatility against usual (Bollinger's width, ATR). Never tested as such: RSI, MACD, ADX, CCI, Ichimoku, Supertrend and the like as people use them, and nothing of Wyckoff: trading ranges and what came before them, springs and upthrusts, effort against result, volume on tests.

## Rules
1. Everything on 2021-07..2023-12 | 2024. Nothing is looked at in 2025-26 before a candidate is frozen.
2. **Readings** (`rounds/i1.py`), written down before they are looked at, each on three time scales: some 45 classic indicators with their textbook settings, some 45 of Wyckoff's, and the phase of Bitcoin and of the average coin.
3. **As something the forecasts could use.** What each is worth beyond the forecasts of the app; then all of them in one second stage (gradient-boosted trees, fitted every quarter on the past alone) that forecasts what the app's forecasts miss. The same second stage on the 87 readings the models have already is the yardstick for what stacking alone does. Goes on if the forecasts with it are better at 12 and at 24 hours in both stretches, by at least .003 in correlation (the hourly gap of search 19 had .008 | .003 and did not pay after costs), and better than the yardstick.
4. Then it is traded at Max as the app 0.29.0 trades. Goes on if it makes more a month in both stretches, also at the same worst fall. At most 20 variants.
5. **As a brake or an accelerator**: is the strategy's own profit different in accumulation, markup, distribution and markdown of Bitcoin and of the average coin, known the day before? Goes on if the best and the worst phase are the same in both stretches and differ with t >= 2 in each.
6. **As a strategy of its own**: one score by the textbook, nothing fitted: long after springs and breakouts from accumulation, short after upthrusts and breakdowns from distribution, the coins against each other and each coin by itself, with the app's costs. Goes on if its Sharpe is over 1.0 in both stretches after costs.
7. What goes on is frozen here and gets **one test** on 2025-01..2026-11 at Max and Extreme, $5,000 and $200: more a month in 2026 and from June to November 2026 with both costs, in 2025 at most 3 points less, worst fall at most 3 points deeper ($200: 5), luck p <= .05 for the large account.

## Log
