# Protocol for the second search (written before any of it was run)

Goal: clearly more profit than the frozen version at the same worst fall, not more leverage.

- **Tune on 2020-07..2023-12 only.** Every trial counted. Models are walk-forward: fitted on past rows, traded on later ones.
- **2024 chooses** between at most five finalists. Every look is counted.
- **2025-01..2026-11 is run once**, on the one chosen. It was already seen for earlier versions, so it is a weak test and is reported as one.
- **Same costs**: 5.5 bps taker + liquidity slippage at 35% of Binance's turnover, real funding, filled one hour after the signal. Also at 2x costs.
- **Bybit only**: nothing the app cannot download from Bybit (candles, funding, open interest).
- **Accept** only if, at the same volatility target, 2024 and 2025-26 both beat the frozen version (2024: Sharpe 2.48; 2025-26: 1.83) and the
  worst fall is no deeper than 30%. Otherwise the frozen version stays and the failure is reported.
