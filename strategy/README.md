# Daily long/short perp book for Bybit

**Thesis**: coins whose funding is high and whose price is weak in its range underperform coins with the opposite, because
leveraged longs overpay to hold them; a slower trend sleeve covers the regimes where that spread is quiet.

This is a fifth of what the Android app and its server trade (`src/auto/flow.*`). The larger part since 0.25.0 is [a learned engine that decides every hour](#the-engine-in-the-app-since-0250) (`src/auto/learned.*`).

## Rules
- **Universe**: Bybit's most traded USDT perps (30-day median turnover >= $10M, 30+ days old). No stocks, metals or stablecoins.
- **Signal** (daily, 00:00 UTC): cross-sectional ranks of funding, its change, momentum, momentum left after BTC's, distance from high and low, volatility and close position in the range, plus a multi-horizon trend sleeve. Average of 50 settings (`bybit_configs.json`). Uses only what Bybit publishes: 4h candles and funding.
- **Trade**: once a day at 01:00 UTC, only when a position is more than 20% off target. No stops.
- **Sizing**: 40% volatility target, gross <= 3x, any coin <= 25%, any alt short <= 5% (Normal risk; see the levels below).
- **Costs in every number**: 5.5 bps taker fee, 1-50 bps slippage by liquidity, actual funding.

## Results (net)
| | Sharpe | CAGR | Max DD |
|---|---|---|---|
| Train 2020-07..2023-12 | 2.60 | 144% | -20% |
| Validation 2024 | 2.48 | 126% | -25% |
| **Holdout 2025-01..2026-11** | **1.83** | **82%** | **-26%** |
| Holdout at 2x costs | 1.60 | 67% | -27% |

2025: 120%, Sharpe 2.56. 2026 to November: 48% a year, Sharpe 1.19. Worst day -13.6%.

| Holdout by account size, before the rounding below | Sharpe | CAGR | Max DD |
|---|---|---|---|
| $100 | 1.28 | 40% | -21% |
| $200 | 1.38 | 53% | -29% |
| $500 | 1.72 | 73% | -26% |
| $2,000 | 1.83 | 82% | -26% |

Risk levels in the app (`risk_levels.py`). Up to Normal the caps stay; above it they grow with the risk, because
with fixed caps 60% volatility made only 86% a year with a -42% fall.

| Holdout by volatility target | 20% Low | 30% Medium | **40% Normal** | 60% High | 80% Max |
|---|---|---|---|---|---|
| Sharpe | 1.97 | 1.99 | **1.83** | 1.90 | 1.91 |
| CAGR | 46% | 70% | **82%** | 142% | 208% |
| CAGR 2025 / 2026 | 56% / 35% | 94% / 46% | **120% / 48%** | 229% / 73% | 361% / 98% |
| Max DD | -13% | -19% | **-26%** | -38% | -49% |
| Worst day | -7% | -10% | **-14%** | -21% | -28% |

## The search for something better
A second search (`PROTOCOL2.md`, rules written first) did not beat this version, so it stays.

| 2024, volatility target 40% | Sharpe | CAGR | Max DD |
|---|---|---|---|
| **This version** | **2.48** | **126%** | **-25%** |
| Its settings on an 8-hour clock | 2.51 | 120% | -22% |
| New search, 3,598 trials (`search8.py`) | 1.44 | 54% | -28% |
| Mean of three 8-hour books, sized by funding spread (`roll.py`) | 2.21 | 100% | -27% |

Dropped earlier, on 2020-2023: intraday reversal and momentum, learned weights, 4-hour refresh, buying crashes,
shorting new listings, the perp premium, open interest and crowd positioning. The rows above come from two backtest
engines (daily and 8-hour); the daily version scores 2.36 on the 8-hour one's code. None was run on 2025-2026.

A third search (`PROTOCOL3.md`, rules written first, about 160 variants on 2020-2024) gave one candidate, and it failed its one test:
a coin that jumps after the daily rebalance tends to go on until the next one, so close jumping shorts and double jumping longs.

| | 2020-07..2024-12 | 2025-01..2026-11 (test) | Same, 2x costs | 1-19 December 2026 |
|---|---|---|---|---|
| **This version** | 2.58, 141%, -25% | **1.83, 82%, -26%** | 1.59, 67%, -28% | +2.8% |
| With the overlay, same risk (`overlay.py`) | 2.92, about 175%, -23% | 1.82, 73%, -15% | 1.30, 46%, -17% | +2.6% |

(Sharpe, CAGR, max DD.) It made less, so it is not in the app. It did fall less, but that was not the rule it was tested by, and on
2020-2024 it fell about as far as this version. December's funding is worked out from the premium index (`fetch_days.py`).

A fourth search (`PROTOCOL4.md`) dropped the daily book for other approaches on hourly candles. Breakouts, reversals, BTC leading and hours of the day do not
cover their costs; trend riding (`ride.py`) made 1-3% a month at a 25% fall. Resting orders that catch crashes (`wick.py`) made 7% a month in 2020-2023 and
9.5% in 2024 with small falls, then **+0.2% a month in 2025-01..2026-11**, its one test. Not in the app.

A fifth search (`PROTOCOL5.md`) used data left out before: 185 perps on stocks, metals and leveraged funds, option volatility, and funding collected with the
price hedged. The first two did not cover their costs. The third, added to this version, looked a fifth better up to 2024 and then made
**+0.0% a month in 2025-01..2026-11**, its one test. Not in the app.

A sixth search (`PROTOCOL6.md`) ran as a loop on all years with every variant counted: 93 of them, and none passed the test for luck. The best of them closes
a short that jumps more than 2 daily volatilities. In 2025-26 the worst month was -9% to -16% instead of -21% to -24%, at whatever hour the day ends, but most of the
extra profit appears at one hour only. It is insurance, not more profit. Not in the app.

A seventh search (`PROTOCOL7.md`) tried coins with $2-10M a day, open interest, crowd positions, perp against spot turnover, and bigger positions with the short
guard. All failed. What it did bring is better rounding for accounts of $100 to $1,000 (`small_orders.py`), which now follow the book more closely.

An eighth search (`PROTOCOL8.md`) used years nobody had looked at (Binance spot, 2017-12..2020-06) and data never used: order-book depth, dated futures, lira pairs, circulating
supply, on-chain activity, prices on other exchanges, stablecoins, and 13 more ideas from candles. Of 32 ideas and three knobs of this version, five became candidates, and
**all five failed their one test on later years**. The nearest (long where more orders rest to sell than to buy) made 6.0% a month against 5.0% in 2025-26, but all of the gain is 2025 and it may be luck (p 0.16).

What the old years did show is that **this version, unchanged, earned in them too**:

| 2017-12..2020-06, no funding, shorts assumed possible | Average month | Worst month | Worst fall |
|---|---|---|---|
| **This version** | **5.8%** | **-9%** | **-25%** |
| At 2x costs | 4.7% | -10% | -29% |
| Only its longs, since most shorts could not be made then | 1.2% | -37% | -77% |
| Holding Bitcoin | -0.2% | -37% | -83% |

2018 made 44%, 2019 82%, January to June 2020 80%. Five days, all rallies of the whole market, made a third of the profit.

A ninth search (`PROTOCOL9.md`) tried **sleeves**: 81 small strategies, every earlier idea included, with a fixed rule that splits the risk by what each had earned so far. It looked better on 2020-2023, then
**failed its one test on 66 other months: 4.8% a month against 5.8%**, with a deeper fall. The good ones are in this version already; the rest is trading costs. It also asked *when* to bet more. Of nine signals fixed beforehand one stood out:
this version earns most while coins go their own ways and little while they all move together (right in all four periods, p 0.002 counting all nine). Risk of 0.5 to 1.5 times by it made 6.6% a month instead of 5.0% in 2025-26, but
in 2017-2020 it paid with a deeper fall (-30% against -25%), and a clean test on 2015-2017 with the few coins of that time was undecided (p 0.22). Not in the app.

By month, this version:

| 2025-01..2026-11 | Low | **Normal** | High | Max |
|---|---|---|---|---|
| Average month (compounded) | 3.1% | **5.0%** | 7.5% | 9.6% |
| 2026 only | 2.4% | **3.1%** | 4.4% | 5.5% |
| Months won | 70% | **70%** | 70% | 70% |
| Worst month | -10% | **-22%** | -33% | -43% |

### The learned engine
The tenth search (`PROTOCOL10.md`) passed its one test and was in the app from 0.23.0 to 0.24.0. Six small sets of boosted trees forecast what each of the 100 most traded coins makes beyond the market over the next 12, 24 and 48 hours,
from 51 readings of hourly candles, funding and the premium. A position moves only when the forecast pays for the trade. Half of the risk is in it, half in the daily book, together sized to 40% volatility with the same limits, and traded every 4 hours.

| Average month / worst fall | 2024 | 2025-01..2026-11 | 2025-26 at 2x costs | $200 account, 2025-26 |
|---|---|---|---|---|
| Daily book alone | 7.2% / -25% | 5.0% / -26% | 4.3% / -27% | 4.5% / -27% |
| **With the engine** | **9.4% / -18%** | **9.1% / -23%** | 7.2% / -26% | 7.0% / -25% |

Worst month -18%, 18 of 23 months won. Every month was forecast by models fitted on the months before it. Reasons for doubt: it is about the tenth idea tried on years that overlap, at 2x costs it is hardly better in 2024, and 2026 made less than half of 2025.

An eleventh search (`PROTOCOL11.md`) built a second engine on 2021-2023: more coins to learn from, what a coin does beyond its peers, open interest, small networks beside the trees, one optimiser for engine and daily book. **It did not pass its one test.** Both with fills two minutes after the decision:

| Average month / worst fall | 2024 | 2025-01..2026-11 | 2025-26 at 2x costs |
|---|---|---|---|
| **In the app** | 11.3% / -16% | 10.1% / -21% | 8.1% / -24% |
| Second engine | 14.3% / -12% | 10.9% / -24% | 8.8% / -25% |

It made more in both, but in 2025-26 with a deeper fall, and the gain may be luck (p 0.19, 0.05 was asked). On its own it is not in the app.

### Limit orders
A twelfth test (`PROTOCOL12.md`) kept every forecast and changed only how the app trades: a limit order one tick better than the last price, moved every minute, after 15 minutes the rest at market; and since that costs less, the engine moves when the forecast pays 0.7 times the cost instead of 1.5.
Chosen on 2021-2023, **it passed its one test**, by small accounts too. In the app since 0.24.0.

| Average month / worst fall | 2024 | 2025-01..2026-11 | $200 account, 2025-26 |
|---|---|---|---|
| In the app, market orders with half the slippage assumed above | 12.0% / -15% | 10.5% / -21% | 9.3% / -23% |
| **Limit orders, trading more** | **15.1% / -16%** | **12.8% / -22%** | 12.1% / -24% |

About a third of the gain is the orders, two thirds the extra trading. Single trades show that small market orders slip about 1 bp on Binance, not the 5 assumed in every test above, so those tests were too strict on costs. On Bybit's own trades they cost 1.1 bps more than on Binance's (see 0.30.0).

### Both engines together, with limit orders
A thirteenth search (`PROTOCOL13.md`) looked again, at the lower costs, at ideas earlier searches had dropped as too expensive. Deciding every hour adds next to nothing. The mean of both engines' forecasts, traded through one optimiser together with the daily book, adds a lot: 27.7% a month on 2021-2023 against 17.8%.
**It passed its one test** (p 0.002; 0.025 was asked, because the second engine had been tried on these years before). This was the app 0.24.0.

| Average month / worst fall / worst month | 2024 | 2025-01..2026-11 | $200 account, 2025-26 |
|---|---|---|---|
| The app with limit orders | 15.1% / -16% / -7% | 12.8% / -22% / -18% | 12.1% / -24% / -19% |
| **Both engines, limit orders** | **19.3% / -11% / -3%** | **15.1% / -20% / -8%** | 13.5% / -22% / -16% |

It stays ahead with every order at market, at twice the cost, 4 or 12 hours late, and without its ten best coins or days. Reasons for doubt: the third test on the same years; 2026 is weaker, with one month (August) making most of it; it reads open interest and accounts long, which were tested on Binance's numbers and cannot be compared with Bybit's from here. So the app compares them at every decision, and does without them when they do not look alike (that version made 17.1% and 14.1% a month, p 0.031: not enough to pass by itself).

**Accounts of about 100 dollars**: Bybit's smallest order is 5 dollars and a coin sold short may be 5% of the account, so under 102 dollars the app (0.23.0) holds no shorts at all and bets on rising prices. On 2021-2023 an account kept at 100 dollars fell by 61% that way, against 17% with the mended rule
(one smallest order of a coin may be sold short up to 10% of the account; orders are rounded up from a quarter of the smallest). In the app since 0.24.0.

**The numbers 0.24.0 showed** (`rounds/y5.py`), decided as the app did it, a limit order filled only when the price went 2 bps past it, the mended rule for small orders:

| 2025-01..2026-11, without / with the short guard | Low | Medium | **Normal** | High | Max |
|---|---|---|---|---|---|
| Average month (compounded) | 7.4% / 7.9% | 11.2% / 11.9% | **15.0% / 16.0%** | 22.4% / 24.3% | 30.0% / 32.7% |
| 2026 only | 4.8% / 5.6% | 7.0% / 8.3% | **9.3% / 11.1%** | 13.3% / 16.5% | 17.5% / 21.7% |
| Worst month | -4% / -3% | -7% / -5% | **-9% / -7%** | -13% / -11% | -18% / -14% |
| Worst fall | -11% / -8% | -16% / -11% | **-21% / -15%** | -30% / -22% | -39% / -29% |

20 of 23 months won at every level. An account that stays at $200: 13.1%, -24%; at $1,000: 15.1%, -21%. The daily book alone with limit orders: 5.4%, -26%.

### The engine in the app since 0.25.0
A fourteenth search (`PROTOCOL14.md`: more coins, 211 readings, decisions every hour) **did not pass** its one test: 15.3% a month against the app's 15.1% in 2025-26, with a deeper fall. A fifteenth (`PROTOCOL15.md`) took 2024 as a year to choose on, and **passed**:

| 2025-01..2026-11 | Sharpe | A month | Worst month | Worst fall |
|---|---|---|---|---|
| The app 0.24.0 | 4.15 | 15.1% | -8% | -20% |
| **The fifteenth search's candidate, the app 0.25.0** | **6.79** | **24.5%** | **0%** | **-13%** |

It decides every hour on some 250 coins over $1.5M a day, half trees and half networks on 211 readings, with a model of sudden jumps, a fifth of the daily book, and a risk that follows what the book expects to earn. No stops on its positions, no short guard.

| 2025-01..2026-11, new models every month (`rounds/z58.py`, `rounds/z63.py`) | Low | Medium | **Normal** | High | Max | $200 | $100 |
|---|---|---|---|---|---|---|---|
| Average month (compounded) | 11.8% | 18.1% | **24.5%** | 38.2% | 52.5% | 21.1% | 14.7% |
| 2026 only | 9.0% | 13.6% | **18.3%** | 27.8% | 37.9% | 16.5% | 12.9% |
| Worst month | 0% | 0% | **0%** | -1% | -1% | -7% | -14% |
| Worst fall | -7% | -10% | **-13%** | -19% | -25% | -21% | -35% |
| Worst day | -4% | -6% | **-8%** | -13% | -18% | -20% | -33% |

**It learns on, since 0.26.0** (`PROTOCOL16.md`). The backtest above had new models every month; the app has those of one day, and models that stay as they are get old. The sixteenth search found nothing more profitable than 0.25.0 with new models, but a way to keep it that good: every fourth hour, once it is known what the coins did, the trees' leaves and the networks move a small step towards it. One test on the same months, **passed**:

| 2025-01..2026-11, Normal | A month | Sharpe | Worst fall | June to November 2026 |
|---|---|---|---|---|
| New models every month | 24.5% | 6.8 | -13% | 10.0% |
| Models of each January, as they are | 16.7% | 4.7 | -22% | 6.4% |
| Models of each January, learning | 25.6% | 7.2 | -12% | 10.8% |
| Models of January 2025 for both years, as they are | 12.6% | 3.5 | -21% | 8.5% |
| **Models of January 2025 for both years, learning** | **23.5%** | **6.9** | **-12%** | **9.7%** |

The app's own numbers are those of the last kind, with the rule as the app has it (`rounds/a22.py`):

| 2025-01..2026-11 | Low | Medium | **Normal** | High | Max until 0.28.0 | $200 | $100 |
|---|---|---|---|---|---|---|---|
| Average month (compounded) | 11.6% | 17.9% | **24.1%** | 37.7% | 52.1% | 22.6% | 20.7% |
| 2026 only | 8.1% | 12.3% | **16.6%** | 25.4% | 34.3% | 14.8% | 17.1% |
| Worst month | -2% | -4% | **-5%** | -7% | -11% | -12% | -16% |
| Worst fall | -6% | -8% | **-11%** | -18% | -23% | -22% | -40% |
| Worst day | -5% | -7% | **-10%** | -15% | -20% | -20% | -34% |

Reasons for doubt: the seventh test on these two years; orders cost 1.1 bps more on Bybit than counted here (see 0.30.0); it made less every year (71%, 42%, 30%, 18% a month in 2021-23, 2024, 2025, 2026), and from June to November 2026 no more than 0.24.0 (10% a month both).

### The safeguards in the app since 0.27.0
A **hedge guard** and an **emergency stop**, both on: `SAFEGUARDS.md`. When Bybit closes shorts by force in a crash, the same share of the longs is closed at once; and when its money stays 40% below its high for five
minutes, everything is closed. Neither changes the numbers above: the backtest has no forced closes, and a $200 account never fell 40%.

### Smaller coins: tested, not taken
The forecasts fade least where little is traded, and in 2026 only some 200 coins are over the app's floor of $1.5M a day. The seventeenth search (`PROTOCOL17.md`) tried a floor of $0.5M once, by rules written first. **It failed one of four
conditions, by a hair**: the coins nobody had looked at ($0.5M to $1M) earned money, but luck could explain it with p .052 where .05 was asked. The whole book would have made 32% instead of 17% a month in 2026, 30% instead of 31% in 2025, and
less in the first three weeks of December 2026. The floor stays.

### What 0.28.0 adds
**Taking the stake out** once the trading money has doubled, and **an alarm** for a server or a key that fails: `SAFEGUARDS.md`. The app also shows **what its orders cost**. In the backtest that is 5.7 to 6.1 bps of each dollar traded with fees, by year,
level and size of the account, and 6.7 to 7.2 when the price has to go 2 bps through a limit order (`rounds/c3.py cost`). At Max every 1 bp more takes 1.5 to 2.5 points off a month.

### What 0.29.0 adds: a better Max, and Extreme above it
The eighteenth search (`PROTOCOL18.md`) found a better way with the small orders of a small account, but it missed one of its five conditions, for $100, by a hair. The nineteenth (`PROTOCOL19.md`) looked for more at Max, and **two of its three parts passed their one test**:
1. **A price on every dollar held.** At Max the book wants more than the 10 times its money it may hold for a part of the time. Until 0.28.0 all positions were then cut alike. Now a price rises by 2% an hour as long as the book wants more, and falls when it does not; the optimiser weighs it like a cost of holding, so the best positions stay and the weakest go.
2. **Each side filled up by whole smallest orders.** An account of $200 cannot trade less than $5 of a coin. What long or short misses that way is made up by one smallest order each in the coins that miss the most, up to $500 of trading money, where it was measured to help.

The third, coins from $0.5M a day, failed, so the floor stays at $1.5M.

**Extreme** is Max with half again the risk (120% yearly volatility) under the same caps. It was asked for, and tested for information only. Without the learned engine Max stays the most.

The app's own numbers (`rounds/f1.py months`, `small` and `stop`), models of January 2025 for all months, learning:

| 2025-01..2026-11 | Max until 0.28.0 | **Max** | **Extreme** | Max, $200 | Max, $100 | Extreme, $200 | Extreme, $100 |
|---|---|---|---|---|---|---|---|
| Average month (compounded) | 52.1% | **58.6%** | **82.3%** | 53.1% | 53.8% | 74.0% | 76.0% |
| The same, price 2 bps through a limit order | 49.4% | 55.2% | 77.6% | | | | |
| 2026 only | 34.3% | **35.0%** | **53.9%** | 31.1% | 32.2% | 44.8% | 51.0% |
| June to November 2026 | 20.6% | **20.7%** | **32.3%** | 18.7% | 21.0% | 28.1% | 36.1% |
| Worst month | -11% | **-11%** | **-18%** | -13% | -25% | -25% | -22% |
| Worst fall | -23% | **-24%** | **-30%** | -26% | -42% | -35% | -41% |
| Worst day | -20% | **-20%** | **-19%** | -21% | -24% | -23% | -27% |
| Deepest fall hour by hour since July 2021 | -29% | **-38%** | **-52%** | -38% | -43% | -52% | -52% |

Reasons for doubt: nearly all of what the price adds is in 2025; in 2026 the forecasts are weak, the book is smaller by itself and seldom at the cap. Since it holds more of its best positions, it falls deeper when they fail together: in the crash of 11 May 2022 -38% instead of -29%. And two of the parts were chosen
knowing these years for small accounts.

### Since June 2026 the longs earn no more than the average coin
What the longs and the shorts made a day against the average coin of the hour, after costs, at Extreme on a large account:

| | longs | shorts | a month |
|---|---|---|---|
| January to June 2025 | +2.15% | +0.83% | +123% |
| July to December 2025 | +1.76% | +0.95% | +102% |
| January to May 2026 | +1.17% | +0.81% | +85% |
| June to November 2026 | **+0.05%** | +0.90% | +32% |

It is not the age of the models (new ones every month do no better), only in part the smaller number of coins, and hardly luck alone (1% to 3% of the draws). The twentieth search (`PROTOCOL20.md`) tried the obvious: trust the longs less when little of what is forecast for them comes true, and put it behind the shorts.
Its rule noticed, but **failed its one test**: from June to November 2026 21% instead of 19% a month for $200 at Max, 27% instead of 28% at Extreme. The shorts are at their limits, and the longs are needed as their hedge. It is not in the app. While the longs stay like this, June to November 2026 is what to expect.

### Classic indicators and Wyckoff's phases add nothing that lasts
The twenty-first search (`PROTOCOL21.md`) put 60 readings of the classic indicators (RSI, MACD, ADX, Bollinger, Ichimoku, Supertrend...) and 72 of Wyckoff's (ranges, accumulation and distribution, springs, upthrusts, effort against result...) to the test, each on three time scales:

- **As strategies of their own** none has a Sharpe over 1.0 in both choosing stretches; springs, upthrusts, RSI 30/70 and Bollinger bands lose money.
- **As a brake or an accelerator**: the strategy earns most while the average coin is in markup, but it swings as much more, so timing the risk by phases makes less than the same risk at all times.
- **Together with the forecasts**, in a second stage refitted every January, they made more in 2022-2024 (+136% -> +161% a month at Max), and **failed the one test**:

| 2025-01..2026-11, a month | the app | with indicators and Wyckoff | the same without them |
|---|---|---|---|
| Max, $200 | +53.1% | +56.4% | +59.1% |
| Extreme, $200 | +74.0% | +79.3% | +77.9% |

The extra money comes from more risk (the Sharpe is lower in all four accounts, the large one falls 34% instead of 30% at Extreme), may be luck (p .15), and is there without the new readings as well. It is not in the app.

### Twelve schools of chart reading add nothing that lasts either
The twenty-second search (`PROTOCOL22.md`) wrote 279 readings by the textbook for Smart Money Concepts and ICT, market profile, Dow, harmonic patterns, Gann, volume spread analysis, Ichimoku, point and figure, Andrews' pitchfork, Wolfe waves, Renko and order flow, checked them on 53 drawn examples and with the future cut off, and tried each alone and mixed:

- **As strategies of their own**: 99 rules, none with a Sharpe over 1.0 in both choosing stretches. All twelve together lose.
- **Added to the forecasts**: nine add nothing. Point and figure, Renko and smart money structure did in 2022-2024; smart money alone was best (Sharpe +.59 over the app, +.32 over the same model without it, also with other seeds).
- **It failed the one test**, with the risk kept as it is:

| 2025-01..2026-11, a month | the app | with smart money structure |
|---|---|---|
| Max, $200 | +53.1% | +52.5% |
| Extreme, $200 | +74.0% | +72.5% |

It is not in the app.

### What 0.30.0 adds: sooner than the crowd of the full hour, and cheaper
Thousands of bots act on closed hourly candles, so prices run away in the seconds after each full hour. The twenty-third search (`PROTOCOL23.md`; strategies, theories and platform rules collected in `ATLAS.md`) decides **three minutes before the full hour** and has its orders out two minutes before it, instead of two minutes after. A trade then costs about a fifth less (2.6 bps less in 4,502 orders replayed on single trades of Binance, t 3.0), so the optimiser may trade more: it asks a trade to bring back 1.1 times its cost, not 1.4. Chosen on 2021-2024, then the one test, **passed**:

| 2025-01..2026-11, a month (worst fall) | the app 0.29.0 | three minutes sooner |
|---|---|---|
| Max, $200 | +53.1% (-26%) | **+65.0% (-27%)** |
| Max, $5,000 | +58.3% (-24%) | **+72.2% (-25%)** |
| Extreme, $200 | +74.0% (-35%) | +90.1% (-39%) |
| Extreme, $5,000 | +81.9% (-30%) | +99.8% (-34%) |

The app begins four minutes before the hour, because reading some 250 coins takes it one to two minutes. The hour that is not over counts as it stands, and the funding paid at its end is the rate Bybit announces. After a failure it tries again five minutes later, then with whole candles. The daily book moves along: its day is the one that ended before 01:00 UTC, traded at 00:56.

**On Bybit's own trades** (`rounds/k12.py`, rules written before any was looked at): 4,949 of its orders on 1,063 coin-days of 2025 and 2026 cost **3.4 bps less** two minutes before the full hour than two minutes after it (t 2.9; 4.4 in 2025, but 1.3 +- 2.3 in 2026). So the change is confirmed there. They also cost 1.1 bps more than on Binance, whose prices the backtest uses. With that counted in (`rounds/k13.py bybit`):

| 2025-01..2026-11 at Bybit's costs, a month (2026) | the app 0.29.0 | **0.30.0** |
|---|---|---|
| Max, $200 | +49.1% (+28.5%) | **+59.7% (+36.6%)** |
| Max, large | +54.4% (+32.6%) | **+67.0% (+43.8%)** |
| Extreme, $200 | +67.3% (+40.9%) | **+83.7% (+55.7%)** |
| Extreme, large | +76.4% (+50.1%) | **+92.7% (+64.6%)** |

**Corrected on 31 December 2026** (`CHECKS.md`, section 17). The tables above and below charge the funding of the full hour on orders that fill only after it (put right in `rounds/k2.py`; less than a point a month), and take it that Bybit has every coin Binance has, with 35% of its turnover. 25 of the 628 coins were never there, others came later, and in the middle Bybit has 27 to 30% of Binance's turnover, thin coins less. So the bot has 160 coins to trade in 2026, not 188. With Bybit's own turnover of every coin and day (read on the server that trades), and the double fees of its Innovation Zone:

| $200, 2025-01..2026-11, a month | Normal | Max | Extreme |
|---|---|---|---|
| All 23 months | **+20.3%** | **+42.0%** | **+55.0%** |
| 2026 | +10.8% | +17.0% | +27.8% |
| June to November 2026 | +6.7% | +11.2% | +14.6% |
| Worst month | -8% | -16% | -24% |
| Worst fall | -20% | -27% | -35% |

An order that rests a step better than the best bid or ask, instead of a step better than the last price, looked .7 bps cheaper in 2021-2024. On Bybit's trades it is not (.05 +- .26), so orders stay where they were.

The app's own numbers (`rounds/k13.py read`), models of January 2025 for all months, learning:

| 2025-01..2026-11 | Low | Medium | **Normal** | High | **Max** | **Extreme** |
|---|---|---|---|---|---|---|
| Average month (compounded) | 13.8% | 21.2% | **28.9%** | 45.6% | **72.1%** | **99.8%** |
| The same, price 2 bps through a limit order | 13.1% | 20.1% | 27.4% | 43.2% | 67.8% | 93.8% |
| The same at Bybit's costs | 13.0% | 19.9% | 27.1% | 42.7% | 67.0% | 92.7% |
| 2026 only | 10.5% | 16.0% | **21.7%** | 33.9% | **47.0%** | **69.3%** |
| June to November 2026 | 7.6% | 11.5% | **15.6%** | 24.0% | **32.5%** | **47.1%** |
| Worst month | -0.4% | -0.6% | **-0.8%** | -1.3% | **-2.3%** | **-4.0%** |
| Worst fall | -7% | -10% | **-13%** | -20% | **-25%** | **-35%** |
| Worst day | -6% | -8% | **-11%** | -17% | **-21%** | **-21%** |
| Deepest fall hour by hour since July 2021 | -7% | -11% | **-15%** | -22% | **-28%** | **-40%** |

| 2025-01..2026-11, small accounts | Normal, $100 | Normal, $200 | Max, $100 | **Max, $200** | Extreme, $100 | **Extreme, $200** |
|---|---|---|---|---|---|---|
| Average month (compounded) | 23.5% | 28.0% | 68.3% | **65.0%** | 92.3% | **90.1%** |
| The same at Bybit's costs | 19.6% | 25.5% | 61.0% | **59.7%** | 84.7% | **83.7%** |
| 2026 only | 18.6% | 22.0% | 50.7% | **39.1%** | 65.4% | **59.6%** |
| June to November 2026 | 7.0% | 13.6% | 30.8% | **28.1%** | 49.4% | **39.2%** |
| Worst month | -6% | -7% | **-33%** | -11% | **-30%** | -13% |
| Worst fall | -34% | -22% | -47% | -27% | -46% | -39% |
| Worst day | -32% | -20% | **-45%** | -22% | **-45%** | -24% |
| Deepest fall hour by hour since July 2021 | -37% | -24% | -50% | -29% | -51% | -43% |

22 of 23 months won at every level on a large account. With $100 the average is as good, but one coin on one day of November 2025 took 45%: the account is too small to spread. What a dollar traded costs, with fees: 5.3 to 5.5 bps (0.29.0: 5.7 to 6.1, `rounds/k13.py cost`).

Reasons for doubt: the fourteenth look at these two years, though the change is one of timing, found on 2021-2024 and seen in single trades too; the orders have to be out before the full hour, and a server that is slow loses what is gained (two minutes sooner: +281% a month in 2021-23; one minute sooner +257%; on the hour +220%; a minute late +197%); when other bots do the same, the gain goes.

Not good enough: notices of exchanges (a real effect, some 30 a year: too rare), unlocks of tokens (rarer still) and models that learned from the rows of every hour (they foresee a little more, and earned less in 2022 and 2024).

### The short guard in the app
The learned engine has none. What follows is the daily book alone, with market orders.

The sixth search's short cut failed the test for luck, so it is in the app as a switch for the daily book, off by default. At each full hour a short that is up more than 2 of its daily volatilities since the daily rebalance is closed at
market, until the next rebalance. `guard_months.py`, closed at once at twice the usual cost:

| 2025-01..2026-11, without / with | Low | **Normal** | High | Max |
|---|---|---|---|---|
| Average month (compounded) | 3.1% / 3.5% | **5.0% / 5.8%** | 7.5% / 8.7% | 9.6% / 11.2% |
| 2026 only | 2.4% / 3.4% | **3.1% / 5.0%** | 4.4% / 7.5% | 5.5% / 9.7% |
| Worst month | -10% / -3% | **-22% / -8%** | -33% / -13% | -43% / -16% |
| Worst fall | -13% / -8% | **-26% / -16%** | -38% / -23% | -49% / -29% |

The extra profit is five days' work and shrinks to 0.1-0.2 points a month when the book is traded at 08:00 or 16:00 UTC. The smaller losses are seen in
2025-26 only. **On 2017-12..2020-06, its first clean test, it failed**: the same profit and falls with days ending 00:00 or 16:00, less profit (3.9% against 4.6% a month) and a
deeper fall (-31% against -24%) at 08:00. Better left off.

## Reasons for doubt
- **It lives on cheap orders** (`CHECKS.md`): .05% more a trade than the .065% measured would take June to November 2026 from 11% to 2% a month at Max and from 7% to 1% at Normal; .08% more, and it loses.
- **Thin coins earn it** (`CHECKS.md`): 42% of 2026's profit at Max came from coins of Bybit's Innovation Zone; with only coins over $10M a day it made 8% a month in 2026 and 3% since June instead of 36% and 24%. In the 38 most traded coins its forecast has been worth nothing since June 2026 (rank correlation with the next 12 hours .005, .087 early in 2025); in thin coins it is as good as ever. Its own learning is not to blame: models that learned nothing since January 2025 lost as much there. The twenty-fourth search (`PROTOCOL24.md`) tried five ways to treat the big coins differently on 2022 to 2024; none passed.
- **Not Bybit's own history**: prices and funding are Binance's, standing in for Bybit's; Bybit's own of 2026 give the same profit within a point a month (`checks/on_the_server.py`, run on the server that trades). Its turnover is less than the tables take for granted, 27 to 30% of Binance's instead of 35%: the correction above has it right. Of its own trades 1,063 coin-days were read (`PROTOCOL23.md`), and orders cost 1.1 bps more there.
- **Holdout not clean**: it was not used to tune this version, but it had been looked at for an earlier one. The clean years (2017-12..2020-06, above) held, but without funding and with shorts that mostly could not be made then.
- **The settings were picked on 2020-2023**, so those years are flattered. Settings picked on past years only earned about the same the year after as the average of all 2,900 trials.
- **It is in a deep fall now**: November 2026 lost 22%, and on 1 December it was 26% below its September peak. The worst 30 days of 2020-2024 were -15%. On 13 November one short (AKE, 3.8% of the account) rose 365% in a day: -13.6%.
- **2026 rests on one month**: August made 61%.
- **Decay**: Sharpe falls in each period (2.6, 2.5, 1.8), and 2026 made less than half of 2025.
- **Missing coins**: with a random 15% of coins gone, holdout Sharpe is 1.7-2.1, but 2024 falls to 1.5 in two of three draws.
- **Not modelled**: exchange failure, auto-deleveraging (but see `SAFEGUARDS.md`), outages, order-book depth in a squeeze.

Expect the holdout row or worse.

## Checks passed
- **An outside opinion, checked** (`CHECKS.md`): the future deleted or replaced by garbage at every stage changes nothing before it; 15 minutes late at market 0.29.0 still made 47% a month at Max instead of 52%; another simulator gives the same profit; charged with the double fees of Bybit's Innovation Zone 0.30.0 makes 59.4% a month at Max with $200 instead of 59.7%. Every order an hour late, at market, for 25 bps in the zone, 10 in coins under $10M a day and 6.5 in the others: still 35% a month at Max, 6% since June 2026.
- Deleting 2025+ changes no earlier weight (largest difference 2e-16).
- The C++ port of the daily book gives the same weights as the Python version on real candles, to 1e-6, at 20%, 40%, 60% and 80% volatility.
- 300 days of history is what the app downloads. With 250 days the book differs by 1.1%, with 200 days by 3.3%.

## The first version
It also used Binance's taker-buy volume, which Bybit does not publish (`configs.json`, `final.py`; holdout Sharpe 2.05, CAGR 84%,
max DD -23%). It was replaced for that reason. Its splits and pass/fail thresholds were committed first, in `PROTOCOL.md`.

