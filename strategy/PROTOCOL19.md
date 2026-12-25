# Nineteenth search: the gap to the index, every hour
Asked for on 25 December 2026 ("keep searching for something even more profitable"). Written before any result.

**Why this.** Eighteen searches have used up most ideas. Looking through what the app reads for something it could read better: the premium (what the perp costs against its spot index) comes in bars of 4 hours, as the mean of open, high, low and close. The app decides every hour, so in three of four hours it knows a gap that is one to three hours old, and never the gap as it is now. Binance keeps the same figure by the hour (720 samples each) for every coin since 2020, Bybit gives it out live (`/v5/market/premium-index-price-kline`). It has not been looked at in any search.

Also open from before: a second stage that weighs forecasts (fifteenth search: 79.8% | 43.6% a month against 71.1% | 42.3%, not taken because it needed seven more models). Here only a small one is allowed: from what the app already works out, and the hourly gap.

## Rules
1. Everything is chosen on 2021-07..2023-12 and 2024, side by side, as in the last searches. A thing has to help in both.
2. First look: is anything in the hourly gap new to the forecasts? Worth beyond the mix (correlation with what comes over the next 1, 4, 12 and 24 hours, own move in usual sizes, from two minutes after the hour), month by month. The order book had .017, .010, .003 over 1, 4, 12 hours and did not pay for its trades (fifteenth search): the gap must do better than that at 4 and 12 hours, or it is dropped.
3. Then a second stage fitted every month on the months before, and traded by the app's own optimiser, orders and costs. At most 60 variants at profits.
4. One candidate is frozen here before anything of it is looked at in 2025-26.
5. **One test**, 2025-01..2026-11, against the app 0.28.0 (models of January 2025 that learn as they go). Accept if all holds:
   - large account at Normal and $200 at Max: a higher Sharpe, with limit orders as simulated and with the price 2 bps through; luck p <= .05 for the large account (20-day blocks);
   - more a month in 2025, in 2026 and from June to November 2026;
   - worst fall at most 3 points deeper ($200 at Max: 5).
   These months have been looked at by nine tests. A pass there is worth less than it looks, and the user is told so.
6. Everything it needs must come from Bybit's public API.

## Log
Average month, Sharpe, worst fall on 2021-07..2023-12 | 2024, as in the last searches. Everything up to "Rules for the second half" was looked at on these years alone.

