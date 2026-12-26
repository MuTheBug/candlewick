#!/usr/bin/env python3
"""Entry point for the echobot 2.0 trading bot.

Usage:
    python3 run.py            # start the bot (Telegram + daily auto-rebalance)
    python3 run.py --signal   # compute & print target weights once, then exit (no trading)
    python3 run.py --signal --equity 200   # same, sized for a $200 account
    python3 run.py --selftest # offline logic test (no network/keys needed)
"""
from __future__ import annotations
import sys
from config import Config


def main():
    cfg = Config.load()
    if "--selftest" in sys.argv:
        import selftest
        selftest.run()
        return
    if "--signal" in sys.argv:
        from exchange import make_exchange
        import signals
        ex = make_exchange(cfg)
        ex.dry_run = True
        eq = None
        if "--equity" in sys.argv:
            eq = float(sys.argv[sys.argv.index("--equity") + 1])
        elif cfg.api_key:
            eq = ex.balance_usdt()
        targets, info = signals.compute_targets(ex, cfg, equity=eq)
        print("\nINFO:", info)
        for s, w in sorted(targets.items(), key=lambda kv: -abs(kv[1])):
            print(f"  {'LONG ' if w>0 else 'SHORT'} {s:<14} {w*100:+6.2f}%")
        return
    from bot import EchoBot
    EchoBot(cfg).run()


if __name__ == "__main__":
    main()
