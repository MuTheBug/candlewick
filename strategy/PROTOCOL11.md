# Protocol for the eleventh search: a second engine (written before any of it was run)

Of ten ideas only the tenth, the learned engine, earned on years it had not seen. It leaves things lying about:
- It decides every 4 hours and learned to trade an hour after the decision, although the app trades within a minute of it. Filled at once it made 10.4% a month, an hour late 9.2%.
- It looks at every coin on its own. Its positions do not know what moves together.
- It reads candles, funding and the premium. Bybit also publishes minute candles, open interest and the share of accounts that are long.
- It is one kind of model.

Rules:
- **Built on months up to 2023-12.** Everything is chosen on 2021-07..2023-12, each quarter forecast by models fitted on the time before it, as in the tenth search. **Tested once on 2024-01..2026-11.** December 2026, which nobody has looked at with an engine, is shown beside it.
- **Fills at minute prices**: every trade is done at the price two minutes after the decision, plus the fee (5.5 bps) and slippage (1-50 bps by liquidity) as always; also at 2x costs. No resting orders.
- **To beat: the app as it is** (0.23.0: half daily book, half engine, 40% volatility, same limits), with the same fills.
- Steps, in this order; each is kept only if it helps on the building years, in most of those years and at 2x costs:
  1. deciding every hour, and learning from the price right after the decision;
  2. positions that know what moves together;
  3. inputs from minute candles, and each coin's movement without the main common movements;
  4. open interest and the crowd's side;
  5. more to learn from (more hours, more coins), and other kinds of models;
  6. more risk while the forecasts promise more.
- **Accept**: the app's mix with the new engine in place of the old makes more a month at the same worst fall in 2024 and in 2025-26, also at 2x costs, and luck (20-day blocks, gain over the app as it is) has p <= 0.05.
- All variants counted. Everything it needs must be there on Bybit, live, for a phone.

## Log
Numbers: average month (compounded) on 2021-07..2023-12, fills two minutes after the decision; "half" = half the risk in the daily book, as in the app.
- **Data**: minute candles of 5699 coin-months of 2020-2023 (`fetch_minutes.py`), hourly open interest and share of accounts long of 2022-2023 (`fetch_oi.py`; hardly any before December 2021). `engine2.py` gives the tenth's numbers again (4.15 Sharpe, 12.2% a month, filled an hour late).
- **The app as it is**: engine 13.4% (Sharpe 4.50, fall -20%, 8.6% at 2x costs); **half 13.9% (4.00, fall -16%, 10.0% at 2x costs)**. This is what to beat here.
- **Step 1, faster**: every hour instead of every four: more before costs, less after them (12.5% against 13.5% with the same two models; with more patience at best the same). Learning from the price right after the decision: +0.1 Sharpe. Kept: every 4 hours, new labels. Weights of
  the horizons chosen by search, 4-hourly and hourly (`w14.py`, 65 and 28 tried on the same data): 5.25 and 5.17 against 4.95 for the plain mean of 12, 24, 48 hours, so the plain mean stays.
- **Step 2, what moves together**: the coin limits inside the optimiser instead of after it: 14.0% against 12.1% with the same forecasts. Kept. Correlations inside the optimiser as well: 4.25 against 4.22 Sharpe and 12.0% against 14.0%. Dropped.
- **Step 3**: 38 inputs from minute candles: nothing (rank correlation with the next 12 hours 0.054 against 0.055). Dropped. Eleven inputs on **what a coin did beyond what all the others explain** (`w4.py peers`): 0.0615 against 0.0549; 16.8% a month against 14.4%. Kept.
  Learning only that part of the future as well (labels "e", `w10.py`): 0.068 against 0.062, but it fades faster; the mix of both labels is a little better than either (17.4%).
- **Step 4, open interest and the crowd** (25 inputs): 0.0630 against 0.0578 for the next 24 hours. Kept: the mix of eight models makes 18.3% (Sharpe 5.37, fall -12%, 11.5% at 2x costs), half 16.3% (4.58, -14%, 11.4%).
- **What a forecast is worth before costs** (`w13.py`): yearly Sharpe 9-10 in the first 4 hours, 6 in the next, 2.5 a day later. Costs take the rest: 5.9% a month of 24%.
- **One optimiser for the daily book and the engine** (`w15.py`), instead of trading each and adding them up: 18.2% a month, worst month +3%, fall -11%, 12.7% at 2x costs, against 16.3%, 0%, -14%, 11.4%. Kept.
