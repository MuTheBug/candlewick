# Twelfth test: limit orders for the app's trades
Asked for on 23 December 2026, after the second engine failed. No new forecasts: the same positions as the app takes today, bought and sold more cheaply. Written before any result.

- **Why**: in 2024-01..2026-11 the app trades 0.67 times the account a day with market orders and pays 2.1% of the account a month for it: 5.5 bps fee and 4.8 bps slippage on average. An order that waits in the book pays 2 bps and no spread, but the price can run away while it waits.
- **Data**: minute candles of the four hours after every decision (every 4 hours), for every coin the app can hold.
- **The order**: two minutes after the decision, when the market order would be filled, a limit order one tick better than the last price, so that it cannot cross. **It counts as filled only when a later price goes through it by at least a tick**; touching it is not enough.
  Fee 2 bps. Every few minutes it is moved to the last price again. After a deadline what is left goes at market: taker fee and slippage as always, at the price of that minute.
- **Choose on 2021-07..2023-12 only**: how often to move it, the deadline, how far from the price, and whether to trade more now that it costs less. All variants counted.
- **One test on 2024-01..2026-11**, against the app as it is with market orders. **Accept** if it makes more a month at the same worst fall in 2024 and in 2025-26, and still does when
  (a) market orders have only half the slippage assumed so far, which is a guess of mine, and (b) a limit order needs the price to go 5 bps through it; and if luck (20-day blocks, day by day against the app as it is) has p <= 0.05.
- Beside it: what the spread really was, from single trades of a sample of days (`aggTrades`).
- Prices are Binance's, as in every test here; Bybit's interface refuses this machine. Fees are Bybit's for an ordinary account.

## Log
