# Fifteenth search: what still helps in 2024
Asked for on 23 December 2026 ("keep searching for something even more profitable"), after the fourteenth search's candidate had failed its test.

These rules were settled when the search began (22:00 UTC) and written down here at 22:50 UTC, **after** the first five looks at 2024 in the log below; none of them looked at 2025 or 2026.

- **To beat: the app 0.24.0**: 15.1% a month in 2025-01..2026-11, worst fall -20% (14.7% with the price 2 bps through the orders).
- **Choosing years: 2021-07..2024-12.** 2024 was a test year until now and becomes a choosing year; the models are fitted on what was known before each month, as before. Both stretches (2021-07..2023-12 and 2024) are always shown side by side, and a change is taken only if it does not need one of them to pay for the other.
- **The base** is the fourteenth search's candidate without its stop order. On the choosing years the stop costs profit and saves nothing (57.7% against 55.8% a month in 2021-23, 28.6% against 28.1% in 2024; worst fall the same). **But the idea came from the test**, which had shown 2025-26 without the stop as well (18.1%, -20%). So a pass of this search's candidate is partly known in advance, and is worth less than a clean pass.
- **One test** of one frozen candidate on 2025-01..2026-11 (seven tests will then have looked at these years). **Accept** if all of this holds:
  1. more a month than the app at the app's worst fall, with a tick through and with 2 bps through;
  2. luck (20-day blocks, against the app) p <= 0.006;
  3. **coins from $1M to $3M a day, which no test has looked at in 2025-26, earn money there on their own**: the profit of the candidate's positions in them after costs is above zero with p <= 0.05. This part is new data.
  4. it also beats the base, else the new parts of this search are left out of whatever is built.
- Every variant looked at is counted.

## Log
Average month, Sharpe, worst fall on 2021-07..2023-12 | 2024 (limit orders a tick through; 2 bps through in brackets where given).
- **46 more readings** (`z30.py`: takers' buying, number and size of trades, the rhythm of funding, spot turnover): 12-hour trees rank .0830/.0834 with them, .0823/.0850 without (two seeds). Nothing. Dropped. (2021-2023 only)
- **Fast learners** (`z31.py`: ridge on the readings' places, updated every day, half-lives of 20 to 160 days): alone .069; a fifth of the mix at 12 hours .102 against .100, worth .072 against .071. A little; profit not measured yet. (2021-2023 only)
- **Where the profit comes from** (`z32.py`): coins of every age, both sides, every turnover from $3M up. In 2024 shorts earned little (+0.14% of 0.88% a day after costs).
- **Forgetting the past, judged on 2024** (`z21.py window= fade=`, 12-hour trees, 4 ways): only the last 12 or 24 months: worth .041, .046 against .048-.049 with all of it; half-lives of 12 or 30 months: .046, .049. Older years still teach. Dropped.
- **Around the settings** (`z34.py around`, 20 ways): nothing is better in both stretches by more than chance (at most 7 times the account: 60.0% | 30.6%, Sharpe 12.7 | 7.6, only more risk). All stay.
- **Coins over $1M to $2M a day as well** (`z34.py small`, 6 ways; the models have learned from them all along): over $3M 57.7%, 12.91, -7% | 28.6%, 7.96, -10%; over $2M 55.8%, 12.84, -9% | 30.5%, 8.76, -10%; over $1.5M 55.4%, 12.84, -12% | 30.8%, 9.04, -10%; over $1M 54.7%, 12.71, -11% | 29.7%, 8.86, -10%.
  In 2021-2023 there were hardly any such coins (14 at a time), in 2024 55. The forecasts rank them best of all in 2024: .105 at $1M to $1.5M, .129 at $1.5M to $2M, .087 at $2M to $3M, against .055 to .080 above. In 2025-26 there are about 150 of them (counted, no price looked at).
- **Two more networks** (seeds 2 and 3, over $1.5M): 54.1%, 12.47 | 31.8%, 9.29 against 55.4%, 12.84 | 30.8%, 9.04 with two. In 2024 networks alone (31.2%, 9.37) beat trees alone (28.7%, 8.49); in 2021-2023 it was the other way round (41.0% against 54.8%).
