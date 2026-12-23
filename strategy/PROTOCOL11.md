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
- **Step 5, more to learn from**: models that learned from the 200 most traded coins over $3M a day, trading only the usual 100 over $10M: 19.6% a month against 17.6% (engine alone, same five models). Kept. Trading the small coins as well: 13.0%; the book then leans short on
  the whole market, and with that hedged the small coins earn the same before costs and cost more. Dropped. Open interest for the wide table too: 0.072 against 0.068.
- **Another kind of model**: a small network (87 inputs and each one's place among the coins of the hour; 96 and 48 units; all horizons and both labels at once) ranks the coins as well as the trees, and the two together better than either: 0.068 against 0.061 (trees) and 0.062.
  A larger one and one without a view of the whole field: no better.
- **Step 6, more risk while more is promised**: on the fifth of days with the highest expected profit it made a Sharpe of 9.0, on the others 2.2-6.4 (`w19.py`), but it already takes twice the risk on those days. Nothing to add.
- About 200 variants in all, 93 of them the search for the weights of the horizons.

## The one candidate, frozen before its test
`second.py` (inputs, labels), `second_fit.py` (models), `second_trade.py` (positions), `rounds/w21.py` (the test).
- **Inputs**: the first engine's 51, 11 on what a coin did beyond its peers (correlations of 4-hour moves over 199 days, half-life 30 days, up to a day before the decision), 25 on open interest and accounts long. Bybit publishes all of it for the last 200 days.
- **Models**: the plain mean of six tree models (labels without the market and beyond the peers; 12, 24, 48 hours) and of four networks that differ only in their starting numbers; half and half. All past data, fitted again each quarter.
- **Positions**: every 4 hours, one optimiser for the daily book and the engine, half the risk each, cost x1.5, 40% volatility, the app's limits (3x, 25% a coin, 5% an alt short), the 100 most traded coins over $10M a day.
- On the building years, with two of the four networks: **22.2% a month (Sharpe 6.14; 9.6, 4.4, 5.9 by year), worst month -3%, fall -11%; 15.4% at 2x costs**. The app as it is: 13.9% (4.04), 0%, -14%; 10.1%. These years chose it, so the test will be worse.
- Inputs and labels are the same with everything after June 2022 removed (gaps up to 0.004, from where the correlation sums begin).
- With all four networks, still on the building years: 22.5% a month (6.21), worst month -1%, fall -11%; 15.9% at 2x costs.

## The test (`rounds/w21.py`, run once on 23 December 2026): not passed
Sharpe, average month, worst fall, and the average month if sized to the app's own worst fall. Both with the same fills, two minutes after the decision.

| | 2024 | 2025-01..2026-11 | luck p |
|---|---|---|---|
| The app as it is | 3.39, 11.3%, -16% | 2.93, 10.1%, -21% | |
| **The candidate** | 4.42, 14.3%, -12%; 19.4% | 3.07, 10.9%, -24%; **9.6%** | **0.19** |
| The app, costs x2 | 2.57, 8.2%, -21% | 2.42, 8.1%, -24% | |
| **The candidate, costs x2** | 3.42, 10.6%, -14%; 17.1% | 2.54, 8.8%, -25%; 8.5% | 0.23 |

- **Refused, on two counts**: at the same worst fall it makes less in 2025-26 (9.6% against 10.1%), and over both periods the gain (+0.40 Sharpe) is within luck. The app stays as it is.
- All 35 months: 12.0% against 10.5% a month, 29 against 26 months won, worst month -14% (April 2026) against -16% (November 2026). December 2026 to the 21st: +20% against +11%.
- Looking back, which proves nothing: the forecasts rank the coins better than the first engine's in 2024 (0.073 against 0.041) and 2026 (0.040 against 0.012) and as well in 2025 (0.084 against 0.086). The networks alone made 14.9% and 11.1% (p 0.11), the trees alone
  8.7% and 7.9%. Three quarters of the extra Sharpe seen on 2021-2023 (+2.2) is gone, as it goes with 200 variants chosen on 30 months.
- The inputs were 99% complete in every quarter and the first engine's forecasts came out identical where they could be compared, so it is no fault in the data.
- Not checked: open interest and accounts long were read from Binance's public files, since Bybit's interface refuses this machine; Bybit's own numbers may behave differently.

