# echobot 2.0: rebuilt for profit, tested out of sample

[The backtest of echobot 1.1.1](echobot-backtest.md) found one real edge, its trend
sleeve, under three sleeves that didn't hold up. It also found bot rules that made the
result depend on which day it started. echobot 2.0 is a rewrite around what worked. The
code is in [`echobot/`](../echobot/); the full research log is
[`echobot/research/STRATEGY.md`](../echobot/research/STRATEGY.md). Candlewick runs the same
strategy as its **Echo trader** (a C++ port that matches the Python code to 1e-12), on a budget
of its own: 200 USDT by default.

![echobot 2.0 at its default grows 589x from the first trade in February 2020 to November 2026, 2.0 at 40% target volatility 47x, and 1.1.1 on its luckier schedule 77x; 2.0 lost 63% on 13 March 2020](echobot-2-equity.png)

## The strategy

Each day after the 00:00 UTC close:

- **Universe:** USDT perpetuals with 60 days of history and at least $20M of daily volume.
- **Signal:** trend strength over 7, 14, 28 and 56 days, each return scaled by its
  volatility.
- **Book:** the 8 strongest coins, long the up-trends and short the down-trends, sized by
  inverse volatility.
- **Risk:** the book is scaled to 80% annual volatility, with gross capped at 3x equity.

There is no drawdown breaker, no 2-day schedule and no residual, positioning or RIFT
sleeve. Each of those was tested and lost money or added nothing.

## How it was chosen

- Every choice was made on **April 2020 to December 2024** data only, looking separately
  at 2022-2024, when the universe was broad.
- **2025-2026 was held out** and run once on the frozen strategy.
- Choices were taken from plateaus, not peaks. For example, 7-56 day lookbacks with 3-8
  names all score alike. Where one setting was a lone spike (a single 15-day volatility
  window), it was replaced with an average of 10, 15, 20 and 30 days.
- I had seen 1.1.1's 2025-2026 results before starting, which is a possible leak. The
  check is that 2.0's held-out Sharpe (1.36) matches its 2022-2024 Sharpe (1.37).

## Results

Bot replay with the bot's own code and rules: daily rebalance, 10% band, $5 minimum
order, delisted coins settled at their last close, 7 bps a side, real funding. Each cell
is CAGR / Sharpe / worst drawdown.

| | Apr 2020-Nov 2026 | 2020-2024 | **2025-2026 (held out)** | 2022-2026 |
|---|---|---|---|---|
| **2.0 default (80% vol)** | 182% / 1.61 / −54% | 210% / 1.71 / −53% | **124% / 1.35 / −54%** | 125% / 1.36 / −54% |
| 2.0 at 60% vol | 134% / 1.59 / −45% | 151% / 1.69 / −45% | 97% / 1.35 / −42% | 97% / 1.34 / −45% |
| 2.0 at 40% vol | 85% / 1.59 / −33% | 94% / 1.68 / −33% | 65% / 1.35 / −29% | 65% / 1.34 / −33% |
| 1.1.1, luckier schedule | 92% / 1.45 / −41% | 86% / 1.41 / −41% | 108% / 1.54 / −36% | 40% / 0.92 / −41% |
| 1.1.1, split over both schedules | 76% / 1.43 / −42% | 74% / 1.42 / −42% | 81% / 1.45 / −31% | 26% / 0.78 / −42% |

echobot 2.0.2 fixed one bug in the sizing: a delisted coin whose price froze could get a
huge weight, because pandas' rolling std leaves a 3e-9 residue instead of zero. With the
fix the default made 181% / 1.60 / −54% from April 2020, 208% / 1.70 / −53% on 2020-2024
and the same 124% / 1.35 / −54% on the held-out 2025-2026. Only 2022 changed (+83%
instead of +90%). The rows above were measured before the fix.

- **By year** (default): 2020 +46%, 2021 +641%, 2022 +90%, 2023 +118%, 2024 +181%,
  2025 +36%, 2026 +242% (to 30 November).
- **Costs:** at 4 / 15 bps a side, 2022-2026 is 139% / 92% a year.
- **Account size:** $300, $1,000 and $10,000 give the same results with a $5 minimum
  order.
- **Things that would break it:**
  - Rebalancing every 2 days: 2025-2026 falls to 30% a year.
  - The old 45% breaker: it fires on 13 March 2020 and the bot stays flat, −6% a year.

## The risks, plainly

- **The worst day was −63%.** On 13 March 2020, in the bot's second week, only 6 coins
  were eligible. The bot was short 3x into the COVID rebound. After April 2020 the worst
  days were −23%, −22% and −20%.
- **Drawdowns are deep.** The worst was −54% at the default, and −75% counting March 2020.
- **One-year odds**, from a block bootstrap of the replay's returns since 2022:

| target vol | median year | 1 year in 10 is below | P(−50% drawdown in a year) |
|---|---|---|---|
| 40% | +56% | −9% | 2% |
| 60% | +84% | −17% | 19% |
| **80% (default)** | +113% | −22% | 41% |
| 100% | +108% | −38% | 66% |

  80% is near the most growth this strategy offers. Above it, risk rises and the median
  year falls.
