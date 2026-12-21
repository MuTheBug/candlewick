# Can the Forecast make money as a daily book? And does funding carry? (No, and not much)

**Short answer: neither beats the Echo trader, so nothing was added.** The Forecast's calls are a
little better than a coin flip, but its 4-bar trades lose to costs (see
[forecast-study.md](forecast-study.md)). A weak signal can still pay when it is spread over many
coins and held for days, as the Echo trader does with trend. So the Forecast was traded the same
way. It was traded alone and mixed into Echo. Funding carry was measured too: hold a coin and short
its perpetual by the same amount, then collect the funding.

## How it was judged

- **Data:** 678 Binance USDT-M perpetuals, delisted ones included, daily bars 2020-2026, with
  real funding. These are the same files as echobot 2.0's study. 7 bps were charged a side.
- **Forecast scores:** the improved daily model (the coin's own 58 readings plus BTC's, target the
  direction 4 bars ahead).
  - For choosing, the weights were fitted on 2020-2022 and judged on 2023.
  - For the test, they were fitted on 2020-2023 and judged once on 2024-2026, which played no part
    in fitting or choosing.
- **The book:** each day after the close:
  - coins that trade 20M+ USDT a day get their score × inverse volatility;
  - the strongest N are held, long or short;
  - the book is scaled to 80% yearly volatility, with at most 3× equity, exactly like Echo.
- **Mixed with Echo:** half of each book, scaled again to 80% volatility.

## Choosing (2023 only)

| book | CAGR | Sharpe | worst fall | correlation with Echo |
|---|---|---|---|---|
| Echo, as in the app | 117% | 1.31 | −44% | 1 |
| Forecast, strongest 8 | 98% | 1.22 | −43% | −0.15 |
| Forecast, strongest 16 | 128% | 1.38 | −49% | −0.12 |
| Forecast, all | 115% | 1.32 | −51% | −0.08 |
| **Forecast 16 + Echo, 50/50** | **176%** | **1.74** | **−26%** | 0.64 |
| Forecast all + Echo, 50/50 | 180% | 1.77 | −26% | 0.67 |

On 2023 the Forecast book earned about as much as Echo while moving independently of it. Mixing the
two looked like a large gain: a higher Sharpe and half the worst fall. Smoothing the weights over 3,
5 and 8 days gave one spike (16 names, Sharpe 1.71) among ordinary results, so the plain book was
kept. Frozen before the test: **Forecast strongest 16, not smoothed, 50/50 with Echo.**

## The test (2024-2026, once)

| book | CAGR | Sharpe | worst fall | on $200: average a day | worst month |
|---|---|---|---|---|---|
| **Echo, as in the app** | **146%** | **1.44** | **−54%** | **$0.71** | −$78 |
| Frozen: Forecast 16 + Echo, 50/50 | 58% | 0.97 | −73% | $0.47 | −$98 |
| Forecast 16 alone | −17% | 0.25 | −93% | $0.12 | −$123 |
| (other) Forecast 8 + Echo | 78% | 1.10 | −68% | $0.54 | −$100 |
| (other) Forecast all + Echo | 96% | 1.21 | −67% | $0.58 | −$94 |

- **The 2023 result did not last.** Alone, the Forecast book made +54% in 2024 and +10% in 2025,
  then lost 65% in 2026. Every mix was worse than Echo alone on return, Sharpe and worst fall.
- At 15 bps a side the mix made 13% a year against Echo's 108%.
- Using the Forecast only to trim Echo's positions that it disagrees with was also tried on 2023.
  It did not help there (Sharpe 1.31 at half strength, 1.14 at full), so it was not tested further.

## Funding carry

Funding carry means holding the coin, shorting its perpetual by the same amount, and collecting the
funding that leveraged longs pay. The rule was fixed in advance, with nothing fitted:

- each week, hold the 5 coins with the highest 7-day funding, while it is positive;
- trade 20M+ USDT a day;
- pay 10 bps on each leg of every change.

Net of costs, a year:

| | 2020 | 2021 | 2022 | 2023 | 2024 | 2025 | 2026 |
|---|---|---|---|---|---|---|---|
| top 5, 10 bps a leg | +13.7% | +41.2% | −11.5% | −4.1% | +25.8% | +2.1% | +11.3% |
| top 5, 20 bps a leg | +5.9% | +26.4% | −26.8% | −19.4% | +17.0% | −8.3% | +2.2% |

- In 2024-2026 it made 13% a year at 10 bps a leg: funding of 23% less costs of 10%. On a $200
  hedged account that is **about 7 cents a day**.
- It lost in 2022 and 2023, and its worst week lost 6%.
- This ignores two real problems:
  - many of the coins with the highest funding have no spot market to hold;
  - the gap between spot and perpetual prices can widen against the position.
- It is steadier than a directional book but earns far less, so it was not built.

## So

The Echo trader stays the most profitable thing tested in this project. On a 200 USDT account since
2022 it averaged about $0.63-0.71 a day, with losing days nearly as common as winning ones and a
worst month of −$78. Nothing measured here adds to it.

The scripts are in [`tools/forecast-book/`](../tools/forecast-book/). They need these inputs, under
one folder passed as the first argument:

- `echo/data/` holds echobot's daily pickles (`tools/echobot-backtest/daily.py`);
- `echo/r/rh.py` is [`echobot/research/studies/rh.py`](../echobot/research/studies/rh.py);
- `fc/f24.npz` holds the Forecast's daily readings;
- `fc/w4_val_sign_btc_htf.npz` and `fc/w_v2.npz` hold the model weights;
- `gain/panel/symbols.txt` is the coin list.

How to run them:

1. `scores.py` builds the score table.
2. `book.py SP val` chooses on 2023.
3. `test.py SP` runs the one test on 2024-2026.
4. `carry.py SP` measures funding carry.
