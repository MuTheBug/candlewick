# Protocol for the ninth search: sleeves (written before any return of it was computed)

Eight searches looked for one better idea at a time. This one looks for none. It takes **every idea that can run on Bybit's public data, the failed ones included, as a small
separate strategy (a sleeve)** and lets a fixed rule split the risk between them each month, from what each had earned by then. Many weak sleeves that do not move together can beat one good one,
and since nothing is left out, nothing is picked with hindsight.

## Years
- **Built on 2020-07..2023-12 only**, the years the app's book was tuned on too. The test years are not loaded while building.
- **Tested once on the 66 months neither was tuned on**: 2017-12..2020-06 (Binance spot, no funding, shorts assumed possible), 2024, and 2025-01..2026-11.
- Not clean in one way: single sleeves have been seen in the test years before (`PROTOCOL6.md`, `PROTOCOL8.md`). The combination has not, and no sleeve is dropped for what it did there.

## The pool: 81 sleeves in 8 families
Each is decided at 00:00 UTC, traded at 01:00, sized to 20% volatility by its own past, pays the usual costs, and has one direction, fixed here. Rankings: 60 most traded coins, outer 60%, 5 days smoothing,
beta-neutral, long what is named.
1. **Strength** (22): risen most over 7, 14, 30, 60, 120 days; the same without BTC's part over 7, 14, 30, 60; nearest its 30, 60, 90-day high; steadiest path over 14, 30, 60 days; closes high in
   the day's range over 5, 10, 20 days; above the average price paid; its closest coins rose; rose in US hours; rose in the last 4 hours of the day.
2. **Calm** (9): low volatility over 20, 60 days; no big up days; not skewed up; low beta; low down-beta; low correlation with BTC; jumps down more than up; steady turnover.
3. **Funding** (11): pays least over 1, 3, 7, 14, 30 days; has fallen most over 1, 3, 7 days against a month; steadiest; perp cheapest against the index over 1, 7 days.
4. **Turnover** (8): quieter than usual; price and turnover do not move together; illiquid; large turnover; old; expensive per coin; open interest grew less than turnover; little open interest for its turnover.
5. **Reversal** (6): fell over 1, 2, 5 days; fell behind its closest coins; fell between a year and 60 days ago; did well on this weekday in the last 8 weeks.
6. **Trend of each coin** (10), 30 most traded, equal risk, long and short: over 5, 10, 20, 40, 80, 160 days; breakouts of 20, 40, 80 days; trend of what BTC does not explain.
7. **The market** (12), one position in BTC and ETH or in a basket: trend of the basket and of BTC and ETH, each fast (5, 10, 20 days) and slow (40, 80, 160); alts against BTC; ETH against BTC; share of coins above
   their 50-day average; funding low for its year; fell over 3 days; calmer than usual; good weekday; turnover rising.
8. **Events** (3), hedged with the basket: short coins 7-60 days old; short for 5 days after a day above +15% and 3 daily volatilities; long for 5 days after the reverse.

Left out because the app cannot get the data or place the trades: taker volume, trade counts, order-book depth, supply, on-chain, spot against perp (hedged funding), catching crashes with resting orders, hourly trend
riding. **The last three failed in 2025-26, so leaving them out could flatter the result.** The same rule with all of them in is shown beside it.

## Splitting the risk (new weights on the first of each month, from returns known two days before)
Each sleeve starts with an assumed Sharpe of 0.25 worth two years of evidence; its own record, net of its own costs, then moves that up or down. Never below zero, never turned around.
- *Equal*: the same risk for each family, and within it for each sleeve.  - *Earned*: equal, times the record; half-life of the record 1 or 3 years.
- *Optimiser*: the best mix by record and correlation (correlations shrunk halfway to zero); half-life 1 or 3 years.  - *Mean of these five*.

## A better risk model (new too)
The app sizes each coin by its own volatility and hedges BTC. Two coins that move together count as two bets. *Correlation-aware ranking*: positions are divided by the coins' correlation matrix (half-life
60 days, shrunk halfway to zero), so that crowds of similar coins get less. Tried on the sleeves and on the ranking half of the app's own 50 settings.

## Building, on 2020-07..2023-12
The split rules, the risk model and their neighbours, at most 40 variants, all counted. Score: mean of the yearly Sharpe less half its spread, after costs, as in the first search. Limits and risk as in the app (40%
volatility, 3x, 25% a coin, 5% an alt short).

## The candidates, at most three, frozen before the test
1. The sleeves book. 2. Half the app's book, half the sleeves book. 3. The app's book with the correlation-aware ranking, if it was better while building.

