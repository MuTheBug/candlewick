# Twenty-fourth search: the big coins
Asked for on 31 December 2026: an outside AI read the second round of `CHECKS.md` and proposed what to try, now that the forecast has been worth nothing in the 38 most traded coins since June 2026 (rank correlation with the next 12 hours .005, .087 early in 2025). Rules written down before the first traded result.

- **The idea comes from 2026**, a year that was to stay unseen. So nothing here may be judged by 2025 and 2026: it has to earn its place in 2022, 2023 and 2024. Those two years can only say no.
- **To beat: the app's own kind of models** (those of each January, learning as they go) with the app's optimiser at Max, orders of the full hour (as in searches 19 to 22: the tables of minute 57 exist only from 2024-11 on this machine). Large account; limit orders filled a tick through, and 2 bps through.
- **Size** is a coin's usual turnover a day on Bybit's scale, as the app reads it: big means $10M and more, the biggest $30M and more.

**Seen before these rules:** the table by size in `CHECKS.md` (2025, 2026), and `checks/learner_by_size.py`, which compares models as they were in January with the learning ones and with those fitted anew every month, by size, in 2022 to 2026. It trades nothing.

## What will be tried, settled now
1. **Who teaches whom.** Every fourth hour one lesson moves the models by the errors of all coins together, and three quarters of the coins are small. (a) Two learners: big and small coins ($10M) each have their own copy of the nine models and learn only from their own kind, same steps as now. (b) The big coins are spoken for by the models as they were in January, the small ones by the learning ones.
2. **The biggest without a forecast** ($30M): (a) their forecast is zero, they may still be held as a hedge; (b) they may not be held at all.
3. **Trust by size, one formula, no knobs turned.** Two groups at $10M. In each, the slope of what came in 12 hours (in units of the coin's volatility, against its group) on what was forecast, weighed with a half-life of 60 days, known outcomes only; divided by the same slope of all coins over all hours so far; cut to 0 to 1; the group's forecasts are multiplied by it. Before 90 days of outcomes: 1. *Placebo:* the same with coins dealt at random into two groups of the same sizes, ten times.

That is five variants.

## When something is taken
All of this, against the app: more a month and a higher Sharpe in each of 2022, 2023 and 2024, with a tick through and with 2 bps through; luck (20-day blocks, all three years) p <= .05; item 3 also better than nine of its ten placebos.

What passes is run once on 2025-01..2026-11 as the app trades (minute 57, as Bybit charges, Bybit's own coins). It is dropped if it makes less in 2025, in 2026 or from June to November 2026. That run cannot prove anything: these years have been looked at some 15 times, and the idea comes from them. The proof can only come from 1 January 2027 on. Nothing goes into the app without being asked for.

## Log
### Before anything was traded: does learning spoil the big coins?
`checks/learner_by_size.py`, forecasts of the full hour. Rank correlation with the next 12 hours among the coins over $30M a day (against the first column, +- error):

| | models of a January, left as they were | the same, learning (the app) | fitted anew every month |
|---|---|---|---|
| 2022 | .054 | .081 (+.028 +- .005) | .085 |
| 2023 | .067 | .071 (+.003 +- .004) | .073 |
| 2024 | .058 | .056 (-.002 +- .004) | .061 |
| 2025 January to June | .093 | .089 (-.004 +- .007) | .091 |
| 2025 July to December | .055 | .056 (+.001 +- .010) | .064 |
| 2026 January to May | .028 | .031 (+.004 +- .017) | .050 |
| 2026 June to November | .031 | .013 (-.018 +- .017) | .017 |

- The models that have learned nothing since January 2025 lose two thirds of their skill in the big coins as well. New ones every month do too. Learning may have cost a little since June 2026: one error's worth. In 2022 it helped the big coins as much as the small ones.

### The five variants (`rounds/l1.py`)
How they were built: (2a) the biggest get no forecast from the learned engine; the daily book keeps its wishes, and the optimiser may hold them to balance the rest; (2b) they get no position at all. (3) as written above; its sums run on from 2021-07 to the end of 2024.
Large account, Max, orders filled a tick through. Percentage points a month against the app (Sharpe against the app's):

| | 2022 | 2023 | 2024 |
|---|---|---|---|
| the app: a month (Sharpe) | +165% (12.40) | +121% (9.40) | +141% (9.02) |
| 1a. big and small coins have their own learners | -19 (-1.30) | +12 (-.05) | +9 (+.48) |
| 1b. big coins by the models as they were in January | -32 (-2.51) | -13 (-.92) | -10 (-.31) |
| 2a. the biggest without a forecast | -60 (-1.83) | -47 (-1.77) | -46 (-.78) |
| 2b. none of the biggest held | -62 (-2.25) | -49 (-1.75) | -45 (-.50) |
| 3. trust by size | -8 (-.02) | -4 (+.02) | -3 (-.03) |
| placebo: ten random groupings, the middle one | -9 (+.05) | -9 (-.06) | -2 (-.05) |

Filled 2 bps through, the picture is the same. Luck: own learners .83 (.80), trust by size .62 (.54).

- **Nothing passes, so nothing was run on 2025 and 2026.** Own learners were worse in 2022 and no better in 2023 for their risk; trust by size earns less in every year at the same Sharpe.
- Against its ten placebos trust by size makes more a month than 7, 10 and 3 of them (2022, 2023, 2024), over the three years together more than all ten; by Sharpe more than 2, 9 and 7, together 7. So size is a sensible way to group coins, but mistrust costs more than it saves.
- Taking the biggest coins out would have cost 45 to 62 points a month in these years.

### Seen after the decision, forecasts only (`l1.py later`)
What the formula of item 3 would have said since: the big coins' forecasts would have counted .84 to 1.0 in 2025, .80 in January and February 2026, .5 to .6 from March to June, .4 from July to October and .66 since November. It would have seen the crack, half a year late.

### Left standing
The five variants stay in `rounds/l1.py` as they are. Whether one of them does better from 1 January 2027 on can be read from data that nobody has seen; that would be a proof.
