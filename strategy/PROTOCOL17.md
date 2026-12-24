# Seventeenth search: smaller coins
Asked for on 24 December 2026 ("Ok do all", to: test the smaller coins properly on past data). These rules were written down before any forecast for a coin under $1M a day was made.

**What was seen before these rules** (same day, looking for what could be improved; all of it on years that eight tests have looked at):
- The forecasts fade: rank correlation with the next 12 hours .054 in 2025, .030 in 2026.
- They fade least where little is traded. By turnover a day (Bybit's share, 0.35 of Binance's), 2025 | 2026: $1M to $1.5M .062 | .054; $1.5M to $5M .050 to .068 | .036 to .043; over $5M .043 to .072 | .022 to .023.
- The app trades coins over $1.5M. There are fewer of them: 256 in 2024, 325 in 2025, 197 in 2026. The rest went below: in 2026 60 coins from $1M to $1.5M, 128 from $0.5M to $1M, 82 from $0.3M to $0.5M, 40 under that.
- The same strategy with a floor of $1M instead of $1.5M: 29.8% against 30.6% a month in 2025, 24.2% against 16.9% in 2026 (large account, Normal); $200 at Max 50.3% against 56.5%, 45.3% against 28.4%. With 20 bps more a trade on the coins under $1.5M still 21.6% and 38.6% in 2026.
- On the choosing years it had been no better (fifteenth search: 54.7% against 55.4% in 2021-23, 29.7% against 30.8% in 2024; hardly any such coins then).

So a lower floor helped in one year of two and that is known: **a gain of the whole book in 2025-26 proves little by itself**. What nobody has looked at are the coins under $1M a day.

## What is tested
The app 0.27.0 as it is (models of January 2025 that learn as they go, by the app's own rule), but for the least turnover a day of the coins it looks at and trades:
- **Step 1: $0.5M. Step 2: $0.3M**, only if step 1 passes. No other floor is tried, nothing is chosen on the way. At most 600 coins instead of 400.
- The coins under the old floor count like all others: in the market's mean, in the places among all coins, in the lessons.
- Costs in the optimiser as they are: fee and 3 bps x root($100M / turnover), at most 50 bps. So a trade in a coin of $0.5M a day has to bring back 48 bps, though a limit order may cost far less.
- **Larger accounts** keep the old floor: a coin must turn over at least 100 times the strategy's money a day (between the new floor and $1.5M). This needs no test, it only goes back to what was tested.

## Accept a step if all of this holds, 2025-01..2026-11
1. **The coins no test has seen** (step 1: $0.5M to $1M; step 2: $0.3M to $0.5M) earn money on their own after costs: profit of the positions in them above zero, luck p <= .05 (20-day blocks), with the price 2 bps through the orders **and 10 bps more on every trade in them**.
2. The whole book makes more a month than the app at the app's worst fall, a tick through and with the 10 bps more; at Normal (large account) and for $200 at Max.
3. $200 at Max: worst fall at most 5 points deeper than the app's.
4. Neither year pays for the other: in 2025 at most 3 points a month less than the app at Normal.

1 to 24 December 2026 is reported only.

**Then Bybit's own numbers**, if they can be had here: what limit orders by the app's rule would have cost on Bybit's own trades in such coins, on days drawn at random. The floor goes no lower than where that is at most 10 bps above what the simulation took.

## Log
**24 December, the check before the test.** `c1.py 1` (the app as it is, made anew by the script that also makes the lower floors) against the forecasts of the last tests: alike .994 to .9999 in every one of the 24 months, slope .99 to 1.01, no coin missing.

**First run of step 1, thrown away.** The script counted every order at market prices: the costs of limit orders were looked up at the wrong hours, so none was found. It showed at once, because the app itself did not come out as it is known: 13.8% a month at Normal instead of 24.1%. What that run said, since it was seen: coins under $1M +0.029% a day at Normal (luck p .25), the whole book 17.9% against 13.8% a month, $200 at Max 19.7% against 17.8%; 1 to 21 December -5.0% against +2.6%. Condition 1 failed in it. The script now checks its costs against those of the last tests (99.3% alike). Nothing else was changed for the second run.

**Step 1, floor $0.5M: not accepted.** The app itself came out as it is known (24.3% a month at Normal, 43.3% for $200 at Max). With the price 2 bps through the orders and 10 bps more in the coins under $1M:
1. Those coins on their own: +0.073% a day at Normal, Sharpe 1.19 (2025 +0.013%, 2026 +0.138%), luck p **.052** where .05 was asked: **no**.
2. More a month at the app's worst fall: 30.0% against 23.2% at Normal, 48.0% against 40.3% for $200 at Max: yes.
3. $200 at Max, worst fall: -29% against -28%: yes.
4. 2025 at Normal: 28.4% against 29.9% a month: yes.

One condition of four failed, by a hair. A line that moves after the result is no line, so the app keeps its floor of $1.5M, step 2 was not run and no other floor was tried.

| a month, limit orders as simulated | 2025 | 2026 | July to November 2026 | Worst fall | 1 to 21 December 2026 |
|---|---|---|---|---|---|
| Normal, the app | 31.4% | 17.1% | 12.1% | -12% | +5.0% |
| Normal, floor $0.5M | 29.9% | 32.1% | 28.6% | -12% | -0.2% |
| $200 at Max, the app | 55.8% | 30.7% | 21.5% | -26% | -2.1% |
| $200 at Max, floor $0.5M | 54.7% | 57.3% | 48.2% | -29% | -5.1% |

- Nearly all of the gain is 2026, the year that gave the idea. The three weeks after it went the other way.
- The costs were not the reason: 99% of the hours of the coins from $0.5M to $1M had their minutes, a limit order paid 8.3 bps in them (6.6 from $1.5M to $5M).
- In the same book the coins from $1M to $1.5M earned +0.145% a day, Sharpe 2.9, p < .001. That is the finding from before these rules again, on the same months: no new proof.
- Bybit's own trades were to be looked at for a lower floor only. The app now counts what its own orders cost (0.28.0).
