# Fourteenth search: more coins to bet on
Asked for on 23 December 2026 ("keep searching for something even more profitable"). Written before any result.

- **To beat: the app 0.24.0** (`PROTOCOL13.md`: both engines, one optimiser, limit orders): 27.7% a month on 2021-07..2023-12 (26.4% with the price 2 bps through the orders); 19.3% in 2024 and 15.1% in 2025-01..2026-11 (18.3%, 14.7%).
- **Why there may be more**: the app trades the 100 most traded coins over $10M a day. In 2024 and 2025 that was 110 coins or more; **in 2026 only 58 were left**, and 2026 is its weakest year. 123 coins still trade over $3M a day, the app reads and forecasts them already, and does not trade them:
  the eleventh search dropped them at 5.5 bps and up to 50 bps slippage a trade. Limit orders changed that.
- **Ideas**, all chosen on 2021-07..2023-12 only, every variant counted:
  1. trade the smaller coins as well: from $5M or $3M a day, with smaller limits for smaller coins or not, and with what moves them all hedged or not;
  2. the minutes around the payment of funding: do prices give back more or less than what was paid?
  3. forecasts for the next 1 to 4 hours from minute candles, every hour, to choose the moment of a trade;
  4. a new kind of model, which reads the last days hour by hour instead of 87 readings made by hand;
  5. the short guard with the engines, and the risk it makes room for.
- **Costs** as in `PROTOCOL12.md`: limit orders a tick better than the last price, moved every minute, after 15 minutes the rest at market; everything also with the price 2 bps through the order.
- **One test** of one candidate on 2024-01..2026-11. **Accept** if it makes more a month at the same worst fall in 2024 and in 2025-26, with a tick through and with 2 bps through, and luck (20-day blocks, against the app 0.24.0) has **p <= 0.0125**: these years have been looked at by five tests, so the bar is four times higher than at first.
- The small coins' own profit in 2024-2026 has not been looked at in any test.

## Log
Average month on 2021-07..2023-12, limit orders a tick through (2 bps through); Sharpe; worst fall.
- **More coins** (`rounds/z1.py`, 32 ways). With limit orders a trade in a coin of $3M to $5M a day costs 7.1 to 7.4 bps, of $5M to $10M 6.0 to 6.3, against 5.1 to 5.7 at $10M to $20M; at market it was 17 to 21. The app's 100 coins (79 on average): 27.7% (26.4%), 7.46, -11%. All over $5M (116): 28.3% (26.9%), 8.26, -10%.
  All over $3M (135): 27.9% (26.6%), 8.37, -12%. The Sharpe rises, the profit does not, because three times the account in positions no longer reaches 40% volatility; with up to five times: 100 coins 28.9% (27.6%), over $5M 31.5% (30.0%), over $3M 32.2% (30.7%), -12%.
  Smaller limits for small coins, a hedge of what moves them all, shorts up to 8% of the account: no better.
