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
