# Twenty-third search: sooner, cheaper, and news from the exchanges
Asked for on 30 December 2026: collect every strategy and trading theory, think out of the box, understand the trading platforms, and make the bot more profitable. Rules written down before the first look.

- **What was collected** is in [ATLAS.md](ATLAS.md): strategies, theories and the platforms' rules, with where each was found, whether it was tested here before, and what became of it.
- **What 22 searches say.** More readings from price and volume add nothing that lasts (searches 19 to 22). What is left: acting sooner, trading cheaper, data nobody here has used (notices of exchanges, dates of token unlocks), and more to learn from.
- **To beat: the app 0.29.0**, at Max and Extreme, with $5,000 and $200.
- **Choosing years: 2021-07..2023-12 | 2024**, side by side. Where the app's own kind of models is needed (those of each January, learning), 2022, 2023, 2024.

**Seen before these rules, so it counts as looked at:**
- Item 1: search 16 found that a trade costs 5.60 | 5.43 bps two minutes after the hour and 3.89 | 4.17 at once, that decisions at quarter to brought as much less as they saved, and that orders at once cost .7 bps less in single trades (+-.65). It was dropped because the app cannot fetch 500 coins in no time.
- Item 3: a public table of notices with medians over **all** years, the test years included: Binance delisting -11% after 5 minutes, -15.1% after an hour, -22.5% after a day, -40.4% after a week; Binance warning -5.1, -7.9, -13, -17.8%; Upbit delisting -6.2, -5.6, -8, -11.6%; Upbit warning -1.1, -2.2, -5.1, -10.2%; Bybit delisting -.8, -.8, -2.3, -7.3%; listing in won at Upbit +23.6, +27.6, +9, +2.4%; Binance spot listing +6.9, +9.2, +2, -4.7%; futures listing at Binance +4.4, +4.6, +1.1, -9.7%, at Bybit +.4, +.9, -2.3, -15.5%.
- Item 5: a public study of 86 unlocks of 10% of supply and more: a hedged short in the 7 days before made 2.4% a trade in 2023, 7.4 in 2024, 8.6 in 2025, 2.6 in 2026.

## What will be tried, settled now
1. **Before the full hour.** The hour's data is cut 1, 2, 3 or 5 minutes before the full hour, the orders go out a minute after the cut, are moved every minute, and what is left goes at market 15 minutes later, as now. The candle of the last hour is what there is of it. Everything else stays. Judged by the minutes (a tick through, 2 bps through) and by single trades on coin-days drawn at random, because minutes flatter who comes early.
2. **Where the order stands.** On Binance's best bid and ask (there are days from 2023-05-16 to 2024-03-30) with the single trades of the same days: a tick better than the last price, as now; at the best price; a tick better than the best price where there is room; moved every 10 or 60 seconds; the rest at market after 5 or 15 minutes.
3. **Notices of exchanges.** Groups, settled now: delisting at Binance, warning at Binance, delisting at Upbit or Bithumb, warning at Upbit or Bithumb, delisting at Bybit, listing in won (Upbit, Bithumb), spot listing at Binance, futures listing at Binance, futures listing at Bybit, listing at Coinbase, listing elsewhere. Known from the next full hour that is at least a minute away. Looked at: what comes in the next 24, 72 and 168 hours beyond the market and beyond what the app forecasts, funding included. A group is taken with at least 15 notices on tradable coins in the choosing years, the same sign on both stretches and t >= 2 over all of them (notices of the same hour count as one). It then moves the forecast by what earlier notices of its kind brought (shrunk by n / (n + 10)), for 24, 72 or 168 hours. A second look: orders two minutes after the notice instead of at the next full hour.
4. **More to learn from.** The models are fitted on the rows of every fourth hour. Search 14 saw a gain from the rows of every hour (rank correlation +6%, Sharpe 10.73 to 10.96 in the mix) and left it for the time it takes. Now: the models of each January from the rows of every hour, and twice as many models from other seeds.
5. **If the data can be had** (hosts this machine may not reach today): unlocks of 10% of supply and more in the 7 days before; Bybit's own trades of the past, to see what items 1 and 2 are worth where the money is.
6. **For information only**: what the same book would bring at the fees of other venues.

**When something is taken.** With the forecasts and the book of 0.29.0: better Sharpe and more a month in each stretch (or each of 2022, 2023, 2024), with a tick through and with 2 bps through, forecasts kept as wide as the app's where they change. Items 1 and 2 must also be cheaper in single trades by t >= 2. Every variant looked at is counted.

