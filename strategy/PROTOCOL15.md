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
- **New listings** (392 coins of 2020-2024): from day 3 to day 45 they fall 0.2% to 0.4% a day against Bitcoin, with a noise of 7% to 9% a day (t about -2.4). Not worth a sleeve. Dropped.
- **Risk that follows what the book expects to earn** (`z36.py`, a new optimiser; 12 + 9 + 10 ways): the expected Sharpe of the day, from the forecasts and the correlations, sorts the days well: realised Sharpe by fifths 6.4, 11.6, 13.1, 17.0, 17.0 | 6.2, 7.8, 10.1, 12.3, 11.8. Risk in proportion to it (ten models, over $1.5M): 54.8%, 12.66 | 31.2%, 9.46 without; to the power 0.5 60.0%, 12.38 | 33.1%, 9.77; **1: 62.3%, 12.02 | 33.5%, 9.75**; 1.5 and 2 no better. Other memories, caps and half-lives of the book's own risk: the same. Taken: 1.
- **Shorts limited by the number of coins** (8 ways): at most 5% of the account x root(100 / coins) in each coin sold short: worst fall in 2024 -5% instead of -9%, Sharpe 12.66 | 9.46 instead of 12.47 | 9.29. Taken.
- **The worst days** (`z37.py`): squeezes of one coin sold short (UNFI, 7 June 2022, -5.9%) and the crash of June 2022. Jumps of 30% and more in coins sold short cost 0.43% of 2.03% a day | 0.34% of 1.25% (`z39.py`).
- **Trees on places only** (`z38.py`): rank .0866 | .0556 against .0879 | .0579; nothing gained in the mix (3 ways). Dropped.
- **Faster forecasts earn more** (`z42.py`, `z44.py`, 25 mixes): a forecast comes true 1.76 times as fast as it says over 4 hours, 1.18 over 12, .75 over 24. Slow models only 44.6%, 10.49 | 29.2%, 9.16; fast only 68.8%, 12.08 | 40.9%, 10.43. Dear coins listening to slower forecasts, a hurdle by persistence: worse. **Four trees (8 and 12 hours, two seeds) and four networks (8, 12 and 24 hours), half and half: 68.8% (63.2%), 12.26, -12% | 40.5% (38.1%), 10.42, -5%.** Taken.
- **A model of jumps** (`z40.py`): the expected part of the next 24 hours' move that lies beyond four usual moves, added to the forecast: x0.5 70.1%, 12.30 | 41.5%, 10.39; **x1 70.2% (64.6%), 12.23, -10%, worst month +15% | 42.2% (39.7%), 10.34, -5%, worst month +9%**; x2 and x4 worse. Taken: 1.
- **The fast ridge in that mix** (`z45.py`, 7 ways): 69.9%, 12.68 | 42.8%, 10.38 at best. Too little for a model that must learn every day. Left out.
- **Settings around the new mix** (12 ways): a quarter less or more risk moves profit and falls together; the daily book's share .2 instead of .35: 71.1% (65.1%), 12.29, -10% | 42.3% (39.8%), 10.45, -4%. Taken: .2. Up to 7 times the account: 84.1% | 53.5%, with more to lose in a crash; left at 5.
- **The chance of a jump** (`z46.py`, `z40.py j`) is forecast very well (by tenths of the forecast it happened to .11% ... 2.28% of the coins in 2024), but limits for shorts by that chance earn no more: 67.9%, 11.83 | 44.2%, 9.64 (9 ways). Sizes by the forecast size of the move (`z40.py v`): worse (5 ways). Dropped.
- **Strong forecasts raised or lowered** (`z47.py`, powers .7 to 1.6, 7 ways): flat between .7 and 1.15, worse above. Stays.
- **Orders waiting away from the price** for every coin and hour (`z48.py`), and **buying sudden drops** hedged with Bitcoin (`z49.py`, 21 ways): buys 1 to 2 usual hourly moves below are worth +2 to +40 bps by the next hour before the way out, less than nothing after it; only drops of 6 moves pay, a few a day, and one such day cost 9 orders. Dropped. (2021-2023; the run on 2024 was not finished.)
- **More patient or faster orders** (`z50.py`, 15 ways): waiting up to 58 minutes, leaving the rest alone, orders never moved: 71.7% to 72.2% against 71.4% | 42.1% to 42.6% against 42.4%. The order a minute after the hour instead of two: 73.5% | 42.9%; five minutes 68.5% | 41.7%; ten 68.8% | 41.2%. Trades cost 5.5 bps, 2 of them the fee and most of the rest the forecast coming true while the order waits. Nothing to gain here; delays cost little. Stays.
- **A line I should not have seen**: at 22:33 a log I opened for a full disk held the rank correlation of two networks over 2024-2026 together (.043 to .049). 2025-26 were in it, made by the fit of December 2024. It decided nothing.
- **A second stage** (`z51.py`, 40 looks at forecasts, 20 at profits): one ridge regression, fitted anew every month on the months before, that weighs all 21 forecasts, how they looked hours ago and what the coin did since. It forecasts 10% to 14% better (worth over 4 hours .0614 | .0528 against .0539 | .0482; over 12 hours .0681 | .0629 against .0601 | .0570), but trades half as much again: 81.3%, 13.39 | 41.6%, 10.83 with 8 hours, 72.2% | 37.4% with the price 2 bps through; with a hurdle that keeps the trading as it was 78.4%, 13.18 | 39.6%, 10.39 against 71.1%, 12.29 | 42.3%, 10.45. Better in one stretch, not in the other. Not taken so far.
- **Fitting the trees anew every week** instead of every month: rank .0808 against .0797, worth .0592 against .0602 (July 2022 to June 2023). Nothing. Dropped. **Wider networks**: .0676 against .0767 | .0625 against .0650. Dropped.
- **The order book, a first look** (`z52.py`, `z53.py`; 26 readings; 100 coins drawn at random, February and March 2024): Binance keeps how much money rests within 1% to 5% of the price, every 30 seconds, **from 2023 on**; the eighth search had tried it for days only. More money waiting to buy than to sell 2% to 5% away from the price: worth +.0234 over the next 2 hours, +.0242 over 4 and +.0243 over 12, **all of it new to the forecasts** (theirs: .038, .047, .060), t about 4.
  Because it starts in 2023, it will be chosen on 2023-04..2023-12 and 2024 side by side (settled now, before any other month was looked at).
