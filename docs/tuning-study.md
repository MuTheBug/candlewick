# Tuning every strategy: what holds up when the choice itself is tested

The request was to fix, tune and loop over all the strategies and indicators until one
performs well. Tuning until a backtest looks good proves nothing: with 122 strategies, 3 bar
lengths and 661 coins, something always looks good by luck. So this study tests **the tuning
loop itself**, walk-forward. Each month it picks strategies from earlier months only, then
trades the month after. Only those later months count.

Short answer:

- **Picking the past winner does not work.** That includes picking each coin's best strategy,
  which is what the Auto Trader's scan did. Of 544 ways of choosing, the one that did best on
  2022-23 made **−0.004R a trade on 2024-26**. How well a way of choosing did on 2022-23 said
  almost nothing about how it did later (rank correlation +0.10).
- **One group held up: the trend rules.** These are EMA crosses, Supertrend flips, Donchian
  breakouts and the Turtle systems, 55 rules. On 4h and daily bars they made money in 2020-23
  and in 2024-26, without being chosen on either. On the 20 most traded coins, 4h bars had no
  losing year from 2020 to 2026, and daily bars were up in 6 of 7 years.
- **The edge is small:** +0.05 to +0.14R a trade, with a monthly t below 2 in the test half. It
  is not a great strategy. It is the best the library has, and it is better than what the scan
  did before.
- **The app now searches only the trend rules by default** (0.20.0, "Trend rules only", on 4h and
  daily candles). The old search is one switch away.
- **The Echo trader is still the strongest thing measured in this project:** 124% a year on
  held-out 2025-26, with a −54% worst drawdown ([echobot-2-study.md](echobot-2-study.md)).
  This study found nothing in the strategy library that comes close.

## Data and harness

- **Data:** 1h candles of 678 Binance USDT-M perpetuals, 2020-01 to 2026-12, with delisted coins kept.
  A coin counts in a month only while it is liquid: more than 600M USDT traded over the 720
  hours before the entry. 661 coins pass at some point.
- **Harness:** [`tools/tuning-study/library_scan.cpp`](../tools/tuning-study/library_scan.cpp)
  runs every library strategy with the app's own backtest engine (`bt::run`). That covers all
  122 one-unit strategies; the 4-unit Turtle is left out because it is backtest-only. Each one
  runs on every coin on daily, 4h and 1h bars (resampled from 1h).
  - Costs as in the app: 0.055% fee, 0.02% slippage, and extra slippage on stops in fast markets.
  - Funding is not counted.
  - Every trade is recorded in the month it opened, by coin and strategy: count, R capped to
    [−3, +10], R², the long trades and the wins.
- **Size of the run:** about 15 million trades. It takes about 2 minutes on 4 cores.

## 1. The whole library, unchosen

Every strategy on every coin, R a trade (monthly t):

| bars | 2022-23 | 2024-26 | longs / shorts, 2024-26 |
|---|---|---|---|
| daily | +0.019 (+0.3) | +0.023 (+0.6) | −0.17 / +0.30 |
| 4h | −0.001 (−0.0) | −0.007 (−0.3) | −0.11 / +0.10 |
| 1h | −0.065 (−4.0) | −0.044 (−4.6) | −0.12 / +0.04 |

- **1h:** costs eat everything, and only 20-26% of the strategies made money there in either half.
- **Daily and 4h:** the rules mostly bet on direction. On daily bars, longs made money in 2020
  (+0.40R) and 2021 (+0.22R). Shorts made money in 2022 (+0.30R) and 2025 (+0.28R).
- **Market filter:** filtering by Bitcoin's 200-day average (longs above it, shorts below it)
  made things worse in 2024-26: −0.20R on daily, −0.11R on 4h.

## 2. The tuning loop, walk-forward

[`walkforward.py`](../tools/tuning-study/walkforward.py) tries 544 ways of choosing. Each month
it reads only months that are at least one month old, so no trade still open is read. It then
trades the month after.

**What it chooses:**

- **global:** a strategy on every coin (the best 1, 3 or 10).
- **global_side:** a strategy's longs or shorts on every coin.
- **pair:** a strategy on one coin (the best 10, 50 or 200 pairs).
- **coinbest:** each coin's single best strategy.
- **scan:** as the Auto Trader's scan. Each coin's best strategy on a development window, kept
  only if it also made money on the holdout after it (the last fifth of the window).

**How it ranks:** by R a trade, t over trades, or t over months. It looks back 6, 12, 24 or 36
months, on daily, 4h, 1h or all three bar lengths together.

**How it was judged:** every procedure was fixed before any result was seen. Stage A
(2022-01..2023-12) chooses the procedure; stage B (2024-01..2026-11) is read once.

| family (median of its procedures) | 2022-23 R / t | 2024-26 R / t | best 2024-26 t |
|---|---|---|---|
| scan, daily | −0.113 / −1.16 | **−0.050 / −0.47** | +1.39 |
| scan, 4h | +0.044 / +1.16 | **−0.026 / −0.34** | +1.11 |
| scan, 1h | −0.020 / −0.49 | +0.009 / +0.27 | +1.28 |
| coinbest, daily | −0.020 / −0.31 | −0.076 / −1.29 | +1.10 |
| coinbest, 1h | −0.025 / −0.89 | −0.014 / −0.87 | +0.26 |
| pair, daily | +0.046 / +0.42 | −0.056 / −0.45 | +1.18 |
| global, 4h | +0.038 / +0.76 | +0.042 / +1.16 | +1.85 |
| global_side, 4h | +0.038 / +0.33 | +0.074 / +0.86 | +2.29 |

