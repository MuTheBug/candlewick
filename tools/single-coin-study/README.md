# Single-coin study

These scripts produce the numbers in [docs/single-coin-study.md](../../docs/single-coin-study.md).
The study tunes strategies for each coin on its own: it chooses on that coin's 2020-23 history
and reads 2024-26 once.

```sh
# 1. the 1h panel of every Binance USDT-M perpetual, and funding rates
#    (see tools/echobot-backtest: dl.py, panel.py, dlf.py)
python3 tools/echobot-backtest/panel.py <downloaded 1h npz files> panel/
python3 -I tools/echobot-backtest/dlf.py <downloaded 1h npz files> fund/
# 2. the app's strategy library, each coin on its own
#    (lib24/lib4/lib1.npy from tools/tuning-study/library_scan.cpp; see its README)
python3 -I tools/single-coin-study/library_percoin.py out/ panel/
# 3. the deeper sweep: 1,258 variants per coin as equity curves, with costs and funding
#    (needs numba; about 15 seconds on 4 cores for 63 coins)
pip install numba
python3 -I tools/single-coin-study/sweep.py panel/ fund/ sweep/ 4
python3 -I tools/single-coin-study/analyse.py sweep/ panel/
```

**What `sweep.py` writes, per coin (`<coin>.npz`):**

- `A`, `B`: Sharpe, CAGR, max drawdown, entries and days for every variant, on 2020-23 and on
  2024-01..2026-11.
- `bestA`: the daily returns of the variant with the best Sharpe on 2020-23, and `dsr`, its
  deflated Sharpe ratio.
- `wf_roll`, `wf_all`: daily returns of the yearly walk-forward picks, with the picks in
  `wf_pick_roll` and `wf_pick_all`.
- `hold`: daily returns of holding the coin.

`variants.txt` and `coins.txt` list the variants and the coins in order.

The downloaded files are untrusted data. Keep them in their own folders and run Python on them
with `-I`.
