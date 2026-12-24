# Sixteenth search: acting sooner, trading cheaper
Asked for on 24 December 2026 ("Can we make it more profitable"), after 0.25.0 went into the app. Rules written down before the first look.

- **To beat: the app 0.25.0** (the candidate of search 15): 24.5% a month in 2025-01..2026-11, worst fall -13%; 10.0% from June to November 2026.
- **Choosing years: 2021-07..2024-12**, always shown as two stretches side by side (2021-07..2023-12 | 2024). A change is taken only if neither stretch pays for the other. The models stay as they are: fitted anew every month on what was known before it.
- **What will be tried**, settled now:
  1. at which minutes of the hour the forecasts come true (no profit looked at, only where it falls);
  2. orders: the first one sooner; at once at market or patiently, by what the price did in the last minutes;
  3. the cap on all positions together inside the optimiser, instead of cutting every position alike;
  4. decisions every 30 or 15 minutes, with the same models on readings whose hours end at a half or a quarter.
- **One test** of one frozen candidate on 2025-01..2026-11 (the eighth test to look at these years). **Accept** if all of this holds: more a month than the app at the app's worst fall, with a tick through and with 2 bps through; luck (20-day blocks, against the app) p <= 0.006; more from June to November 2026 as well, the months that count most for what comes next.
- 1 to 21 December 2026 has not been read by any test. It is far too short to decide anything and will only be reported, for the app and the candidate alike.
- Every variant looked at is counted.

## Log
Average month, Sharpe, worst fall on 2021-07..2023-12 | 2024 (limit orders a tick through; 2 bps through in brackets where given).

**To beat** (0.25.0 on these years): 71.1% (65.1%), Sharpe 12.29, -10% | 42.3% (39.8%), 10.45, -4%.

1. **Where in the hour the profit falls** (`rounds/a1.py`; nothing chosen). What the app buys has gone up, and what it sells down, since the hour's end by, in bps: 1.9 | 1.1 after one minute, 3.5 | 1.8 after 5, 4.3 | 3.0 after 15, 6.7 | 5.2 after an hour, 12.6 | 12.7 after four, 17.0 | 18.8 after eight. What it holds earns only a little more just after the hour (13% | 23% of an hour's profit in its first five minutes; 8% if it were even).
2. **Orders** (`rounds/a2.py`; 8 ways). A trade costs 5.60 | 5.43 bps now (limit order from minute 2, the rest at market after 15). From minute 1: 5.16 | 5.08. **At once: 3.89 | 4.17.** Waiting 30 or 58 minutes: 5.54 | 5.36 and 5.53 | 5.34. At market: 10 to 13.5. So only sooner is cheaper, not more patient. The last minutes do say where the next 15 go (-2.9 to +7.6 | +8.9 bps between the outer tenths, on months not learned from), but not enough to pay for the market, and waiting gains nothing: dropped.
3. **The cap on all positions** (`rounds/a3.py`; 6 runs). A price on every dollar held, rising while the book is over 5 times the account, instead of cutting every position alike; without the price the program gives 0.25.0's positions to the last digit.
   - price moving 1% an hour: 79.3% (72.9%), 12.07, -11% | 51.6% (48.4%), 10.19, -4%
   - **2% an hour: 80.5% (73.8%), 12.13, -10% | 53.1% (49.8%), 10.21, -5%**
   - 5% an hour: 81.7% (75.0%), 12.18, -10% | 53.9% (50.4%), 10.07, -6%
   - 2% an hour with the risk x 0.85: 74.0% (67.9%), 12.34, -9% | 47.6% (44.7%), 10.24, -4%
   - for comparison, no price and a cap of 7: 87.5% (80.1%), 11.93, -10% | 54.2% (50.7%), 10.05, -5%