- **Funding** (`z2.py`, 454,000 payments): the price gives back 74% to 99% of what longs are paid in the first minute after the payment. Coins whose longs are about to be paid 50 to 100 bps rise by 80 in the hour before, but that was one such payment a day, and the engines hold those coins already. Dropped.
- **Forecasts for the next 1 to 4 hours** (`z3.py`, `z4.py`): of the 10% strongest hourly forecasts, 5 to 6 bps come true in the first hour, 8 in two, 15 in four, and a trade there and back costs 10. Adding 4- and 8-hour forecasts to the value of a coin: 25.0% against 25.2%. Dropped.
- **The short guard with the engines** (`z5.py`, 22 ways): worse at every threshold, for shorts, longs or both (25.9% against 26.4%, fall -14% against -11%). What it saved in 2025-26 is not to be found here. Dropped.
- **A network with memory** (`z6.py`, 4 looks): reads the readings of the last 12 days. Ranks the coins like one of the app's networks (0.079, 0.074, 0.055 in three half-years against 0.071, 0.081, 0.060), 0.6 to 0.7 alike with them; mixed in, nothing gained. Dropped.
- **More readings for the models** (`z7.py`, `z9.py`). 64 at first: the coin at the same hours of the day and week before, longer history of the premium, skew and extremes, money flow, price against the price paid, moves of up to half a year, distance to its highest price, beta in falls against rises. Trees rank the coins far better with them:
  0.073 against 0.059 for the next 24 hours, 0.081 against 0.067 with the label beyond the peers (quarterly, app's 100 coins). Ranks among the coins as extra readings for the trees: 0.063 against 0.059, less than these; dropped.
  61 more (volume together with price, shape of the volatility, late reactions to the market, funding, premium and open interest in their own range): 0.073 against 0.069 (half-yearly). 24 on what the coins that move alike are doing: nothing (0.066). Dropped.
- **Every coin over $1M a day** (`UNI=all`, 123 coins in 2021, 138 in 2022, 181 in 2023 against 103, 78, 78 over $10M): a limit order costs 9.3 bps at $1M to $2M, 8.4 at $2M to $3M.
- **What small orders in the smaller coins really pay** (`z13.py`, single trades of 900 coin-days, July 2022 to December 2023, 1,795 of the new engine's trades): from $1M to $20M a day half the spread is 1.8 to 1.9 bps, a small market order pays 6.3 to 6.6 bps with its fee, a limit order 5.6 to 6.7 if it is last in the queue and 1.3 to 1.9 if first. The simulation charges 6.4 to 9.1: enough. (Binance; Bybit is thinner.)
- **Bigger trees** (half-yearly, 7 ways): 31 leaves and a quarter of the readings a tree: 0.076 against 0.073 with 15 leaves and half of them; 63 and 127 leaves the same, 255 worse. More of them that each learn less: the same. Taken: 31 leaves.
- **Networks learned too long**: 12, 6, 3, 2 passes over the past: rank correlation 0.052, 0.065, 0.080, 0.077; correlation with the move itself 0.046, 0.058, 0.061, 0.053. Taken: 3 passes instead of 6.
- **Random combinations of the readings and one ridge regression** (`z12.py`): 0.060, and it turns the book over twice as fast. Dropped.
- **Fresh forecasts matter**: what the book earns an hour is highest in the first hour after a decision; mixing each forecast with the ones before it (5 ways) loses 7% to 25% of the profit.
- **Limits a coin** (16 ways): shorts up to 4%, 3%, 2% of the account instead of 5%: 32.0%, 28.0%, 22.3% a month against 34.2%; 8%: 34.7%. The worst days are squeezes of one coin (UNFI on 7 June 2022: -13%) and days on which everything falls. 5% stays.
- **Sizing the bets together** (`z14.py`, 40 ways). The optimiser so far took each coin on its own. It now also counts how much coins move together (correlations of the last 30 days' 4-hour moves, up to the decision, 40% of the way towards one common movement, made to fit together). The eleventh search had dropped this at twice the cost, 79 coins and at most 3 times the account.
  The same forecasts, coins over $3M, up to 5 times the account: 34.2% (32.5%), 8.45, -17% coin by coin; 37.9% (35.9%), 9.30, -17% with half of the correlations, 38.2%, 9.40 with 0.7 of them, 38.6%, 9.71 with 0.85, 35.8%, 9.27 with all. Half-lives of 15 and 60 days, and 20% or 70% towards one movement: 9.19 to 9.60. Taken: 0.7, 30 days, 40%.
- **The daily book's share** with it: 0%, 25%, 35%, 50%, 65%: Sharpe 9.87, 9.88, 9.79, 9.3, 8.42. Taken: 35%. At most 3, 4, 5, 7 times the account: 29.3%, 35.2%, 38.0%, 38.8%. Hurdle 0.4, 0.7, 1: 34.5%, 36.0%, 35.3% with the price 2 bps through; stays 0.7.
- **A stop order for every position** (`z15.py`, followed on 5-minute highs and lows, 16 ways; a stop pays 1% beyond its price and the coin is left alone until the next decision). Profit with the price 2 bps through: none 39.7%, 9.60, -16%, worst day -8.4%; coins sold short, stopped 10%, 15%, 20%, 30%, 50% above the last decision's price: 34.3%, 38.2%, 37.8%, 38.7%, 39.0% with worst falls of -19%, -14%, -13%, -11%, -14%. Coins bought, stopped 15%, 20%, 30% below: 34.9%, 36.3%, 38.1% and deeper falls: a coin that crashed comes back. Taken: **30% above for coins sold short**, none for coins bought. It costs a point a month and takes the worst squeezes away.
- **Which forecasts, sized together** (quarterly refits, 211 readings, coins over $3M, 5 times): 12 hours 41.9% (37.3%), 24 h 34.6% (32.3%), 48 h 29.2% (28.0%); beyond the peers 12 h 33.1%, 24 h 31.1%, 48 h 25.3%. 12 + 24 + 24 beyond peers: 42.1% (39.4%), 10.20; all six 39.9% (37.6%), 9.70. Networks alone (half-yearly) 27.3% to 31.9%, four of them 34.8%; three trees and three networks 42.4% (39.7%), 10.09, -16%.
- **How much each coin will move, forecast from the same readings** (`z17.py`, 8 ways): the model explains a quarter of what the usual size leaves open, but sizing by it takes 43.6%, 10.30 only to 44.4%, 10.57. Not worth a model of its own.
- **A mistake found in the rank networks**: a rounding test took 26 readings that are the same for all coins (Bitcoin's moves, the spread of the coins, ...) for readings of a coin and turned them into ranks, all alike: the network never saw them. Repaired: rank correlation over 24 hours 0.082 instead of 0.075, with the move itself 0.058 instead of 0.054.
- **Forgetting the older past** (half its weight after 12 or 24 months): 0.054 and 0.057 against 0.059. Dropped.
- **Deciding every hour** (`z16.py`, forecasts made anew from tables of every hour, costs from the minutes after every hour, 20 ways). Trees for 12 and 24 h, everything else the same: every 4 hours 42.4% (39.1%), 10.35; every 2 hours 44.6% (41.3%), 10.58; **every hour 47.1% (44.1%), 11.18**, with a hurdle of 1.4 instead of 0.7 and so fewer trades than now (5.7 instead of 6.6 times the account a day). Averaging the last three hours' forecasts: 42.3%.
  Mixes at every hour: trees 8 + 12 + 24 h + 24 h beyond peers 48.1% (44.8%), 11.18; with two rank networks 47.4% (44.6%), 11.09, trading less; with 48 h and 12 h beyond peers 46.4%, 11.01; plain networks lower it (45.3%, deeper falls); networks alone 35% to 37%, 9.0.
- **How the orders are placed, once more** (`z16.py fills`, 8 ways, decisions every hour): moved every minute, 5 or 15 minutes; the rest at market after 15, 30 or 55; 2, 5, 10 bps away from the last price: 5.6 to 6.4 bps a trade, the way of now 5.7. Nothing to gain; stays.
- **The stop with decisions every hour** (`z15.py hourly`, 14 ways): 30% above the lowest price of the last four decisions, then 24 hours out of that coin: 43.5%, 10.79, **-10%**, worst month +7% against 44.6%, 10.63, -18%, worst month -3% without (price 2 bps through). Taken instead of the one above.
- **Around the settings** (`z16.py around`, 17 ways, one at a time): correlations counted 0.5, 0.85, 1: Sharpe 11.0, 11.0, 10.5 (0.7: 11.1); hurdle 1, 1.8: 11.1, 10.6; the daily book's share 0, 20%, 50%: 11.2, 11.2, 10.8; at most 3, 4, 7 times the account: 36.3%, 43.8%, 49.4% a month (5: 47.4%); coins over $2M, $5M, $10M: 46.0%, 47.2%, 44.0%. All stay as chosen.
- **Correlations of the last days** (`z16.py corr`, 17 ways): from 4-hour moves with half-lives of 60, 30, 20, 15, 10 days: Sharpe 10.8, 11.1, 11.3, 11.4, 11.6; from hourly moves with 15, 10, 7, 5, 3 days: 11.5, 11.7, 11.8, 11.9, 12.0. Taken: **hourly moves, 5 days**: 50.8% (47.9%), 11.91, -12%.
- **Faster measures of a coin's usual move, for the risk** (`z16.py size`, 8 ways): Sharpe 11.8 to 12.1 against 11.9. Dropped.
- **Learning from the rows of every hour** instead of every fourth (`z18.py`): rank correlation +6%, 33.7% (30.5%), 9.64 to 34.0% (31.1%), 10.05 a month alone, 40.8% (39.3%), 10.73 to 41.7% (40.2%), 10.96 in a mix (August 2022 to December 2023, refits every half year). Four times the tables and the time: not taken.
- **How often the models are fitted anew** (12 hours, 211 readings, the same seed, every coin): twice a year, 4 times, 12 times: rank correlation with the next 12 hours 0.078, 0.082, 0.088. Decisions every hour with that model alone: quarterly 48.7% (43.4%), 11.44, -11%; **monthly 54.4% (48.9%), 12.36, -10%**.
  Not a leak at the seam: the month's first day gains no more than the days 13 to 18, nothing is gained in the first month of a quarter (the same fit), 0.007 in the second, 0.010 in the third; the last label used ends before the first hour it is asked about.
- **Late orders** (`z16.py late`): orders 5, 10, 20, 30 minutes after the hour instead of 2: 46.2%, 46.7%, 43.3%, 41.4% a month with the price 2 bps through against 47.9%; forecasts an hour old: 38.4%. A few minutes do not matter; an hour does.
- **All six models fitted anew every month**: 54.6% (51.6%), 12.40, -10% against 50.8% (47.9%), 11.91, -12% fitted every quarter. Taken.
- **Weights in the mix** (`z23.py`, 14 ways; monthly models, decisions every hour, no stop): the four trees alone 54.6% (50.9%), 12.41, -8%; the two networks alone 40.0% (37.5%), 10.11; without the 8-hour trees 50.1% (47.8%), 11.91; the 12-hour trees counted twice 56.1% (52.8%), 12.73, -9%; **8 and 12 hours counted twice 57.9% (54.1%), 12.87, -9%**; 8 + 12 hours and the networks only 56.2% (52.3%), 12.50.
  The networks' shorter horizons instead of 12, 24 and 48 hours: 55.6% (52.0%), 12.54, trading more. A hurdle of 1 instead of 1.4: the same after costs.
- **Second seeds, 4 hours, other sampling** (monthly, 14 ways): two seeds each for 8 and 12 hours instead of counting them twice: 57.7% (54.0%), 12.91, -7%. Trees for the next 4 hours alone 27.6% (17.3%), added to the mix 58.0% (53.6%), 12.85; sampling by the size of the error (GOSS) no better. Taken: two seeds.
- **The whole candidate with its stop**: **55.8% (52.1%), 12.85 (12.29), -7%**, worst month +14% (+13%), 42% volatility; without the stop 57.7% (54.0%), 12.91, -7%. The stop stays: it is there for squeezes worse than those of 2021-2023.

## The candidate, frozen on 23 December 2026, 19:42 UTC, before any forecast for 2024-2026 was made
About 440 variants were looked at on 2021-07..2023-12, none on 2024-2026.
1. **Coins**: the models learn from every USDT perpetual over $1M a day (Binance's turnover x 0.35, as Bybit's); traded are up to 400 over $3M a day.
2. **Readings**: 211 of each coin (87 of `second.py`, 64 of `z7.py`, 60 of `z9.py` without the move of 8760 hours), known when the hour has closed.
3. **Forecast**: the plain mean of eight models' daily rate: trees (31 leaves, a quarter of the readings a tree, 200 rounds) for the next 8 and 12 hours with seeds 2 and 3, for the next 24 hours and for 24 hours beyond the peers with seed 2; two networks on the readings' places among the coins (3 passes, seeds 0 and 1).
   All fitted anew on the **first of every month** on everything known before it (rows every 4 hours from 2020 on), from January 2024 to December 2026; the limits of the trees' classes are set anew every January.
4. **Decisions every hour**, orders two minutes later. One optimiser with the daily book (35% of the risk), correlations of hourly moves with a half-life of 5 days (40% of the way to one common movement, 0.7 of them counted), a trade must bring 1.4 times its cost, 40% volatility a year, at most 5 times the account, at most 25% in a coin and 5% short in a coin other than Bitcoin and Ether.
5. **Orders** as in the app 0.24.0: limit orders a tick better, moved every minute, after 15 minutes the rest at market.
6. **Stop** for coins sold short: 30% above the lowest price of the last four hourly decisions, paid 1% beyond the stop, then 24 hours out of that coin.

The test: `UNI=all DATA=data/new z20.py test`, once. The daily results of the app 0.24.0 come from `y2.py` (the test of 23 December). Judged with the stop; the lines without it are shown beside it and decide nothing.

## The one test (23 December 2026, 21:40 UTC, run once): FAILED
| | 2024: month, worst fall | at the app's worst fall | 2025-01..2026-11 | at the app's worst fall | luck |
|---|---|---|---|---|---|
| the app 0.24.0 | 19.3%, -11% | 19.3% | 15.1%, -20% | 15.1% | |
| **the candidate** | 28.1%, -9% | 35.7% | 15.3%, **-28%** | **10.4%** | p 0.016 |
| the app, 2 bps through | 18.3%, -11% | 18.3% | 14.7%, -20% | 14.7% | |
| **the candidate, 2 bps through** | 26.4%, -9% | 31.7% | 14.5%, -29% | **9.4%** | p 0.024 |
| *without the stop (decides nothing)* | 28.6%, -10% | 29.3% | 18.1%, -20% | 17.8% | p 0.005 |
| *without the stop, 2 bps through* | 26.8%, -11% | 26.7% | 17.4%, -20% | 16.9% | p 0.009 |

Rejected: in 2025-26 it makes no more than the app and falls deeper. The app stays as it is.

What did it: the stop for coins sold short. In 2021-2023 it was hit once in four days, in 2024-2026 four times in five; the coins that jump by 30% come back, and the stop buys them at the top. On 2021-2023 it had cost 2 points a month and saved nothing (fall -7% with and without); it was kept as an insurance, against what the numbers said.
Without it the same candidate would have met the rule. It was not the one that was frozen, so that is a hint and no result: taking it now would be choosing by the test.

By month, the candidate (the app): 2024 +6 +38 +45 +37 +8 +17 +15 +25 +16 +22 +133 +12 (+5 +36 +37 +27 -3 +23 +10 +3 +14 +11 +64 +21); 2025 +14 +20 +23 +22 +60 +23 +16 +16 +14 +21 +24 +14 (+40 +6 +27 +12 +26 +23 +33 +18 +18 +23 +13 +18); 2026 +23 +11 +12 -10 +6 -20 +24 +32 +16 +5 +6 +17 (+13 +7 +9 -8 +20 -6 +14 +51 +3 +14 -8 +15; December to the 21st).
