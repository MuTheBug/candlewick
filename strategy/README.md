# Perp carry + taker-flow + trend ensemble

**Thesis**: coins with high funding and weak aggressive buying underperform coins with the opposite, because leveraged
longs overpay to hold them; a slower trend sleeve covers the regimes where that spread is quiet.

## Rules
- **Universe**: the 30-100 most traded Binance USDT perps (30-day median volume >= $10M, 30+ days old). No stocks, metals or stablecoins.
- **Signal** (daily, 00:00 UTC): cross-sectional ranks of funding, taker-buy share, momentum, distance from high and low volatility, plus a multi-horizon trend sleeve. Average of 50 configs (`configs.json`).
- **Trade**: once a day at 01:00 UTC, only when a position is more than 20% off target. No intraday stops.
- **Sizing**: 40% volatility target, gross <= 3x, any coin <= 25%, any alt short <= 5%.
- **Costs in every number**: 5 bps taker fee, 1-50 bps slippage by liquidity, actual funding.

## Results (net)
| | Sharpe | CAGR | Max DD | Sharpe at 2x costs |
|---|---|---|---|---|
| Train 2020-07..2023-12 | 3.33 | 201% | -18% | 3.12 |
| Validation 2024 | 3.04 | 157% | -17% | 2.85 |
| **Holdout 2025-01..2026-11** | **2.05** | **84%** | **-23%** (-24% hourly) | 1.82 |

Expect the holdout row or worse, not the first two. BTC lost money in both holdout years.

## Reasons for doubt
- **Lucky month**: without August 2026 (+54%) the holdout is Sharpe 1.48, CAGR 50%.
- **In drawdown now**: the data ends 2026-11-30 at -22.7% from the peak, close to its worst.
- **Few coins matter**: the best 10 coins made about 65% of holdout P&L.
- **Wide error bars**: bootstrap 90% range is Sharpe 0.6-3.5, max drawdown -15% to -41%.
- **Decay**: Sharpe falls in each period (3.3, 3.0, 2.1).
- **Holdout not perfectly blind**: a data check listed extreme one-day moves, including 2025-26 ones, before the alt-short cap was chosen. Without the cap the holdout is Sharpe 1.78, CAGR 90%.
- **Not modelled**: exchange failure, auto-deleveraging, outages, order-book depth in a squeeze.

**Capacity**: comfortable to about $1M (largest position 0.5% of daily volume); at $20M it reaches 11%.

**Suggested kill switch**: stop at -35% from peak, or if the trailing 6-month Sharpe is below 0.

## Checks passed
Replay from raw files with separate accounting matches the engine to 1e-6. Scrambling future data changes no past weight.
Random coins with the same weights lose money before costs. All 300 randomly sampled configs were profitable in 2024.

## Reproduce
```
pip install numpy pandas pyarrow requests
for i in $(seq 0 11); do python3 fetch.py $i 12 & done; wait
python3 panel.py && python3 test_engine.py
python3 search.py 1 400; python3 search.py 2 1200; python3 search.py 3 1200
python3 final.py freeze; python3 final.py valid; python3 final.py holdout
python3 audit.py replay; python3 audit.py placebo; python3 audit.py luck; python3 ablate.py
```
Rules for the splits and pass/fail thresholds were committed first, in `PROTOCOL.md`.