## The one test
One frozen candidate, once, on 2025-01..2026-11 (some 13 single tests have looked at these years, so the bar is higher than it was). **Accept** if all of this holds against the app 0.29.0:
- higher Sharpe at Max with $5,000 and with $200, with a tick through and with 2 bps through; luck (20-day blocks, $5,000) p <= .01;
- more a month in 2025, in 2026 and from June to November 2026;
- worst fall at most 3 points deeper ($200: 5).

1 to 21 December 2026 is only reported. Nothing goes into the app without being asked for.

## Log
**Item 3, notices** (`rounds/k4_table.py`, `k4.py`, `k5.py`; 11 groups, 2 paths, 9 traded variants). 6,722 notices of 2017-2026 from two public tables, times alike to the minute for Binance and Upbit.
- *A coin gets a won market* (Upbit, Bithumb; 36 | 60 notices on coins the app trades): it is up 17% | 13% in the day before the first decision after the notice, and then loses 5.1% | 2.6% in 24 hours and 10.4% | 6.3% in 168 beyond the market (t -4.3), 7.1% beyond what the models say (t -3.8). Where it had jumped by more than 10% in the two hours before: -13.6% | -14.1% in a week, 41 times. A real effect that the models do not know.
- *A warning at Upbit or Bithumb* (13 | 6): -5.5% | -4.2% in 168 hours, beyond the models -4.8% (t -2.7).
- The rest fails: delisted at Binance (+11% | -3%), listed at Coinbase (+2% | -3%), under watch at Binance (15 notices in 5 hours), and seven groups with too few notices.
- Traded as a tilt of the forecast for 24, 72 or 168 hours: Sharpe -0.04 to +0.02, a month -4 to +1 points. There are about 30 such notices a year, a short may take 5% of the account, and the book is short of half of these coins anyway. **Too rare to be worth anything here: dropped.**

**Item 1, before the full hour: holds** (`rounds/k1.py`, `k2.py`, `k3.py`, `k7.py`, `k8.py`; cuts 1, 2, 3 and 5 minutes before, orders a minute after the cut; beside them the full hour with orders at once and after a minute; the premium and the turnover of the unfinished candle read both loosely and strictly, only the strict way counts). Max, a month, Sharpe, worst fall; limit orders filled a tick through (2 bps through):
| cut / orders, minutes to the full hour | 2021-07..2023-12 | 2024 |
|---|---|---|
| the app: 0 / +2 | +218.8%, 11.92, -18% (+196.1%, 11.33) | +129.3%, 10.10, -10% (+119.6%, 9.68) |
| 0 / +1 | +227.7%, 12.03 | +132.2%, 10.25 |
| 0 / 0 | +253.5%, 12.81 | +139.1%, 10.41 |
| -1 / 0 | +226.8%, 12.46, -21% (+201.5%, 11.85) | +135.8%, 10.57, -11% (+124.5%, 10.09) |
| -2 / -1 | +258.4%, 13.16, -23% (+234.3%, 12.69) | +139.9%, 10.52, -10% (+131.1%, 10.14) |
| **-3 / -2** | **+277.4%, 13.59, -20% (+252.2%, 13.10)** | **+139.4%, 10.73, -12% (+130.7%, 10.39)** |
| -5 / -4 (premium read loosely) | +278.7%, 13.91, -20% (+255.6%, 13.45) | +138.4%, 10.50, -12% (+129.3%, 10.15) |

- Luck of -3 / -2 against the app: p .000 | .004.
- *With the app's own kind of models* (those of each January, learning as they go), now and at -3 / -2, 2 bps through in brackets: 2022 +156.7%, 12.06, -17% and **+212.2%, 13.45, -21%** (11.26 and 12.86; p .003); 2023 +117.4%, 9.48, -23% and **+147.3%, 10.91, -23%** (9.07 and 10.56; p .000); 2024 +130.4%, 8.94, -23% and **+143.3%, 9.75, -16%** (8.54 and 9.36; p .001). Months better: 12, 11 and 10 of 12.
- *Single trades*, last in the queue, fees included, against the price at the cut: 4,502 orders on 895 coin-days cost 4.91 bps when sent 2 minutes before the full hour and 7.52 two minutes after it: **-2.61 +- .87 (t 3.0; -2.25 +- 1.04 | -3.37 +- 1.57)**. At the full hour itself 6.75; every moment before it 4.7 to 5.0. The app's own trades of today: the price goes 1.4 bps their way in the 15 seconds after the full hour, 1.8 in 30, 2.4 in two minutes: the rush of everyone who acts on closed candles.
- *As the app would read it* (whole candles of the past and one unfinished one, instead of hours cut at minute 57): 31,429 forecasts at 124 hours of 2024, .986 alike to those of the full hour three minutes later; correlation with the next 12 hours .0596, the full hour's .0596, the shifted hours' .0585. Nothing is lost.