4. **Is a forecast worth the same everywhere?** (`rounds/a4.py`; nothing traded). What came for each unit forecast, by side, size, volatility, turnover, age, hour, day, market, last moves, funding: where one stretch says more, the other mostly says less. Only three groups agree in both: coins just after a big fall or a big hour (1.1 to 1.9 times the usual), a market moving much more than usual (1.3), coins that pay a little funding (1.1 to 1.4).
5. **Forecasts between the hours** (`rounds/a5.py`): the same monthly models on the same 211 readings, made from hours that end at half past. Checked: hours shifted by 60 minutes are the next hours to the last digit; the full hours made anew are 0.9999 like the kept ones. They are as good as the full hour's (`rounds/a7.py`); the mean with the one before is no better.
6. **Decisions every half hour** (`rounds/a6.py`; 8 runs). The simulator with two steps an hour gives the hourly one back when it only trades at full hours (71.4% | 42.2%). With a fresh forecast at every half hour: 69.0% (60.2%), -11% | 43.1% (39.2%), -6%; with the price of item 3: 77.7% (67.7%) | 53.3% (48.4%) against 81.0% (74.4%) | 52.8% (49.4%) at full hours only. Half again as much trading eats what the fresher forecasts bring: dropped, and 15 minutes with it.
7. **Orders sooner** (`rounds/a8.py`, `a9.py`; 4 runs). One minute after the hour instead of two: 73.2% (67.0%) | 42.9% (40.6%); at once: 79.7% (72.8%), -8% | 44.5% (41.8%), -4%. But 4,186 trades of the app followed through single trades on 900 random coin-days: the price goes 0.8 bps the trade's way in the first 5 seconds, 1.4 in 15, 1.8 in 20, and a limit order costs 6.06 bps at once, 6.34 after 10 s, 6.55 after 20 s, 6.76 after a minute, 6.80 after two (10 s against 120 s: -0.46 +- 0.65). An app that has to fetch 500 coins first does not get there in time: dropped.
8. **Hurdles by what a trade really costs** (`rounds/a3.py dear`; 6 runs with the price). The real cost hardly rises with the slippage counted (3.8 to 7.7 | 3.8 to 6.8 bps) and rises with the size of the price step (3.9 to 9.7 | 3.8 to 8.6). Best: 83.4% (75.0%) | 55.9% (51.1%) against 80.5% (73.8%) | 53.1% (49.8%). Gone in the worlds of item 9: not taken.

Three ideas that were not in the plan above came up on the way, before any look at 2025-2026:

9. **What if forecasts go on fading?** (`rounds/a10.py`). Forecasts have been worth less every year. In prices from which part of what the forecasts say was taken out (everything else left as it was), 0.25.0 with the price earns 21.1% (16.5%), -42% | 15.2% with half of it left and 3.0% (-0.7%), -75% | 2.6% with 30% left: it keeps trading for gains that no longer come. What forecasts were worth in the last 60 days tells these worlds apart (slope over 12 hours .44 +- .07 | .50 +- .08; .21 | .21 with half left). 8 rules in 3 worlds. Taken: **the cost a trade has to bring back is divided by the root of what forecasts were worth lately** (1 = usual; half-life 60 days, held between .25 and 1.5): 80.1% (73.7%), 12.07, -10% | 53.1% (49.6%), 10.19, -5% as things are; with half left 21.9% (18.7%), -35% | 13.6% (11.9%); with 30% left 8.2% (5.9%), -44% | 4.9% (3.7%).
10. **Models that keep themselves fresh** (`rounds/a11.py`, `a12.py`, `a13.py`, `a14.py`). The app carries the models of one day, and they age (`z62.py`: 24.6% a month with new ones every month, 20.0% three months older, 14.5% twelve months older). So: the models of each January stay all year, and whenever an outcome is known, what sits in the leaves that spoke moves a small step towards it (networks: one small step of Adam every four hours). No new trees, no old data needed. Monthly refits of the leaves (7 ways) were worse than learning from every outcome (15 ways looked at by correlation only). Traded, 2022 | 2023 | 2024, a tick through:
    - new models every month: 62.2%, -10% | 41.7%, -7% | 42.3%, -4%
    - January's as they are: 36.4%, -16% | 31.1%, -13% | 41.9%, -9%
    - **January's, learning (trees 1e-5, networks 1e-4): 58.8%, -5% | 39.1%, -8% | 41.9%, -5%**
    - learning from every hour instead of every fourth: ruined in 2024. The model of jumps went out of control: nearly all coins sit in the same leaves there and its outcomes come 26 hours late, so with more coins each step overshoots. The step must not grow with the number of coins; to be settled before anything is frozen.
