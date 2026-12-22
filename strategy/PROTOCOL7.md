# Protocol for the seventh search: smaller coins, crowd and spot data, and how much risk the guard buys (written before any of it was run)

2020-07..2026-11 has been searched six times, so nothing here can be proven on it. The rules are the sixth search's, and its count goes on.

## A. Risk
The short guard (in the app, off by default) made the worst falls smaller on all three trading hours. Smaller falls allow bigger positions. No new signal is chosen here.
- Run Normal, High and Max with the guard, at days ending 00:00, 08:00 and 16:00 UTC and the mean of the three, against Normal without it.
- **"Better at no deeper fall" is said only if, at each of the three hours, in 2020-07..2024-12 and in 2025-01..2026-11, the average month is higher and the
  worst fall no deeper than Normal without the guard**, also at 2x costs. More risk always makes more in a good backtest, so the size of a bad year is shown too:
  blocks of 20 days drawn at random, 24 months long, and once more with half the average profit.

## B. New information. Signs are fixed here, before looking
1. **Small coins**: the same 50 settings on coins with $2-10M a day on Bybit (the app only takes $10M and more; a small account can trade less liquid ones).
2. **Open interest** growing faster than the coin's turnover: too much leverage, so lower returns. Open interest against turnover, high: lower.
3. **Crowd**: many accounts long against short: lower returns. Top traders' positions long against the crowd: higher.
4. **Perp against spot turnover**, high or rising: speculation, so lower returns.
- Each is first shown alone by year, then added to the book at a quarter of the risk, with the guard. At most 24 variants, all stored and counted with the 93.
- **Accept** as in `PROTOCOL6.md`: better over all years, in 2025-26 and in 5 of 7 years, at 2x costs, and White's check over every variant p <= 0.05.
- Open interest and crowd numbers are Binance's, standing in for Bybit's, which publishes both.

## Log
- **A, risk: failed.** With the guard, High made more than Normal without it at all three hours, but fell deeper in 2020-07..2024-12 (-36%, -42%, -43% against -25%,
  -31%, -27%), and at 08:00 in 2025-26 too. The smaller falls belong to 2025-26 only, so the guard does not pay for bigger positions.

| Average month / worst fall, day ends 00:00 | 2020-07..2024-12 | 2025-01..2026-11 | Two years drawn at random: 1 in 20 falls more than | Same, half the profit |
|---|---|---|---|---|
| Normal | 7.7% / -25% | 5.1% / -25% | 38% | 54% |
| Normal + guard | 8.2% / -25% | 5.9% / -16% | 30% | 49% |
| High + guard | 12.0% / -36% | 8.8% / -23% | 43% | 65% |
| Max + guard | 15.8% / -46% | 11.4% / -29% | 53% | 76% |

- **B1, small coins: failed.** Alone: Sharpe 0.1, -1.5% a month in 2025-26, -3.6% at 2x costs. A quarter of the risk in it costs the book 0.4 Sharpe.
- **B2, B3, open interest and crowd** (from December 2021): failed. The steadiest, crowd long, was right in 3 of 5 years and lost 1.9% a month in 2025-26. Every mix scored below the book with the guard alone
  (Sharpe 2.29-2.56 against 2.60).
- **B4, perp against spot turnover: failed.** It paid up to 2024 and lost 5-9% a month alone in 2025-26.
- 18 variants, 116 counted with the sixth search's. White's check: p 0.63 for the best of all of them. **Nothing accepted.**

## C. Rounding for small accounts (added after A and B had failed, so not one of the ideas above)
Not a signal: a $200 account cannot place its smallest orders, so it does not hold the book it should. Judged by how closely it follows the full book, not by profit.
`small_orders.py`: on each side, what is too small to order is pooled into the largest of those positions, one smallest order each, never more than double a coin's
target nor past the caps.

| Off the full book, a year (2020-24 / 2025-26) | $50 | $100 | $200 | $300 | $500 | $1,000 |
|---|---|---|---|---|---|---|
| Too small is left out (before) | 31% / 34% | 22% / 27% | 15% / 17% | 10% / 12% | 6% / 8% | 3.3% / 3.5% |
| Pooled | 39% / 41% | 16% / 19% | 11% / 13% | 8% / 9% | 5% / 6% | 2.5% / 2.8% |

- Closer at every size from $100 up, in both periods; worse at $50. **In the app from $100 up.**
- 2025-26 with profits kept in, average month: $200 3.9% -> 4.5%, $500 4.5% -> 5.1%, $2,000 5.0% -> 5.0%. The gain is within luck (at a fixed $100 it was -0.6 points); the
  closer fit is not. Up to about $500 it should bring a small account nearer to the full book's result, not past it.
