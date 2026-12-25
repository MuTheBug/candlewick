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
**25 December 2026, on 2021-24 only.**

*The readings one by one* (`rounds/i1.py`: 60 classic, 72 of Wyckoff's, 30 of the market's state; checked against plain textbook formulas, and with everything after the hour cut off: the same to the last digit). Beyond the app's forecasts not one classic indicator says something in both stretches (|t| >= 2), and one of Wyckoff's 72: breakouts out of an accumulation of 30 days, and with the opposite sign (who chases them loses: t -3.4 | -3.2).

*Rule 6, as strategies of their own* (`rounds/i3.py alone`): nothing has a Sharpe over 1.0 in both stretches after costs. Best: Wyckoff's breakouts with volume over 30 days, +.61 | +.57 (coins against each other) and +1.40 | +.41 (each by itself). Springs and upthrusts, RSI 30/70 and Bollinger bands lose money in both. The app's strategy has 11.9 | 10.1. **Dropped.**

*Rule 5, the market's phases* (`rounds/i3.py phases`): the strategy earns most in the markup of the average coin and least in its accumulation (range of 30 days: +7.8% against +2.7% a day, t 7.0 | +7.0% against +1.8%, t 4.6), so the rule is met. But the swings grow as much as the profit, and the app already holds nearly all it may. Half as much risk again in markup makes +222% | +132% a month, the same average risk at all times +229% | +135% (`rounds/i4.py`). **Dropped.**

*Rule 3, one second stage from all of them* (`rounds/i2.py`, `i6.py`): this one works. Correlation with the next 12 / 24 hours, refitted every quarter, half of it added to the forecasts:

| | 2022-23 | 2024 |
|---|---|---|
| the forecasts of the app | .0651 / .0593 | .0599 / .0648 |
| + the yardstick (the 87 readings the models have) | .0666 / .0612 | .0613 / .0660 |
| + all readings | .0692 / .0637 | .0651 / .0698 |

Trees only: a small network added nothing. Net buying is left out from here on, Bybit's candles do not have it. Classic indicators and Wyckoff's readings each add to the yardstick alone (beyond the forecasts, 12 hours, 2022 | 2023 | 2024: yardstick .026 | .015 | .016, with the classic ones .034 | .024 | .025, with Wyckoff's .032 | .015 | .025).

*Age.* Fitted once and left alone it keeps nine tenths of its worth in the first year with 2.5 years to learn from, but only a third in the second (with 1.5 years to learn from). Letting its leaves learn as they go helps an old one and harms a fresh one (`rounds/i9.py`): not used. A new fit every January keeps some four fifths of what a new fit every quarter gives.

*Rule 4, traded at Max* (`rounds/i5.py`; 14 variants: weights, smoothing, one to four fits, which readings, refitted every quarter or every January), on top of the app's own kind of models, those of each January that learn as they go. A month, worst fall, a month at the app's worst fall:

| | 2022-23 | 2024 |
|---|---|---|
| the app 0.29.0 | +136.3%, -23% | +130.4%, -23% |
| yardstick, every quarter | +154.0%, -28%, +110.2% | +144.6%, -24%, +138.0% |
| four fits, every quarter, weight .5 | +165.8%, -31%, +106.0% | +159.7%, -20%, +195.1% |
| **four fits, every January, weight .5** | **+160.6%, -25%, +142.2%** | **+161.3%, -21%, +193.4%** |

The deeper fall of the third line is one coin on one day: UNFI rose from 3.5 to 33 dollars in two hours on 7 June 2022, both had sold it short. The last line meets the rule, with 2 basis points through the price too (+145.8% against +123.5% | +148.4% against +119.6%). At the app's swings it makes +144% | +144%. An hour late +159% | +157%, four hours late +160% | +152%, a day late +148% | +142%: slow news, not the last trades of the hour. Accounts that stay at $200 in 2024: Max +129.8% -> +160.9%, Extreme +159.7% -> +206.2%.

**Frozen for the one test** (`rounds/i8.py`): the readings of `rounds/i1.py` without net buying, the 87 the models have and the forecast itself; four fits (values and places among the coins of the hour, seeds 1 and 2) of 200 trees with 31 leaves, rate .03, on the mean of the next 12 and 24 hours less what the forecast says of it, on all rows since July 2021 up to two days before each January (2025 and 2026); half of their mean added to the forecasts, renewed every four hours; traded as 0.29.0 does. Rule 7 decides. Beside it, to be told but not to decide: the same fitted once in January 2025 and left alone for 23 months, and the yardstick with the 87 readings only.

**The one test, 25 December 2026: not passed.** 2025-01..2026-11, a month at limit orders' costs (`rounds/i8.py test`; a first start was killed for lack of memory before it had printed or kept anything):

| | the app 0.29.0: all, 2025, 2026, Jun-Nov 2026, worst fall | with the second stage | the yardstick, no new readings |
|---|---|---|---|
| Max, $5,000 | +58.3%, +83.4, +34.9, +20.6, -24% | +63.7%, +86.9, +41.6, +28.4, -23%, p .04 | +63.7%, +86.2, +42.2, +27.9, -27% |
| Extreme, $5,000 | +81.9%, +112.2, +53.7, +32.2, -30% | +84.8%, +112.5, +58.6, +38.2, **-34%, p .28** | +83.0%, +105.2, +61.5, +38.5, -34% |
| Max, $200 | +53.1%, +76.4, +31.1, +18.7, -26% | +56.4%, +80.6, +33.6, +22.4, -30%, p .15 | +59.1%, +79.7, +39.3, +26.3, -29% |
| Extreme, $200 | +74.0%, +106.0, +44.8, +28.1, -35% | +79.3%, +109.6, +51.3, +34.2, -33%, p .15 | +77.9%, +99.5, +57.0, +37.5, -33% |

With 2 basis points through the price the same picture. Extreme with $5,000 falls 3.7 points deeper than the app (3 allowed) and its gain may be luck, so the rule is not met: **not in the app.** What the numbers say besides:

- **More money, by more risk.** Its Sharpe is lower than the app's in all four (6.95 -> 6.74, 6.98 -> 6.53, 6.17 -> 5.88, 6.20 -> 6.01). At the app's swings its money grows 3 to 7% slower, not faster.
- **Not the new readings.** The yardstick, the same second stage from the 87 readings the models have, does as well. Classic indicators and Wyckoff's readings added nothing to it that could be banked.
- What they say beyond the forecasts comes and goes: over the next 12 hours +.029 in the first half of 2025, +.008, -.001 and +.032 in the second half of 2026 (2022-24, refitted every January: +.016 to +.026 in every half-year). The forecasts of the app themselves fell from .045 in 2025 to .025 in 2026.
- Fitted once in January 2025 and left alone it makes +61.7% | +82.1% | +56.8% | +78.2% a month.
