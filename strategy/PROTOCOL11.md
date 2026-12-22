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