- **Not modelled:** intraday moves (at the default, every leg at its worst intraday price
  at once would be about −41% on the worst day), exchange minimums above $5, and slippage
  above 7 bps on large accounts.
- **2025-2026 alone:** 1.1.1 had the higher Sharpe (1.45-1.54 vs 1.35). 2.0's advantage
  comes from 2022-2024 and from not depending on its start day.

No backtest guarantees future profit. Start on testnet in dry-run, then small.

## What a $200 account can expect (2.0.1)

On $200 some coins can't be sized: BTC's smallest order is about $100 on Binance. 2.0.1
skips any coin whose minimum order is above 10% of equity and holds the next-best coin
instead. Replay at $200 with BTC skipped, from every start day since 2022:

| over | 1 day | 1 week | 1 month | 3 months | 1 year |
|---|---|---|---|---|---|
| chance of at least +$2 | 38% | 47% | 54% | 66% | 91% |

- **Average:** about $0.60 a day at first, growing with the balance. The median balance
  after a year was about $340.
- **Losses:** a day loses at least $2 37% of the time. The worst day was −$49 and the worst
  month −$75.
- **$2 a day on average** from $200 needs about 10x leverage, which wiped the account out in
  April 2023 in the replay. 8x averaged $1.82 a day and still turned $200 into $142. The
  default made $200 into $8,642 over 2022-2026.
- **What gets you to $2 a day is the balance:** at the default's average of about 0.3% a day,
  that means roughly $650-700. At the replay's pace $200 grew to that in about 18 months.

## Daily earnings and the profit lock (Candlewick 0.16.0)

The question was whether the Echo trader can earn every day, and whether more of its profit can be
kept. In the replay at $200 since 2022 it lost money on **half of all days**, half of all weeks
and 4 months in 10, whatever the setting. No setting tested changes that, so it cannot be made to
earn daily. Retuning the strategy for more profit was not tried again: every year of data has
been looked at, so new settings would only fit the past.

What can change is how much of the profit is kept. Candlewick's Echo trader has a **profit lock**
(off by default). At each daily rebalance, before sizing, a share of its trading money above a
mark is set aside and never traded again:

- the mark starts at the budget;
- **All** sets aside everything above it, so the book keeps trading the budget;
- **Half** sets aside half of each new profit, and the mark rises by the half it keeps.

On a real Bybit account it can also move what it sets aside to the Funding wallet, where no order
can use it. The replay, with the bot's own rules, 7 bps a side and real funding:

| from $200, 2022-01-01 to 2026-11-30 | end total | of it set aside | worst fall of the total |
|---|---|---|---|
| Off (everything keeps trading) | $10,711 | $0 | −54% |
| Half of each new profit | $2,863 | $1,344 | −37% |
| All profit above $200 | $1,047 | $850 | −25% |

From 2024-01-01 the three ended at $2,569, $1,290 and $747, with worst falls of −54%, −39% and
−27%.

Over 477 one-year windows starting from 2022:

| | median after a year | 1 year in 10 below | below $200 after a year | median set aside |
|---|---|---|---|---|
| Off | $378 | $225 | 6.3% | $0 |
| Half | $361 | $240 | 5.0% | $119 |
| All | $345 | $249 | 2.9% | $191 |

- Locking gives up most of the long-run growth, because compounding is where the big numbers
  came from.
- In return the money it set aside cannot be lost, and falls are shallower.
- Profit was set aside on about 1 day in 20: after a losing day the book first has to climb back
  above its mark.
- With All, the replay averaged about $0.47 a day on $200, in uneven steps.

At 4 bps a side instead of 7 (limit orders), the median year would be about $25 better on $200.
That was not built: the paper simulator cannot test how limit orders fill, and a mistake there
would trade real money.

The scripts are `echobot/research/studies/lock_windows.py`, `lock_paths.py` and `lock_days.py`.

## A safety bug in 1.1.1, fixed in 2.0

The 1.1.1 `.env` loader kept inline comments as part of each value. With the shipped
`.env.example`, `DRY_RUN=true   # …` and `BINANCE_TESTNET=true   # …` loaded as **false**,
so the bot traded **live on mainnet** as soon as keys were filled in. Numeric lines with
comments fell back to their defaults: 1.1.1 really rebalanced every 3 days, not 2. 2.0
strips inline comments, keeps the safe default for any unclear boolean, and tests that
the example loads as dry-run + testnet. On a 1.1.1 install, `/status` shows `MAINNET` and
no `DRY-RUN` flag if you were affected.

## Reproduce

```bash
# data: tools/echobot-backtest/ (dl.py, dlf.py, panel.py, daily.py) → daily c/qv/funding pickles
cd echobot/research
python3 backtest_bot.py --data <folder>                  # default bot
python3 backtest_bot.py --data <folder> --target-vol 0.4 # or --cost 15, --every 2, --breaker 0.45 --trail 0.25
cd ../bot && python3 run.py --selftest                   # offline tests
```