**Added when item 1 was known: a cheaper price of trading in the optimiser** (`KW=kap=` in `rounds/k2.py`, `k11.py`; three values looked at). The optimiser asks a trade to bring back 1.4 times its cost, a number from the time when a trade cost 5.6 bps; at the new time it costs 4.5, and that is worth a factor of 1.1. App's own kind of models, cut 3 minutes before, a month and Sharpe, 2 bps through in brackets:
| | 2021-07..2023-12 | 2024 |
|---|---|---|
| 1.7 | +242.0%, 12.99 (+223.5%, 12.58) | |
| 1.4 (the app) | +265.0%, 13.36 (+241.0%, 12.87) | +143.3%, 9.75 (+132.9%, 9.36) |
| **1.1** | **+280.7%, 13.54 (+249.8%, 12.90)** | **+159.1%, 10.10 (+144.5%, 9.58)** |
| 0.9 | +287.3%, 13.58 (+250.6%, 12.83) | +167.4%, 10.11 (+148.7%, 9.46) |

More a month in each half-year of 2022 to 2024 at both costs, most of all in the last one (+140.8% to +163.7%). 1.1 is taken: it is what the costs ask for, and it is better at both costs.

In accounts of the size that matters (`rounds/k11.py`, orders of 5 USDT at least), Max, a tick through:
| | 2022 | 2023 | 2024 |
|---|---|---|---|
| $200, the app | +162.5%, 12.04, -17% | +118.7%, 9.34, -25% | +129.8%, 8.76, -27% |
| $200, 3 minutes before | +213.2%, 13.22, -22% | +145.3%, 10.70, -25% | +147.5%, 9.59, -25% |
| $200, 3 minutes before, 1.1 | +234.3%, 13.52, -22% | +156.6%, 10.58, -25% | +159.0%, 9.83, -22% |