11. **A step that cannot run away** (`rounds/a15.py`; 10 ways looked at on the 12-hour trees). The error that all coins of an hour share is left out (what is traded is the difference between coins), and no lesson may move the forecasts it is about by more than a tenth of their errors. Worth over 4, 12 and 24 hours .0508, .0559, .0458 against .0504, .0555, .0452 with the shared error; as they were in January .0429, .0468, .0397, new every month .0507, .0569, .0494. A lesson moves the trees' own forecasts by 1% at most: far from running away. The model of jumps is left as it is: learning, it earns less (45.4% against 47.1%). Networks learn from the outcomes that are used (8, 12 and 24 hours, 28 hours late) as well as from all ten.
12. **How long** (`rounds/a16.py`; looks at forecasts only). The models of January 2022 in the second half of 2024, worth over 12 hours: trees .0256 as they were, .0470 having learned, .0533 those of January 2024 having learned; networks .0267, .0468, .0575.
13. **Traded** (`rounds/a17.py`), 2022 | 2023 | 2024 | all three: new models every month 62.2% | 41.7% | 42.3% | 48.5%, Sharpe 10.98, -10%; January's as they are 36.4% | 31.1% | 41.9% | 36.4%, 8.29, -16%; **January's, learning 59.8% | 40.6% | 41.5% | 47.1%, 10.68, -8%** (43.8% against 32.7% with 2 bps through; luck p < .0001).
14. **Before the crowd** (`rounds/a18.py`; 4 runs). After a full hour prices go on the trade's way by 4.3 | 3.0 bps in a quarter of an hour, after half past by 2.2 | 1.0. So decisions at quarter to, with their own forecasts: 66.8% | 40.3% | 40.0% in 2022 | 2023 | 2024 against 62.2% | 41.7% | 42.3% at the full hour (all: 48.5% both); at half past 59.1% | 37.4% | 42.5%. Trades cost .6 | .3 bps less and bring as much less: dropped.
15. **The price on positions and the hurdle by worth, looked at again at equal risk.** 71.9% a month against 62.3% over all choosing years, worst fall -10% both, but Sharpe 11.53 against 11.72: at the same volatility 61.0% against 62.3%. They earn more by swinging more. That is what the app's risk levels are for: **both dropped.**
16. **Fresh models and older ones that learned, half and half**: Sharpe 11.21 against 10.98 with fresh ones alone in 2022-2024 (p .06): not worth twice the models.

## The candidate, frozen on 24 December 2026 before anything of it was looked at in 2025-26
About 75 variants and 60 looks at forecasts led here. **None of them makes the strategy of 0.25.0 better than it is with new models.** What is left keeps it as good as it is when no new models come:

The app 0.25.0, unchanged but for this: **its models learn as they go** (`rounds/a19.py FROZEN`).
1. Trees (8 and 12 hours, two seeds each): every fourth hour, when the outcomes of the coins looked at 10 or 14 hours before are known, each leaf that spoke for a coin moves by 1e-5 x (outcome - forecast, less the mean of that over all coins), with the cap of item 11. Outcomes as in the fits: the move from two minutes after the hour, without the market, in usual sizes.
2. Networks (four): at the same hours one step of Adam (1e-4, the first hundred steps smaller) on the coins of 28 hours before, on the outcomes over 8, 12 and 24 hours.
3. The model of jumps, the optimiser, the orders and all limits stay.

**The question of the test is another one than at the top of this page**: not whether a new strategy beats the app, but whether the app should learn. So it gets its own rule, written down now. `UNI=all DATA=data/new END=2026-12-22 python3 rounds/a19.py test`, run once, on 2025-01..2026-11: the same app with old models as they are and learning, (a) with the models of each January (up to 12 months old) and (b) with the models of January 2025 for both years (up to 23 months old). **Accept** if all of this holds:
- (b) more a month at the others' worst fall, with a tick through and with 2 bps through, luck (gain in Sharpe, 20-day blocks) p <= .05;
- (a) more a month at the others' worst fall, with a tick through and with 2 bps through: learning must not harm models that are still young;
- more from June to November 2026, in (a) and in (b).

On 2024 the same script gives (a) 41.5% against 41.9% (9.69 against 10.04; more at the same worst fall), (b) 35.9% against 25.5% (9.20 against 7.18, p .012).

## Result: passed (24 December 2026)
`a19.py test`, run once. 2025-01..2026-11, limit orders a tick through; 2 bps through in brackets.

| | a month | Sharpe | worst fall | Jan-Jun 2025 | Jul-Dec 2025 | Jan-May 2026 | Jun-Nov 2026 |
|---|---|---|---|---|---|---|---|
| new models every month (what 0.25.0 was tested with) | 24.5% (23.4%) | 6.79 | -13% | 35.2% | 26.1% | 29.4% | 10.0% |
| (a) models of each January, as they are | 16.7% (15.6%) | 4.66 | -22% | 29.4% | 9.6% | 24.6% | 6.4% |
| **(a) models of each January, learning** | **25.6% (24.5%)** | 7.21 | -12% | 36.1% | 27.5% | 30.4% | 10.8% |
| (b) models of January 2025 for both years, as they are | 12.6% (11.4%) | 3.51 | -21% | 29.4% | 9.6% | 3.2% | 8.5% |
| **(b) models of January 2025 for both years, learning** | **23.5% (22.5%)** | 6.87 | -12% | 36.1% | 27.5% | 22.2% | 9.7% |

