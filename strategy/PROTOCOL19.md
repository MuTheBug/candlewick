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