1. **Liquidations**: Binance no longer publishes them. Out.
2. **The hourly gap to the index** (`fetch_prem1h.py`, `rounds/e1.py`; forecasts only). New beyond the mix, over 1, 4, 12, 24 hours: the gap now less the one the app knows -.012, -.014, -.012, -.012 (t -5 to -6) | -.006, -.006, -.005, -.005 (t -2 to -3); the last hour's gap less the last day's -.013, -.018, -.020, -.018 | -.013, -.015, -.014, -.013 (t -1 to -2). As much as the order book for the next hours, and it lasts longer: rule 2 is met.
3. **A second stage** (`rounds/e2.py`; ridge, fitted every month on the months before; worth over 4, 12, 24 hours). The mix alone .0558 .0609 .0576 | .0484 .0574 .0641. With the app's own forecasts and what they said 1 to 24 hours ago .0598 .0659 .0568 | .0513 .0605 .0633; with the gap as well .0655 .0687 .0573 | .0506 .0586 .0598; with 15 more models as well .0658 .0709 .0597 | .0518 .0619 .0637. The gap helps up to 2023 and harms in 2024.
4. **Traded at Max** (`rounds/e4.py`, `e3.py`; 11 runs, with the price of item 6): 219.1%, 11.92, -18% | 129.7%, 10.10, -10% without it. The app's own forecasts and their past 207.6%, 11.84 | 124.2%, 10.65, half and half with the mix 219.2%, 12.11 | 131.2%, 10.60; with the gap 232.4%, 11.44 | 99.1%, 8.92, half and half 239.2%, 12.03 | 120.8%, 9.87; with everything, half and half 240.3% to 245.7% | 128.5% to 128.6%. More trading eats what better forecasts bring in 2024. **Dropped, and the gap with it.**
5. **Other weights for the app's own forecasts** (6 runs): a third for the trees instead of half, only 12 or 24 hours, and so on: 197% to 218% | 127% to 133%. Nothing.
6. **More out of the same 10 times the account** (`rounds/e3.py`, `a10.py`). The user trades at Max, where the cap on all positions is what holds the book back, and there is no higher level. The price on every dollar held of the sixteenth search (dropped there because it does the same as more risk) gives at Max, large account:
   - the app 185.9%, 12.11, -18% | 100.4%, 10.36, -8%; **with the price (2% an hour) 219.1%, 11.92, -18% | 129.7%, 10.10, -10%**; 5% an hour 221.6%, 11.96, -19% | 132.0%, 10.07, -13%. No more is held (8.9 | 8.2 times the account instead of 9.2 | 8.4), it is held where it earns more. At the app's worst fall both make the same: it is risk, but risk that more leverage would otherwise be needed for.
   - half again the risk with the price 274.8%, 11.19, -24% | 159.6%, 9.68, -18%; twice 310.5%, 10.65, -34% | 183.0%, 9.35, -29%; without the price 188.7%, 11.34 | 110.1%, 10.22
   - no daily book, a tenth of it, hurdle 1 or 2, shorts half again as large: 189% to 252% | 103% to 134%
   - with half of what the forecasts say taken out of the prices: 37.6%, -63% | 24.1%, -42% as it is, 43.2%, -68% | 30.3%, -48% with the price
   - $200: 183.3%, 11.81, -15% | 99.3%, 9.37, -21% as it is; 189.8%, 11.90 | 101.9%, 9.94 with the orders of the eighteenth search (each side filled up by whole smallest orders); 214.1%, 11.80 | 121.2%, 9.69 with the price; **225.4%, 11.81, -21% | 126.9%, 9.69, -20% with both**. $100: 158.1% | 89.4% as it is, 213.5% | 112.6% with both. $500: 185.1% | 98.1%, 225.2% | 131.1%
   - hurdles by what trades really cost (as in the sixteenth search, item 8; $200, both): 221.8% to 233.6% | 127.4% to 135.4%. Too little for one more part.

49 runs at profits up to here, the app itself counted each time.

7. **What small orders cost where little is traded** (`rounds/e5.py`). Bybit's own trades cannot be had here, so Binance's thinnest markets stand in for markets of the same turnover: 900 coin-days from July 2025 to November 2026 drawn at random, an order each way after every full hour, followed through single trades. All costs with the fee, in bps:

| the market's own turnover a day | half the spread | at market | limit order, last in the queue | first in the queue | as charged in the tests |
|---|---|---|---|---|---|
| $0.3M to $0.5M | 3.1 | 7.6 | 6.4 +- .3 | 2.2 | 5.8 |
| $0.5M to $1M | 2.5 | 6.6 | 6.4 +- .2 | 3.0 | 6.1 |
| $1M to $1.5M | 2.3 | 7.1 | 6.7 +- .3 | 2.3 | 5.9 |
| $1.5M to $3M | 2.1 | 6.2 | 6.3 +- .2 | 2.6 | 5.8 |
| $4.3M to $14.3M | 1.4 | 6.0 | 6.3 +- .2 | 2.4 | 5.8 |

   So a small order costs the same in a market of $0.3M a day as in one of $10M, at least on Binance. The 10 bps more that the seventeenth search charged coins under $1M have nothing to stand on. **"2 bps through" is the honest side of the costs, for thin coins too.**
8. **A slip in the seventeenth search.** Its rules said 600 coins at most under the lower floor; the script looked at 400 (`c1.py`: a floor in dollars compared with 1). From June 2025 to June 2026 up to 94 coins a day over $0.5M were left out, the thinnest ones. Nobody has seen what the forecasts are worth in them, nor in the coins from $0.3M to $0.5M.

## Rules for the second half (written on 25 December 2026, before any of it was looked at in 2025-26)
The rules at the top were for forecasts with the hourly gap; that is dropped. What is left is for **small accounts at Max**, and has three parts. What is known of them in 2025-26: the orders of small accounts (part 2) helped there (46.2% against 43.2% a month, eighteenth search); coins from $0.5M helped in 2026, not in 2025 (seventeenth search, with at most 400 coins: 55.8% against 43.2% for $200 at Max), and failed their test by p .052 where .05 was asked, with 10 bps more a trade than they cost (p .025 without). The price (part 1) has never been looked at there.