**Item 2, where the order stands** (`rounds/k6.py`; Binance's best bid and ask with single trades, 2023-05-17..2024-03-29; 3,305 orders of the app on 659 random coin-days; 12 ways). The spread is 3.1 bps (one price step in 80% of the cases). Costs with fees, against the last price at the moment of the order; an order that joins a price waits behind all that rests there:
| | moved every 60 s, market after 15 min | every 10 s, 15 min | every 10 s, 5 min |
|---|---|---|---|
| a step better than the last price (the app) | 4.80 | 4.35 (-0.45 +- 0.25) | 4.37 (-0.42 +- 0.27) |
| at the best price | 4.51 (-0.29 +- 0.23) | 4.39 (-0.41 +- 0.28) | 4.24 (-0.56 +- 0.30) |
| a step better than the best price where there is room, else at it | 4.28 (-0.51 +- 0.22) | 4.11 (-0.68 +- 0.28) | **3.96 (-0.83 +- 0.30)** |

At market at once: 6.9.

At the new time (the book decided at minute 58, orders a minute before the full hour; 5,639 orders on 1,123 other coin-days):
| | moved every 60 s, market after 15 min | every 10 s, 15 min | every 10 s, 5 min |
|---|---|---|---|
| a step better than the last price (the app) | 4.44 | 4.44 (-0.00 +- 0.16) | 4.46 (+0.02 +- 0.16) |
| at the best price | 3.74 (-0.70 +- 0.13) | 3.84 (-0.60 +- 0.17) | 3.85 (-0.59 +- 0.17) |
| a step better than the best price where there is room, else at it | **3.73 (-0.71 +- 0.13)** | 3.81 (-0.63 +- 0.17) | 3.81 (-0.63 +- 0.17) |

**Holds at both times** (t 2.3 and 5.5 for the simplest: the place alone changes, everything else as now). The last price sits half of the time on the own side of the book, and a step better than that is a step behind the queue. Moving more often adds nothing at the new time.

**Item 4, more to learn from: dropped** (`rounds/k9.py`, `k7.py`, `k2.py`; 4 tree models, the model of jumps and the networks with 1, 2 and 3 passes from the rows of every hour, which are there since July 2021; four mixes traded, at two prices of trading). They foresee more: correlation of the whole mix with the next 12 hours .0554 to .0588 in 2022, .0435 to .0447 in 2023, .0524 to .0548 in 2024 with the new trees (over 24 hours +13%, +6%, +4%); the new networks add in 2022 and 2024 and nothing in 2023, the jumps nothing. Traded at the new time it does not last: Sharpe 13.45 to 13.68, 10.91 to 11.36 and **9.75 to 9.44**, a month +212% to **+194%**, +147% to +155% and +143% to **+139%**; at the price of 1.1: 13.78 to 14.11, 10.83 to 11.58 and **10.10 to 9.69**. The app's models make up most of the difference by learning as they go. Twice as many models from other seeds was not traded, as the trees themselves had failed.

## The candidate, frozen (30 December 2026, before any result of 2025 or 2026)
The app 0.29.0 (its models, optimiser, limits, small-account rules) with two changes that the minutes can judge:
1. the book is decided from the data of **3 minutes before the full hour**, orders go out a minute later, 2 minutes before it; moved every minute, the rest at market after 15 minutes, as now;
2. the optimiser asks a trade to bring back **1.1 times** its cost instead of 1.4.

And one that only single trades can judge, already settled there: orders rest a step better than the best bid (ask) where there is room, else at it, instead of a step better than the last price. It is not in the numbers of the test.

The test: `rounds/k10.py test`, once, with the rules above.

## The result: PASSED (30 December 2026, run once)
2025-01..2026-11, models of January 2025 learning as they go, orders filled a tick through (2 bps through in brackets):
| | the app 0.29.0 | the candidate |
|---|---|---|
| Max, $5,000 | +58.3% a month, 6.95, -24% (+54.9%, 6.66, -24%) | **+72.2%, 7.90, -25% (+67.8%, 7.57, -25%)** |
| Max, $200 | +53.1%, 6.17, -26% (+50.2%, 5.95, -26%) | **+65.0%, 6.86, -27% (+60.9%, 6.56, -26%)** |
| Extreme, $5,000 | +81.9%, 6.98, -30% (+77.7%, 6.73, -31%) | +99.8%, 7.72, -34% (+93.6%, 7.41, -35%) |
| Extreme, $200 | +74.0%, 6.20, -35% (+69.0%, 5.93, -37%) | +90.1%, 6.85, -39% (+84.4%, 6.57, -39%) |

A month in 2025 | 2026 | June to November 2026, a tick through:
| | the app 0.29.0 | the candidate |
|---|---|---|
| Max, $5,000 | +83.4 / +34.9 / +20.6% | +98.9 / +47.0 / +32.5% |
| Max, $200 | +76.4 / +31.1 / +18.7% | +93.0 / +39.1 / +28.1% |
| Extreme, $5,000 | +112.2 / +53.7 / +32.2% | +132.4 / +69.4 / +47.5% |
| Extreme, $200 | +106.0 / +44.8 / +28.1% | +123.3 / +59.6 / +39.2% |

- Every condition holds at Max with $5,000 and $200 at both costs: Sharpe +.61 to +.95, luck p .0000, fall .5 to 1.2 points deeper. Extreme was not part of the bar: its worst fall is 2 to 4 points deeper.
- 1 to 21 December 2026 (reported only), Max $200: -1.5% now, +12.4% the candidate.
- It is the 14th single test on these years. The p of .0000 is the luck of the days, not of the 14 looks; the change is one of timing, found on 2021-2024 and seen in single trades too.
- Looked at again after the run, for a hidden advantage: what is bought just before the full hour pays that hour's funding in full; the daily book, the turnover and the correlations are those of the hour before; open interest and accounts are read an hour late; the premium's unfinished candle is left out. The funding rate of the coming full hour is taken as known at minute 57: live it is the predicted rate of the ticker, which differs a little for coins that pay every hour.
- Not in these numbers: the better place of the orders (.7 bps cheaper in single trades). Not seen yet: Bybit's own trades (item 5); all prices here are Binance's.
- Prices from a wrong minute (hours without minutes, where the simulator falls back to the full hour's price): .02% of what was traded, worth 0.00% of the account in 23 months.
- *How late the orders may be* (2021-07..2023-12 | 2024, app's models, 1.1, data cut 3 minutes before the full hour, a tick through): 2 minutes before it +280.7%, 13.54 | +159.1%, 10.10; 1 minute before +257.1%, 13.02 | +160.0%, 10.08; at the full hour +220.1%, 12.08 | +152.3%, 9.77; a minute after it +197.3%, 11.30 | +142.2%, 9.50. **They have to be out before the full hour.** As a cut 5 minutes before with orders 4 minutes before was as good as 3 and 2, an app that needs a minute or two for its work should begin 4 minutes before the hour.

## Item 5, Bybit's own trades: rules written on 30 December 2026 before any order was looked at there
The user allowed Bybit's public archive (`public.bybit.com`, every single trade to the day before) after the test. It refuses about half of the requests at random, so it is asked slowly, one file at a time, each only once; what is refused is left out.
- **Orders**: those of the frozen candidate at Max, 2025-01..2026-12-21, on coin-days drawn at random by what was traded, without Bitcoin and Ether.
- **The moment**: the same orders sent two minutes before the full hour and two minutes after it, a step (Bybit's) better than the last price, moved every minute, at market after 15 minutes, last in the queue, fees included, against the last price at minute 57. The same on Binance's trades of the same coin-days beside it. **Confirmed if sooner is cheaper on Bybit by t >= 2** over coin-days; if not, the change is not recommended.
- **The place**: best bid and ask as the last sale and the last purchase show them. Confirmed if a step better than the best price (else at it) is cheaper by t >= 2 than a step better than the last price.
- **Unlocks** are not asked for any more: some 25 a year, and a short may take 5% of the account; that is the arithmetic of the notices, which were too rare.

### Item 5: read once, on 30 December 2026, when every file had been asked for
1,300 coin-days drawn, 1,261 asked for (the rest are coins that Bybit's archive does not have by that name), 179 refused, 15 not there, 4 another coin of the same name: **4,949 orders on 1,063 coin-days of Bybit's own trades**, the same orders on Binance's trades of the same days beside them. What an order costs in bps, fees included, against the last price at minute 57, last in the queue (first in the queue below it):

| orders sent | Bybit | Binance |
|---|---|---|
| **two minutes before the full hour** | **7.41** (5.58) | **6.33** (3.31) |
| one minute before it | 8.11 (6.38) | 7.23 (4.23) |
| at the full hour | 9.41 (7.41) | 8.45 (5.41) |
| a minute after it | 10.25 (8.77) | 9.22 (6.28) |
| **two minutes after it** | **10.81** (9.23) | **9.52** (6.59) |

- **The moment is confirmed.** Two minutes before the hour is 3.40 +- 1.18 bps cheaper than two minutes after it on Bybit (t 2.9), 3.19 +- 1.17 on Binance (t 2.7). It is most of it 2025: 4.41 +- 1.37 on Bybit, in 2026 1.33 +- 2.26, which alone would prove nothing. The prices of both run away alike after the hour (4.0 and 3.9 bps in five minutes).
- **The place is not.** A step better than the best price costs .05 +- .26 bps less than a step better than the last price on Bybit, .15 +- .21 on Binance. The .7 bps of the 5,639 orders of 2021-2024 do not show in these. Orders stay where they are: a step better than the last price.
- **An order costs 1.1 bps more on Bybit than on Binance** (1.3 two minutes after the hour). Not because of price steps (1.35 and 1.32 bps in the middle) or the number of trades a day (alike); why, was not looked into. The backtest is on Binance's prices, so its numbers are that much too good: `rounds/k13.py bybit` counts it in.
- So the change goes into the app, version 0.30.0: decided and traded before the full hour, a price of trading of 1.1. The place of the orders does not change.

## In the app
- **From nothing** the app works out its last 60 days hour by hour and goes on from there. Against the tested book, which has run since the start of its stretch (`rounds/k13.py replay`), it is off by 5.5% to 9.8% of the book in 2021-23, 6.9% to 7.4% in 2024 and 5.9% to 7.1% in 2025-26, at Normal, Max and Extreme; it holds .98 to 1.01 of its size, and what the next hour brings the two is alike to .992 to .999.
- **C++ against Python**: forecasts before the full hour to 7e-8, positions to 3e-4 of the money.
- **Real history served as Bybit serves it** (`rounds/z61.py live`), read, forecast and decided by the app's own code: 3 November 2026 for 13:00, 14:00 and 16:00 before the hour, for 15:00 after it as when a try has failed, 4 November for 00:00 (a new day) and 01:00 (the daily book moves). Candles, premium, open interest and accounts are those of the research. The positions differ by .004 to .037 of some 2.4 times the money, those for 01:00 read from nothing by .0035: read hour by hour the app remembers what it said when the hours were not over. The first time takes 120 s, the next hour 3 s here. Bybit answers slower: some 250 coins with up to five questions each, at most 60 questions a second.