- **Best on stage A:** the top daily strategy by t over the last 24 months scored t +3.57 on
  2022-23. On 2024-26 it made **−0.004R a trade (t −0.04)**.
- **Across all 544 procedures:** the median stage B t is +0.32. Only 3% are above t 2, which is
  about what chance gives. The rank correlation between stage A and stage B is +0.10.
- **Where it looks better:** the global families on 4h do look a little better. That is
  because they leaned on 4h trend rules and on shorts in a falling market.

## 3. What held up: the trend rules

The trend rules are fixed by what they do, not by their results: entries that buy strength
and sell weakness with no other filter. They are the 26 EMA crosses, 12 Supertrend flips, 14
Donchian breakouts and the 3 one-unit Turtle systems. In the app,
`bt::isTrendRule` / `bt::trendStrategies` define them, and
[`trend_family.py`](../tools/tuning-study/trend_family.py) measures them.

All coins, R a trade (share of the 55 rules that made money that year):

| bars | 2020 | 2021 | 2022 | 2023 | 2024 | 2025 | 2026 | 2020-26 |
|---|---|---|---|---|---|---|---|---|
| daily | −0.01 (42%) | +0.14 (93%) | +0.15 (96%) | +0.06 (73%) | +0.09 (78%) | +0.11 (78%) | +0.12 (95%) | +0.104 (t +1.7) |
| 4h | +0.09 (82%) | −0.01 (47%) | +0.12 (96%) | −0.04 (35%) | +0.06 (84%) | +0.02 (73%) | −0.01 (51%) | +0.027 (t +0.95) |
| 1h | +0.00 | −0.01 | +0.01 | −0.10 | +0.00 | −0.00 | −0.06 | −0.023 |

The other 67 rules, on daily bars: −0.033R a trade on 2020-23 and −0.032R on 2024-26.

### On the 20 most traded coins

[`liquid.py`](../tools/tuning-study/liquid.py) ranks the coins each month by the volume of the
30 days before it. The 20 most traded coins are what the Auto Trader scans by default.

| trend rules | 2020 | 2021 | 2022 | 2023 | 2024 | 2025 | 2026 | 2020-23 | 2024-26 |
|---|---|---|---|---|---|---|---|---|---|
| daily, top 20 | +0.05 | +0.17 | +0.09 | +0.07 | **−0.07** | +0.23 | +0.32 | +0.102 (t +1.1) | +0.144 (t +1.5) |
| 4h, top 20 | +0.09 | +0.06 | +0.14 | +0.05 | +0.05 | +0.08 | +0.00 | +0.082 (t +2.4) | +0.047 (t +0.9) |
| 4h, top 10 | +0.12 | +0.08 | +0.13 | +0.06 | +0.04 | +0.07 | +0.05 | +0.096 (t +2.4) | +0.053 (t +0.8) |

### Choosing within the trend rules

On the top 20, each coin's best trend rule (walk-forward, as above) does about as well as
taking every trend rule without choosing:

- **4h:** the scan-like choosing made +0.04 to +0.18R a trade on 2024-26 in all 6 variants.
  No choosing made +0.047R.
- **Daily:** the scan-like choosing was mixed (−0.24 to +0.32R), on few trades.
- **Choosing over everything on 4h** made −0.09 to +0.08R.

So the trend rules carry the gain, and the choosing adds little. The scan keeps its choosing,
because each pair trades one rule at a time.

## Limits

- **The group was seen in the data before it was named.** It was spotted by looking at both
  halves. It is also what published research on crypto reports (time-series momentum). Its
  steadiness year by year is the better evidence, but it is not a clean held-out test.
- **It follows the trend either way.** Longs made the money in 2020-21 and shorts in 2024-26.
  A long sideways market with sharp reversals would hurt it.
- **Small edge, little money.** With 3 pairs on 4h bars, about 7 trades a month × 0.05-0.09R is
  roughly 0.4-0.7R a month. At 1% risk a trade, that is about 5-8% a year before funding, with
  long flat stretches. Daily bars trade about 6 times less often.
- **The scan was copied, not rerun.** The walk-forward copies its development / holdout step
  but not its luck bar or its nudged-settings check. Those only remove candidates, so they
  cannot make picking past winners pay. The Heikin-Ashi, Renko, volume, pulse and chart-call
  searches were not walked forward at all. They add more of the same choosing.
- **Funding is not counted.**

## What changed in the app (0.20.0)

- **Auto Trader setting "Trend rules only", on by default:**
  - The scan tests only the 55 trend rules, on 4h and daily candles, each pair on its better
    one.
  - The bar types, the signal charts' calls and the AI's own strategies are not searched.
  - The AI can still review the pairs with the news.
- **Older settings:** settings saved before 0.20.0 get the trend rules too.
- **Switching it off:** this restores the old search (every strategy, 30m-12h, every bar type and
  chart call), with a warning on Android. In the terminal, use `--all-rules`.
- **VPS:** a server older than 0.20.0 keeps the old search. The Android screen says so, with the
  update command.

## Reproduce

See [tools/tuning-study/README.md](../tools/tuning-study/README.md): the harness, then
`walkforward.py`, `trend_family.py` and `liquid.py`.