- **The order book, all coins, 2023 and 2024** (`z54.py`, `z55.py`, `z57.py`; 42 readings in a ridge regression and in trees): that sample had been lucky. Worth beyond the mix over 1, 4, 12 hours: .017, .010, .003 | .014, .010, .007 (t 10, 5, 1 | 10, 6, 3). Trees get .023, .015, .008 | .025, .024, .017, and **the same without the book**, from the last hours' moves alone. On top of the mix it only adds trades: 37.7% | 40.8% against 40.5% | 42.3% (2023-04..12 | 2024), worse the more of it. Dropped.
- **Labels measured against how wild a coin is just now** (`z56.py`, `z21.py cond=1`): 12-hour trees rank .0884 against .0879 | .0616 against .0579, worth .0623 against .0643 | .0466 against .0462; in the mix 73.4%, 12.34, -12% | 42.6%, 10.25 (4 ways). Nothing. Dropped.
- **Half the mix, half the second stage** (11 ways): with everything 79.8% (72.8%), 13.19, -7% | 43.6% (40.5%), 10.94, -5% against 71.1% (65.1%), 12.29, -10% | 42.3% (39.8%), 10.45, -4%: more than luck in 2021-23, in 2024 not (p .16). It would need seven more models, one of them learning every day. **Not taken**, for simplicity.

