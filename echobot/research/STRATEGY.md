# echobot 2.0: how the strategy was found and tested

## The strategy in one paragraph

Each day after the 00:00 UTC close, hold the **8 USDT perpetuals with the strongest
volatility-adjusted trend**. Long the up-trends, short the down-trends, sized by inverse
volatility. Scale the book to an **80% annual volatility target**, with gross capped at 3x
equity. Trend strength is the mean over 7, 14, 28 and 56 days of
`tanh(2.5 × return / (30-day daily vol × √days))`. Size is strength × the mean inverse
volatility over 10, 15, 20 and 30 days, smoothed with 3, 5 and 8-day EMAs. Only coins with
60 days of history and a 30-day median volume of at least $20M are eligible. Code:
[`../bot/strategy.py`](../bot/strategy.py).

## Data and costs

- 678 Binance USDT-M perpetuals, hourly, January 2020 to November 2026, **delisted coins
  included**, built into daily bars. Real funding rates for every coin.
- Costs: 7 bps a side (5 fee + 2 slippage) on traded notional, drift-aware. Funding is
  charged on held notional (longs pay positive rates).
- About 155 coins are eligible on an average day at a $5M volume floor, from about 23 in
  2020 to 269 in 2025. Tokenized stocks and metals are excluded.

## Protocol

- **Choices were made on April 2020 to December 2024 only**, looking at the whole span
  and at 2022-2024 on its own. The later period has a broad universe and matters most
  for today.
- **2025-2026 was held out** and checked once, after the strategy was frozen.
- Disclosure: before this work I had backtested echobot 1.1.1, so I had already seen
  how its sleeves did in 2025-2026. In particular, its trend sleeve was strong in 2025.
  That knowledge could have leaked into choices. The defence is that each choice below
  follows from the 2020-2024 numbers alone, and the frozen candidate's 2025-2026 Sharpe
  (1.36) matches its 2022-2024 Sharpe (1.37).

## What was tested (2020-2024 only)

Sharpe ratios are shown as 2020-04..2021 | 2022-2024, at 7 bps with real funding,
unless noted.

**Starting point.** echobot 1.1.1's trend sleeve (15-90 day lookbacks, 10 names, 5-15 day
smoothing) gave 1.32 over 2020-2024 and 0.82 in 2022-2024.

**Trend speed × number of names** (`studies/e2.py`):

| lookbacks | top 3 | top 5 | top 8 | top 10 | top 15 |
|---|---|---|---|---|---|
| 3-24 days | 2.04 \| 1.06 | 2.22 \| 0.73 | 2.15 \| 0.58 | 2.20 \| 0.57 | 1.91 \| 0.59 |
| 5-40 | 2.93 \| 1.05 | 2.61 \| 1.08 | 2.50 \| 0.97 | 2.36 \| 0.88 | 1.95 \| 0.70 |
| **7-56** | 2.63 \| 1.41 | 2.70 \| 1.38 | **2.44 \| 1.38** | 2.47 \| 1.12 | 2.13 \| 1.03 |
| 10-80 | 2.04 \| 1.34 | 1.99 \| 1.26 | 1.92 \| 1.03 | 2.06 \| 0.92 | 1.89 \| 0.80 |
| 15-90 | 2.02 \| 1.39 | 2.11 \| 1.21 | 2.13 \| 1.06 | 2.15 \| 1.03 | 1.95 \| 0.72 |

7-56 days with 3-8 names is a plateau, not a single peak. I chose 8 names for breadth.

**Signal details** (`e3.py`, `e7.py`, `e8.py`):
- Smoothing 3/5/8 days: best. No smoothing doubles turnover and drops 2022-24 to 0.8-1.1.
- k = 2-3 are equal; 2.5 was used.
- Inverse-vol sizing is essential: without it, 2022-24 falls from 1.37 to 0.58. A single
  15-day window was a spike (1.41, with 1.06-1.33 next to it). The mean over 10/15/20/30
  days gives 1.37 with no spike, so the ensemble was used.
