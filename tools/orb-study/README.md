# ORB study

These scripts produce the numbers in [docs/orb-study.md](../../docs/orb-study.md). The study
backtests the opening range breakout on 5-minute bars of the 10 most traded Binance perpetuals:

- 1,728 variants: the session open, range length, follow or fade, stop, target, time limit and
  filter;
- after fees, slippage and funding;
- each variant against a random-entry control;
- variants chosen on 2020-23 and read once on 2024-26.

```sh
# 1. the 1h panel of every Binance USDT-M perpetual (see tools/echobot-backtest);
#    its quote volume decides each month's 10 most traded coins
python3 tools/echobot-backtest/panel.py <downloaded 1h npz files> panel/
# 2. the coins ever in a month's top 10 (107), their 5m candles from 2020 on (about 600 MB),
#    and their funding rates
python3 -I tools/orb-study/coins.py panel meta
python3 -I tools/orb-study/dl5m.py meta raw5m
python3 -I tools/echobot-backtest/dlf.py raw5m fund
# 3. every variant on every coin, every day (under 2 minutes on 4 cores);
#    the last argument is the share of costs, 0 for the run before costs
python3 -I tools/orb-study/orb.py raw5m panel fund out 4
python3 -I tools/orb-study/orb.py raw5m panel fund out_nocost 4 0
# 4. the tables: every variant, the best on 2020-23 read on 2024-26, families, years,
#    and BTC and ETH alone
python3 -I tools/orb-study/analyse.py out
python3 -I tools/orb-study/analyse.py out_nocost
```

**What `orb.py` writes:**

- `orb_top10.npy` (variant × month × 8) sums each month's trades on that month's 10 most traded
  coins. The 8 fields are trades, R, R², longs, long R, wins, control trades and control R.
- `orb_coins.npy` (coin × variant × month × 2) holds the trades and R of every coin, every month.
- `orb_meta.json` lists the variants and the coins.

The downloaded files are untrusted data. Keep them in their own folders and run Python on them
with `-I`.