## The candidate, frozen on 24 December 2026 before anything of it was looked at in 2025-26
(Its trees and two of its networks for these years were made for the fourteenth search's test; the other two networks were fitted in the background an hour before the freeze, their logs unread; the model of jumps was fitted after it.)
About 290 variants and 110 looks at forecasts led here (search 15 alone).
1. **Coins**: every USDT perpetual (no stocks, no metals) over $1.5M a day (at Bybit's share of the turnover, 0.35 of Binance's), at most 400. Decisions every hour, orders two minutes later: a limit order a tick better, moved every minute, after 15 minutes the rest at market.
2. **Forecast** (`qm_y8+qn_y8+qm_y12+qn_y12+4*n:y8,y12,y24~1*qj_x24`): half four tree models on the 211 readings (next 8 and 12 hours, two seeds), half four networks on the readings' places (3 passes, four seeds; their outputs for 8, 12 and 24 hours), and on top the model of what lies beyond four usual moves (next 24 hours). All fitted anew every month on everything before.
3. **Sizes** (`z36.py trade`, settings in `z41.py FROZEN`): one optimiser over all coins with 0.7 of the correlations (hourly moves, 5 days), a fifth of the daily book, hurdle 1.4; 40% volatility a year times the expected Sharpe of the day / 0.65 (between 0.4 and 2, averaged over a day); at most 5 times the account, 25% in a coin, 5% x root(100 / coins) in a coin sold short (not Bitcoin and Ether). No stop.
4. **On the choosing years**: 71.1% a month (65.1% with the price 2 bps through), Sharpe 12.29, worst fall -10%, worst month +14% in 2021-07..2023-12; 42.3% (39.8%), 10.45, -4%, +9% in 2024. The app 0.24.0: 27.7% | 19.3%. These years chose it: expect far less.

**One test**: `UNI=all DATA=data/new python3 rounds/z41.py test`, 2025-01..2026-11, accepted by the four rules at the top.

## Result: passed (24 December 2026)
`z41.py test`, run once. 2025-01..2026-11, limit orders a tick through; 2 bps through in brackets.

| | Sharpe | A month | Months won | Worst month | Worst fall | A month at the app's worst fall | Luck |
|---|---|---|---|---|---|---|---|
| The app 0.24.0 | 4.15 (4.04) | 15.1% (14.7%) | 87% | -8% | -20% | | |
| **The candidate** | **6.79 (6.53)** | **24.5% (23.4%)** | **96%** | **0% (-1%)** | **-13%** | 39.3% (37.2%) | p .0028 (.0038) |
| Search 14 without its stop | 5.43 (5.22) | 19.3% (18.4%) | 91% | -13% | -20% | 18.9% (17.9%) | p .036 (.048) |

1. More a month at the app's worst fall, both fills: **yes**. 2. Luck p <= .006: **yes**, .0028 and .0038. 3. Coins from $1M to $3M a day, never looked at in these years: +0.255% a day after costs, Sharpe 3.2, p < .001, with 28% of the positions: **yes**. 4. Better than the base: **yes**.

| Month by month, % | J | F | M | A | M | J | J | A | S | O | N | D |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Candidate 2025 | 21 | 15 | 35 | 32 | 72 | 40 | 26 | 17 | 30 | 35 | 16 | 36 |
| Candidate 2026 (December to the 21st) | 49 | 33 | 9 | 33 | 24 | 3 | 23 | 8 | 13 | 0 | 15 | 6 |
| App 2025 | 40 | 6 | 27 | 12 | 26 | 23 | 33 | 18 | 18 | 23 | 13 | 18 |
| App 2026 | 13 | 7 | 9 | -8 | 20 | -6 | 14 | 51 | 3 | 14 | -8 | 15 |

**By half-year**: 35.2%, 26.1%, 24.6% a month and 11.4% in July to November 2026; the app 21.9%, 20.1%, 5.6%, 13.1%. **From June to November 2026 the candidate made no more than the app** (10.0% against 9.8%), with less than half of what it made before. It may be chance (two months of 3% and 0%); it may be that this fades as every year before it did: 71%, 42%, 30%, 18% a month in 2021-23, 2024, 2025, 2026.
Worst days: -8.0% (4 November 2025), -5.6%, -5.3%. Without its best 10 days of 700: 20.5% a month.

Beside the test (`z58.py`):
- **Small accounts** that stay at their size: $200 21.0% (19.3%), -21%; $1,000 23.8% (22.7%), -13%; $5,000 24.5% (23.4%), -13%.
- **Risk** half, three quarters, one, one and a half, twice: 15.2%, -9%; 20.5%, -10%; 24.5%, -13%; 38.2%, -19%; 52.5%, -25%, with up to 5, 5, 5, 7.5 and 10 times the account in positions.
- **Inside the hours**, followed every 5 minutes: worst fall -14.6% instead of -14.2%; 10 October 2025, the big crash, cost 5.2% and 3.3% in its two worst hours. An exchange that closes profitable shorts by force on such a day is not in the simulation.

**Reasons for doubt**: the seventh test to look at these years, and the base's result in them was known before (a pass was partly known in advance); 290 variants led here; prices, volumes and open interest are Binance's, the app trades on Bybit; how limit orders fill on Bybit is not known from here; the profit has fallen every year.

## In the app since 0.25.0
- **What it does** (`src/auto/learned*.cpp`, reference `appengine3.py`): from the last 240 days of hourly candles, funding and premium and 150 days of open interest and accounts long, all from Bybit, it makes the 211 readings, the forecasts of nine models and the positions, every hour. It works out the last 60 days hour by hour, starting from no positions,
  and keeps the forecasts it has made. From that much history its forecasts are 0.9998 to 0.9999 alike with the tested ones (`z60.py`, two moments).
- **Models** fitted once more on everything to 22 December 2026 (`learn3.py`), and a second set without open interest and accounts, taken when Bybit's numbers do not look like those learned from (`learn3.looks`, the check of 0.24.0).
- **They get old** (`z62.py`). The test had new models every month, the app has those of one day. The same months, decided by older ones: of the month before 24.6% a month, Sharpe 6.8, worst fall -13%; 3 months older 20.0%, 5.5, -15%; 6 months 19.5%, 5.3, -17%; 12 months 14.5%, 4.0, -24%. They should be fitted anew every month or so.
- **Risk levels** (`z58.py`): the limits now move with the risk below Normal too, so each level is the same book in another size. With the limits of Normal, half the risk earned more (15.2% a month) but its worst day was as bad as Normal's (-9%), one coin sold short; on the choosing years the Sharpe is the same or better with them smaller (12.37 against 12.41 in 2021-23, 10.55 against 9.82 in 2024).
  Low 11.8% a month, worst fall -7%, worst day -4%; Medium 18.1%, -10%, -6%; Normal 24.5%, -13%, -8%; High 38.2%, -19%, -13%; Max 52.5%, -25%, -18%.
- **Small accounts** (`z63.py`). Bybit's smallest order is 5 dollars, so an account of $50 can sell nothing short and one of $100 has no hedge in Bitcoin and Ether: with the rounding of 0.24.0 the first bet on rising prices with three times its money. Now what one side cannot hold the other gives up as well.
  Chosen on 2021-2024 ($50: worst fall -28% and -11% instead of -95% and -83%; $100: the same profit, worst month in 2024 -8% instead of -13%; nothing changes from $200 on). 2025-26 with it: $50 0% a month (it holds next to nothing), $75 13.9%, -27%, $100 14.7%, -35%, worst day -33%, $200 21.1%, -21%, worst day -20%, $500 22.2%, -13%, $1,000 23.9%, -13%.
- **Its own risk** (`z64.py`, `z65.py`). The tested book measures how much it has moved with a half-life of 30 days and forgets nothing, the app knows its 60 days. That costs nothing by itself (24.5% a month, -12%). But in the first 20 of them the risk is not known yet and nothing held single coins back: one of them jumping then made the app's positions up to 31% smaller than the tested ones for weeks. Now the limits go by the tested book's usual size until then:
  at 27 moments of 2025-26 the app's positions are 1.00 of the tested ones in size on average and 0.90 at the least (0.95 and 0.69 before), and differ by 5% on average (10% before).
- **C++ against Python** (`test_vector_learned.py`, `z61.py check`): on made-up data every reading, forecast, correlation and position agrees; on three real windows of 462 to 553 coins the positions differ by 0.02%.
- **The app's own download and decisions on the real past** (`z61.py live`). A stand-in for Bybit serves the history in Bybit's format as it stood at a moment, to an app that knows nothing: the hours it reads are the research's (funding apart in the last digits), and its positions differ by 0.2 to 0.4% of the book from the same engine's on the research's data in June 2025, by 3.7% in December 2025:
  34 coins had left the exchange in the eight months before, which the app can no longer ask for. An app that has been running and one that starts from nothing at the same hour decide the same to 0.3%. The first run takes about 3 minutes here, a later one 4 to 8 seconds, the memory in use stays under 330 MB (270 on the server), its files take 75 MB.
