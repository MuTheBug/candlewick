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
