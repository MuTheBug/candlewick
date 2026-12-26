# echobot 2.0: autonomous USDT-perpetual trend bot with Telegram control

echobot trades one strategy on **Binance USDT-M or Bybit linear perpetuals**, rebalancing
once a day just after the 00:00 UTC close, and takes commands and sends alerts on Telegram.

**The strategy (`strategy.py`, one file):** hold the 8 coins with the strongest
volatility-adjusted trend over 7, 14, 28 and 56 days, long the up-trends and short the
down-trends, sized by inverse volatility. The whole book is scaled to an 80% annual
volatility target, with total exposure capped at 3x equity. Only coins trading at least
$20M a day are eligible. The backtest calls the same function, so the bot trades exactly
what was tested. Research and results: [`../research/STRATEGY.md`](../research/STRATEGY.md).

```
run.py ── bot.py (loop: poll Telegram + daily rebalance + optional DD rules)
            ├─ signals.py   fetch closed daily klines → strategy.target_weights
            ├─ strategy.py  the strategy (shared with research/backtest_bot.py)
            ├─ trader.py    target weights → minimal orders (band/dust/reduce-only)
            ├─ exchange.py  signed Binance / Bybit REST (dry-run + testnet aware)
            ├─ notifier.py  Telegram (raw HTTP long-poll)
            └─ state.py     equity history, transfer-adjusted P&L, flags (state.json)
```

## ⚠️ Read this first
- **Leveraged futures can lose 100% of your capital.** At the default setting the bot
  replay's worst drawdown was **−54%** after April 2020 and **−75%** counting its first
  weeks. The worst single day was **−63%** (13 March 2020, short 3x into the COVID
  rebound), and 20%+ daily losses happened three more times. In a one-year bootstrap the
  chance of a 50% drawdown at some point was about 41%.
- **Lower `TARGET_VOL` to cut risk:** 0.40 halves exposure. In the replay that meant about
  65%/yr with a −33% worst drawdown over 2022-2026.
- The bot ships **DRY-RUN + TESTNET ON**. It will not touch real money until you set
  `DRY_RUN=false` **and** `BINANCE_TESTNET=false` (or `BYBIT_TESTNET=false`).
  **Paper-trade first.**
- API keys: enable **Futures only**, **disable withdrawals**, and IP-whitelist them.
- Backtests are optimistic. Expect live results below them: slippage, funding changes,
  downtime, and the future being different from 2020-2026.

## Setup
```bash
cd bot
pip install -r requirements.txt
cp .env.example .env          # then edit .env (keys, telegram, risk dial…)

python3 run.py --selftest     # offline tests (no network/keys)
python3 run.py --signal       # print today's target weights once (needs the exchange reachable)
python3 run.py                # start the autonomous bot
```

### Telegram in 3 steps
1. Create a bot with **@BotFather**, copy the token into `TG_TOKEN`.
2. Leave `TG_CHAT_IDS` empty, start the bot, then send it any message. It **auto-learns**
   your chat id (confirm with `/id`, then paste it into `TG_CHAT_IDS` to lock it down).
3. Send `/help`.

## Commands
| command | action |
|---|---|
| `/status` | mode (dry/live, testnet/main), equity, DD, risk settings, next rebalance |
| `/balance` | equity, net deposits, trading P&L, true drawdown |
| `/positions` | open positions + unrealized PnL |
| `/pnl` | transfer-adjusted PnL summary (deposits/withdrawals excluded) |
| `/profit` | detailed profit report: $ and % since inception, pace, 24h/7d/30d windows, max DD, live Sharpe, transfers |
| `/report` | live performance vs the backtest reference |
| `/signal` | recompute target weights now (no trading) |
| `/weights` | last computed targets |
| `/rebalance` | force a rebalance immediately |
| `/flat` | **panic**: close ALL positions (reduce-only market) |
| `/pause` `/resume` | stop / start auto-rebalancing (resume also clears a breaker) |
| `/leverage <x>` | multiplier on the vol target (1 = as tested; capped at `MAX_GROSS`) |
| `/dryrun <on\|off>` | toggle paper mode at runtime |
| `/risk` `/log` `/id` | risk settings · recent log · chat id |

## How it trades
- **Daily** at `REBALANCE_UTC_HOUR:MINUTE` (default 00:05 UTC) it fetches the last 300
  fully closed daily klines (close and quote volume) for every USDT perpetual, computes
  the target weights and reconciles the book with the **minimum set of orders**. Closes
  and new positions always trade. A held coin is resized only if it is more than
  `REBALANCE_BAND` (10%) off target. Closes and trims use `reduceOnly`; side flips don't,
  so they fill.
- **Sizing:** `target_notional_i = weight_i × equity`. Weights include the vol target;
  `LEVERAGE` multiplies them and total gross is hard-capped at `MAX_GROSS`.
- **Execution:** post-only limit at the touch first, market fallback after
  `MAKER_WAIT_S` seconds (`EXEC_STYLE=market` to skip).
- **Drawdown rules (optional, off by default):** `MAX_DRAWDOWN_STOP` flattens and pauses
  past a drawdown (latched until `/resume`); `TRAIL_DD` scales the book down past a
  drawdown. Both were tested and hurt (see `../research/STRATEGY.md`). If you turn the
  breaker on, set it deep (e.g. 0.70) and plan to `/resume` yourself.
- **Transfer-aware accounting:** drawdown and all P&L reporting use a return index that
  nets out deposits and withdrawals.

## Run it 24/7 (systemd)
See `../echobot.service.example`:
```bash
sudo systemctl enable --now echobot && journalctl -u echobot -f
```
State (`state.json`) and `.env` persist across restarts; the Telegram offset is saved so
commands aren't reprocessed. Never commit `.env`.

## Notes & limits
- **One-way position mode required.** On startup the bot checks your account; in Hedge
  mode it **blocks live orders** and tells you to switch.
- **Keep the daily cadence.** In the replay, rebalancing every 2 days cut 2025-2026 from
  124%/yr to 30%/yr.
- **Small accounts ($200 and up):** coins whose smallest possible order is more than
  `MAX_LOT_PCT` (10%) of equity are skipped and the next-best coin is held instead. On
  $200 that means BTC (about $100 minimum on Binance). Orders below a coin's minimum
  quantity are never sent. Replay of a $200 account from every start day since 2022:
  - about **$0.60 a day** on average at first, growing as the account compounds;
  - **≥ $2 profit** in a single day 38% of the time, over a week 47%, a month 55%,
    3 months 66%, a year 91% (median balance after a year: about $340);
  - a day loses ≥ $2 37% of the time. The worst day was −$49 and the worst month −$75.
  - averaging $2 *a day* from $200 would take about 10x leverage, which wiped the account
    out in the replay. At the default, $2 a day comes at a balance of roughly $650-700.
  Preview what a $200 account would hold: `python3 run.py --signal --equity 200`.
- **Capacity:** 8 positions in coins trading at least $20M a day. Above a few hundred
  thousand dollars, expect more slippage than the 7 bps a side tested.
- Funding is real on perps: the trend book paid about 10%/yr of equity in funding in the
  replay, already included in the results.
- This is research software provided as-is, **not financial advice.** You are responsible
  for every order it places. Start on testnet, in dry-run, small.
