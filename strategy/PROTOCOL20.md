# Twentieth search: trust in the longs
Asked for on 25 December 2026 ("Why from June to November it's so much less per month?", then "Yes" to testing a version that relies less on the longs when they stop earning). Written before any result of it.

**Why this.** The strategy's profit in 2025-26, split into its longs and its shorts, each measured against the average coin of the hour, after costs, at Extreme on a large account, a day:

| | longs | shorts | coins to choose from | a month |
|---|---|---|---|---|
| January to June 2025 | +2.15% | +0.83% | 349 | +123% |
| July to December 2025 | +1.76% | +0.95% | 378 | +102% |
| January to May 2026 | +1.17% | +0.81% | 287 | +85% |
| June to November 2026 | **+0.05%** | +0.90% | 238 | +32% |

All of the drop is in the longs. It is not one month (June to November -1.0, +1.6, -0.3, -0.1, -0.1, +0.1 a day; the difference to the 17 months before -1.67% a day, 95 in 100 between -2.33 and -1.03). It is not the age of the models (new ones every month +28% a month against +32%), and the smaller number of coins explains a part at most (2025 with only the 238 most traded coins +101% and +98%, with a third of the coins taken out at random +53% to +91%). Six months this weak by luck alone: 1.0% to 2.5% of the draws (blocks of 5 to 30 days).

**What this does to the test.** The idea comes from the very months it would be tested on. So a test on 2025-26 cannot say whether the idea is good; it can only say whether a rule whose settings were chosen elsewhere would have noticed in time and helped. The settings have to come from 2021-24, and there the longs may never have stopped earning. Therefore the longs are also made worthless artificially in those years, to see what each rule saves when it happens and what it costs when it does not.

