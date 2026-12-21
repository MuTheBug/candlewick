# Protocol for the second search (written before any of it was run)

Goal: clearly more profit than the frozen version at the same worst fall, not more leverage.

- **Tune on 2020-07..2023-12 only.** Every trial counted. Models are walk-forward: fitted on past rows, traded on later ones.
- **2024 chooses** between at most five finalists. Every look is counted.
- **2025-01..2026-11 is run once**, on the one chosen. It was already seen for earlier versions, so it is a weak test and is reported as one.
- **Same costs**: 5.5 bps taker + liquidity slippage at 35% of Binance's turnover, real funding, filled one hour after the signal. Also at 2x costs.
- **Bybit only**: nothing the app cannot download from Bybit (candles, funding, open interest).
- **Accept** only if, at the same volatility target, 2024 and 2025-26 both beat the frozen version (2024: Sharpe 2.48; 2025-26: 1.83) and the
  worst fall is no deeper than 30%. Otherwise the frozen version stays and the failure is reported.

## Log
- Tried on 2020-2023 and dropped: intraday reversal and momentum (fees eat it), learned weights (ridge, boosted trees), 4h refresh (no better than
  8h), dip buying (a -53% day in Luna), new-listing shorts, perp premium, crowd positioning and open interest (Binance's crowd, not Bybit's).
- 2024, first look: frozen daily 2.36; same settings on an 8h clock 2.51; new search of 3,598 trials 1.44 (overfitted, rejected); both averaged 1.84.
- Fifth and last finalist, frozen here before its 2024 run (`roll.py`): the frozen 50 settings recomputed at 00:00, 08:00 and 16:00 UTC, the mean of
  the last three books held; 0.6-1.4x size by how far funding differs between coins (rank in 240 days); limits grow with the volatility target.
- Its 2024 run: Sharpe 2.21, 100%, -27% (without the funding sizing 2.37, 113%, -27%). Below the frozen version's 2.48, so it fails.
- **Result: nothing accepted.** The frozen daily version stays. 2025-2026 was not run for any candidate. It was used once more, for the frozen
  version only, to report what the app's higher risk levels would have done (`risk_levels.py`); no choice was made on it.
