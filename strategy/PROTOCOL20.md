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
