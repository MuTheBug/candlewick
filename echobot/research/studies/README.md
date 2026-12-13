# Studies behind echobot 2.0

Research scripts, kept as they were run. Layout they expect:

```
work/
├── r/       these scripts (rh.py is the shared harness)
├── data/    daily c/qv/funding/h/l/o.pkl from tools/echobot-backtest/daily.py
├── ls/      top-trader positioning npz files (only for e4/e5/e9, tools/echobot-backtest/dl_ls.py)
└── lib/     echo.py, rift.py, engine.py, strategies.py from echobot-1.1.1 (only for e4/e5/e9)
```

Run from `work/` as `python3 -I r/<script>.py r` (e6* also take the hourly panel folder
as a second argument). `ECHOBOT_DATA` / `ECHOBOT_LS` override the data folders.
Only `final.py` and `chk_strategy.py` print 2025-2026.

| script | question | answer |
|---|---|---|
| `e1.py` | one-factor changes to 1.1.1's trend sleeve | faster lookbacks, fewer names, lighter smoothing help |
| `e2.py` | trend speed × number of names | 7-56 days with 3-8 names is a plateau |
| `e3.py` | smoothing, k, multi-speed, 15 bps | spans 3/5/8 and k 2-3; holds up at 15 bps |
| `e4.py` | 1.1.1's other sleeves and funding carry as add-ons | none helps in 2022-2024 |
| `e5.py` | cadence, vol window, gross cap, BTC filter | daily is best; the rest is noise or worse |
| `e6.py` `e6b-d.py` | the same signal on 4-hour bars | worse; the edge needs daily-return volatility |
| `e7.py` | volume floor; vol-window grid | floor $5M-$50M equal; a single 15-day window is a spike |
| `e8.py` | vol-window ensembles | mean inverse vol over 10/15/20/30 removes the spike |
| `e9.py` | positioning sleeve on the final trend book | +0.06 Sharpe, below the 0.10 bar: dropped |
| `e10.py` | vol target × gross cap; worst intraday day | 80% × 3x; intraday worst about −41% |
| `e11.py` | drawdown-based scaling | cuts growth far more than drawdown |
| `netcap.py` | cap on net long/short exposure | same: costs growth, maxDD unchanged |
| `crash.py` | the worst days and the book on them | 13 Mar 2020: short 3x, 6 coins eligible |
| `final.py` | the frozen strategy, with 2025-2026, once | 2025-26 Sharpe 1.36 vs 1.37 in 2022-24 |
| `chk_strategy.py` | does bot/strategy.py reproduce final.py? | yes, exactly |
| `usd200.py` | what a $200 account makes per day / week / month / year | ≥ $2: 38% of days, 91% of years |
| `daily2.py` | can more risk average $2/day from $200? | only at 10x, which wipes the account out |
| `boot.py` | one-year bootstrap of the bot replay | odds of a −50% drawdown by target vol |
| `chart.py` | the equity chart in the candlewick docs | |
| `lock_windows.py` | $200: keep compounding, or lock profit away at each rebalance? (1-year windows since 2022) | locking all: median $345 vs $378, below $200 after a year 2.9% vs 6.3% |
| `lock_paths.py` | the same, one path from 2022 and from 2024 to November 2026 | from 2022: $10,711 compounding, $2,863 locking half, $1,047 locking all |
| `lock_days.py` | how often a day, week or month lost | half of all days and weeks, 4 months in 10, either way |

`lock_*.py` run from anywhere as `python3 -I lock_windows.py REPO DATA` (the candlewick checkout
and the daily data folder); they replay the bot with `../backtest_bot.py` and `../../bot/strategy.py`.