**The candidate**: the app 0.28.0 (models of January 2025 learning as they go), at Max, but for this:
1. *the price on every dollar held*: 2% an hour, at most 2 usual forecasts (`rounds/a3.py`), at Max only;
2. *each side filled up by whole smallest orders* (eighteenth search), where the account times the level is $1,000 or less;
3. *coins from $0.5M a day*, at most 600, for small accounts: a coin has to turn over at least 100 times account x level / 2 a day, between $0.5M and $1.5M.

**Three tests, 2025-01..2026-11, each once.** Costs: limit orders a tick through, and 2 bps through.
- **T1, the price alone**, $5,000 at Max (nothing to round), against the app: more a month with both costs in 2025, in 2026 and from June to November 2026; worst fall at most 5 points deeper; luck of the faster growth p <= .05 (20-day blocks). If not, part 1 is left out.
- **T2, coins nobody has seen**: the book of the app at Normal with a floor of $0.3M and 600 coins. The positions in coins for which the seventeenth search had no forecast at that hour (under $0.5M, or not among its 400) must earn money on their own, with the price 2 bps through: above zero, p <= .05 (20-day blocks). If not, part 3 is left out. The floor stays $0.5M even if the coins below it do well.
- **T3, the parts that are left together**, $200 at Max against the app: more a month with both costs in 2026 and from June to November 2026, in 2025 at most 3 points less; worst fall at most 5 points deeper; luck of the faster growth p <= .05.

A pass of T3 proves little by itself, since two of the parts were chosen knowing these years. T1 and T2 are the new ones. 1 to 21 December 2026 is reported only. Reported beside it, and nothing is chosen by them: $100, $500, $1,000; and $200 with half again the risk under the same cap (the user wants the most risk there is; on the choosing years 286.1%, -28% | 160.4%, -22%).

The script: `rounds/e6.py T1`, `T2`, `T3 PARTS`; it refuses to run a test twice.

## Log of the second half
All on 25 December 2026. Each test was run once, in this order: T2, T1, T3.

