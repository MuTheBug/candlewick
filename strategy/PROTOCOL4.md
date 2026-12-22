# Protocol for the fourth search: a different approach (written before any of it was run)

The daily ranking book is left out entirely. Goal: more profit per month. Everything is reported by month: average, share of months won, worst month.

- **Find on 2020-07..2023-12. 2024 chooses** between at most five finalists. **2025-01..2026-11 once, for one.** That period is known from other
  strategies, so it is a weak test. 1-21 December 2026 beside it.
- **Same costs**: 5.5 bps taker + 1-50 bps slippage by liquidity on every fill, real funding, Bybit data only. Also at 2x costs and with fills an hour late.
- **Compared at the same worst fall** as the daily book, not at more leverage.
- **Accept** only if in 2024 and in 2025-26 its average month beats the daily book's (2025-26: 5.1% compounded) with a worst fall no deeper than 30%.

Families, all on hourly candles, each first as a plain table of what happens after the event, by year:
1. Breakouts and volume surges, ridden for hours to days, long and short.
2. Reversal of moves the market does not share, hours to a day.
3. Crashes bought, squeezes sold.
4. BTC leading the others.
5. Hours of the day, days of the week, the hours around funding.
6. Quiet ranges that break.
7. Few coins, long trends, trailing exits.

## Log
- 2020-07..2023-12, event tables: hourly breakouts, reversals, BTC leading, hours and weekdays: at or below the ~20 bps round trip. Dropped.
- Trend riding (`ride.py`, break of a 3-14 day range in the direction of BTC's trend, trailing exit; 124 single runs, then 28 variants each averaged over 6
  settings): Sharpe 0.6-1.3, 1-3% a month at a 25% fall. Too little.
- **Resting orders that catch wicks** (`wick.py`): buy orders 8-20 hourly volatilities below the last hourly close, out at market 4 hours after the fill. Every year
  2020-2023 made money. About 50 runs. Selling spikes the same way makes little. Holding 8 hours or longer brings back big falls (-24%).
  Most of the profit is the bounce inside the hour of the fill: paid at the worse of the order price and that hour's close it makes 2% a month instead of 6-7%.

## The five finalists for 2024, frozen before that run
Buy side only, 60 most traded coins, all orders together never more than 3x equity (5% a coin), 4 hours, price must trade 0.3% beyond the order.
A: 12 volatilities. B: 8, 12 and 18, a third each. C: 10, 14 and 20. D: A with the larger of the 20-day and the last day's volatility. E: B with that.
Chosen by the average month in 2024 at a 25% fall, if B-like neighbours agree. The no-bounce version is shown beside it.

## 2024
| | Average month | Months won | Worst fall | At a 25% fall | Without the bounce |
|---|---|---|---|---|---|
| A | +12.0% | 83% | -3% | +95.1% | +2.5% |
| **B** | **+9.5%** | **92%** | **-2%** | **+95.5%** | +0.9% |
| C | +9.0% | 83% | -2% | +92.5% | +1.3% |
| D | +8.4% | 83% | -1% | +83.1% | +1.4% |
| E | +7.7% | 92% | -0% | +85.4% | +0.8% |
| Daily book | +7.0% | | -25% | +7.0% | |

"At a 25% fall" only ranks them (up to 12 times the size, 36x equity: not tradable). Minute candles of 260 of the 2024 fills: at each one $1M or more (half of them
over $13M) traded in the minutes below the order; 5 minutes later the price was 3.3% above it on average.

**Chosen: B, at 3x equity for all orders together.** Its one test: `python3 final_wick.py test B` (2025-01..2026-11). It must beat 5.1% a month with a worst fall
no deeper than 30%, also at 2x costs and with 1% through.

## Result of the test: failed
| B, 2025-01..2026-11 | Average month | Months won | Worst month | Worst fall |
|---|---|---|---|---|
| As frozen | +0.2% | 57% | -20% | -21% |
| 2x costs | +0.0% | 57% | -21% | -21% |
| 1% through | -0.3% | 61% | -19% | -20% |
| Daily book, same period (Normal) | +5.0% | 70% | -22% | -26% |

- **Nothing accepted.** 1-21 December 2026: B -4.6%.
- Why (looked at afterwards): crashes of single coins stopped bouncing. Four hours after the fill they were 0.4-8% up in every half-year to 2024H1, then 1-4% down in
  every one to 2026H1. Crashes of the whole market still bounced but came in 14 hours of 2025-26, against 41 of 2023-24. On 10 October 2025 the orders filled
  far above the lows (-15% that day, -7% the next).
- Using only whole-market crashes would look better on 2025-26, but that is hindsight on the test, so it was not run.
- Lesson: five good years, a clean validation year, real fills at minute level, and it still stopped working. The daily book can stop the same way.