- (b) at the others' worst fall 46.7% against 12.6% a month (43.9% against 11.4%); gain in Sharpe +3.36, luck p .0002 (both ways of counting costs). Holds.
- (a) at the others' worst fall 52.7% against 16.7% (50.6% against 15.6%); gain in Sharpe +2.56, p < .0002. Holds.
- June to November 2026: 10.8% against 6.4%, 9.7% against 8.5%. Holds.
- 1 to 21 December 2026, not part of the test: new models every month +6.0%; (a) -6.1% as they are, +4.0% learning; (b) -8.3%, +3.1%.

So an app that learns is as good after one or two years as one that gets new models every month; one that does not learn loses a third to a half of its profit and falls almost twice as deep. **It says nothing about a better strategy**: with new models, 0.25.0 is what it was.

## As the app does it (0.26.0)
An app knows less than the test: it sees hourly candles, and it should not have to keep what it said weeks ago. So, decided on 2022-24:
- **Outcomes from the closes of full hours** (`rounds/a20.py`) instead of prices two minutes after them: .987 to .997 alike. Gaps of up to 72 hours are filled.
- **Errors against what the leaves say now**, not against what they said then: nothing has to be kept but the leaves.
- Lessons start where the fit ended (22 December 2026). After a pause up to 60 days are caught up; at least 10 coins with a known outcome, or no lesson.

| `rounds/a13.py`, `a19.py` with the app's rule (2 bps through in brackets) | a month | Sharpe | worst fall |
|---|---|---|---|
| 2022-24, each January's models learning, as tested | 47.1% (43.8%) | 10.68 | -8% |
| 2022-24, the app's rule | 47.0% (43.6%) | 10.78 | -11% |
| 2025-26, each January's models learning, as tested | 25.6% (24.5%) | 7.21 | -12% |
| 2025-26, the app's rule | 25.6% (24.5%) | 7.21 | -11% |

A mistake on the way: the first run of the app's rule overwrote forecasts already given with those made after the lesson, so it knew part of the outcome (50.6% and 29.3% a month). It was found because it was too good. The tested version never had it.

**What the app shows** (`rounds/a22.py`): the hardest case, one set of models from January 2025 for all 23 months, learning by the app's rule.

| 2025-01..2026-11 | Low | Medium | **Normal** | High | Max | $1,000 | $200 | $100 |
|---|---|---|---|---|---|---|---|---|
| Average month (compounded) | 11.6% | 17.9% | **24.1%** | 37.7% | 52.1% | 23.3% | 22.6% | 20.7% |
| 2026 only | 8.1% | 12.3% | **16.6%** | 25.4% | 34.3% | 15.1% | 14.8% | 17.1% |
| Months with a gain, of 23 | 22 | 22 | **22** | 22 | 22 | 22 | 21 | 19 |
| Worst month | -2% | -4% | **-5%** | -7% | -11% | -6% | -12% | -16% |
| Worst fall | -6% | -8% | **-11%** | -18% | -23% | -12% | -22% | -40% |
| Worst day | -5% | -7% | **-10%** | -15% | -20% | -10% | -20% | -34% |

Normal with 2 bps through: 23.0% a month, -12%.

**The app against the backtest**: its lessons give what the Python gives (`test_vector_learned.py`, differences below 2e-4 of a usual move). On the coins and hours of 60 real days (to 28 February 2026, 563 coins, models of January 2026) its learned forecasts are .9992 alike with the research's, .9999 in the last ten days; without learning only .78.

**Its two sets of models** (`rounds/a21.py`). The app has a second set without open interest and accounts, for when Bybit's do not look like Binance's: it goes by it when the forecasts of the two, over 60 days, are less than .7 alike. Both learn. The models of January 2025, in 12 stretches of 60 days until November 2026: .89 to .94 alike learning, .78 to .91 as they were fitted, so learning does not set that off. Worth over 12 hours, on average: with open interest .0415 learning and .0297 as fitted, without .0384 and .0312.
