# Changelog

## 2.0.2

A fix to the sizing, found while porting the strategy to C++ (Candlewick's Echo trader).
- A coin whose price froze (a delisted coin that kept printing its last close) could get
  a huge weight. Its rolling volatility should be exactly zero, but pandas' rolling std
  leaves a rounding residue (about 3e-9), so `1/vol` came out near 3e8 instead of being
  dropped. Volatility at or below 1e-6 now counts as missing (`_vol_or_nan` in
  `strategy.py`). Live trading on an exchange's current coins was not affected; replays
  on history with delisted coins were.
- Replay with the fix (7 bps, real funding): Apr 2020-Nov 2026 181%/yr, Sharpe 1.60,
  worst drawdown −54% (was 182% / 1.61 / −54%); 2020-04..2024 208% / 1.70 (was 210% /
  1.71); 2025-2026 unchanged at 124% / 1.35 / −54%. Only 2022 changed: +83% (was +90%).
  A $200 account since 2022 (BTC skipped): $0.58/day on average in the first month (was
  $0.59), $0.63/day at $200 on average, a median $337 after a year (was $342); worst day
  −$49 and worst month −$75 as before.
- The C++ port matches this code to 1e-12 on four real windows (2020, 2022, 2024, 2026).

## 2.0.1

Made for small accounts (tested at $200).
- Coins whose smallest possible order is above `MAX_LOT_PCT` (default 10%) of equity are
  skipped, and the book holds the next-best coins instead. Before, a $200 account would
  get targets it could not trade: BTC's minimum is about $100 on Binance, and coarse lot
  sizes round small orders down to zero. The bot now reads equity before computing
  targets. `/weights` shows how many coins were skipped.
- Orders below a coin's minimum quantity are no longer sent; the exchange would reject them.
- `python3 run.py --signal --equity 200` previews the book for a given account size.
- Replay of a $200 account (BTC skipped, 7 bps, real funding), every start day since 2022:
  about $0.60/day on average at first. At least $2 profit happens on 38% of days, in 47%
  of weeks, 55% of months and 91% of years; a day loses at least $2 37% of the time.
  Averaging $2 a day from $200 would take about 10x leverage, which wiped the account out
  in the replay; at the default, $2 a day comes at a balance of roughly $650-700.

## 2.0.0

**Safety fix (affects 1.1.x installs).** The `.env` loader read inline comments as part of
the value. The shipped example's `DRY_RUN=true   # …` and `BINANCE_TESTNET=true   # …`
therefore loaded as **false**: a bot set up from the example traded **live on mainnet**
once keys were added, while the docs promised dry-run and testnet. The same bug sent
numeric lines with comments silently to their defaults (1.1.1 rebalanced every 3 days,
not the 2 in its example). 2.0 strips unquoted inline comments. A boolean that is not
clearly true or false now keeps its safe default. A self-test checks that the example
loads as dry-run + testnet. **On a 1.1.x install, check the startup message or
`/status`: it shows `net=MAINNET mode=LIVE` if you were affected.**

A new strategy, rebuilt from scratch after an independent backtest of 1.1.1 on 678
Binance perpetuals (delisted coins included, 7 bps a side, real funding). Details:
`research/STRATEGY.md`.

**Strategy**
- One book instead of four sleeves: the 8 coins with the strongest vol-adjusted trend
  over 7/14/28/56 days, long and short, sized by inverse volatility, scaled to an 80%
  annual vol target with gross capped at 3x.
- Dropped: residual momentum, crowd-positioning fade, RIFT and the carry overlay. Each
  lost money or added nothing in 2022-2024. The Binance positioning feed is no longer
  needed.
- Volume floor raised from $5M to $20M a day. Quote volume is now read directly from
  klines on both Binance and Bybit.
- The strategy is one file, `bot/strategy.py`. The bot no longer imports `research/`,
  and the backtest calls the same function.

**Bot rules**
- Rebalance daily (was every 2 days). In the replay, 2 days made results depend on the
  start day, and cut 2025-2026 from 124%/yr to 30%/yr.
- Drawdown breaker and trailing throttle are now **off by default**. The old 45% breaker
  would have fired on 13 March 2020 and left the bot flat for good. Both still exist as
  options; `MAX_DRAWDOWN_STOP=0` no longer means "flatten at any drawdown".
- Removed the conviction floor, the dust-day skip and the 30-position cap. They were
  tied to the old 30-name book.
- No-churn band 25% → 10%.
- `LEVERAGE` is now a multiplier on the vol target (default 1.0); `TARGET_VOL` is the
  risk dial (default 0.80).

**Results (bot replay, 7 bps, real funding, Apr 2020-Nov 2026):** 182%/yr, Sharpe 1.61,
worst drawdown −54% at the default. At `TARGET_VOL=0.40`: 85%/yr, Sharpe 1.59, worst
drawdown −33%. For 1.1.1 as shipped: 76-92%/yr, Sharpe about 1.44, worst drawdown −42%.
2025-2026 was held out while building 2.0: 124%/yr, Sharpe 1.35, worst drawdown −54%.

**Tests:** `run.py --selftest` now runs offline on synthetic markets. It checks
reconciliation, flatten, trend capture, the top-N and gross limits, no look-ahead, the
live signal path against the strategy, and the Telegram commands.
