# An outside opinion, checked (30 December 2026)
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

His 65 to 80% at Max needs forecasts that are worthless live: then the costs alone take 20 to 27% a month at Max. A forced close, or the exchange failing, is in none of these numbers.

## What stays true of his doubts
1. The 23 test months were looked at 14 times. Luck does not explain a Sharpe of 6, but the size of the profit is flattered.
2. The edge shrinks (2025, 2026, since June 2026), and since June the longs have earned nothing.
3. The emergency stop at 40% does not limit the loss to 40% when positions are closed by force or prices jump.
4. Nobody has seen it trade real money for long. Only live fills can settle that: what its orders cost per $100 (the app shows it; about 7 cents are expected, more than about 14 leave nothing at what it earned since June 2026), and its days against the backtest's of the same days.
