# Protocol for the fifth search: data never used before (written before any return was looked at)

2025-2026 crypto prices have been used by four searches and no longer test anything. This search uses what was always left out.

- **A. Perps on stocks, metals, oil and leveraged ETFs** (250 of them, most listed April-August 2026; excluded from every search so far).
  Found on data to **2026-08-31**. **Test: 2026-09-01..2026-12-21**, once, for one candidate. Under four months: a pass means "worth a demo account", no more.
  Ideas: pairs that must converge (a stock and its 2x fund, gold and gold tokens, two crude oils); what happens while the real market is shut;
  momentum and reversal between them; trend.
- **B. Funding collected with the price hedged** (spot against perp). Found on 2020-2023, checked on 2024, tested once on 2025-01..2026-12.
- **C. Selling options** (implied volatility index against what then happened; from 2023-06). Found to 2024-12, tested once on 2025-01..2026-12.
- Costs as always: 5.5 bps taker, 2 bps maker only where the price trades through the order, 1-50 bps slippage by liquidity, real funding. Also at 2x.
- Results by month. **Accept** only if the test's average month beats the daily book's 5.0% with a worst fall no deeper than 30%, or if adding it to the
  daily book makes the average month at the same worst fall better by a fifth or more.

## Log
- **A, stock and metal perps** (to 2026-08-31, 185 contracts): the last hours' move partly comes back (rank correlation -0.07 at 1-4 h, t -11), 5-13 bps a day per $1 before
  costs, nothing after taker costs in 24 variants; with resting orders (30 variants) adverse fills make it worse. Off-hours moves do not come back in the
  session. BTC and QQQ do not lead. Twins of one asset (gold, oil, SK Hynix, 2x and 3x funds): spreads smaller than costs, funding gaps change sign.
  2x/3x funds against their stock first showed Sharpe 8-13; that was log returns counting volatility drag as profit. In dollars: about zero.
  No candidate, so its test window (September-December 2026) was not used.
- **C, selling options**: BTC implied 56 against 47 realised, 79% of 30-day periods won, on the volatility *index*. But real quotes (June-October 2023) for 30-day
  at-the-money options were 6.4 (BTC) and 8.2 (ETH) points below the index, which is the whole premium. Dropped before its test.
- **B, funding with the price hedged** (`combo.py`): spot long, perp short, 7 variants: +2-4% a month in 2020-2021, about zero in 2022-2023, +0.4-1.1% in 2024, worst
  month -1.5%. Too small alone.
- **Together with the daily book**, average month at a 25% fall: 2020-2023 9.7% -> 11.5%, 2024 7.3% -> 8.8%. Trend riding as a third engine makes it worse (2024: 3.7%).

## The candidate, frozen before its test
The daily book as it is, plus $1 of spot and $1 of short perp per $1 of equity in the 5 best-paying (30-day funding, above 5% a year) of the 30 most traded
coins. `python3 combo.py test`, once. Rule: its average month at the book's worst fall must be a fifth better than the book's.

## Result of the test: failed
| 2025-01..2026-11, average month | At normal costs | At 2x costs | 2026 only |
|---|---|---|---|
| Daily book (Normal) | 5.0% | 4.3% | 3.1% |
| Hedged funding alone | +0.0% | -0.6% | -0.1% |
| Daily book + hedged funding | 5.1% | 3.7% | 3.0% |

- Rule: a fifth better than the book. It was 2% better, and worse at 2x costs. **Nothing accepted.**
- Funding no longer pays enough to cover the trading of the hedge.
- Over five searches, everything that beat the daily book up to 2024 (the inside-the-day overlay, catching crashes, hedged funding) earned less than it from 2025 on.
