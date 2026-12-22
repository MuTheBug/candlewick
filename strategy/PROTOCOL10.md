# Protocol for the tenth search: an engine that learns again every month (written before any of it was run)

Nine searches picked fixed rules on 2020-2023. The short-term ones (jumps that go on, crashes that bounce, hedged funding) all earned for years and then stopped, some even turned round. A fixed rule cannot follow that.
So the rule here is not a pattern but a way to find the current one: **each month a model is fitted on the recent past only, and trades the next month**. Every month traded is new to the model that trades it.

- **Hours, not days.** Decisions at any full hour, held for hours to three days, on the 60-100 most traded coins. Everything from candles and funding, which Bybit publishes.
- **Costs as always**: 5.5 bps + 1-50 bps slippage by liquidity on every fill, real funding; also at 2x, and with fills one hour late.
- **Built on months up to 2023-12.** Inputs, horizons, length of the past, thresholds and sizing are fixed there. **Tested once on 2024-01..2026-11** (35 months), where the model goes on learning month by month but nothing else changes.
- Step 1, before any model: do short-term effects last long enough to be learned? A map of what follows extreme hours (moves, turnover, funding, premium, age), by half-year. If a half-year's map says nothing about the next one, the approach is
  dropped. The map is judged on half-years to 2023; later ones are not printed.
- **Accept**: the app's book with the engine beside it (risk split fixed before the test) makes more a month at the same worst fall in 2024 and in 2025-26, also at 2x costs, the engine alone makes money in both, and luck (20-day blocks) p <= 0.05.
- All variants counted.

## Log
- **Step 1** (`rounds/v1.py`, to 2023-12): 480 cells (16 inputs, 6 extremes, 5 horizons) in 7 half-years. One half-year's map says little about the next (rank correlation 0.27, 0.19, 0.11, 0.01, 0.10, -0.01); the cells beyond two standard errors went on the
  same way in 4 of 6 half-years, +40 bps on average against a round trip of 22. Weak, not nothing, so the model is tried.
- **Step 2, the model** (`relearn.py`): boosted trees on 51 inputs for each of the 100 most traded coins every 4 hours (moves over 1 hour to 60 days with and without the market's, place in the range, turnover, funding, premium, volatility, age, beta, the
  market's own state). It learns what a coin makes beyond the market over the next hours, filled one hour late, on **all** of the past, and is fitted again each quarter. Inputs do not change when later data is cut off.
- **Step 3, trading it** (`rounds/v4.py`): plain rankings of its forecasts made Sharpe 1.9 and spent most of the profit on costs (3.7 before them). So a coin's position moves only when the forecast beats the cost of the trade, and only to the edge of that zone.
- **Building, 2021-07..2023-12, every quarter forecast by a model that had not seen it** (`v5.py`, `v6.py`; mean of four ways to trade; about 60 variants in all). Horizon 8, 12, 24, 48 hours: Sharpe 2.8, 3.4, 3.1, 2.1. Only the last 12 months to learn from: 1.9, so
  what it finds is lasting, not a fashion: my reason for this search was wrong, the method is not. Smaller / usual / bigger trees: 3.3 / 3.1 / 2.9. Fitted once a year: 2.7. Every mix of 12 to 48 hours: 3.3-3.7, and 2.0-2.3 at 2x costs. The app's
  book on the same days, tuned on them: 1.8.
- **Audit** (`rounds/v7.py`) of the mix of six (12, 24, 48 hours, two tree sizes) at 1.5 times the cost: Sharpe 4.1, 12% a month, 90% of months won, worst month -19%, fall -22%; 2.6 at 2x costs; 3.6 without its ten best days. Longs 74% of the profit, shorts
  26%; all coin sizes and all hours pay; 68% of 222 coins; correlation with the app's book 0.25.

## The one candidate, frozen before its test
**Half the risk in the app's book, half in the engine, then 40% volatility with the app's limits** (3x, 25% a coin, 5% an alt short), traded every 4 hours, filled an hour late.
Engine: the mix of six above, all past data, fitted again each quarter, cost x1.5, no smoothing. `rounds/v8.py`, once, on 2024-01..2026-11. Accept rule as at the top; "luck" is the gain in Sharpe over the app's book on those 35 months.
For information only: the engine alone, a third and two thirds of the risk in it, the engine never fitted again after 2023.
- Before the test, while its models were being fitted (no result of 2024-2026 seen): the inputs of 2020-2023 are the same to 0.001 with and without the later data (`rounds/v9.py`). The engine's own trades on minute candles, 60 random days of 2022-2023
  (`rounds/x1.py`, 4,644 trades): the price moves against the trade by 3 bps in the first minute, 6 in five, 14 (+-4) in the hour that the backtest waits. So the hour's delay costs about 8 bps a trade more than trading at once would. Resting orders do not
  help: what they save in fees and spread they lose in worse prices. The test keeps the hour's delay.

## The test (2024-01..2026-11), run once: **passed**
First start stopped before printing any result (the loader was asked for a day past the last price); only that end date was corrected.

| average month / worst fall | 2024 | 2025-01..2026-11 | 2024, 2x costs | 2025-26, 2x costs |
|---|---|---|---|---|
| the app's book | 7.2% / -25% | 5.0% / -26% | 6.5% / -28% | 4.3% / -27% |
| **half book, half engine** | **9.4% / -18%** | **9.1% / -23%** | 6.4% / -26% | 7.2% / -26% |
| the same, sized to the book's worst fall | 12.8% | 10.3% | 6.9% | 7.7% |
| engine alone | 8.5% / -25% | 8.0% / -23% | 4.5% / -28% | 5.9% / -25% |
| half and half, engine never fitted again after 2023 | 8.8% / -20% | 7.9% / -30% | 5.6% / -28% | 5.5% / -33% |

Sharpe 2.89 and 2.67 against 2.54 and 1.80; gain over the book +0.69, luck p 0.037; months won 67% and 78% against 50% and 70%. Every point of the accept rule holds; at 2x costs in 2024 only just (6.9% against 6.5%).