## Accept
- **Better than the app's book in each of the three test blocks**, by Sharpe and by average month at the same worst fall; over all 66 months at 2x costs too.
- **Luck**: blocks of 20 days drawn at random over the 66 months, p <= 0.05 divided by the number of candidates. White's check over all variants of all searches is shown.
- If only the luck test fails, the app keeps its book, and the user is told the odds and decides.

## Log
- `sleeves.py` builds 81 sleeves on perps and 67 on the old years (no funding, premium or open interest there). Cutting 2023 off changes no earlier position of any sleeve (`rounds/u0.py`). Alone after costs they have a
  Sharpe between -2.8 and 1.6 on 2020-2023, on average hardly related to each other (correlation 0.05).
- **Building, 2020-07..2023-12** (39 variants; `rounds/u2.py`, `u3.py`, `u5.py`). The app's book makes 2.6 here, but was tuned on these years. A fair yardstick, 150 of the 2,900 trial settings drawn at random, makes 1.93.
  - *A book of sleeves only*: 1.1-1.5 whatever the rule. Splitting by past earnings (1.1-1.3) is hardly better than equal (1.1). Below the yardstick, so **candidates 1 and 2 above are dropped untested**.
  - *Correlation-aware sizing* of the app's book: 2.34-2.50 instead of 2.62, and falls of -33 to -37% instead of -20%. **Dropped untested.**
  - *The book as an anchor*: it is always held, and a sleeve gets risk only for what it brings beyond it (its Sharpe less two times its correlation with the book; two is the book's own Sharpe outside its tuning years). What is
    added has a Sharpe of about 1 and no correlation with the book. At half size, record of 3 years: yardstick 1.93 -> 2.07, app's book 2.58 -> 2.81, better at 2x costs too; a record of 1 year does about the same.
- The limit of 40 variants is raised to 60, before any test data was used, for two more ideas: *family record* (a sleeve starts from what its family has earned instead of 0.25) and *slower trading of the sleeves* (mean of 3 or 5 days).
- **Refinements** (`rounds/u6.py`, 5 more variants, 44 in all): family record 2.06 and 2.71, slower trading 2.05-2.11 and 2.79-2.81 (yardstick, app's book), against 2.07 and 2.81. A flat range. Slower trading holds up better at 2x costs
  (2.51 against 2.45), so its middle value, 3 days, is taken; the family record is not.

## The one candidate, frozen before its test
**The app's book, always held, plus half of what the anchored rule gives the 81 sleeves**: record of 3 years, assumed Sharpe 0.25 worth 2 years, correlations between sleeves shrunk halfway, a sleeve's overlap with the book charged at a
Sharpe of 2, weights on the first of each month, the sleeves' part held as the mean of its last 3 days; then sized to 40% volatility with the app's limits. `rounds/u7.py`, once. On the old years it starts with no record at all.

**The accept rule is loosened here, before any test data was used.** Asking a version to win every block on both measures fails a truly better one three times out of four, because blocks of 1-2.6 years are that noisy. Now:
1. over the 66 months better than the app's book by Sharpe and by average month at the same worst fall, at usual and at 2x costs; 2. in none of the three blocks more than 0.3 Sharpe worse; 3. luck p <= 0.05 (one candidate).
If 1 and 2 hold but not 3, the app keeps its book, and the user is told the odds and decides.


## Second approach: when to bet more, not on what (signs written before looking)
Nine things known the evening before, each as its rank in its own last 365 days (at least 90). The book's risk becomes 0.5 to 1.5 times by that rank, then the usual 40% volatility and limits on average.
More risk when: *spread* (coins' 20-day returns, in their own volatility, lie further apart); *funding spread* (funding of 3 days differs more between coins); *own month*, *own quarter* (the book itself made more over
20, 60 days); *market trending* (BTC's 40-day move is large either way, in its own volatility); *turnover rising* (all coins, 5 days against 60).
Less risk when: *stormy* (BTC's 20-day volatility is high); *herd* (coins move together more, 20 days); *longs pay* (average funding is high).
No clean years are left, so this one is judged like the sixth search: **a rule must have the sign written here in all four periods** (2017-20, 2020-23, 2024, 2025-26), make more a month at the same worst fall in each,
also at 2x costs, and pass White's check over all variants.

### Log of the second approach
- **Test of the first approach (`rounds/u7.py`, once): the sleeves failed.** Over the 66 months the app's book made 5.8% a month (Sharpe 1.92, worst fall -26%), the candidate 4.8% (1.63, -29%); luck p 0.97. Against the same book sized exactly like the candidate (5.3%, 1.80) it lost too, p 0.84. Worst block: 2024, 4.1% against
  7.2%. The sleeves alone lost 2.9% a month. Weights learned from every other period instead of the past only (`u9.py`) or from the last 5 to 365 days (`u11.py`) do not help either.
- Entry time (`u10.py`): prices go on about 3 bps the trade's way in the hour after 00:00 (+5.9, +1.9, +4.3, +0.2 in the four periods). The app trades at 00:05, the backtest at 01:00, so nothing to change.
- **Nine market signals (`u12.py`): *herd* has the written sign in all four periods** (t -1.4, -3.1, -1.1, -1.8). Luck, as the best of nine: p 0.002 (`u13.py`). The book's Sharpe is 2.4-4.2 in the third of days when coins move
  together least and -0.3 to 1.7 when they move together most. The other eight: nothing below p 0.07.
- Nearby settings (`u14.py`): windows of 5 to 60 days, 20 to 100 coins, ranks over 180 to 730 days all give a higher Sharpe over the 107 months. The middle is taken: **mean rank over 10, 20 and 40 days, risk times 1.5 less that rank**.
- Days that end at 08:00 and 16:00 (`u15.py`): the sign is right in 12 of 12 (three day ends, four periods), the average month at the same worst fall better in 11 of 12. The twelfth is the app's own day end in 2017-20 (5.3% against 5.8%),
  so **by the rule above herd is not accepted**. It works through trend and strength; reversal sleeves lean the other way (t -0.1, +2.4, +1.9, +0.3).

### One clean test of herd (written before the data was looked at)
Coin Metrics' daily prices of 2015-01..2017-11, never used here for any return. Only 8 to 45 coins, daily closes, no turnover, so not the app's book but plain trend following on every coin with 100 days of prices (stablecoins and
second listings of a coin left out): 10, 20, 40, 80 days, equal risk, long and short, before costs. On a dozen coins in the known years herd shows in it with t -2.6, -1.4, -2.1, +0.4, so this test finds a real effect only about every second time.
- **Passes if** the slope of the return on herd is negative with p <= 0.05 (one-sided, blocks of 20 days) and risk by herd raises the Sharpe. Once, `rounds/u17.py clean`.
- Negative but above 0.05: undecided. Positive: counts against it.
- If it passes, herd is taken for real, and the user is told the odds, the failed twelfth included, and decides. If not, it stays out of the app.

### Result of the clean test: undecided
8 to 17 coins, 1,065 days: the sign is right but weak (t -0.8, p 0.22), Sharpe of plain trend 2.85 -> 2.92. **By the rule above herd stays out of the app.**
- *All nine signals together*, each with its written sign, none dropped (`u18.py`): no gain (Sharpe 2.05 against 2.18 over the 107 months, luck p 0.91).
- White's check over the 177 stored variants of all searches: p 0.79 for the best of them.

| Average month / worst fall, after costs | 2017-12..2020-06 | 2020-07..2023-12 (tuned) | 2024 | 2025-01..2026-11 |
|---|---|---|---|---|
| The app's version | 5.8% / -25% | 7.8% / -20% | 7.2% / -25% | 5.0% / -26% |
| With the sleeves | 5.1% / -27% | 8.4% / -18% (built here) | 4.1% / -29% | 4.7% / -24% |
| Risk by herd, 0.5 to 1.5 times | 6.2% / -30% | 10.0% / -23% | 7.0% / -20% | 6.6% / -24% |
| Risk by herd, never above usual | 5.5% / -25% | 8.0% / -19% | 6.4% / -18% | 5.4% / -24% |

At the same volatility herd made 7.2% a month against 6.6% over the 107 months (luck p 0.04, alone) and 6.1% against 5.8% over the 66 the app's version was not tuned on (p 0.24), with slightly deeper falls (-28% against -26%).

**Verdict: nothing accepted.** Sleeves add trading and noise, not profit: what is good in them is already in the app's version. Herd is the best lead of the nine searches, but not proven.

## Running it again
```
cd strategy; export PYTHONPATH=.; python3 sleeves.py all 3; DATA=data/old0 python3 sleeves.py all 3
for d in data/old0 data; do DATA=$d python3 rounds/u8.py book; done; DATA=data/old0 python3 rounds/u7.py old; python3 rounds/u7.py new; python3 rounds/u7.py both; python3 rounds/u8.py show        # the sleeves' test
for d in data/old0 data; do DATA=$d python3 rounds/u12.py run; DATA=$d python3 rounds/u16.py run; done; python3 rounds/u12.py show; python3 rounds/u16.py show        # herd
python3 rounds/u17.py clean        # needs Coin Metrics' public data, see PROTOCOL8.md
```
