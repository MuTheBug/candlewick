# Daily long/short perp book for Bybit

**Thesis**: coins whose funding is high and whose price is weak in its range underperform coins with the opposite, because
leveraged longs overpay to hold them; a slower trend sleeve covers the regimes where that spread is quiet.

This is the strategy in the Android app and its server. The C++ port is `src/auto/flow.*`.

## Rules
- **Universe**: Bybit's most traded USDT perps (30-day median turnover >= $10M, 30+ days old). No stocks, metals or stablecoins.
- **Signal** (daily, 00:00 UTC): cross-sectional ranks of funding, its change, momentum, momentum left after BTC's, distance from high and low, volatility and close position in the range, plus a multi-horizon trend sleeve. Average of 50 settings (`bybit_configs.json`). Uses only what Bybit publishes: 4h candles and funding.
- **Trade**: once a day at 01:00 UTC, only when a position is more than 20% off target. No stops.
- **Sizing**: 40% volatility target, gross <= 3x, any coin <= 25%, any alt short <= 5%.
- **Costs in every number**: 5.5 bps taker fee, 1-50 bps slippage by liquidity, actual funding.

## Results (net)
| | Sharpe | CAGR | Max DD |
|---|---|---|---|
| Train 2020-07..2023-12 | 2.60 | 144% | -20% |
| Validation 2024 | 2.48 | 126% | -25% |
| **Holdout 2025-01..2026-11** | **1.83** | **82%** | **-26%** |
| Holdout at 2x costs | 1.60 | 67% | -27% |

2025: 120%, Sharpe 2.56. 2026 to November: 48% a year, Sharpe 1.19. Worst day -13.6%.

| Holdout by account size | Sharpe | CAGR | Max DD |
|---|---|---|---|
| $100 | 1.28 | 40% | -21% |
| $200 | 1.38 | 53% | -29% |
| $500 | 1.72 | 73% | -26% |
| $2,000 | 1.83 | 82% | -26% |

| Holdout by volatility target | 20% | 30% | **40%** | 50% | 60% |
|---|---|---|---|---|---|
| Sharpe | 1.97 | 1.99 | **1.83** | 1.60 | 1.51 |
| CAGR | 46% | 70% | **82%** | 81% | 86% |
| Max DD | -13% | -19% | **-26%** | -35% | -42% |

## Reasons for doubt
- **Not Bybit's own history**: prices and funding are Binance's, standing in for Bybit's. Bybit's turnover is assumed to be 35% of Binance's. Bybit's API could not be reached where this was built.
- **Holdout not clean**: it was not used to tune this version, but it had been looked at for an earlier one.
- **Decay**: Sharpe falls in each period (2.6, 2.5, 1.8), and 2026 made less than half of 2025.
- **Missing coins**: with a random 15% of coins gone, holdout Sharpe is 1.7-2.1, but 2024 falls to 1.5 in two of three draws.
- **Not modelled**: exchange failure, auto-deleveraging, outages, order-book depth in a squeeze.

Expect the holdout row or worse.

## Checks passed
- Deleting 2025+ changes no earlier weight (largest difference 2e-16).
- The C++ port gives the same weights as the Python version on real candles, to 1e-6.
- 300 days of history is what the app downloads. With 250 days the book differs by 1.1%, with 200 days by 3.3%.

## The first version
It also used Binance's taker-buy volume, which Bybit does not publish (`configs.json`, `final.py`; holdout Sharpe 2.05, CAGR 84%,
max DD -23%). It was replaced for that reason. Its splits and pass/fail thresholds were committed first, in `PROTOCOL.md`.

## Reproduce
```
pip install numpy pandas pyarrow requests
for i in $(seq 0 11); do python3 fetch.py $i 12 & done; wait
python3 panel.py && python3 panel4h.py && python3 test_engine.py
python3 bybit_search.py 1 1450; python3 bybit_search.py 2 1450; python3 bybit_search.py freeze   # any seeds
python3 bybit_final.py valid; python3 bybit_final.py holdout
python3 bybit_checks.py causal; python3 bybit_checks.py window; python3 bybit_checks.py accounts 200 2000
python3 export_cpp.py && python3 parity.py 3
```
The arguments of each step are at the top of its file.
