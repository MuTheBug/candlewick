# Sixteenth search: acting sooner, trading cheaper
Asked for on 24 December 2026 ("Can we make it more profitable"), after 0.25.0 went into the app. Rules written down before the first look.

- **To beat: the app 0.25.0** (the candidate of search 15): 24.5% a month in 2025-01..2026-11, worst fall -13%; 10.0% from June to November 2026.
- **Choosing years: 2021-07..2024-12**, always shown as two stretches side by side (2021-07..2023-12 | 2024). A change is taken only if neither stretch pays for the other. The models stay as they are: fitted anew every month on what was known before it.
- **What will be tried**, settled now:
  1. at which minutes of the hour the forecasts come true (no profit looked at, only where it falls);
  2. orders: the first one sooner; at once at market or patiently, by what the price did in the last minutes;
  3. the cap on all positions together inside the optimiser, instead of cutting every position alike;
  4. decisions every 30 or 15 minutes, with the same models on readings whose hours end at a half or a quarter.
- **One test** of one frozen candidate on 2025-01..2026-11 (the eighth test to look at these years). **Accept** if all of this holds: more a month than the app at the app's worst fall, with a tick through and with 2 bps through; luck (20-day blocks, against the app) p <= 0.006; more from June to November 2026 as well, the months that count most for what comes next.
- 1 to 21 December 2026 has not been read by any test. It is far too short to decide anything and will only be reported, for the app and the candidate alike.
- Every variant looked at is counted.

## Log
Average month, Sharpe, worst fall on 2021-07..2023-12 | 2024 (limit orders a tick through; 2 bps through in brackets where given).

**To beat** (0.25.0 on these years): 71.1% (65.1%), Sharpe 12.29, -10% | 42.3% (39.8%), 10.45, -4%.

1. **Where in the hour the profit falls** (`rounds/a1.py`; nothing chosen). What the app buys has gone up, and what it sells down, since the hour's end by, in bps: 1.9 | 1.1 after one minute, 3.5 | 1.8 after 5, 4.3 | 3.0 after 15, 6.7 | 5.2 after an hour, 12.6 | 12.7 after four, 17.0 | 18.8 after eight. What it holds earns only a little more just after the hour (13% | 23% of an hour's profit in its first five minutes; 8% if it were even).
2. **Orders** (`rounds/a2.py`; 8 ways). A trade costs 5.60 | 5.43 bps now (limit order from minute 2, the rest at market after 15). From minute 1: 5.16 | 5.08. **At once: 3.89 | 4.17.** Waiting 30 or 58 minutes: 5.54 | 5.36 and 5.53 | 5.34. At market: 10 to 13.5. So only sooner is cheaper, not more patient. The last minutes do say where the next 15 go (-2.9 to +7.6 | +8.9 bps between the outer tenths, on months not learned from), but not enough to pay for the market, and waiting gains nothing: dropped.
3. **The cap on all positions** (`rounds/a3.py`; 6 runs). A price on every dollar held, rising while the book is over 5 times the account, instead of cutting every position alike; without the price the program gives 0.25.0's positions to the last digit.
   - price moving 1% an hour: 79.3% (72.9%), 12.07, -11% | 51.6% (48.4%), 10.19, -4%
   - **2% an hour: 80.5% (73.8%), 12.13, -10% | 53.1% (49.8%), 10.21, -5%**
   - 5% an hour: 81.7% (75.0%), 12.18, -10% | 53.9% (50.4%), 10.07, -6%
   - 2% an hour with the risk x 0.85: 74.0% (67.9%), 12.34, -9% | 47.6% (44.7%), 10.24, -4%
   - for comparison, no price and a cap of 7: 87.5% (80.1%), 11.93, -10% | 54.2% (50.7%), 10.05, -5%
4. **Is a forecast worth the same everywhere?** (`rounds/a4.py`; nothing traded). What came for each unit forecast, by side, size, volatility, turnover, age, hour, day, market, last moves, funding: where one stretch says more, the other mostly says less. Only three groups agree in both: coins just after a big fall or a big hour (1.1 to 1.9 times the usual), a market moving much more than usual (1.3), coins that pay a little funding (1.1 to 1.4).
5. **Forecasts between the hours** (`rounds/a5.py`): the same monthly models on the same 211 readings, made from hours that end at half past. Checked: hours shifted by 60 minutes are the next hours to the last digit; the full hours made anew are 0.9999 like the kept ones. They are as good as the full hour's (`rounds/a7.py`); the mean with the one before is no better.