## Rules
1. Everything is chosen on 2021-07..2023-12 and 2024, side by side. Nothing more is looked at in 2025-26 before the test.
2. **First look, no profits of the book**: how much of what the forecasts promise each side comes true, month by month (the forecasts' own bets, their next 24 hours against the average coin: earned / promised). Does it change by more than luck? Does the record of the last 15 to 120 days say anything about the next 5 to 30?
3. **The rule**: each side's forecasts are multiplied by a trust between a floor and a ceiling, from its own record, drawn towards the usual by as many days of record as it takes. Then the forecasts are made neutral again, so that longs that are not trusted become a broad hedge for the shorts. At most 40 variants at profits, at Max as the app 0.29.0 has it, on a large account (nothing to round).
4. **The longs made worthless**: from a date on, what the forecasts say for the longs is handed to other coins (a fixed drawing of lots, so that the bets change as often as before), the shorts keep theirs. Several drawings and dates, on both stretches.
5. Taken is the variant that saves most in rule 4 among those that cost at most 2% of the monthly growth, relative, on each of the two stretches as they were, at the same worst fall. If none does, or none saves at least a quarter of what the worthless longs cost, the search ends without a test.
6. One candidate is frozen here before anything of it is looked at in 2025-26.
7. **One test**, 2025-01..2026-11, against the app 0.29.0 (models of January 2025 that learn), Max and Extreme, $5,000 and $200, limit orders as simulated and with the price 2 bps through. Accept if all holds in all of these:
   - more a month in 2026 and from June to November 2026;
   - in 2025 at most 3 points a month less;
   - worst fall at most 3 points deeper ($200: 5);
   - luck of the faster growth over the whole time p <= .10 for the large account (20-day blocks). Not .05: a rule that rests while all is well has little to show in 2025.
   1 to 21 December 2026 is reported only.
8. It must work from what the app has: its own forecasts and Bybit's prices of the last 60 days, or a record it keeps itself.

## Log
All on 25 December 2026. Average month at Max, large account, 2021-07..2023-12 | 2024. 24 variants at profits, the app itself counted each time.

1. **First look** (`rounds/g1.py`). Of what the forecasts promise, .71 comes true for the longs and .65 for the shorts. The months differ hardly more than by luck: +-.31 against +-.27 for the longs (chi2 52 for 41), +-.34 against +-.30 for the shorts (53 for 41). The longs never stopped in these years: the worst three months in a row were still at .3. Their record says nothing about their next weeks (correlation -.05 to +.11, t under 1, half-lives of 15 to 120 days, 5 to 30 days ahead); the shorts' a little about the next 30 days (+.24 to +.29, t 1.6 to 1.9). So there is nothing here to earn from while all is well: the rule can only be an insurance.
2. **The longs made worthless** (`rounds/g2.py`; from July 2022 | May 2024 on, three drawings each): +33.3% | +33.7% a month instead of +138.8% | +102.9% from then on, worst fall -33% | -21%.
3. **What a rule could save that knew it at once**: to stop trusting the longs and nothing else makes it worse, +24.2% | +20.5%: the whole book shrinks to half. With what the longs lose given to the shorts (longs x0, shorts x2) +42.6% | +46.7%, 12% | 22% of what was lost; x.25 and x1.75 +44.1% | +44.8%; x.5 and x1.5 +43.7% | +42.2%. More is not there: the shorts are at their limits, and half of the 10 times the account goes to the longs that hedge them. With less risk, so that the 10 times are seldom reached (as in 2026), 18% | 29%.
4. **Rules that have to see it in the record** (trust = came true / promised, over the usual .7; what one side loses the other gets):

| | as it was: a month (at the same worst fall, relative) | longs worthless: a month | saved |
|---|---|---|---|
| no rule | +218.8% \| +129.3% | +33.3% \| +33.7% | |
| both sides, half-life 30 days, 30 days of record to weigh as much as the usual | +219.3% (-2.6%) \| +130.5% (-3.8%) | +39.6% \| +40.0% | 8% \| 11% |
| the same, 60 days | +219.6% (-2.5%) \| +130.2% (-5.9%) | +39.7% \| +39.1% | 8% \| 9% |
| the same, 120 days | +219.2% (+2.4%) \| +129.1% (-5.4%) | +39.6% \| +36.6% | 8% \| 5% |
| 60 days, 60 to weigh as much | +219.1% (-1.0%) \| +128.6% (-2.2%) | +38.8% \| +37.3% | 7% \| 6% |
| only the longs, 60 days, 30 to weigh as much | +216.8% (-6.4%) \| +129.2% (-0.1%) | +41.2% \| +36.5% | 10% \| 5% |
| only the longs, only under .6 of the usual, 20 days | +218.2% (-5.5%) \| +128.8% (-0.3%) | +40.3% \| +40.2% | 9% \| 11% |
| the same, 30 days | +218.7% (-0.5%) \| +129.3% (-0.0%) | +40.3% \| +37.7% | 9% \| 7% |
| the same, 60 days | +218.7% (-0.0%) \| +129.3% (-0.0%) | +38.7% \| +35.4% | 7% \| 3% |
| under .4, 60 days | +218.8% (-0.0%) \| +129.3% (-0.0%) | +36.7% \| +34.3% | 4% \| 1% |
| under .8, 30 days | +218.5% (-5.5%) \| +128.6% (-0.3%) | +42.6% \| +40.2% | 12% \| 11% |
| both sides, under .6, 30 days | +219.4% (-0.4%) \| +129.6% (+0.9%) | +39.6% \| +37.7% | 8% \| 7% |
| both sides, under .8, 30 days | +219.6% (-3.9%) \| +129.4% (+0.8%) | +41.7% \| +40.3% | 10% \| 11% |
| **only the longs, under .6, 30 days, from the last 60 days alone** | **+219.1% (-0.7%) \| +128.7% (-0.3%)** | **+40.1% \| +40.1%** | **8% \| 11%** |
| the last 30 days, each alike | +214.7% (-7.7%) \| +127.9% (-0.7%) | +40.1% \| +37.9% | 8% \| 7% |
| the last 45 days, each alike | +217.2% (-5.3%) \| +128.9% (-0.2%) | +39.5% \| +41.3% | 8% \| 13% |

5. **With the app's kind of models** (`rounds/g4.py`; those of each January, learning as they go): .59 | .75 of the longs' promises come true, .56 | .78 of the shorts'. The rule in bold rests there too: +135.1% | +130.2% a month against +136.3% | +130.4%.

**Rule 5 changed, before anything was looked at in 2025-26.** It asked that a quarter of the loss be saved. That was written without knowing how much can be saved at all: item 3 says 12% to 22%, for a rule that knows at once. In its place: at least a third of what such a rule saves. The bold one saves 67% | 50% of it, and it is the one that saves most among those that cost at most 2%. The user has asked for the test, and nothing in rule 7 is changed. What to expect of it: an insurance that costs nothing and, when the longs are worthless, makes +40% a month out of +33%.

**The candidate** (frozen): the app 0.29.0, but every hour each forecast above the neutral line is multiplied by k and each below it by 2 - k, then all are made neutral again. k = 2 t / (1 + t), t = min(1, r / (.6 x .7)), r = what came true of the longs' promises / what was promised, over the bets of the last 60 days whose day is over (one every 4 hours, weights halved every 30 days), at least 0. The test: `rounds/g3.py test`, which refuses to run twice; dry on 2024 it gives the tested book to a tenth of a point.

## The test
**Run once, on 25 December 2026: not passed.** The rule did what it was made for: its trust in the longs was 1.00 until October 2025, .94 to 1.00 until May 2026, then .85, .65, .57, .24, .20, .26 from June to November. It did not earn enough by it.

| a month, limit orders (2 bps through) | 2025-01..2026-11 | 2025 | 2026 | Jun-Nov 2026 | worst fall | luck p | 1-21 Dec |
|---|---|---|---|---|---|---|---|
| Max, $5,000, the app | 58.3% (54.9%) | 83.4% | 34.9% | 20.6% (19.0%) | -24% (-24%) | | +5.1% |
| **with the trust** | 59.4% (55.7%) | 83.5% | 36.7% | 24.5% (22.1%) | -24% (-26%) | .20 (.24) | +7.2% |
| Extreme, $5,000, the app | 81.9% (77.7%) | 112.2% | 53.7% | 32.2% (29.9%) | -30% (-31%) | | +8.2% |
| **with the trust** | 81.6% (77.0%) | 112.5% | 53.1% | 32.5% (29.4%) | -30% (-32%) | .54 (.63) | +9.4% |
| Max, $200, the app | 53.1% (50.2%) | 76.4% | 31.1% | 18.7% (17.5%) | -26% (-26%) | | -1.5% |
| **with the trust** | 53.9% (50.3%) | 76.4% | 32.6% | 21.4% (19.9%) | -26% (-28%) | .23 (.49) | +4.5% |
| Extreme, $200, the app | 74.0% (69.0%) | 106.0% | 44.8% | 28.1% (25.5%) | -35% (-37%) | | +5.3% |
| **with the trust** | 73.1% (67.7%) | 105.3% | 43.7% | 27.2% (25.4%) | -33% (-36%) | .63 (.68) | +4.2% |

- At Max it made 2 to 4 points a month more from June to November 2026, within luck; at Extreme nothing, $200 a point less. From July to 21 December 2026, while it was at work: Max 20.5% against 24.0% (p .15) and $200 17.6% against 22.8% (p .08), Extreme 31.9% against 32.9% (p .44) and $200 29.0% against 27.2% (p .59).
- Why so little: the shorts are held to a share of the account each, and at Extreme they are there already; the longs have to stay as their hedge whether they are trusted or not.
- **Not taken, the app stays as it is.** What is left of the search is the finding: since June 2026 the profit is the shorts' alone, and no way was found to put more behind them. While that lasts, June to November 2026 is what to expect, not the average since 2025.
