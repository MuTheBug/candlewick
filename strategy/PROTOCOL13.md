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

## The one test (23 December 2026, `rounds/y2.py test`)
Sharpe, average month, worst fall; in brackets the average month at the worst fall of the app with limit orders.

| | 2024 | 2025-01..2026-11 | luck |
|---|---|---|---|
| The app with limit orders | 4.41, 15.1%, -16% | 3.62, 12.8%, -22% | |
| **Candidate** | **5.85, 19.3%, -11% (30.4%)** | **4.15, 15.1%, -20% (17.0%)** | **+0.79, p 0.0024** |
| The app, 2 bps through | 4.16, 14.2%, -17% | 3.52, 12.4%, -22% | |
| Candidate, 2 bps through | 5.55, 18.3%, -11% (30.0%) | 4.04, 14.7%, -20% (16.6%) | +0.78, p 0.0024 |
| For the record: the first engine alone, one optimiser | 4.89, 17.0%, -14% (20.1%) | 3.75, 13.0%, -19% (15.2%) | +0.25, p 0.088 |

**Passed.** Months won 92% and 87% against 75% and 87%; worst month -8% against -18%.
- Candidate by month: 2024 +5 +36 +37 +27 -3 +23 +10 +3 +14 +11 +64 +21; 2025 +40 +6 +27 +12 +26 +23 +33 +18 +18 +23 +13 +18; 2026 +13 +7 +9 -8 +20 -6 +14 +51 +3 +14 -8, December to the 21st +15 (the app with limit orders +8).
- **2026 is weaker than 2024 and 2025, and one month (August, +51%) is most of it.**
- Accounts that stay at one size: $200: 13.5% against 12.1% in 2025-26 (17.6% against 12.6% in 2024), p 0.025; $1,000: 14.9% against 12.8% (19.1% against 15.1%), p 0.007.
- `y2.py doubt`, candidate and app with limit orders, 2025-01..2026-11 (2024): all at market with the slippage of the earlier tests 13.1% and 10.8% (15.6% and 11.7%); every trade twice as dear 13.4% and 11.2% (16.2% and 12.4%); traded 4 hours later 12.0% and 10.4% (13.2% and 10.5%); 12 hours later 8.3% and 7.6% (10.3% and 7.8%); without its ten best coins 10.6% and 9.2% (13.6% and 8.0%); without its ten best days 12.6% and 10.2% (16.2% and 11.9%).

## Accounts of about 100 dollars (found after the test)
- 100 dollars put in on 1 April 2024 fell by 43% that summer while larger accounts fell by 11%. The reason: Bybit's smallest order is 5 dollars and a coin sold short may be 5% of the account at most, so **under 100 dollars there are no shorts and the book is a bet on rising prices**. The app as it is (0.23.0) has the same rule, with orders of 5.10 dollars at least and nothing rounded up below 100 dollars: no shorts under 102 dollars.
- Mended on 2021-07..2023-12 (`y1.py tiny`, 7 ways): a coin may be sold short for one smallest order while that is at most 10% of the account, and orders are rounded up from a quarter of the smallest instead of half, at any size. Average month and worst fall of an account that stays at this size, now and mended (`y1.py tiny rule`):

| | $60 | $80 | $100 | $110 | $150 | $200 | $500 |
|---|---|---|---|---|---|---|---|
| Candidate, now | 7.2% -21% | 9.7% -25% | 12.5% -58% | 26.9% -10% | 25.1% -12% | 25.9% -12% | 27.3% -10% |
| Candidate, mended | 34.3% -15% | 31.7% -12% | 29.1% -11% | 28.6% -12% | 26.6% -12% | 25.8% -13% | 27.5% -10% |
| The app with limit orders, now | 4.9% -24% | 5.8% -32% | 7.6% -61% | 15.7% -16% | 16.8% -14% | 17.0% -15% | 17.6% -15% |
| The app with limit orders, mended | 19.7% -21% | 17.8% -17% | 17.7% -17% | 17.4% -17% | 17.3% -14% | 16.6% -15% | 17.4% -15% |

- 100 dollars for two years from each month of 2024, profits left in (`y2.py mended`): the app now (market orders) 694 to 1,766 dollars, worst fall -34%; candidate with the app's rule 1,368 to 5,838, -28%; **candidate mended 2,431 to 7,864, middle 4,548, worst fall -20%, never below 90 dollars**; with the price 2 bps through the orders 2,207 to 6,195.

## A second question, written before its answer: without open interest (`VERSION=p`)
What goes into the app must read Bybit's own numbers. Candles and funding are checked there; open interest and accounts long cannot be from here. So the version on candles and funding alone (62 inputs, 26.0% on 2021-2023) faces **the same test and the same bar**: more a month at the same worst fall in both periods, a tick through and 2 bps through, p <= 0.025. If it passes, it is the one for the app. If not, the app needs open interest, and a check of Bybit's numbers on the phone first.

