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

**Item 2, where the order stands** (`rounds/k6.py`; Binance's best bid and ask with single trades, 2023-05-17..2024-03-29; 3,305 orders of the app on 659 random coin-days; 12 ways). The spread is 3.1 bps (one price step in 80% of the cases). Costs with fees, against the last price at the moment of the order; an order that joins a price waits behind all that rests there:
| | moved every 60 s, market after 15 min | every 10 s, 15 min | every 10 s, 5 min |
|---|---|---|---|
| a step better than the last price (the app) | 4.80 | 4.35 (-0.45 +- 0.25) | 4.37 (-0.42 +- 0.27) |
| at the best price | 4.51 (-0.29 +- 0.23) | 4.39 (-0.41 +- 0.28) | 4.24 (-0.56 +- 0.30) |
| a step better than the best price where there is room, else at it | 4.28 (-0.51 +- 0.22) | 4.11 (-0.68 +- 0.28) | **3.96 (-0.83 +- 0.30)** |

At market at once: 6.9.