- A volume floor anywhere from $5M to $50M gives the same result. $20M was used for
  capacity and slippage.

**Add-on sleeves** (`e4.py`, `e9.py`): each was vol-targeted and blended with the trend
book.

| sleeve alone | 20-21 | 22-24 | blended with trend, 22-24 |
|---|---|---|---|
| trend (new) | 2.32 | 1.35 | — |
| residual momentum (1.1.1 sleeve B) | 2.13 | −1.21 | worse (0.99 at 20%) |
| crowd positioning fade (1.1.1 sleeve C) | 0.22 | 0.58 | +0.06 at 20% (below the 0.10 bar set in advance) |
| RIFT weekly momentum | 1.03 | −0.51 | worse (1.07 at 20%) |
| funding carry | 0.10 | 0.25 | no gain |

All four were dropped. The bot no longer needs the positioning feed.

**Cadence and intraday** (`e5.py`, `e6*.py`):
- Daily rebalance beats every 2 or 3 days (1.26 vs 1.20 vs 1.16 in 22-24, tranched).
- Rebuilding the signal on 4-hour bars and rebalancing every 4 or 12 hours was worse.
  The edge needs volatility measured on daily returns: with 4-hour-return volatility,
  2022-24 Sharpe was about 0.6, against 1.1 with daily volatility on the same bars. The
  time of day of a daily rebalance does not matter (00:00 vs 12:00 UTC: 1.11 vs 1.14).

**Risk overlays** (`e5.py`, `e10.py`, `e11.py`, `netcap.py`), 2020-2024 CAGR / maxDD:

| overlay | CAGR | maxDD | Sharpe |
|---|---|---|---|
| none (80% vol target, gross cap 3) | 213% | −54% | 1.71 |
| drawdown scaling, 1 + DD/1.0, floor 0.5 | 131% | −45% | 1.53 |
| drawdown scaling, 1 + DD/0.8, floor 0.3 | 99% | −43% | 1.38 |
| halve longs when BTC < 100-day average | 163% | −65% | — |
| net exposure capped at 2x | 184% | −53% | 1.64 |
| net exposure capped at 1x | 129% | −50% | 1.55 |

None was used: each cut profit far more than drawdown. The **vol target is the risk
dial** instead.

| vol target × gross cap | 2020-24 CAGR | maxDD | 2022-24 CAGR |
|---|---|---|---|
| 60%, 3x | 151% | −46% | 99% |
| **80%, 3x** | **213%** | **−54%** | **130%** |
| 100%, 3x | 248% | −62% | 131% |
| 120%, 4x | 300% | −71% | 149% |

## The out-of-sample check (run once)

Frozen strategy, daily rebalance, research simulator (`studies/final.py`):

| | 2020-04..2024 | 2022-2024 | **2025-2026 (held out)** | 2022-2026 |
|---|---|---|---|---|
| 4 bps | 230% / 1.77 / −53% | 145% / 1.44 / −53% | 142% / 1.44 / −52% | 143% / 1.44 / −53% |
| **7 bps** | 213% / 1.71 / −54% | 130% / 1.37 / −54% | **126% / 1.36 / −54%** | 128% / 1.37 / −54% |
| 15 bps | 171% / 1.55 / −56% | 94% / 1.18 / −56% | 91% / 1.17 / −57% | 93% / 1.17 / −57% |

The held-out Sharpe matched 2022-2024. In 2025-2026 most of the profit came from the
short side (gross P&L: shorts +216%, longs +59%).

## The bot as it trades

`backtest_bot.py` replays the bot with its own code: targets from `bot/strategy.py`,
coins with no bar that day dropped, delisted coins settled at their last close, a 10%
no-churn band, a $5 minimum order, 7 bps a side, real funding. Sampled dates showed
that the live path (the last 300 bars, only coins listed that day) gives the same
targets as full history, within 0.002. Results (CAGR / Sharpe / worst drawdown):