**It failed** (`VERSION=p y2.py test`, 23 December 2026): more a month in both periods, but not surely enough.

| | 2024 | 2025-01..2026-11 | luck |
|---|---|---|---|
| Without open interest | 5.20, 17.1%, -11% (26.4%) | 3.93, 14.1%, -18% (17.5%) | +0.45, p 0.031 |
| 2 bps through | 4.92, 16.1%, -11% (26.0%) | 3.84, 13.7%, -18% (17.1%) | p 0.032 |

- By month: 2024 +3 +35 +45 +25 -6 +18 +7 +2 +11 +8 +56 +17; 2025 +42 +6 +22 +14 +20 +19 +36 +23 +23 +20 +11 +14; 2026 +8 +5 +6 -3 +19 -5 +11 +50 -1 +13 -10, December to the 21st +14.
- So the app gets the candidate that passed, reads open interest and accounts long from Bybit, and **holds them at every decision against the numbers the engine learned from**. When they do not look alike, the version without them takes its place.

## In the app (0.24.0)
Not another search: is what the app does the version that was tested?
- **No memory.** At each decision the app reads 200 days of candles and works the last 90 days out again (`appengine2.py`, `src/auto/learned.*`). Over the whole test that makes 18.8% a month, -12% (2024) and 15.5%, -21% (2025-26), p 0.007, 0.997 alike day by day with the tested version (`y3.py replay`).
- **The daily book counts for about a third of the risk, not half.** The size of the engine's own bets, which translates the book into its units, is measured by what they make in the first hour after each decision only. That is how it was chosen and tested, so it is kept.
- **Models** fitted once more on everything: the first engine to 1 December 2026, the second to 22 December (`learn.py`, `learn2.py`). Checked against LightGBM and the networks as fitted.
- **200 days against all of history** on three dates (`y3.py sample`): forecasts 0.999 alike, positions off by 0.03 of 2.30.
- **C++ against Python** on three dates with 378 to 410 coins (`y4.py`, since then replaced by `z61.py`): positions off by less than 0.001 of 2 to 3. A decision takes 5 to 8 seconds on this computer.
- **The check on Bybit's numbers** (`learn2.looks`): both known for 80% of the coins and hours, forecasts with and without them at least 0.7 alike, and at most one of the 25 inputs outside what it was in any quarter since 2022. At 45 moments of 2024-2026 none was; the forecasts were 0.87 to 0.93 alike in every quarter. Numbers made wrong on purpose, two dates (`y3.py wrong`):

| | forecasts against the right ones | inputs that look odd | used |
|---|---|---|---|
| Open interest counted on both sides (as Bybit's documents say it is), an hour late, or ratios of two digits | 0.99 to 1.00 | 0 | yes |
| A day late | 0.93 | 0 | yes |
| Open interest twice as jumpy | 0.91 | 1 | yes |
| Open interest in dollars | 0.93 | 2 to 4 | no |
| Accounts short for long | 0.78 | 2 | no |
| Share for ratio; half as jumpy; one value a day | 0.93; 0.98; 0.96 | 8; 6; 6 | no |
| Another coin's; a third of the coins missing | 0.84; 0.98 | known for 56%; 66% | no |

- **The app's own download and decisions on the real past** (`x11.py`, since then replaced by `z61.py`): a stand-in for Bybit served the history as it stood on 17 June 2025 and 21 April 2026, to an app that knew nothing and then went on 4 hours at a time. Every hour it read was right in all columns (accounts to Bybit's four digits), and its targets were 0.004 to 0.037 off the reference's 1.6 to 2.5 in five decisions; what is left comes from coins delisted since, which the app cannot see. It showed one fault, now mended: the app stopped at the first gap in a coin's open interest.
- **The numbers on its screens** (`y5.py`), January 2025 to November 2026, a limit order filled only when the price went 2 bps past it: Normal risk 15.0% a month, worst month -9%, worst fall -21%, 20 of 23 months won, 2026 alone 9.3%; with the short guard 16.0%, -7%, -15%, 11.1%. By month +36 +5 +29 +12 +28 +21 +31 +18 +18 +23 +12 +17; +14 +8 +8 -8 +20 -6 +15 +52 +6 +14 -9.
- Accounts that stay at one size, the rule of 0.23.0 and the mended one: $100 2.1% and 17.7% a month, $200 13.4% and 13.1%, $500 14.3% and 14.4%, $1,000 14.8% and 15.1%, $2,000 15.1% and 15.1%. The mended rule is for the smallest accounts; from $200 on it changes nothing that counts.
- **Not known from here**: how limit orders fill on Bybit itself, and whether its open interest and accounts long look like Binance's.
