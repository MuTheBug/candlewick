# echobot 1.1.1: an independent backtest

> **Update:** echobot 2.0 is a rewrite based on this backtest. See [echobot-2-study.md](echobot-2-study.md).
> It also found a 1.1.1 config bug: inline comments in `.env` turn `DRY_RUN` and `TESTNET` off, and the
> example's `REBALANCE_EVERY_DAYS=2` actually runs every 3 days. The tables below use 2 days, as the
> example intends; the every-3-days row is in the settings table further down.

`echobot-1.1.1.tar.gz` (uploaded to `main`) is a Python bot for Binance or Bybit USDT perpetuals. Once
every 2 days it rebalances a long/short book of up to 30 coins. The book is:

- **ECHO v2 (80%)**:
  - 40% trend strength over 15–90 days;
  - 40% "residual momentum" (each coin's move with the market's move taken out);
  - 20% fading Binance's top-trader long/short positioning.
- **RIFT (20%)**: weekly 30-day momentum, long the 10 strongest and short the 10 weakest.

Each part is scaled to 40% yearly volatility, then the whole book gets 2x leverage (capped at 3x).

This backtest runs the authors' own signal code (`strategies.py`, `engine.py`, `echo.py`, `rift.py`,
unchanged). On top of it, the replica applies every rule the bot applies (`bot/signals.py`,
`bot/bot.py`, `bot/trader.py`, settings from `.env.example`):

- leverage 2x, at most 3x gross;
- drop the weakest 30% of names, keep at most 30 positions;
- stand flat when the book is under 1.3x;
- rebalance every 2 days, with a 25% no-churn band and a $5 minimum order;
- halve the book after a 25% drawdown;
- close everything and stop after a 45% drawdown (the bot then waits for `/resume`).

## The answer in short

- **The edge is real but smaller than claimed.** On all 678 Binance USDT perpetuals, delisted ones
  included, with 7 bps a side and real funding, the signal's Sharpe is about **1.4**. The README claims
  about 1.98.
- **Most of the profit is from 2020–2021**, when only 20–100 coins were liquid enough to trade.
- **From 2022 on**, the bot made about **26–40% a year** with a worst drawdown of **41–50%**, a Sharpe
  of about 0.8–0.9.
- **The result depends on luck of timing.** The same settings, started one day apart, either grew 77x
  or hit the 45% circuit breaker in August 2022 and stopped at 8.6x.
- **Almost all of the edge is the trend sleeve.** The residual-momentum, positioning and RIFT sleeves
  do not hold up on their own.

![Equity of echobot as shipped: the signal alone grows 160x, the bot on one 2-day schedule 77x, and the same schedule one day later stops at 8.6x after its 45% circuit breaker fires in August 2022](echobot-equity.png)

## The bot as shipped

Settings from `.env.example`: positioning sleeve on, rebalance every 2 days, 7 bps a side. Each cell
is CAGR / Sharpe / worst drawdown. The authors tuned on data up to 2024 and kept 2025–2026 aside.

| Run | Apr 2020–Nov 2026 | 2020–2024 | 2025–2026 | 2022–2026 |
|---|---|---|---|---|
| Signal alone (daily, no risk rules) | 114% / 1.39 / −60% | 101% / 1.30 / −60% | 151% / 1.61 / −42% | 54% / 0.94 / −60% |
| Bot, schedule A | 92% / 1.45 / −41% | 86% / 1.41 / −41% | 108% / 1.54 / −36% | 40% / 0.92 / −41% |
| Bot, schedule B (one day later) | 38% / 1.09 / −46% | 57% / 1.29 / −46% | flat (stopped) | −7% / −0.43 / −46% |
| Schedule B, owner sends `/resume` a week later | 79% / 1.33 / −50% | 69% / 1.25 / −50% | 108% / 1.54 / −36% | 32% / 0.79 / −50% |
| Money split across both schedules | 76% / 1.43 / −42% | 74% / 1.42 / −42% | 81% / 1.45 / −31% | 26% / 0.78 / −42% |

By year:

| | 2020* | 2021 | 2022 | 2023 | 2024 | 2025 | 2026* |
|---|---|---|---|---|---|---|---|
| Signal alone | +431% | +262% | −28% | +35% | +48% | +251% | +66% |
| Bot, schedule A | +488% | +151% | −1% | +11% | +17% | +147% | +64% |
| Bot, schedule B | +326% | +196% | −31%, then stopped | 0 | 0 | 0 | 0 |

\* 2020 from April 3; 2026 to November 30.

Other facts about the bot:

- Its throttle halved the book for about 3 of the 6½ years.
- The "dust day" rule kept it flat on 17% of days.
- Trading costs were about 7% of equity a year. Funding earned it about 4% a year, mostly from
  shorting alts with expensive funding.

## How much the settings matter

Each cell is CAGR / Sharpe / worst drawdown, with the money split across every schedule offset unless
noted.

| Change | Apr 2020–Nov 2026 | 2022–2026 | Note |
|---|---|---|---|
| Rebalance every 3 days (`config.py` default) | 95% / 1.48 / −41% | 46% / 0.99 / −41% | 2022–2026 ranges from 27% to 50% across the three offsets |
| Rebalance daily | 86% / 1.41 / −45% | 38% / 0.90 / −45% | one schedule only |
| Costs 15 bps a side | 59% / 1.27 / −43% | 14% / 0.55 / −43% | schedule B's breaker fires in April 2022 |
| Costs 4 bps a side (maker fills) | 78% / 1.45 / −43% | 27% / 0.80 / −43% | |
| No positioning data (the bot's own fallback) | 83% / 1.38 / −40% | 30% / 0.78 / −40% | |
| No RIFT (`BLEND_ECHO=1.0`) | 60% / 1.19 / −46% | −2% / 0.14 / −46% | the breaker fires in late 2024 on both schedules |

## Each sleeve on its own

These are research-style runs, rebalanced daily, at the bot's sizing (40% volatility × 2):

| Sleeve | 2020–2024 Sharpe | 2025–2026 Sharpe | 2022–2026 Sharpe | Worst drawdown |
|---|---|---|---|---|
| Trend strength | 1.02 | 1.38 | **1.23** | −63% |
| Residual momentum | 0.61 | 1.05 | 0.03 | −95% (2022: −83%) |
| RIFT weekly momentum | −0.48 | 0.42 | −0.47 | −99.5% |

The positioning fade, at 1x and with data only from 2022 on, made −14% in 2022, +24% in 2023, +3% in
2024, −6% in 2025 and −22% in 2026. That is about nothing over 2023–2026, and a loss on the 2025–2026
data the authors held out. On its own it also trips the bot's dust rule: its weight is spread over
about 250 coins, so its 30 largest positions add up to less than 1.3x.

## Against the authors' claims

| Claim | Found here |
|---|---|
| Combined book Sharpe about 1.98 (`bot/README.md`) | about 1.4 (signal alone 1.39; bot 1.09–1.45 depending on the schedule) |
| "Positive every year" (`STRATEGY.md`, for the older trend-only v3) | 2022 lost money on both 2-day schedules of the shipped bot (−1% and −31%) |
| 2x research config saw a −62% drawdown (`bot/README.md`) | Signal alone −60%. The bot's throttle keeps it nearer −41% to −50%, but its own 45% breaker can then stop it for good |
| Positioning sleeve "lifts the blend's Sharpe through ~2.0" | It loses on its own. In the blend it raised 2025–2026 (1.37 → 1.61) and lowered 2020–2024 (1.38 → 1.30) |

## What this backtest does not cover

- **Intraday moves.** It uses daily closes. A coin can move 50% or more within a day, and with up to
  3x gross across alts, liquidation or a breaker hit inside a day is possible and not modelled.
- **Small accounts.** Exchange minimum order sizes (on Binance, up to 100 USDT for BTC and about 5 USDT
  for most coins) mean an account of a few hundred dollars cannot hold the 30-name book. It is run here with
  $10,000.
- **Positioning coverage.** Binance's public archive has positioning for only about 18 of 120 tradeable
  coins in 2022; it covers nearly all of them from 2023 on. Four coins with Chinese-character names
  have none.
- **The authors' own data.** Their price files are not in the package, so their numbers cannot be
  checked for survivorship bias. The data here includes every delisted perpetual.
- **Live execution.** Maker fills, downtime and restarts are not modelled. A breaker that fires stays
  latched until someone sends `/resume`.

## Reproduce

The scripts are in `tools/echobot-backtest/`.

1. Download Binance USDT-M 1h klines and funding from data.binance.vision:
   - `dl.py` downloads the klines and `dlf.py` the funding;
   - `panel.py` aligns them on one hourly grid.
2. Build daily bars with `daily.py PANEL FUNDING OUT`.
3. Download the positioning archive:
   - `need.py OUT ls/need.txt` lists the files needed;
   - `dl_ls.py ls/need.txt ls 1600` downloads them (resumable).
4. Copy the four research modules from the tarball into `lib/`, then run:
   - `python3 -I bt.py OUT lib --ls ls --every 2` prints all the tables above;
   - `chart.py` draws the picture.
