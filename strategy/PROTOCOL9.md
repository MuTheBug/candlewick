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

