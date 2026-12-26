# The Forecast chart: how the weights were found and what they do

The request was a chart that weighs every known indicator, market structure and the Wyckoff
phase, draws itself, and draws a line at least 4 candles ahead to where price is expected to go.
This is how that line was built and measured before it went into the app. It is honest about the
result: **the line is right about the direction only a little more often than a coin toss, and
trading it did not pay after costs.** The band around it is the part that works.

## Data

- Binance USDT-M perpetuals, 1h candles, 2020-01-01 to 2026-11-30: **678 markets, delisted ones
  included** (a coin that died still counts, so survivors don't flatter the result).
- Resampled to 4h and daily candles. Each timeframe counts the same in the fit.
- A bar is used once the market has 250 bars of history and traded at least 2M USDT over the last
  24 hours. On 1h every 4th bar is used (overlapping 4-bar moves add little): 3.10M rows on 1h,
  2.97M on 4h, 364k on daily.
- **Fit on 2020-2023, judged on 2024-2026.** The judged years played no part in choosing the
  readings, the model or its settings.

## The readings (58, all scale-free)

| Group | Readings |
|---|---|
| Trend | EMA 20/50/200 distances and slope, MACD and its histogram, Supertrend (10, 3), Parabolic SAR, Ichimoku cloud and Tenkan-Kijun, ADX with +DI/-DI, Donchian 20/55 position |
| Momentum | RSI, Stochastic, Stochastic RSI, Williams %R, CCI, moves over 1, 4, 24, 72 and 168 bars |
| Volume | OBV, MFI, CMF, volume against normal, VWAP-24 distance |
| Volatility | ATR against price, noise now against normal, Bollinger %b and width |
| Candle | body, upper and lower wick |
| Structure | swing highs and lows 3 and 8 bars each side: higher highs and lows or lower ones, the last break of a swing (BOS) and whether it turned the trend (CHoCH), fading over 20 bars; distance to the last swing high and low in ATRs |
| Wyckoff | a 60-bar range that went nowhere (efficiency under 0.3) after a fall is accumulation, after a rise distribution; out of a range, markup or markdown; range width and position; events at its edges, fading over 10 bars: spring, upthrust, sign of strength or weakness (a close out of the range on high volume), selling or buying climax (a 2.5-noise bar on heavy volume at the end of a move) |

Each reading is centred on its training median and divided by its interquartile range, so one
weight fits every coin and timeframe.

## The target and the model

- The move 1 to 8 bars ahead, as a log return divided by the market's noise: the standard
  deviation of 1-bar log returns over the last 100 bars, times the square root of the bars ahead.
- **Ridge regression**, one set of weights per horizon, pooled over the three timeframes, penalty
  0.03. The weights are generated into `src/indicators/forecast_model.hpp`.
- The band: the 10% and 90% quantiles of what came after, minus the forecast, on the training
  years. The chance it ends higher: a logistic fit of up/down on the forecast.
- "Leans" is the top tenth of forecasts by size on the training years; "strong" the top 2%.

## Results on 2024-2026 (never seen in the fit)

| | 1h | 4h | Daily |
|---|---|---|---|
| Rank correlation, forecast vs 4-bar move | 0.012 | 0.029 | 0.031 |
| Direction right, 4 bars ahead | 50.5% | 50.6% | 51.8% |
| Direction right, strongest tenth | 51.7% | 53.5% | 54.4% |
| Closes inside the 10-90% band, 4 bars ahead | 79.9% | 79.6% | 79.4% |
| Closes inside the band, 8 bars ahead | 80.0% | 79.6% | 79.2% |
| Strong calls traded: average a trade after costs | +0.052% | +0.111% | -0.330% |
| t-statistic of that average | 0.7 | 0.6 | -0.3 |

The trade test: at each bar, in time order, the strongest 2% of forecasts among the 50 most
traded coins (24h turnover) open a trade in their direction while one of 5 slots is free: in at
the close, out 4 bars later, 0.13% round-trip costs, simple (not log) returns for shorts.

Share of the forecast's moves that comes from each group: Wyckoff 22%, volatility 20%, trend 18%,
momentum 18%, volume 9%, structure 9%, candle 5%.

## What else was tried

- **A model per timeframe.** The weights disagreed from one timeframe to the next and did worse
  out of sample than the pooled ones.
- **Boosted trees (LightGBM) and binned models.** On daily and 4h bars they looked profitable at
  first, but judged long and short apart almost all of it was shorting alts in their 2024-2026
  fall; their long calls lost. Nothing they found carried over cleanly, so the plain ridge weights
  stayed: they are easy to check and do not pretend.

## Checks that the app matches the study

- The C++ readings were compared one by one with the Python study's: on BTCUSDT 1h all 58 match on
  60,346 bars, and on DOGEUSDT 4h too. On SOLUSDT daily the only differences come from five days
  missing in the study's data (live candles have no gaps).
- The chart never looks ahead: each forecast uses only bars up to its close, and the unit tests
  check that adding later bars changes no earlier forecast.
- BTCUSDT 1h over its whole history, as the chart keeps its record: right 49.7% of the time, 81% of
  closes inside the band, strong calls right 47.4%.

## How to read the chart, then

The line is a summary of what the indicators, the structure and the Wyckoff phase say together,
weighed by how much each helped in the past. Most of the time they cancel out and the chart says
**NO CLEAR LEAN**. When it leans, it is right a little more often than not, but not enough to
trade on by itself after fees. The band is a fair guide to how far price is likely to go in the
next 1 to 8 bars. The Auto Trader's scan does not pick this chart; **Auto-trade** on the chart
backtests its strong calls on that market with the Strategy Lab's checks before anything trades.
