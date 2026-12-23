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
Numbers on 2021-07..2023-12. The app made 94,497 trades there, 1.07 times the account a day.
- **Placing them** (`limits.py`, `rounds/x12.py grid`, 24 ways: until 5 to 238 minutes, moved every 1, 5, 15 minutes or never): all pay **4.4 to 5.9 bps a trade instead of 10.6**, in every year. 97% are limit fills within five minutes, 99% within fifteen.
  Further away than a tick (8 ways) is no better. Chosen for a phone, not for the last tenth of a basis point: **moved every minute, after 15 minutes the rest at market: 5.1 bps**.
- **How the fill is counted matters**: if the price must go 2 bps through the order, 6.5 bps a trade; 5 bps through, 9.7; 10 bps, 14.7.
- **Single trades of 700 coin-days** (`spread_sample.py`, 1,333 of the app's own trades): half the spread was 1.1 bps. A small market order paid 0.2 bps more than the last price, not the 5.1 assumed here so far: 5.7 bps with the fee. A limit order paid 4.0 +- 0.5 bps, fee included, if it is always last in the queue, 2.7 +- 0.4 if it is first.
  So market orders are cheaper than assumed in every test up to now, and limit orders save 2-3 bps, not 5. On Bybit, with fewer orders in the book, both the spread and the saving should be larger; that could not be measured from here.
- **Trading more** (`rounds/x13.py`, 12 ways): the engine moves a position when the forecast pays 1.5 times the cost it reckons with. At 1, 0.7, 0.5, 0.3 times: 17.4%, 17.8%, 17.9%, 17.5% a month with limit orders against 16.0% at 1.5; with the price 2 bps through 16.7%, 16.9%, 16.8%, 16.2% against 15.4%. A narrower or wider band: no better.
  Small accounts gain as much: $200 17.0% against 14.4%, $1,000 17.8% against 14.8% (market orders, half the slippage). 10 to 26 orders each time.

## Frozen before the test
- **Limit orders one tick better than the last price, moved every minute, after 15 minutes the rest at market; the engine moves when the forecast pays 0.7 times the cost instead of 1.5.** Nothing else changes. On 2021-2023: 17.8% a month (Sharpe 4.93, fall -14%); 16.9% with the price 2 bps through.
- **Two of the rules above are changed here, before any result on 2024-2026.** (1) It is judged against the app as it is with market orders that slip **half** as much as assumed so far (14.9% on 2021-2023, not 13.9%): harder. (2) "5 bps through" becomes **"2 bps through"**: single trades show orders that are last in the queue
  paying 2 bps more than the last price, where 5 bps through makes them pay 7.5. The result with 5 bps is shown as well.
- **Accept** if it makes more a month at the same worst fall in 2024 and in 2025-26, with a tick through and with 2 bps through, and if luck has p <= 0.05 in both.
- About 45 variants in all.

## The test (`rounds/x14.py`, run once on 23 December 2026): passed
Sharpe, average month, worst month, worst fall; then the average month if sized to the app's own worst fall. The app as it is pays 7.9 bps a trade here (half the slippage assumed before).

| | 2024 | 2025-01..2026-11 | luck p |
|---|---|---|---|
| The app as it is, market orders | 3.59, 12.0%, -9%, -15% | 3.05, 10.5%, -15%, -21% | |
| **Limit orders, trading more** | 4.41, **15.1%**, -7%, -16%; 14.5% | 3.62, **12.8%**, -18%, -22%; 12.3% | 0.0004 |
| **with the price 2 bps through** | 4.16, 14.2%, -8%, -17%; 12.6% | 3.52, 12.4%, -18%, -22%; 11.8% | 0.002 |
| 5 bps through (the first rule, given up before the test) | 3.66, 12.2%, -10%, -19%; 9.4% | 3.28, 11.5%, -18%, -24%; 10.2% | 0.13 |
| Only the orders changed | 3.85, 13.1% | 3.20, 11.1% | |
| Only trading more, at market | 3.88, 13.1% | 3.32, 11.6% | 0.04 |

- **Under the rule as first written (5 bps through) it would not have passed.** That rule was replaced before any result here because single trades contradict it, and they do so again in 2024-2026 (`spread_sample.py x14 1000`, 2,134 of the candidate's trades): half the spread 0.8 bps, a small market order 5.5 bps with its fee,
  a limit order 4.5 +- 0.4 last in the queue, 2.9 +- 0.3 first in it.
- **With the costs so measured on both sides** (`x14.py measured`: market orders the fee and half the spread, limit orders halfway between first and last in the queue): 15.6% against 12.6% in 2024, **13.1% against 10.9%** in 2025-26, p 0.0006. Of the 2.2 to 3 points, 0.4 to 0.7 come from the orders and 1.4 from trading more: the app reckoned with costs twice as high as they are.
- Small accounts, 2025-26 (2024): $200 12.1% against 9.3% (12.6%, 11.2%); $500 12.4% against 10.1% (14.2%, 10.9%); $1,000 12.8% against 10.2% (15.1%, 11.8%); $5,000 12.8% against 10.6% (15.2%, 12.0%).
- 1 to 21 December 2026, looked at afterwards: +8% against +11%.
- Not known: how such orders fill on Bybit itself, whose interface refuses this machine.

