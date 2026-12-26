# echobot 2.0: install / upgrade guide

Self-contained package: the live bot (`bot/`) and the research that produced it
(`research/`). **No secrets included**: you supply your own API keys in `bot/.env`.

## Contents
```
echobot-2.0.2/
├── install.sh                 one-command setup (venv + deps + .env + selftest);
│                              asks binance/bybit and configures .env accordingly
├── echobot.service.example    systemd unit template for 24/7 operation
├── CHANGELOG.md               what changed from 1.1.1 and why
├── bot/                       the bot (run.py is the entry point)
│   ├── strategy.py            the whole strategy, shared with the backtest
│   ├── .env.example           copy → .env, fill in keys/Telegram, pick the risk dial
│   └── README.md              full docs: commands, how it trades, risks
└── research/
    ├── STRATEGY.md            how 2.0 was found, tested and checked out of sample
    ├── backtest_bot.py        bot-exact replay (the bot's own code and rules)
    └── studies/               the experiments behind every choice
```

## Fresh install
```bash
tar xzf echobot-2.0.2.tar.gz
cd echobot-2.0.2
./install.sh            # prompts: binance or bybit?  (or: ./install.sh bybit)
# then: edit bot/.env  →  test with run.py --signal  →  run.py
```
Requires Python 3.9+ and pandas 2.1+. The bot starts **DRY_RUN=true + TESTNET=true**:
it cannot touch real money until you flip both in `bot/.env`. Paper-trade first.

## Upgrade from 1.1.x
2.0 is a different strategy: an 8-coin trend book instead of the 30-name blend. Your
current positions will be replaced at the first rebalance, which costs a round of fees.
Your `bot/.env` and `bot/state.json` are the only stateful files. Keep `state.json`, but
**start a new `.env` from `bot/.env.example`**: most 1.1 settings are gone, and three
old ones would be wrong for 2.0 (`LEVERAGE=2.0`, `TARGET_VOL=0.40`,
`REBALANCE_EVERY_DAYS=2`; the old breaker `MAX_DRAWDOWN_STOP=0.45` is also not
recommended).
```bash
tar xzf echobot-2.0.2.tar.gz
cp echobot-2.0.2/bot/*.py /path/to/current/bot/
cp echobot-2.0.2/bot/.env.example /path/to/current/bot/
# merge your keys/Telegram settings into a fresh .env from .env.example
systemctl restart <your-service>
```
The old `research/` folder is no longer imported by the bot and can be deleted.

**From 2.0.0 or 2.0.1:** copy `bot/*.py` as above (2.0.2 changes only `strategy.py` and the
version). Your `.env` and `state.json` stay as they are.

## Safety notes (read `bot/README.md` in full)
- Leveraged futures can lose 100% of capital. At the default 80% vol target the replay's
  worst drawdown was −54% after April 2020 (−75% counting March 2020), and its worst
  day was −63%.
- API keys: futures-trading permission only, **withdrawals disabled**, IP-whitelisted.
- Account must be in **One-way** position mode.