## Reproduce
```
pip install numpy pandas pyarrow requests
for i in $(seq 0 11); do python3 fetch.py $i 12 & done; wait
python3 panel.py && python3 panel4h.py && python3 test_engine.py
python3 bybit_search.py 1 1450; python3 bybit_search.py 2 1450; python3 bybit_search.py freeze   # any seeds
python3 bybit_final.py valid; python3 bybit_final.py holdout
python3 bybit_checks.py causal; python3 bybit_checks.py window; python3 bybit_checks.py accounts 200 2000
python3 export_cpp.py && python3 parity.py 3
```
The learned engine in the app since 0.25.0 (`PROTOCOL14.md`, `PROTOCOL15.md`): `relearn.py`, `second.py`, `rounds/w4.py`, `rounds/z7.py` and `rounds/z9.py` (its readings), `rounds/z21.py`, `rounds/z40.py` and `rounds/z10.py` (its models, month by month), `rounds/z36.py` (the optimiser),
`limits.py` (limit orders minute by minute), `rounds/z41.py` (the test), `rounds/z58.py`, `rounds/z62.py` and `rounds/z63.py` (risk levels, older models, small accounts), `rounds/a13.py`, `rounds/a19.py`, `rounds/a20.py` and `rounds/a22.py` (learning as it goes: the forecasts, the test, outcomes from closes, the app's numbers), `appengine3.py` (as the app does it), `learn3.py` (fit to date, write, embed in the app), `test_vector_learned.py` and `rounds/z61.py` with `z61.cpp` (the C++ against it, and the app's own download and decision on the real past).
The safeguards (`SAFEGUARDS.md`): `rounds/b1.py` (positions and minutes of the crash hours), `rounds/b2.py` (hedge guard), `rounds/b3.py` (emergency stop), `rounds/c3.py` (stake, positions left alone, what orders cost).
The smaller coins (`PROTOCOL17.md`): `rounds/c1.py` (forecasts with a lower floor), `rounds/c2.py` (the test).
Ahead of the full hour (`ATLAS.md`, `PROTOCOL23.md`): `rounds/k2.py` (the decision moved, minute by minute), `rounds/k10.py` (the test), `rounds/k12.py` (Bybit's own trades), `rounds/k13.py` (the app's numbers), `rounds/z61.py` and `rounds/z61.cpp` (real history served as Bybit does, read by the app's own code).
What Bybit really has (`CHECKS.md`, section 17): `checks/on_the_server.py` and `checks/turnover_on_the_server.py` (to be run where Bybit answers), `checks/real_turnover.py` (the test with Bybit's own turnover), `checks/live_holes.py` (what if orders fill worse), `checks/odds.py`.
The big coins (`PROTOCOL24.md`): `checks/learner_by_size.py` (who learned what), `rounds/a13.py` with `@big` and `@small` (learners of their own), `rounds/l1.py` (the five variants).
The better Max (`PROTOCOL18.md`, `PROTOCOL19.md`): `rounds/a3.py` (the price on every dollar held), `rounds/d1.py` (small accounts and the filling up), `rounds/e6.py` (the tests), `rounds/e8.py` (seven sizes), `rounds/f1.py` (as the app runs it, and Extreme).
Those of 0.23.0 and 0.24.0: `learn.py`, `rounds/v8.py`, `appengine.py`, `rounds/x7.py`, `rounds/x9.py`, `rounds/x10.py`; `second_fit.py`, `learn2.py`, `rounds/y2.py`, `appengine2.py`, `rounds/y3.py`, `rounds/y5.py`. The arguments of each step are at the top of its file.
