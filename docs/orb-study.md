# Opening range breakout (ORB) on crypto: backtest

The opening range breakout trades the first break of the high or low of a session's first
minutes. This study tested it on 5-minute bars of 107 Binance perpetuals, 2020-2026, with the
same rules as the other studies:

- every variant was fixed before any result was seen;
- variants were chosen on 2020-23 and read once on 2024-26;
- results are after fees, slippage and funding;
- each variant was compared with a control that enters the same trade at a random later moment.

Short answer: **it does not pay.**

- **After costs, none of the 1,728 variants made money in 2024-26.** About 1% did in 2020-23,
  and only barely.
- **The best variant on 2020-23 lost −0.070R a trade on 2024-26** (t −2.8, 10,553 trades). It
  traded the New York open with a 60-minute range, followed the break, put the stop at the
  other side of the range, and aimed for 3R.
- **Before costs, the New York open has a small real edge.** Following the break of the first
  30-60 minutes after 09:30 New York made about +0.04 to +0.13R a trade, and beat random entry
  times in both periods.
- **Costs take about 0.11-0.13R a trade, more than that edge:** 0.055% fee and 0.02% slippage
  on each side, plus funding.
- **BTC alone:** no variant made money after costs in either period. **ETH alone:** 2% and 1% did.

## What was tested

- **Data:** 5-minute candles of every Binance USDT-M perpetual that was among the 10 most traded
  in any month of 2020-2026, with delisted coins kept (107 coins).
- **Which coins count:** each month, only the 10 most traded coins, by the volume of the 30 days
  before that month.
- **Choosing and testing:** variants were chosen on 2020-02..2023-12 and read once on
  2024-01..2026-11.

**The rule:**

1. At the session's open, the high and low of its first minutes are the range.
2. The first 5-minute bar that trades past one side triggers a stop order at that price. The
   fill is at the bar's open if it gapped past. A bar that breaks both sides is skipped.
3. The position is held until its stop, its target or the time limit.

**The variants** (1,728 in all, every combination):

| | choices |
|---|---|
| session open | 00:00 UTC (the daily candle, also Tokyo's open), London 08:00, New York 09:30 (local time, with daylight saving) |
| range | the first 5, 15, 30 or 60 minutes |
| way | follow the break, or fade it (the other side at the same price and the same distance) |
| stop | the other side of the range, or 0.25 × the daily ATR 14 |
| target | 1R, 2R, 3R or none |
| time limit | 4, 8 or 16 hours after the range closes |
| filter | none; trend (only the side of yesterday's close against its 50-day EMA); narrow ranges (smaller than their median of the 60 days before, in daily ATRs) |

**Costs and sizing:**

- 0.055% fee and 0.02% slippage on each side.
- Funding is paid or received at every funding time the trade is held.
- Positions are capped at 2× equity at 1% risk. A stop under 0.5% away is sized down, so its
  fees cannot exceed 0.3R.
- R is capped to [−3, +10].
- When a 5-minute bar is ambiguous, the trade gets the worse outcome: a stop and a target in
  one bar count as the stop, a stop in the entry bar counts, and a target in the entry bar
  does not.

**The control:** the same trade (side, stop distance in %, target and time limit) entered at
the open of a random later bar in the same window.

**Checking the backtest:** a slow trade-by-trade version on BTC gave the same trades and the
same total R in each of the three months checked (2021-05, 2024-03, 2026-10).

## Results

### Every variant

| | 2020-23 | 2024-26 |
|---|---|---|
| variants above 0 after costs | 1% (median −0.109R) | 0% (median −0.128R) |
| variants above 0 before costs | 52% (median +0.003R) | 50% (median +0.001R) |

The variants' t-statistics in the two periods agree closely (rank correlation +0.75). The
ordering is stable; it is just stably negative after costs.

### Families, after costs (median R a trade, 2020-23 | 2024-26)

| | 2020-23 | 2024-26 |
|---|---|---|
| 00:00 UTC | −0.101 | −0.139 |
| London 08:00 | −0.119 | −0.130 |
| New York 09:30 | −0.115 | −0.119 |
| follow the break | −0.089 | −0.115 |
| fade the break | −0.140 | −0.137 |
| 5 / 15 / 30 / 60 min range | −0.125 / −0.122 / −0.103 / −0.089 | −0.139 / −0.139 / −0.132 / −0.116 |
| stop at the range / 0.25 ATR | −0.173 / −0.083 | −0.194 / −0.092 |
| trend filter / narrow ranges / none | −0.118 / −0.107 / −0.103 | −0.125 / −0.132 / −0.127 |

Longer ranges and wider stops lose less, mostly because costs weigh less on a wider stop.

### Before costs (median R a trade of the session's variants)

| | 2020-23 | 2024-26 |
|---|---|---|
| New York, follow | +0.064 | +0.043 |
| London, follow | +0.027 | +0.054 |
| 00:00 UTC, follow | +0.023 | −0.034 |
| New York, fade | −0.070 | −0.028 |

### The variant chosen on 2020-23

**New York 09:30, 60-minute range, follow, stop at the other side, target 3R, out after 16 h.**

| | trades | R a trade (t) | before costs | control | over the control |
|---|---|---|---|---|---|
| 2020-23 | 13,999 | +0.017 (+0.7) | +0.134 | −0.101 | t +4.7 |
| 2024-26 | 10,553 | **−0.070 (−2.8)** | +0.038 | −0.132 | t +2.6 |

R a trade by year (about 3,500 trades a year):

| 2020 | 2021 | 2022 | 2023 | 2024 | 2025 | 2026 |
|---|---|---|---|---|---|---|
| −0.011 | +0.035 | +0.112 | −0.064 | −0.092 | −0.111 | −0.001 |

The best of the other sessions and ways, chosen on 2020-23 and read on 2024-26:

| best of | 2024-26 R a trade |
|---|---|
| 00:00 UTC, follow | −0.223 |
| 00:00 UTC, fade | −0.031 |
| London, follow | −0.052 |
| London, fade | −0.121 |
| New York, fade | −0.119 |

### BTC and ETH on their own

**BTC:**

- No variant made money after costs, in either period (medians −0.167R and −0.204R).
- Its best on 2020-23 made +0.009R there and −0.119R on 2024-26.

**ETH:**

- 2% of variants made money on 2020-23 and 1% on 2024-26.
- Its best on 2020-23 traded the New York open with a 60-minute range and the trend filter. It
  made +0.092R there (t 1.4) and −0.025R on 2024-26.

## What it means

- **The New York open does move crypto.** A break of its first 30-60 minutes tends to carry on,
  more than at random times. That showed in both periods.
- **The move is too small to pay for itself.** It is a few hundredths of the stop distance,
  while a stop-order entry and exit cost about a tenth of it.
- **Cheaper fills would change the sums, but this was not tested.** Maker fees or rebates would
  help, but a breakout cannot be entered with a resting limit order without missing the trades
  that run.
- **Not added to the app.** With no variant paying after costs in the test years, ORB is not
  in the Strategy Lab or the Auto Trader. The tools below reproduce the numbers.

## Reproduce

See [tools/orb-study/README.md](../tools/orb-study/README.md).