**T2, coins nobody has seen: not passed.** 43 such coins a day in 2025, 91 in 2026. With the price 2 bps through they made +0.033% a day at Normal (Sharpe .51, luck p .21): those from $0.3M to $0.5M nothing (-0.001%, p .52), those over $0.5M +0.035% (Sharpe 1.29, p .032). The line was drawn for both together, so **part 3 is left out and the floor stays at $1.5M**. What can be said beside the rule: from $0.5M on the coins earned in both looks at them (the seventeenth search's coins under $1M: p .025 at costs as they are), under $0.5M there is nothing.

**T1, the price on every dollar held, $5,000 at Max: passed.** With eta 0 the script gives the app's positions to the last digit.

| a month, limit orders (2 bps through) | 2025-01..2026-11 | 2025 | 2026 | Jun-Nov 2026 | Sharpe | worst fall |
|---|---|---|---|---|---|---|
| the app | 52.2% (49.1%) | 69.2% | 35.6% | 21.8% | 6.98 | -24% |
| **with the price** | **58.9% (55.5%)** | 83.0% | 36.1% | 21.9% | 6.98 | -24% |

Luck of the faster growth p .0016 (.0018). It holds less than before (7.05 times the account instead of 7.24). Nearly all of the gain is in 2025: in 2026 the forecasts are weak, the strategy takes less risk by itself, and the cap is seldom reached.

**T3, both parts, $200 at Max: passed.**

| a month, limit orders (2 bps through) | 2025-01..2026-11 | 2025 | 2026 | Jun-Nov 2026 | Sharpe | worst fall | 1-21 Dec |
|---|---|---|---|---|---|---|---|
| the app | 43.2% (40.2%) | 55.8% | 30.6% | 17.3% | 5.51 | -26% (-28%) | -2.1% |
| **with both** | **54.8% (50.8%)** | 77.3% | 33.4% | 20.6% | 6.33 | -27% (-28%) | +3.8% |
| *with both, half again the risk under the same cap (for information)* | *75.0% (69.3%)* | *103.7%* | *48.2%* | *28.6%* | *6.25* | *-33% (-38%)* | *+11.1%* |

Luck of the faster growth p .0010 (.0018). Beside it: $100 56.2% against 52.2% (worst fall -47% against -41%, p .12), $500 57.6% against 50.2% (p .003), $1,000 59.2% against 52.1% (p .001).

By month, $200 at Max, limit orders, percent:

| | Jan | Feb | Mar | Apr | May | Jun | Jul | Aug | Sep | Oct | Nov | Dec |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 2025, the app | 13 | 7 | 91 | 104 | 140 | 62 | 73 | 64 | 70 | 46 | -8 | 71 |
| 2025, with both | 26 | 20 | 91 | 128 | 227 | 91 | 111 | 123 | 80 | 86 | -10 | 66 |
| 2026, the app | 55 | 31 | 25 | 75 | 64 | -2 | 82 | 22 | 11 | -9 | 18 | |
| 2026, with both | 60 | 37 | 30 | 66 | 64 | 3 | 97 | 28 | 14 | -11 | 16 | |

One account's rounding is one throw of the dice, so the same for the sizes around (`rounds/e8.py`, after the tests, nothing chosen): seven accounts from $180 to $400 at Max together 55.4% a month against 44.8% (2025 79.7% against 59.8%, 2026 32.6% against 30.0%, June to November 2026 19.6% against 18.2%), worst fall -28% on average against -27%. With half again the risk 76.4%, 106.3%, 48.6%, 29.3%, worst fall -34% on average, -37% at worst. Of all starts since June 2026, $200 stood after 30 days at $233 in the middle, $178 in the worst tenth, below $200 in 26% (as it is $230, $182, 26%; with half again the risk $256, $166, 22%).

**What the limit orders really cost** (`rounds/e7.py`; found on the way, nothing chosen by it). Binance published the best bid and ask with their sizes from May 2023 to March 2024. The app's orders were followed through them, with all orders that lie in front at the same price counted as in front:
- the app's own trades (1,134 on 240 coin-days): 3.6 | 4.4 bps from the middle of the book, fee included, if it goes by prices a second old, 4.5 | 5.6 if they are five seconds old (May to October 2023 | November 2023 to March 2024);
- 101,368 orders both ways every ten minutes on 357 coin-days: 4.1 | 4.0 bps; 99% fill as limit orders, after 75 seconds on average. The simulator charges 5.8 to 6.1 for such orders: **it is about 2 bps a trade too strict**, at least on Binance.
- Other places for the order (at the best price, a tick better than it where there is room; moved every 5, 15, 30 or 60 seconds) save .0 to .2 bps and fill sooner (26 to 60 seconds). Not worth a change by itself.

## In the app and on the server since 0.29.0
The user said yes to parts 1 and 2 and to half again the risk under the same cap, which is a level of its own above Max, **Extreme** (120% yearly volatility; Max 80%). Nothing was chosen by what follows (`rounds/f1.py`); it says how close the app comes to what was tested, and what its levels made.
- **A replay of 60 days.** The app keeps no book of its own idea: every hour it goes through the last 60 days anew, from no positions, no price and no knowledge of its own risk. The price therefore waits until its own risk is known (20 days into the replay). Against the tested book, hour by hour on dates spread over the years, its positions differ by .093 | .081 of their size in 2024 (Max | Extreme), .061 | .070 in 2021-23 and .072 | .065 in 2025-26; the Max of 0.28.0 differs by .102 in 2024. Size .98 to 1.02 times, the profit of the next hour .992 to .998 alike.
- **The C++ against the Python** on three real windows (August and December 2025, November 2026; one with the cap at work a third of the time): positions .0002 to .0003 of their size apart, the price to four digits. The filling up to the last order on real books of $100, $200 and $500 (`tests/fill_vector.inc`).
- **Filling up is for up to $500 of trading money**, at Max and Extreme with the learned engine. Above that it did nothing or a little harm.
- **Limits.** Extreme has those of Max: 10 times its money, half of it in one coin, a tenth in one short. More would leave no margin in a crash.
- **What the levels made** is in `README.md`, what they do to the safeguards in `SAFEGUARDS.md`.

**Reasons for doubt.** The tenth to twelfth test on the same months; the parts were chosen on 2021-24, where they helped more (+23% to +28% relative) than in 2026 (+3 points a month); prices are Binance's; and in 2026 the forecasts are worth half of what they were. What the user can expect from parts 1 and 2 in a year like 2026 is a little more, not a different result; what changes a year like 2026 is more risk.
