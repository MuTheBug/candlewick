# An outside opinion, checked (30 and 31 December 2026)
**What 0.30.0 would have made on Bybit stands in section 17**: +20% a month at Normal, +42% at Max, +55% at Extreme with $200, and +7%, +11%, +15% since June 2026. The older numbers above it are too high.
Another AI was asked what is wrong with the backtest. It did not believe it, gave three reasons (a peek of a minute or two into the future, orders that fill too well on thin coins, tuning and crashes) and
five tests that should kill it. They were run on 0.30.0, or on 0.29.0 where the tables of 0.30.0 are not kept (said so each time). Nothing was changed or chosen by them.
Scripts: `checks/` (run from `strategy/` with `PYTHONPATH=. UNI=all DATA=data/new END=2026-12-22`; big tables in `/dev/shm`). Test months: 2025-01..2026-11. "A month" is the compounded average.

## 1. Does it look into the future? No
| Test | Result |
|---|---|
| `cutoff.py`: 24 random hours; all data after each deleted, 211 readings and all forecasts made again (0.29.0) | 7,326 forecasts .9991 alike, same sign 99.2% |
| `garbage_readings.py`: 0.30.0 at minute 57, everything after one moment replaced by garbage (20 August 2025 14:00, 17 March 2026 08:00) | 6,681,104 readings before it equal to the last bit |
| `garbage_lessons.py`: outcomes that end after 1 March 2025 replaced by garbage | 354 lessons of a tree model and 355 of a network before it: equal to the last bit |
| `garbage_sizes.py`: all the optimiser reads replaced by garbage from 1 April 2025 on | positions of 2,761 hours before it: equal to the last bit |
| `refit_january.py`: the model of January 2025 fitted again by new code on outcomes that ended before 2025 | ranks the coins of 2025, 2026 with .0534, .0365; the stored one .0546, .0325: it has not seen them |
| `outcomes.py`: are the outcomes learned from the 12 hours after the decision? | .973 alike with the coins' raw moves over just those hours, .89 an hour sooner or later, 0 with the 12 hours before |

- What was not alike in the first test (16 of 211 readings under .999, nearly all of open interest and accounts long) was worked out by hand (`open_interest.py`): the table of the backtest had been made when the archive on the disk was shorter,
  so for some coins it knew **less** of the past than the app. Changes over 4, 24 and 168 hours are equal to four digits.
- Scrambled forecasts lose money (`README.md`). That shows that the simulator makes no money from nothing. It says nothing about a look ahead: he is right there.

