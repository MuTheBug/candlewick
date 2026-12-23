# Thirteenth search: what cheaper trading makes possible
Asked for on 23 December 2026 ("Can we make it better?"), after limit orders passed their test (`PROTOCOL12.md`). Written before any result.

- **Why**: a trade costs about 5 bps with limit orders, not the 10.6 every earlier search reckoned with. Ideas that were good before costs and fell to them deserve a second look.
- **To beat**: the app with limit orders and the engine moving at 0.7 times the cost: 17.8% a month on 2021-07..2023-12; 15.1% in 2024 and 12.8% in 2025-01..2026-11.
- **Costs**: as in `PROTOCOL12.md`: limit orders one tick better than the last price, moved every minute, after 15 minutes the rest at market; everything also with the price 2 bps through the order.
- **Ideas**, all chosen on 2021-07..2023-12 only:
  1. decide every hour, or every two, instead of every four, with the app's own inputs and models;
  2. the second engine's forecasts (`PROTOCOL11.md`, frozen there) beside the first's;
  3. the first order one minute after the decision instead of two;
  4. another split of the risk between the daily book and the engine.
- **One test** of one candidate on 2024-01..2026-11. **Accept** if it makes more a month at the same worst fall in 2024 and in 2025-26, with a tick through and with 2 bps through, and luck (20-day blocks, against the app with limit orders) has p <= 0.05; **p <= 0.025 if the second engine is part of it**, since its forecasts were tried on these years once before.
- These years have now been looked at by three tests. A pass here means less than the first one did.

## Log
Average month on 2021-07..2023-12 with limit orders a tick through (with the price 2 bps through); Sharpe; worst fall. The app with limit orders: 17.8% (16.9%), 4.93, -14%.
- **Deciding more often** (`rounds/y1.py hours`, 9 ways; the same inputs, models learned again from the price right after the decision): every 4 hours 19.0% (18.1%), 5.23; every 2 hours 19.1% (18.1%), 5.36; every hour 19.3% (18.2%), 5.44. Too little for a phone that has to wake up every hour. Dropped.
- **Both engines** (`y1.py second`, 24 ways): one optimiser for the daily book and the engine instead of trading them apart: 19.9% against 17.8% with the first engine alone. The second engine: 27.6% (26.0%), 7.21, -14%. **The mean of both engines' forecasts: 27.7% (26.4%), 7.46, -11%.** The hurdle hardly matters between 0.5 and 1 times the cost, so 0.7 stays.
- **The split with the daily book** (`y1.py split`, 6 ways): 0%, 25%, 35%, 50%, 65%, 80% of the risk in it: Sharpe 7.75, 7.71, 7.69, 7.46, 6.71, 5.12, worst fall -16%, -14%, -13%, -11%, -11%, -12%. Half stays.
- **Ordering sooner or later** (`y1.py sooner`, 5 ways): the first order 1, 2, 3, 5, 10 minutes after the decision: 28.0%, 27.7%, 27.1%, 26.7%, 26.4%. A phone that is late loses about a point. Two minutes stay.
- **Without open interest and accounts long**: the tests read them from Binance's files, and whether Bybit's own numbers behave the same cannot be checked from here. The second engine is fitted again on candles and funding alone (62 inputs). Decided before seeing it: unless that costs more than 1.5 points a month or 0.3 of Sharpe in the final mix, the version without them is the candidate.
  Result (`y1.py plain`): 26.0% (24.7%), 7.05, -12% against 27.7% (26.4%), 7.46, -11%. It costs 1.7 points and 0.41 of Sharpe, more than allowed, so **the version with open interest is the candidate**. If it goes into the app, the version without it is the one to fall back on.

## Frozen before the test (`rounds/y2.py`, VERSION empty)
- **The mean of the first engine's forecasts and the second's as frozen in `PROTOCOL11.md`; one optimiser for the daily book and the engines, half the risk each; the engine moves when the forecast pays 0.7 times the cost; limit orders as in `PROTOCOL12.md`; every 4 hours.** 27.7% a month on 2021-2023.
- Judged against the app with limit orders on 2024-01..2026-11 by the rules above: p <= 0.025. About 46 variants in this search.

