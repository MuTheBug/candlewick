# Protocol for the third search (written before any of it was run)

- **Development: 2020-07..2024-12.** 2024 was looked at six times in the second search, so it is no longer a test. An idea must help in
  2020-2022 and in 2023-2024 separately, not only overall.
- **Test: 2025-01..2026-11, run once, for one candidate**, chosen and committed before. It is a first run for the candidate, but the frozen
  version's result there is known (Sharpe 1.83, 82%, -26%), so it is not a blind test.
- **1-21 December 2026** has never been looked at. It is run for the candidate and the frozen version side by side. Three weeks prove little.
- **Same costs, same volatility target (40%), same caps** as the frozen version. Also at 2x costs. Bybit data only.
- **Accept** only if on the test it beats the frozen version on Sharpe and on yearly profit, with a worst fall no deeper than 30%.

Ideas, in this order:
1. The same signals, sized with how coins move together (shrunk correlations) instead of one by one.
2. Choosing the 50 settings again as years are added, judged walk-forward.
3. Independent sleeves: riding sharp pumps, shorting new listings.
4. Cutting shorts that are being squeezed, inside the day.

## Log
All on 2020-07..2024-12, about 160 variants looked at. Frozen version there: Sharpe 2.58, 141% a year, -25%.
- **Sizing with correlations** (20 variants): worse everywhere (best 2.41, most 1.4-2.2, falls of -31% to -50%). Dropped.
- **Choosing the settings again each year**: picks made on past years earned about the same as the average of all 2,900 trials the year after
  (2022 below zero, 2023 about zero, 2024 1.8-2.2). So choosing adds little, and **the frozen version's 2020-2023 numbers are flattered by it**; 2024 on
  is what to expect. Dropped.
- **Sleeves** (pumps on the 8h clock, listing shorts), **mixes that follow the signals that worked lately**: no gain. Dropped.
- **Stops**: on longs, or on the whole book, they cost money. On shorts they help in both halves.
- **Inside-the-day overlay** (`overlay.py`): a coin that is up more than 1.5 daily volatilities since the 01:00 rebalance tends to go on until the next
  one. Closing such shorts and doubling such longs helps in each year 2020-2024, for every threshold (1 / 1.5 / 2) and size (1.5 / 2 / 3) tried, with fills
  0 to 4 hours after the signal and at 2x costs. The same trades in random held coins at the same hours give 2.52-2.63.

## The candidate, frozen before its test
Daily book as before with a 34% volatility target (34.4% matched the frozen version's risk on 2020-2024), and the overlay with k = 1.5, x = 2, shorts
closed, filled one hour after the hourly close at 2x the usual cost, coin cap 25% and sum cap 3x kept inside the day. 2020-2024: Sharpe 2.92, about 175%, -23%.
Test: `python test3.py`, once. Accept rule as written above.

## Result of the test: failed
| 2025-01..2026-11 | Sharpe | CAGR | Max DD | Worst day | At 2x costs |
|---|---|---|---|---|---|
| Frozen version | 1.83 | 82% | -26% | -13.6% | 1.59, 67% |
| Candidate | 1.82 | 73% | -15% | -6.8% | 1.30, 46% |
| Same trades in random held coins (3 draws) | 1.65-1.72 | 64-70% | -24 to -26% | -11.5% | |

- Rule: beat the frozen version on Sharpe and on yearly profit. It beat neither. **Nothing accepted; the frozen version stays.**
- By year: 2025 82% against 120%, 2026 65% against 48%. Gain over the frozen version -6 points a year, 90% range -26 to +14.
- The smaller fall comes mostly from November 2026 (-9% against -24%), when shorts were squeezed. That was not the rule, so it does not count as a pass.
- 1-19 December 2026, never seen before: frozen +2.8%, candidate +2.6%, BTC -23%.
- **2025-2026 is now used up.** Anything chosen from here on needs new days: paper or demo trading, or data from 2027.