| target vol | Apr 2020-Nov 2026 | 2020-04..2024 | 2025-2026 | 2022-2026 |
|---|---|---|---|---|
| 40% | 85% / 1.59 / −33% | 94% / 1.68 / −33% | 65% / 1.35 / −29% | 65% / 1.34 / −33% |
| 60% | 134% / 1.59 / −45% | 151% / 1.69 / −45% | 97% / 1.35 / −42% | 97% / 1.34 / −45% |
| **80% (default)** | **182% / 1.61 / −54%** | 210% / 1.71 / −53% | 124% / 1.35 / −54% | 125% / 1.36 / −54% |
| 100% | 212% / 1.59 / −63% | 244% / 1.68 / −63% | 144% / 1.37 / −62% | 133% / 1.32 / −63% |

**2.0.2:** a frozen price (a delisted coin) no longer gets a huge inverse-vol weight from
a rounding residue in pandas' rolling std. With that fix the default made 181% / 1.60 / −54%
over Apr 2020-Nov 2026, 208% / 1.70 / −53% on 2020-04..2024, the same 124% / 1.35 / −54%
on 2025-2026, and 124% / 1.35 / −54% on 2022-2026; 2022 became +83%. The other rows were
measured before the fix.

Default by year (before the 2.0.2 fix): 2020 +46% (from 29 Feb), 2021 +641%, 2022 +90%, 2023 +118%, 2024 +181%,
2025 +36%, 2026 +242% (to 30 Nov). Since 2022, the median month was +9.3%, 35 of 59
months were up, and the worst month was −31%. Turnover is 0.50 of equity a day; costs
are 12.7%/yr and funding paid is 10.4%/yr, both already in the numbers.

Other bot settings in the replay:
- Costs at 4 / 15 bps: 2022-2026 CAGR 139% / 92%.
- Band 0 / 0.05 / 0.25: same Sharpe (1.71 in 2020-2024).
- Account size $300 / $1,000 / $10,000 with a $5 minimum: same results.
- **Every 2 days:** 2025-2026 fell to 30% / 0.73.
- **The old rules (45% breaker + 25% throttle):** the breaker fires on 13 March 2020 at
  −63% and the bot stays flat: −6%/yr.

**The worst day.** The bot's first weeks fell in the March 2020 crash, when only 6 coins
were eligible. It was short 3x into the 13 March rebound and lost 63% that day, so the
full-period worst drawdown from 29 February is −75%. After April 2020, the worst days
were −23%, −22% and −20%.

**One-year odds.** A block bootstrap (30-day blocks, 5,000 paths) of the replay's daily
returns since 2022:

| target vol | median year | 10th pct | 90th pct | P(loss) | P(−50% drawdown) | P(−80%) |
|---|---|---|---|---|---|---|
| 40% | +56% | −9% | +174% | 14% | 2% | 0% |
| 60% | +84% | −17% | +318% | 16% | 19% | 0% |
| 80% | +113% | −22% | +487% | 17% | 41% | 0.7% |
| 100% | +108% | −38% | +634% | 22% | 66% | 3.6% |

80% is close to the growth-maximizing level: going higher adds drawdown, not growth.

## Compared with echobot 1.1.1

Same data, each bot replayed with its own rules (1.1.1 numbers from
`docs/echobot-backtest.md` in the candlewick repo):

| | Apr 2020-Nov 2026 | 2025-2026 | 2022-2026 |
|---|---|---|---|
| 1.1.1, luckier schedule | 92% / 1.45 / −41% | 108% / 1.54 / −36% | 40% / 0.92 / −41% |
| 1.1.1, money split over both schedules | 76% / 1.43 / −42% | 81% / 1.45 / −31% | 26% / 0.78 / −42% |
| **2.0 at 40%** | 85% / 1.59 / −33% | 65% / 1.35 / −29% | 65% / 1.34 / −33% |
| **2.0 at 80% (default)** | 182% / 1.61 / −54% | 124% / 1.35 / −54% | 125% / 1.36 / −54% |

2.0 is far stronger from 2022 on, and it no longer depends on which day it starts. In
2025-2026 alone, 1.1.1 had the higher Sharpe; its 2025 was its best year.

