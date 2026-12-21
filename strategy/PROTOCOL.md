# Protocol (written before any combined strategy was tested, and before 2024+ performance was looked at)

- **Data**: every Binance USDT perp ever listed, delisted ones included. Stocks/ETF/metal/stablecoin perps removed.
- **Splits**: train 2020-07..2023-12 (tune freely), validation 2024 (choose between finalists, count every look), holdout 2025-01..2026-11 (one run, frozen config).
- **Costs**: 5 bps taker fee + `3bps*sqrt($100M/ADV)` slippage (1-50 bps) on every traded dollar, real funding stamps, fills one hour after the signal.
- **Selection**: score = mean - 0.5*std of yearly train Sharpe (each clipped at 3); final config averages the top trials, not the single best.
- **Pass**: holdout net Sharpe >= 1.0, CAGR >= 20% at the frozen risk level, max drawdown better than -30%, still positive at 2x costs.
- **Fail**: holdout Sharpe < 0.5 or drawdown worse than -40%. In between = inconclusive. A failed holdout is reported, not re-tuned.
