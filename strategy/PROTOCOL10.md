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

## After the test
Nothing below changed the candidate.
- **A second simulation, written apart from the first** (`rounds/x5.py`): 9.2% a month in both over the 35 months (engine alone 8.2% in both), daily results correlate 0.955.
- **Where it comes from**: 547 coins, 58% of them made money, the best one 7% of the profit. Without its ten best days 6.6% a month. Filled at once, or 1, 2 or 4 hours late: 10.4%, 9.2%, 9.0%, 8.7% a month.
- **By month at Normal** (percent). 2024: -3 +25 +29 +17 -10 +12 +1 -3 -4 +3 +46 +15. 2025: +27 +3 +6 -8 +10 +21 +28 +15 +12 +20 +13 +10. 2026 to November: +12 -2 +2 -6 +21 -7 +7 +61 +3 +1 -19.
- **Small accounts** (`rounds/x3.py`, 35 months, against the app's book): $200 7.5% (5.0%), worst month -21%; $500 8.6% (5.8%); $1,000 9.1% (6.0%); $2,000 9.0%; $5,000 9.2%.
- **Hour by hour with the short guard and every risk level** (`rounds/x6.py`, `x10.py`): the numbers of the app's screens, below.

| 2025-01..2026-11, without / with the short guard | Low | **Normal** | High | Max |
|---|---|---|---|---|
| Average month (compounded) | 4.7% / 4.9% | **9.1% / 9.5%** | 13.5% / 13.9% | 17.2% / 18.2% |
| 2026 only | 2.8% / 3.6% | **5.2% / 6.9%** | 7.3% / 9.9% | 9.0% / 12.6% |
| Worst month | -10% / -4% | **-18% / -9%** | -26% / -13% | -34% / -18% |
| Worst fall | -12% / -10% | **-24% / -19%** | -33% / -27% | -43% / -35% |

## In the app
- **From 200 days of hourly candles**, since that is what a phone can load: the engine replays its last 90 days (45 to settle, 45 to size from) and needs no saved state (`appengine.py`). Its forecasts correlate 1.000 with the tested ones; traded that way
  over the 35 months it made 9.4% a month, fall -24% (tested version 9.2%), and 7.2% at 2x costs (6.9%).
- **The model is fixed**, fitted on prices to 2026-12-01 (`learn.py`), 320 KB in the app. The test's row "never fitted again after 2023" is what an old model does: it keeps most of its profit for years, with deeper falls. It should still be fitted anew
  now and then: `learn.py write`, then `learn.py embed`.
- **C++ against Python** (`rounds/x9.py`): on a made-up market and on five real dates (220-289 coins) positions differ by at most 0.0005 in total, of 1.7-2.4 held.
- **The whole live path** (`rounds/x11.py`, since then replaced by `rounds/z61.py`): a stand-in for Bybit serves the real history in Bybit's format, as it was at past moments; the app downloads from it and decides, first from nothing, then 4 hours at a time from what it keeps. 25 decisions
  in five months (2024-10, 2025-05, 2026-02, 2026-08, 2026-11). Every hour it read equals the research's, and with the same coins to choose from its positions are the reference's to 0.0008 in total, of 0.8-2.7 held (0.003 once). Against the backtest itself
  they are 1-2% off, because the app cannot see coins that were delisted since; on 28 and 29 November 2026 16-25%, because the research takes a new contract with a dead coin's ticker (ANT) for the old coin, and the app waits its 14 days.
- **What this found, now mended:** funding was booked an hour late; hours without a trade counted as prices; a coin's first day did not count when it began in the afternoon; and an exclude list left from the old bot kept out six coins the strategy was
  tested with (BILL, BTW, CHIP, GENIUS, SLX, ZEST), in the daily book too, since its first version: 0.22 of 2.75 held on 2026-08-20.

## Reasons for doubt
- It is about the tenth idea tested on years that overlap. Luck p 0.037 is for this test alone.
- At 2x costs its lead in 2024 is almost nothing.
- 2026 made 5.2% a month against 12.7% in 2025, August 2026 most of it, and November lost 18%.
- Binance's prices, funding and premium stand in for Bybit's. Bybit's own could not be reached from here.