**Trading later** (`prices.py`, `delay.py`; 0.29.0's positions, a large account at Max, a simulator written anew on raw minutes, every order at market for 8 bps):
| Minutes late | 0 | 2 | 5 | 15 | 60 | 240 | 1,440 |
|---|---|---|---|---|---|---|---|
| A month | +56.7% | +52.2% | +48.7% | +47.3% | +41.8% | +26.9% | -2.3% |
| 2026 | +33.1% | +31.1% | +29.0% | +27.6% | +23.0% | +11.7% | -0.4% |
| June to November 2026 | +19.4% | +17.3% | +14.6% | +13.5% | +12.1% | +3.8% | -2.7% |

A peek of a minute or two would be gone after five. With 5.5 bps and 2 minutes the new simulator gives +59.7% (Sharpe 7.06), the old one +58.5% (6.96).

**From a plain rule to the bot** (`simple.py`, `bridge.py`, `monthly.py`, `bridge_monthly.py`; new code: as much bought as sold, sized by forecast / volatility, no correlations, an **hour** late, 80% volatility, 8 bps a trade; at 5 bps in brackets):
| Forecasts from | A month | Sharpe |
|---|---|---|
| a simple model: 18 numbers from candles and funding, fitted before 2025 | -2.8% | 0.0 |
| one model with the 211 readings, fitted before 2025: new code | -6.6% (-1.3%) | -.6 (.2) |
| the same, the stored one | -1.4% (+4.2%) | .2 (1.0) |
| one model fitted anew every month: new code | +4.2% (+10.9%) | 1.0 (1.9) |
| the same, the stored ones | +8.6% (+14.5%) | 1.6 (2.3) |
| the bot's: nine models that learn every four hours | +19.8% | 2.9 |
| the bot's, with the bot's own sizes (from the table above, an hour late) | +41.8% | 5.5 |

No step jumps. Most comes from staying fresh, then from sizing by what moves together.

## 2. Costs
- **He is right about the fee, and it had been missed**: coins of Bybit's Innovation Zone cost 4 bps (maker) and 11 (taker), twice the usual. 109 of the backtest's 628 coins were in it in June or August 2026 (`checks/fee_groups.json`; taken for all 23 months, which is on the hard side).
- On Bybit's own trades an order for a coin of the zone costs 10.5 +- 2.8 bps before that extra fee, for the others 7.1 +- .5; Binance 6.9 and 6.3 (`order_costs.py`, 4,949 orders of `rounds/k12.py`, last in the queue, with the price that runs away). Under $10M a day 10.1 +- 1.9.
- **0.30.0 charged with all that** (`zone_fees_030.py`; every coin 1.1 bps dearer, as the app says, in brackets):

| $200 | A month | 2026 | Jun-Nov 2026 | Worst month | Worst fall |
|---|---|---|---|---|---|
| Normal | +25.1% (+25.5%) | +19.3% (+20.2%) | +10.9% (+11.9%) | -9% | -22% |
| Max | +59.4% (+59.7%) | +35.6% (+36.6%) | +24.1% (+25.0%) | -14% | -28% |
| Extreme | +81.8% (+83.7%) | +52.7% (+55.7%) | +33.7% (+36.8%) | -15% | -39% |

- **He is right that a little more would erase the recent profit** (`dearer.py`, $200, on top of all that):

| More on every trade | Normal: a month (Jun-Nov 2026) | Max | Extreme |
|---|---|---|---|
| nothing | +25.1% (+10.9%) | +59.4% (+24.1%) | +81.8% (+33.7%) |
| 4 bps | +16.2% (+5.2%) | +42.0% (+14.3%) | +57.5% (+19.8%) |
| 8 bps | +7.8% (+0.1%) | +25.9% (+3.4%) | +35.4% (+6.0%) |
| 10 bps | +3.9% (-2.6%) | +18.4% (+0.2%) | +25.7% (-1.4%) |
| 15 bps | -5.2% (-8.6%) | +1.9% (-10.6%) | +4.0% (-15.3%) |

  The 6.5 bps counted per trade at Max already hold the fee, the spread and the price that runs away, measured on Bybit's own trades; his 8 to 10 would have to come on top. Only live fills can show it.
- An optimiser that knows the dearer fee earns no more (0.29.0, Max, $200: +47.0% against +48.1%; `zone_fees_029.py`).
- **Bybit's prices instead of Binance's** at the bot's own 4,949 orders: worse by .07 +- .30 bps (`venue.py`).
- **Open interest**: since 11 June 2026 Bybit shows it counted once, but the field the app reads (`openInterest`) still counts both sides; the single count came as new fields. Nothing broke.

## 3. The weak spot: thin coins
`thin_coins_030.py`, `liquid.py`; $200 at Max, charged as Bybit charges:
| | A month | 2026 | Jun-Nov 2026 |
|---|---|---|---|
| 0.30.0 | +59.4% | +35.6% | +24.1% |
| without the zone's coins | +41.9% | +19.6% | +9.2% |
| only coins over $10M a day on Bybit | +26.2% | +8.0% | +2.8% |
| only over $20M (0.29.0) | +21.3% | +4.7% | -2.7% |
| the 20 most traded (0.29.0) | +12.0% | +5.2% | -0.6% |
| the best 10 longs and 10 shorts (0.29.0) | +7.3% (fall -87%) | +7.8% | -2.5% |

- The zone's coins made 13% of the profit in 2025 and **42% in 2026** (47% since June) with 19% of the trades. If Bybit changes the zone, or its coins trade worse than measured, that part goes first.
- So fewer and bigger coins, as he advises, is safer to fill but has earned next to nothing since June 2026. Not taken.
- **How much money fits** (`capacity.py`): at Max an order takes .01% of what its coin turns over in 15 minutes with $200, 1% with $20,000, 5% with $100,000, half with $1M. "$200 becomes $10M" cannot happen: he is right.

## 4. October 2025 and forced closes
- October 2025, $200 at Max (`october.py`): +83%, 23 of 31 days won. 10 October +1%, 11 October -4%, 12 October -1%; without 9 to 12 October +89%, without the best three days +35%. The crash did not make the month.
- Prices that were hardly real (`october_wicks.py`): in the hour from 21:00 on 10 October 5 of 513 coins fell 90% or more for a moment on Binance. The test fills an order at its own price, never at such a wick.
- Forced closes (`forced.py`; what $200 held in 12 crash hours, a close in any minute): all shorts closed and the longs cut 5 minutes later leaves .88 on average at Max and nothing in 1% of the minutes (3% on 10 October 2025); without the guard nothing in 16%.
  At half of Max, about Normal: nothing in none of them, .24 at worst; without the guard nothing in 2%.

## 5. Odds within a year
`odds.py`: years made of blocks of 10 days from the 23 months, $200, for a live edge smaller than the tested one. Below half of the start | half lost from a high:
| Edge left | Normal | Max | Extreme |
|---|---|---|---|
| as tested | 0% / 0% | 0% / 0% | 0% / 5% |
| half | 0% / 0% | 1% / 8% | 4% / 38% |
| a quarter | 1% / 2% | 10% / 40% | 21% / 74% |
| none (it just pays its costs) | 14% / 25% | 50% / 85% | 60% / 96% |

His 65 to 80% at Max needs forecasts that are worthless live: then the costs alone take 20 to 27% a month at Max. A forced close, or the exchange failing, is in none of these numbers. With Bybit's own turnover the odds are worse: section 17.

## What stays true of his doubts
1. The 23 test months were looked at 14 times. Luck does not explain a Sharpe of 6, but the size of the profit is flattered.
2. The edge shrinks (2025, 2026, since June 2026), and since June the longs have earned nothing.
3. The emergency stop at 40% does not limit the loss to 40% when positions are closed by force or prices jump.
4. Nobody has seen it trade real money for long. Only live fills can settle that: what its orders cost per $100 (the app shows it; about 7 cents are expected, more than about 13 leave nothing at what it earned since June 2026, section 17), and its days against the backtest's of the same days.

---

# The second round (31 December 2026)
The same AI read the answers above. It gave up its first guess (a look ahead) and came back with a bug it was sure of, smaller ones, tests that would still kill the bot, and marks for the first two weeks of live trading.
Every point was checked again; nothing was chosen by it. $200, 2025-01..2026-11, a month compounded, unless said otherwise. "As Bybit charges": costs as measured on Bybit's own trades, with the dearer fees of the Innovation Zone.

## 6. The bugs he names
| What he says | What was found |
|---|---|
| An order that fills only after the full hour is charged, or given, the funding paid at the full hour, and fills all the more easily because the price jumps by the funding then | **Right. 0.30.0's test had that wrong.** Prices do fall by the funding in the first minute after it (`after_funding.py`: 59,116 fundings; -102 bps paid, price -103 +- 7; -30 paid, -33 +- 3). 18% of what is ordered before a funding fills after it (`fill_times.py`, `fund_time.py`). But where rates are extreme, orders fill within seconds, before the hour; so the test gave .01 bps a trade too much |
| The funding rate is read at minute 57 as it was finally paid | **Right, and harmless.** In its last three minutes a rate usually still moves by less than .1 bps (`coming_funding.py`). Forecasts of July and October 2026 made again with rates moved like that: .9995 and .9972 alike. $200 at Normal then made +45.1% and -10.3% in those months instead of +45.9% and -8.9%, and +42.0% and -6.8% had it not known the coming rate at all: noise |
| The price an order starts from is stale, so gaps are filled for nothing | No: it is the last price in the minute before the order goes out, and `limits.py` charges the way from there to the fill |
| Coins that do not trade for 15 minutes cost nothing | Too rare to matter: .004% of the coin-hours have no price move at all |
| Coins that stop trading: the last price stands, a position vanishes for nothing | It happens (`halted.py`): 116 coins ended in the 23 months, 10 (Normal) to 19 (Extreme) of them held in their last hour. If each had lost another 30%: Normal +23.9%, Max +55.7%; if each had lost everything: +21.1%, +48.9% |
| Whether a coin may be traded is read off a price filled in for up to 6 hours | Right: 630 of 5.4 million coin-hours, .01% |
| `G["top"]` (all-time high) and the models of `rounds/k7.py` might know the future | No: the high is that of the past only; the models are those of January 2025, learning as they go, never fitted again |

The funding put right (now in `rounds/k2.py`; `FUND=new` makes the published tables again):

| $200: a month (2026, June to November 2026) | Normal | Max | Extreme |
|---|---|---|---|
| as published for 0.30.0 | +28.0% (+22.0%, +13.6%) | +65.0% (+39.1%, +28.1%) | +90.1% (+59.6%, +39.2%) |
| the funding put right | +28.0% (+22.0%, +13.6%) | +65.1% (+39.7%, +28.4%) | +90.7% (+60.2%, +40.4%) |
| as Bybit charges | +25.1% (+19.3%, +10.9%) | +59.4% (+35.6%, +24.1%) | +81.8% (+52.7%, +33.7%) |
| **as Bybit charges, the funding put right** | **+25.1% (+19.3%, +10.9%)** | **+58.6% (+34.2%, +23.9%)** | **+80.8% (+52.3%, +33.7%)** |

Orders that step out of the way for the minute of the funding (`step_aside.py`) would add half a point at Max, nothing at Normal: not built.

## 7. His first kill test: every order late, at the market, and dearer
`late_and_dear.py`: 0.30.0's positions in a simulator of its own on raw minutes, a large account, no limit orders at all. A month (June to November 2026):

| Minutes late | 0 | 2 | 5 | 15 | 60 |
|---|---|---|---|---|---|
| Normal; zone 15, under $10M a day 10, others 6.5 bps | +23.7% (+10.3%) | +23.2% (+10.1%) | +21.1% (+8.7%) | +19.1% (+6.8%) | +16.4% (+5.5%) |
| Normal; the same, zone 25 | +22.0% (+8.1%) | +21.5% (+8.0%) | +19.4% (+6.5%) | +17.4% (+4.7%) | +14.8% (+3.4%) |
| Normal; market fee and slippage guessed from turnover, 17.5 bps a trade | +12.2% (+1.9%) | +11.8% (+1.7%) | +9.9% (+.5%) | +7.9% (-1.4%) | +5.5% (-2.5%) |
| Max; zone 15 | +57.4% (+20.3%) | +56.1% (+20.0%) | +50.8% (+17.5%) | +45.1% (+13.5%) | +38.9% (+9.9%) |
| Max; zone 25 | +52.8% (+15.9%) | +51.7% (+15.7%) | +46.5% (+13.1%) | +40.8% (+9.1%) | +34.9% (+5.7%) |
| Max; 17.5 bps a trade | +27.4% (+3.0%) | +26.6% (+2.8%) | +21.9% (+.4%) | +17.1% (-3.0%) | +11.9% (-6.3%) |

It does not kill the bot at the costs he names. At 17.5 bps a trade, as if no limit order ever filled, next to nothing is left since June 2026. In the test 97% of the orders fill as limit orders.

The same costs with limit orders and $200 (`coin_costs.py`; measured: zone 11.1, others under $10M 6.8, others 5.1 bps):

| Costs | Normal | Max |
|---|---|---|
| as measured | +25.1% (+10.9%) | +58.6% (+23.9%) |
| zone 15, under $10M 10 bps | +20.5% (+7.6%) | +50.5% (+18.6%) |
| zone 25, under $10M 10 bps | +18.2% (+4.7%) | +45.4% (+13.5%) |
| half of the orders at market | +13.0% (+2.4%) | +36.2% (+9.2%) |
| all at market | +2.0% (-5.7%) | +16.0% (-4.4%) |

## 8. The $200 account
- **Not reset** (`real_account.py`): the test puts the money back to $200 every hour, for the sake of the smallest orders. $200 left alone for 90 days, begun on the 1st of 21 months: Normal $388 in the middle (the test's way $397), worst $239 ($221); Max $726 ($678), worst $246 ($252); Extreme $1,148 ($1,114), worst $312 ($298). Lowest on the way $163. Coarser order steps for other dear coins change it by 4% at most. It hides nothing.
- **Margin** (`margin.py`): the bot asks for 20x at Max (10x at Normal), or what the coin allows. If the zone's coins allowed only 5x: at most 58% of the money tied up at Normal, 80% at Max, 88% at Extreme. If every coin under $10M a day allowed only 5x: Normal still fits (90%), Max and Extreme would not (over 100% in most hours). The zone's coins are 6 to 8% of what it holds. What Bybit really allows has been read since (section 17): it is enough.

## 9. Coins that Bybit has
- **Which coins** (`on_bybit_only.py`, from Bybit's public archive, one file a day for each contract; `bybit_days.json`): 603 of the 628 coins were there at some time, nine of them under another name (each checked by a day's prices). Of what Max held, 2.8% was in coins that Bybit did not have then, or for less than two weeks (3.4% in 2026).
- **How much is traded: he is partly right.** The floor of $1.5M a day is one on Bybit's scale, not on Binance's: the test takes 35% of Binance's turnover. Measured (`bybit_turnover.py`, 47 coin-days drawn from what Max held; the archive refused 13 more): .31 in the middle, .40 since June 2026; but **.25 for thin coins** (reckoned at $1.5M to $3M), a quarter of them under .16, the least .06. In the middle those trade $1.1M a day, 1 of 22 less than $300,000. By number of trades (`trades_a_day.py`, 1,067 coin-days) Bybit has 1.05 of Binance's in the middle, thin coins .71, the zone's .52 in 2026.
- The app reads Bybit's own turnover and leaves out what trades less than the floor there. `thinner_on_bybit.py` gives every coin a share of its own, drawn from those measured: 160 to 170 coins to trade in 2026 instead of 187.

| $200, as Bybit charges, the funding put right: a month (2026, June to November 2026; worst fall) | Normal | Max | Extreme |
|---|---|---|---|
| all coins of the test | +25.1% (+19.3%, +10.9%; -22%) | +58.6% (+34.2%, +23.9%; -28%) | +80.8% (+52.3%, +33.7%; -40%) |
| only what Bybit traded then | +22.5% (+17.0%, +10.1%; -21%) | +51.3% (+32.5%, +22.6%; -23%) | +67.2% (+46.5%, +29.5%; -29%) |
| **and with Bybit's uneven turnover, three draws** | **+18 to +23%** (+11 to +16%, +7 to +11%; -12 to -20%) | **+41 to +52%** (+20 to +31%, +18 to +24%; -18 to -29%) | **+57 to +72%** (+32 to +49%, +24 to +36%; -30 to -36%) |

The draws were guesses. Bybit's own turnover of every coin has been read since, and it is less kind: section 17.

## 10. Where the edge still is: he is right about the crack
Is it the forecast that got worse, or do prices only move less? Rank correlation of the forecast with the next 12 hours among coins of like size (`skill_by_size.py`):

| Traded a day on Bybit | Coins | 2025 Jan-Jun | 2025 Jul-Dec | 2026 Jan-May | 2026 Jun-Nov |
|---|---|---|---|---|---|
| Innovation Zone | 36 | .058 | .057 | .043 | **.065** +- .009 |
| others under $3M | 116 | .063 | .055 | .036 | **.063** +- .008 |
| $3M to $10M | 82 | .047 | .039 | .030 | **.037** +- .009 |
| $10M to $30M | 41 | .042 | .043 | .024 | **.021** +- .009 |
| over $30M | 38 | .087 | .057 | .033 | **.005** +- .014 |

- **In the 38 biggest coins the forecast has been worth nothing since June 2026**; it had been best there early in 2025. In thin coins it is as good as ever. So the bot now lives on thin coins, and what thin coins cost decides everything.
- Where the money comes from (`parts.py`, Max, June to November 2026, a month): price +42.3%, funding -4.9%, costs -13.9%. Shorts +31.1%, longs -2.8%. Zone +13.6%, others under $10M a day +7.9%, all the rest +2.1%.

## 11. "A rally of small coins will squeeze the shorts": so far the opposite
`rally.py`: in the strongest tenth of all fortnights of the average small coin since July 2021, Normal made +54% on average (+21% over all fortnights), Max +174% (+57%), Extreme +215% (+69%), and lost in none. In 2025-26 alone: Normal +24% (+12%), Max +58% (+26%).
The bot holds as much long as short; rallies move coins apart, and that pays. Its worst fortnights (Normal -11%, Max -23%, Extreme -38%, to the end of November 2025) came when small coins fell.

## 12. Two weeks of live trading: his marks
`fortnight.py` holds them against every fortnight of the test itself, and against forecasts worth nothing (those of another time):
| His mark | Tested bot | Worthless forecasts |
|---|---|---|
| rank correlation with the next 12 hours .020 or more: alive | 84% of the fortnights (80% since June 2026) | 16% |
| .005 or less: dead | 6% (11%) | 60% |

- A good mark, far better than the profit: a fortnight at Normal makes +10% in the middle, and one in ten loses (three in ten since June 2026).
- One fortnight in ten looks dead though the bot is as tested. So "dead" needs two marks at once: the forecast and what the orders cost.
- **What only the user's own server can tell**, as Bybit does not answer where the tests are run: `python3 strategy/checks/on_the_server.py`. It reads public data (no key, no order) and lays Bybit's own prices, funding, turnover, smallest orders and highest leverage of 2026 beside the test's. Done: section 17.

# The third round (31 December 2026)
The same AI read the second round, went through the repaired funding line by line, and asked whether the bot broke its own big coins. $200, 2025-01..2026-11, a month compounded, as Bybit charges, the funding put right, unless said otherwise.

## 13. The repaired funding: his three questions
| Question | Answer (`edge_cases.py`) |
|---|---|
| Which minute is minute 0? If it began at :58, the repair would be off by one | It begins at :57. The close of the hour is that of minute 59 of the files in all of 7,438 hours of five coins. The first minute after the full hour is 60, as `rounds/k2.py` has it |
| The corrected costs must never reach the optimiser | They do not. All 25 inputs of the optimiser are the same to the last bit with the repair and without it |
| Printed costs are now slightly wrong when the funding is large | Right: by .01 bps a trade on average. The app's figure was made before the repair |

## 14. "Its own learner bent itself to thin coins and broke the big ones": no
Three quarters of the rows it learns from are coins under $10M a day, 12% are coins over $30M; that is so. But models that have learned **nothing** since January 2025 lost as much (`learner_by_size.py`; rank correlation with the next 12 hours in the coins over $30M a day):

| | January 2025's models, left as they were | the same, learning (the app) | fitted anew every month |
|---|---|---|---|
| 2025 January to June | .093 | .089 | .091 |
| 2025 July to December | .055 | .056 | .064 |
| 2026 January to May | .028 | .031 | .050 |
| 2026 June to November | .031 | .013 (-.018 +- .017) | .017 |

The big coins changed, not the bot. In 2022 learning helped them as much as the small ones (+.028 +- .005).

## 15. His remedies: none passes
Tested by the rules of `PROTOCOL24.md`, written first, on 2022, 2023 and 2024 (`rounds/l1.py`): learners of their own for big and small coins; the big ones by January's models; the biggest without a forecast; none of the biggest held; and trust by size, his formula as he gave it (two groups, 60 days, never below 0), with ten random groupings beside it. Each of them fell short of the app in at least one of the three years. So nothing was tried on 2025 and 2026, and nothing changes in the app.

## 16. What no past trade can prove about live orders
- **How many orders** (`live_holes.py orders`): with $200 usually 11 an hour, not 100 to 165; one hour in 20 has more than 26, the busiest had 225. They leave one after another, nine a second: 3 seconds, at most 25. From $5,000 on usually 25 an hour. Bybit's "too many visits" is answered with up to five tries.
- **Picked off while waiting:** the test has that. An order fills because the price runs through it, and at the end of that minute the price stands 2.9 bps beyond it (zone 3.6), five minutes later 1.4. What Bybit's own trades cost on top of that is counted too (section 7). His +1 to +8 bps would come on top of both.
- **Last price or bid and ask:** the app, the test and the measurement on Bybit's own trades all put the order a step better than the last price, and in the app never across the book. Measured, a step better than the best price is no cheaper (.05 +- .26 bps).
- **Filled in part:** the app sees it from the position and goes on with the rest; what is left after 15 minutes goes at market, or stays undone until the next hour if it is under Bybit's smallest order.

What if it is worse all the same (`live_holes.py run`, with Bybit's own turnover of section 17)? A month (June to November 2026):

| | Normal | Max | Extreme |
|---|---|---|---|
| as tested: 98% filled in the book | +20.3% (+6.7%) | +42.0% (+11.2%) | +55.0% (+14.6%) |
| picked off, his middle: +2 bps, zone +5.5 | +15.9% (+3.7%) | +33.7% (+6.8%) | +42.9% (+7.0%) |
| one order in five misses, by chance | +15.6% (+4.2%) | +32.3% (+6.5%) | +42.0% (+9.2%) |
| both | +12.1% (+1.6%) | +25.7% (+2.5%) | +32.8% (+2.7%) |
| half of the orders filled only in part | +12.4% (+3.8%) | +34.7% (+6.9%) | +45.4% (+10.2%) |
| filled only when the price runs 10 bps through | +4.9% (-3.2%) | +12.5% (-5.3%) | +15.3% (-9.2%) |
| filled only when it runs 20 bps through (72% are) | | -7.8% (-16.5%) | |
| none filled in the book, all at market after 15 minutes | | +.8% (-12.0%) | |

He is right that this is the cliff. How many orders miss matters less than which: one in five by chance costs a quarter of the profit; fills that come only when the price is already 10 bps past the order cost two thirds of it, and since June 2026 more than all of it.

## 17. Read on the server that trades: Bybit has less turnover than the test took for granted
He had said so in his second round; the draws of section 9 were kinder than the truth. Two scripts ran on 31 December 2026 where Bybit answers (public data, no key, no order).

**`on_the_server.py`** lays Bybit's own prices, funding, smallest orders and highest leverage beside the test's positions of 2026 ($200, to 20 December). Its last line leaves out what the bot may not trade there and puts nothing in its place:

| A month in 2026 (since June) | Normal | Max | Of what it held |
|---|---|---|---|
| Binance's prices, all coins | +18.0% (+9.4%) | +33.2% (+21.1%) | 100% |
| the same, only where Bybit has prices | +14.4% (+8.2%) | +28.4% (+20.3%) | 95% |
| Bybit's own prices and funding | +14.7% (+8.5%) | +28.1% (+19.4%) | 95% |
| and only when the bot may trade the coin there | +10.2% (+5.1%) | +17.9% (+11.6%) | 81% |

- **Prices and funding:** Bybit's own make the same profit, within a point a month. That doubt is gone.
- **Smallest orders:** more than $5.50 in 5 of the 154 coins it held last (BTC $51, ETH $16, ZEC $10, SOL and SUI $6). **Leverage:** 5x to under 10x in 5 of them, 10x to under 20x in 6, more in 143. Tied up as margin: usually 28% of the money at Normal (at most 54%), 32% at Max (57%). $200 is enough.

**`turnover_on_the_server.py`** asks for every coin and day whether the usual day of the last 30 reached the bot's floor of $1.5M on Bybit (`bybit_turnover_2025_2026.txt`):

| Bybit's turnover as a share of Binance's, in the middle; taken for granted: .35 | 2025 | 2026 | since June |
|---|---|---|---|
| coins taken for $1.5M to $3M a day | .22 | .27 | .25 |
| $3M to $10M | .25 | .31 | .29 |
| $10M to $30M | .33 | .33 | .31 |
| over $30M | .36 | .33 | .33 |
| Coins to trade on a day, as assumed | 309 | 188 | 168 |
| **by Bybit's own turnover** | **253** | **160** | **137** |

**`real_turnover.py`** lets 0.30.0 choose anew, every day among the coins that it may trade on Bybit. (Checked two ways: fed with 35% of Binance's turnover it gives the old numbers back within a point a month; and the server's last line comes out again from the second download, +9.8% (+5.4%) and +17.7% (+12.7%).)

| $200, 2025-01..2026-11, a month | Normal | Max | Extreme |
|---|---|---|---|
| **All 23 months** | **+20.3%** | **+42.0%** | **+55.0%** |
| 2025 | +29.6% | +69.4% | +85.0% |
| 2026 | +10.8% | +17.0% | +27.8% |
| June to November 2026 | +6.7% | +11.2% | +14.6% |
| Worst month | -8% | -16% | -24% |
| Worst fall | -20% | -27% | -35% |
| Months won | 20 of 23 | 19 of 23 | 19 of 23 |

**These are the numbers to go by.** They take the place of the ranges in section 9: the middle of the range at Normal, its low end at Max, below it at Extreme, and since June 2026 half of it at Max and Extreme.

- **More risk pays less than it did.** Since June Extreme has made only twice what Normal has, with falls nearly twice as deep.
- **What orders may cost** (`live_holes.py`): 5 bps more a trade leaves +1.1% a month at Normal since June, +2.2% at Max, +.8% at Extreme; 8 bps more loses at every level. In the app's words: about 7 cents per $100 are expected, more than about 13 leave nothing.
- **Odds within a year** (`odds.py`; below half of the start / half lost from a high), if the year is made of the months since June only:

| Edge left live | Normal | Max | Extreme |
|---|---|---|---|
| as tested | 0% / 0% | 3% / 13% | 9% / 39% |
| half | 0% / 0% | 16% / 39% | 26% / 67% |
| none (it just pays its costs) | 3% / 5% | 44% / 70% | 52% / 87% |

- **What it cannot tell:** the bot may also trade coins that only Bybit lists. The test has none of them.
