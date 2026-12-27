# Twenty-second search: twelve schools of chart reading, one by one and mixed
Asked for on 27 December 2026 ("Try adding and testing one of, mix of, maybe all of... Whatever improves profitability from the following"): Smart Money Concepts / ICT, Auction Market Theory and Market Profile, Dow Theory, harmonic patterns, Gann, Volume Spread Analysis, Ichimoku, Point and Figure, Andrews' pitchfork, Wolfe waves, Renko and range bars, order flow and footprint. Written before any result.

**What is known.** Search 21 tested classic indicators and Wyckoff the same way: in 2022-24 a second stage with them made more a month, on 2025-26 it made more only by more risk, and as much without the new readings. Of today's list only pieces were ever tried: two readings of Ichimoku (21), takers' buying by the hour (15 and 21), highs and lows of fixed windows. Swing points, structure, gaps, order blocks, profiles by price, patterns of five points, boxes and bricks never.

## Rules
1. Everything on 2021-07..2023-12 | 2024. Nothing is looked at in 2025-26 before a candidate is frozen. Those years have decided some twelve single tests by now, so the bar is higher than before.
2. **Readings** (`rounds/j1.py`), by the textbook, written down before they are looked at, for every coin of the app's universe every 4 hours, each on three time scales (bars of 1, 4 and 24 hours; or a day, a week and a month; or swings of 1, 2.5 and 6 usual daily moves). A swing point counts only once it is confirmed, a pattern only as far as it could be drawn at the time. Checked with the future cut off, and on drawn examples of each pattern. Order flow from Binance's takers (Bybit does not publish them in its candles): if only that one helps, the app needs a new source.
3. **Each school on its own**, by the textbook, nothing fitted: in while its setup is valid, out when it is reached or broken, coins against each other and each coin by itself, with the app's costs; and all twelve together with equal weights. Goes on if its Sharpe is over 1.0 in both stretches.
4. **Each school added to the forecasts**: the second stage of search 21 (gradient-boosted trees on what the app's forecasts miss, fitted on the past alone, here every half-year) from the 87 readings the models have and the school's own. Yardstick: the same without the school. A school helps if the forecasts are better than with the yardstick at 12 and at 24 hours in 2022-23 and in 2024, and the difference by months has t >= 2 over the 36 months.
5. **Mixed**: all twelve, and those that help by rule 4 together. The better one goes on if it meets rule 4 itself.
6. **Traded** as the app 0.29.0 trades at Max, on top of the app's own kind of models (those of each January, learning as they go), with a second stage refitted every January. The forecasts are kept as wide as the app's, hour by hour: more risk is no gain. Goes on if the Sharpe is higher than the app's and than the yardstick's in 2022, in 2023 and in 2024, a month makes more in each, and the gain at equal swings is not luck (p <= .05). At most 12 variants.
7. What goes on is frozen here and gets **one test** on 2025-01..2026-11 at Max and Extreme, $5,000 and $200: more a month in 2026 and from June to November 2026 with both costs, in 2025 at most 3 points less, a Sharpe not lower than the app's, worst fall at most 3 points deeper ($200: 5), luck p <= .05 for the large account.

## Log
**27 December 2026: the readings** (`rounds/j1.py`, 279 of them: SMC and ICT 34, market profile 30, Dow 25, harmonic patterns 18, Gann 19, volume spread 24, Ichimoku 24, point and figure 27, pitchfork 15, Wolfe waves 9, Renko 18, order flow 36). 53 drawn examples and comparisons with plain formulas (`rounds/j2.py`) agree: each harmonic pattern both ways, Wolfe waves until their target line, order blocks, gaps, sweeps, the volume spread bars, the profile, Ichimoku, columns and bricks. With the future cut off at 8 random hours all 1,689 lines stay exactly what they were.

**Rule 3, each school on its own by its textbook** (`rounds/j3.py`; 99 rules, the rules of each school together and all twelve together, each with coins against each other and each coin by itself, after costs): **none has a Sharpe over 1.0 in both stretches.** Sharpe 2021-07..2023-12 | 2024:

| School | Best rule (by its worse stretch) | its Sharpe | Rules that make money in both, before costs / after | All its rules together, each coin by itself |
|---|---|---|---|---|
| Point and figure | double tops and bottoms, box of a usual day, against each other | +.87, +1.41 | 10 / 3 of 18 | +.13, -.04 |
| Ichimoku | cross on the right side of the cloud, out at Kijun, 4 h, each by itself | +1.17, +.98 | 16 / 5 of 18 | +.16, +.35 |
| Renko | three large bricks in a row, each by itself | +.52, +.54 | 5 / 2 of 12 | -.24, -.04 |
| Order flow | price and a day's delta part: against the price, each by itself | +.46, +.69 | 13 / 3 of 32 | -1.41, -.34 |
| SMC, ICT | with the structure of daily bars, each by itself | +.32, +.48 | 3 / 1 of 26 | -1.51, -1.64 |
| Market profile | outside the month's value and value follows, each by itself | +.32, +.26 | 6 / 2 of 18 | -2.20, -2.84 |
| Wolfe waves | to the target line, large swings, against each other | +.26, +.95 | 3 / 2 of 6 | +.13, -.22 |
| Harmonic patterns | the four patterns, large swings, against each other | +.25, +.34 | 1 / 1 of 12 | -2.32, -.58 |
| Pitchfork | break of the outer line, small swings, each by itself | +.05, +.07 | 2 / 1 of 12 | -.85, -.61 |
| Dow | with the trend the averages confirm, large swings, against each other | -.09, +.91 | 2 / 0 of 12 | -.44, +.06 |
| Gann | above or below both 1x1 lines, 180 days, each by itself | +.05, -.17 | 3 / 0 of 14 | -1.45, -.97 |
| Volume spread | all signals, 4 h, each by itself | -.71, -.20 | 3 / 0 of 18 | -2.19, -.74 |
| All twelve with equal weights | | | | -1.29, -.40 |

What pays at all is slow: the best rules hold for days or weeks and are trend following under other names.

**One by one, beyond the forecasts.** Of 273 readings one says something the forecasts do not know at 12 and at 24 hours in both stretches with |t| >= 2: how far it is to the counted target of point and figure (box of a usual day); luck alone gives .3.

**Rule 4, each school added to the forecasts** (`rounds/j4.py`; four fits each: values and places, two seeds; every half-year on the past alone; on top of the app's own kind of models at half weight). Correlation with the next 12 | 24 hours, 2022, 2023, 2024: the forecasts alone .0734 .0511 .0559 | .0592 .0436 .0583; the yardstick .0762 .0540 .0580 | .0633 .0473 .0613. Less the yardstick, times 10,000, and the t of the 36 months' differences:

| School | 12 hours | 24 hours | t | |
|---|---|---|---|---|
| Point and figure | +11.3 +11.2 +6.9 | +20.0 +19.5 +3.6 | +2.6 | helps |
| Renko | +4.5 +8.9 +4.1 | +8.6 +12.8 +4.6 | +2.3 | helps |
| SMC, ICT | +15.4 +10.4 +17.6 | +20.6 +15.1 +15.9 | +2.1 | helps |
| Market profile | +15.4 +11.5 +1.1 | +13.4 +6.8 -2.1 | +2.0 | not in 2024 |
| Dow | +1.5 +7.8 +4.3 | +4.8 +14.5 +.3 | +1.3 | |
| Ichimoku | +6.1 +4.7 -.1 | +8.7 +4.1 -3.8 | +1.0 | |
| Wolfe waves | -3.7 +7.3 +1.5 | -2.4 +9.9 -.5 | +.9 | |
| Pitchfork | +2.2 +1.8 -.3 | +5.1 +4.7 -1.8 | +.7 | |
| Order flow | +4.0 +9.8 -2.4 | -.2 +9.7 -5.2 | +.7 | |
| Harmonic patterns | -2.1 +1.0 +.9 | -.5 +3.5 -3.5 | .0 | |
| Gann | -3.3 -.5 +1.2 | +.4 -1.8 +1.0 | -.2 | |
| Volume spread | -13.1 -6.6 -6.4 | -14.1 -10.9 -10.3 | -3.6 | hurts |

**Rule 5, mixed.** All twelve together (366 readings): +27.1 +26.4 +12.9 | +32.4 +40.6 +6.2 over the yardstick, t 3.0. The three that help together: +31.8 +20.8 +14.8 | +44.3 +32.3 +13.3, t 3.1, the better one.

**Rule 6, traded** (`rounds/j5.py`; at Max on the app's own kind of models, stages refitted every January, the forecasts kept as wide as the app's hour by hour; nine variants). Limit orders: a month and Sharpe in 2022, 2023, 2024, then the gain in Sharpe over the three years at equal swings (luck p) against the app and against the yardstick; money traded a day in 2022-23:

| | 2022 | 2023 | 2024 | against the app | against the yardstick | traded |
|---|---|---|---|---|---|---|
| The app | +156.7%, 12.06 | +117.4%, 9.48 | +130.4%, 8.94 | | | 17.3x |
| Yardstick | +162.1%, 12.34 | +126.3%, 10.10 | +135.2%, 8.96 | +.27 (.035) | | 16.0x |
| **SMC, half weight** | +175.6%, 12.95 | +130.5%, 10.28 | +142.6%, 9.20 | **+.59 (.000)** | **+.32 (.002)** | 15.9x |
| SMC, full weight | +161.1%, 12.14 | +114.4%, 9.63 | +146.6%, 9.20 | +.12 (.334) | -.14 | 14.1x |
| The three in one, half | +172.4%, 12.74 | +132.3%, 10.41 | +144.6%, 9.06 | +.49 (.002) | +.22 (.042) | 15.6x |
| The three in one, .75 | +167.8%, 12.34 | +127.0%, 10.28 | +147.9%, 9.06 | +.32 (.097) | +.06 (.377) | 14.5x |
| The three in one, full | +159.1%, 11.92 | +116.0%, 9.76 | +147.0%, 8.96 | -.01 | -.28 | 13.4x |
| Point and figure, half | +160.5%, 12.08 | +132.4%, 10.49 | +142.3%, 8.97 | +.29 (.049) | +.02 (.433) | 15.7x |
| Renko, half | +160.7%, 12.10 | +126.8%, 10.16 | +140.0%, 8.97 | +.21 (.093) | -.06 | 15.9x |
| Mean of the three stages, half | +169.5%, 12.56 | +129.7%, 10.26 | +141.5%, 9.05 | +.40 (.004) | +.13 (.054) | 16.0x |
| Mean of SMC and the three in one, half | +173.6%, 12.83 | +132.1%, 10.38 | +143.6%, 9.14 | +.55 (.000) | +.29 (.007) | 15.8x |

With orders filled only 2 bps through the price the order is the same (SMC, half weight: +.62 (.000), +.32 (.002)).

**Tries to break it.** Other seeds: yardstick +.37, SMC +.58. A placebo, each coin given the smart money readings of another coin of the hour drawn by lot: +.33, like the yardstick. The second stage 1, 4 and 24 hours late: +.48, +.44, +.02. Point and figure and Renko also depend on the hour the history starts (the same reading from 240 days of candles and from all of them correlates .87 and .90); smart money's do not (1.000), so the app could read them as tested.

**Frozen for the one test** (`rounds/j6.py`): the 34 readings of smart money and ICT, the 87 the models have and the forecast itself; four fits (values and places among the coins of the hour, seeds 1 and 2; `PAR` in `rounds/j4.py`) on the mean of the next 12 and 24 hours less what the forecast says of it, on all rows since July 2021 up to two days before each January; half of their mean added to the forecasts every 4 hours, then every hour's forecasts brought back to the width the app's have; everything else as in the app 0.29.0, at Max and Extreme.

**The one test, 27 December 2026: not passed.** 2025-01..2026-11, a month at limit orders' costs (`rounds/j6.py test`, run once):

| | the app 0.29.0: all, 2025, 2026, Jun-Nov 2026, worst fall, Sharpe | with smart money structure | the yardstick |
|---|---|---|---|
| Max, $5,000 | +58.3%, +83.4, +34.9, +20.6, -24%, 6.95 | +58.6%, +81.3, +37.0, +27.5, -23%, 6.85, p .45 | +56.4%, 6.63 |
| Extreme, $5,000 | +81.9%, +112.2, +53.7, +32.2, -30%, 6.98 | +78.2%, +103.7, +54.0, +38.3, -30%, 6.70, p .84 | +75.0%, 6.44 |
| Max, $200 | +53.1%, +76.4, +31.1, +18.7, -26%, 6.17 | +52.5%, +71.2, +34.5, +26.2, -24%, 5.94, p .57 | +52.8%, 5.94 |
| Extreme, $200 | +74.0%, +106.0, +44.8, +28.1, -35%, 6.20 | +72.5%, +99.8, +47.0, +34.7, -33%, 6.09, p .65 | +70.2%, 5.94 |

With 2 basis points through the price the same picture. The Sharpe is lower than the app's in all four and nothing about the gain is beyond luck: **not in the app.** What the numbers say besides:

- **At the same risk a second stage earns nothing in these two years.** By half-years it is better, worse, worse, better than the app; June to November 2026 looks good only next to the five months before, in which it made less.
- **Smart money structure itself is not empty**: against the same second stage without it the Sharpe is .22 and .26 higher with $5,000 (p .10 and .07), .00 and .15 with $200. That is of the size it had in 2024 (+.24), and too small to pay for what the second stage loses.
- Point and figure and Renko were not tested on these years; traded in 2022-24 they were no better than the yardstick.