## A $200 account

On $200, BTC's minimum order (about $100 on Binance) is too big to size, so the bot skips
any coin whose smallest order is above 10% of equity and holds the next-best coin instead
(`MAX_LOT_PCT`). The replay ran at $200 with a $5 minimum order. Each column is the share
of start days since 2022 where the account made at least $2 over that span
(`studies/usd200.py`):

| setting | avg $/day, 1st month | 1 day | 1 week | 1 month | 3 months | 1 year | median after 1 year |
|---|---|---|---|---|---|---|---|
| 80%, all coins | $0.63 | 38% | 47% | 55% | 68% | 94% | $380 |
| **80%, BTC skipped (what $200 gets)** | **$0.59** | 38% | 47% | 54% | 66% | 91% | $342 |
| 80%, BTC skipped, with the 2.0.2 fix | $0.58 | 38% | 46% | 54% | 66% | 91% | $337 |
| 80%, BTC/ETH/SOL/BNB skipped (stress) | $0.47 | 38% | 46% | 53% | 63% | 81% | $320 |
| 60%, BTC skipped | $0.44 | 35% | 46% | 54% | 67% | 91% | $316 |
| 100%, BTC skipped | $0.69 | 40% | 47% | 53% | 65% | 90% | $360 |

A day loses at least $2 37% of the time. The worst day was −$49 and the worst month −$75.
Making $2 *every day* (1% a day, over 3,000% a year) is not something this or any tested
strategy does.

**Can more risk make $2 a day from $200?** (`studies/daily2.py`, since 2022, BTC skipped)

| target vol × gross cap | avg $/day at $200 | days ≥ +$2 | yearly growth | worst drop | $200 became |
|---|---|---|---|---|---|
| **80% × 3 (default)** | $0.63 | 38% | 115% | −57% | $8,642 |
| 120% × 4 | $0.92 | 42% | 133% | −72% | $12,800 |
| 160% × 6 | $1.26 | 44% | 110% | −87% | $7,691 |
| 240% × 8 | $1.82 | 45% | −7% | −99% | $142 |
| 320% × 10 | $2.37 | 47% | −82% | −100% | wiped out, April 2023 |

The only setting that averages $2 a day from $200 wipes the account out. Above roughly
120% the swings eat the gains. What gets to $2 a day is the balance: at the default's
average of about 0.3% a day, $2 a day means roughly $650-700 in the account. At the
replay's pace, $200 grew to that in about a year and a half; adding money gets there sooner.

## Caveats

- **Not a guarantee.** This is one 7-year sample of a young market, mostly bullish
  trends with violent reversals. Trend following has long losing stretches. 2025 made
  only 36% at the default and had a −54% drawdown.
- **Intraday moves are not modelled.** The simulation marks positions at daily closes.
  If every leg hit its worst intraday price at once, the worst day after April 2020 would
  be about −41% at the default. That is not a liquidation at 3x gross, but stops or
  exchange risk limits on a smaller account could make it worse.
- **Capacity:** 8 positions in coins trading at least $20M a day. Large accounts will
  see more slippage than 7 bps.
- **Exchange minimums:** some coins have minimum orders above $5 (around $100 for BTC on
  Binance). 2.0.1 skips such coins on small accounts; the replay approximates this by
  skipping BTC, since historical lot sizes are not in the data.
- **Funding** cost about 10%/yr of equity in the replay; it varies with market regime.

## Reproduce

1. Build the data with `data_tools/` (in the tarball; `tools/echobot-backtest/` in the candlewick repo): `dl.py`
   (hourly klines), `dlf.py` (funding), `panel.py`, then `daily.py`. This gives
   `c/qv/funding/h/l/o.pkl`.
2. `python3 backtest_bot.py --data <folder>` replays the bot. Add `--target-vol 0.4`,
   `--cost 15`, `--every 2` or `--breaker 0.45 --trail 0.25` for the variants above.
3. The studies are in `studies/`; see `studies/README.md`.
