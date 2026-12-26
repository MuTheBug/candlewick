"""
Offline self-test: exercises the bot's logic with NO network and NO API keys.
  * order reconciliation (open / trim / flip / close, banding, dust)
  * flatten
  * the strategy on synthetic prices (trend capture, top-N, gross cap, no look-ahead)
  * the live signal pipeline against a fake exchange serving synthetic klines
  * Telegram command handlers end to end with mock clients (no keys)

Run: python3 run.py --selftest
"""
from __future__ import annotations

import numpy as np
import pandas as pd

from config import Config
import strategy
import trader


class MockClient:
    """Stand-in for an exchange client with deterministic filters/prices."""
    def __init__(self):
        self.dry_run = True
        self.orders = []
        self._pos = {}
    def round_qty(self, symbol, qty):
        return round(float(qty), 3)
    def set_leverage(self, symbol, lev):
        return {"dry_run": True}
    def place_order(self, symbol, side, quantity, reduce_only=False, order_type="MARKET"):
        self.orders.append((symbol, side, quantity, reduce_only))
        return {"dry_run": True, "symbol": symbol, "side": side, "quantity": quantity}
    def positions(self):
        return dict(self._pos)


def test_env_parsing():
    """Inline comments must not change values, and a bad boolean keeps the safe default."""
    import os
    import config as C
    p = C.parse_env_line
    assert p("DRY_RUN=true                    # true = compute only") == ("DRY_RUN", "true")
    assert p("BINANCE_TESTNET=true\t# fake money") == ("BINANCE_TESTNET", "true")
    assert p("TARGET_VOL=0.80  # risk dial") == ("TARGET_VOL", "0.80")
    assert p('TG_TOKEN="abc#def"  # quoted keeps #') == ("TG_TOKEN", "abc#def")
    assert p("API_SECRET=ab#cd") == ("API_SECRET", "ab#cd")
    assert p("# comment") is None and p("") is None
    assert p("export EXCHANGE=bybit") == ("EXCHANGE", "bybit")
    old = os.environ.get("DRY_RUN")
    try:
        for v, want in [("true", True), ("false", False), ("ture", True), ("true # x", True)]:
            os.environ["DRY_RUN"] = v
            assert C._b("DRY_RUN", True) is want, (v, want)
    finally:
        if old is None:
            os.environ.pop("DRY_RUN", None)
        else:
            os.environ["DRY_RUN"] = old
    # the shipped example must load as dry-run + testnet
    here = os.path.dirname(os.path.abspath(__file__))
    vals = dict(kv for kv in (p(l) for l in open(os.path.join(here, ".env.example"))) if kv)
    assert vals["DRY_RUN"] == "true" and vals["BINANCE_TESTNET"] == "true" and vals["BYBIT_TESTNET"] == "true"
    assert float(vals["TARGET_VOL"]) == 0.80 and int(vals["REBALANCE_EVERY_DAYS"]) == 1
    print("  ✓ .env parsing: inline comments ignored, example loads as DRY-RUN + TESTNET")


def test_reconcile():
    cfg = Config.load()
    cfg.min_order_usdt = 5.0
    cfg.rebalance_band = 0.25
    client = MockClient()
    equity = 10_000.0
    prices = {"BTCUSDT": 100.0, "ETHUSDT": 50.0, "SOLUSDT": 10.0, "XRPUSDT": 1.0}
    positions = {"BTCUSDT": 20.0, "ETHUSDT": -20.0, "XRPUSDT": 500.0}
    targets = {"BTCUSDT": 0.10, "ETHUSDT": 0.10, "SOLUSDT": -0.15}
    orders = trader.reconcile(targets, equity, positions, prices, client, cfg)
    by = {o.symbol: o for o in orders}
    assert by["BTCUSDT"].side == "SELL" and by["BTCUSDT"].reduce_only, "BTC should trim (reduceOnly SELL)"
    assert by["ETHUSDT"].side == "BUY" and not by["ETHUSDT"].reduce_only, "ETH should flip (BUY, not reduceOnly)"
    assert by["SOLUSDT"].side == "SELL" and not by["SOLUSDT"].reduce_only, "SOL should open short"
    assert by["XRPUSDT"].side == "SELL" and by["XRPUSDT"].reduce_only, "XRP should close"
    o2 = trader.reconcile({"BTCUSDT": 0.21}, equity, {"BTCUSDT": 20.0}, prices, client, cfg)
    assert all(o.symbol != "BTCUSDT" for o in o2), "no-churn band should suppress tiny drift"
    print("  ✓ reconcile: trim / flip / open / close / banding")


def test_flatten():
    cfg = Config.load()
    client = MockClient()
    client._pos = {"BTCUSDT": 1.5, "ETHUSDT": -3.0}
    trader.flatten(client, cfg, log=lambda *a: None)
    sides = {o[0]: o[1] for o in client.orders}
    assert sides["BTCUSDT"] == "SELL" and sides["ETHUSDT"] == "BUY"
    assert all(o[3] for o in client.orders), "flatten orders must be reduceOnly"
    print("  ✓ flatten: closes longs with SELL, shorts with BUY, reduceOnly")


def synthetic_market(n_days=400, n_coins=30, seed=7):
    """Random-walk coins plus one strong up-trender (UPC) and one down-trender (DNC)."""
    rng = np.random.default_rng(seed)
    idx = pd.date_range("2024-01-01", periods=n_days, freq="D", tz="UTC")
    rets = rng.normal(0.0, 0.04, size=(n_days, n_coins))
    names = [f"C{i:02d}" for i in range(n_coins - 2)] + ["UPC", "DNC"]
    rets[:, -2] = rng.normal(0.02, 0.02, n_days)
    rets[:, -1] = rng.normal(-0.02, 0.02, n_days)
    close = pd.DataFrame(100.0 * np.exp(np.cumsum(rets, axis=0)), index=idx, columns=names)
    qvol = pd.DataFrame(5e7, index=idx, columns=names)
    qvol.iloc[:, 0] = 1e6                         # C00 is too illiquid to trade
    return close, qvol


def test_strategy():
    close, qvol = synthetic_market()
    p = strategy.Params()
    W, elig, scale = strategy.target_weights(close, qvol, p)
    last = W.iloc[-1]
    assert last["UPC"] > 0 and last["DNC"] < 0, "strategy should be long the up-trend, short the down-trend"
    assert last["C00"] == 0, "illiquid coin must not be held"
    assert (W.abs().gt(1e-12).sum(axis=1) <= p.top_n).all(), "never more than top_n positions"
    assert (W.abs().sum(axis=1) <= p.max_gross + 1e-9).all(), "gross must respect the cap"
    # no look-ahead: weights up to day t do not change when later data is removed
    t = 300
    W2, _, _ = strategy.target_weights(close.iloc[:t + 1], qvol.iloc[:t + 1], p)
    assert np.allclose(W.iloc[:t + 1].to_numpy(), W2.to_numpy(), atol=1e-12), "look-ahead detected"
    print(f"  ✓ strategy: long UPC {last['UPC']:+.2f}, short DNC {last['DNC']:+.2f}, "
          f"gross {last.abs().sum():.2f}x, no look-ahead")


class FakeExchange:
    """Serves synthetic daily klines in Binance layout (offline signal test)."""
    def __init__(self):
        self.close, self.qvol = synthetic_market()
        self.dry_run = True
    def load_filters(self):
        self._filters = {f"{b}USDT": {"step": 0.001, "minQty": 0.0, "tick": 0.0, "minNotional": 5.0, "base": b}
                         for b in self.close.columns}
        self._filters["UPCUSDT"]["minNotional"] = 100.0     # like BTC on Binance
        return self._filters
    def klines(self, symbol, interval="1d", limit=300):
        base = symbol[:-4]
        c, q = self.close[base].tail(limit), self.qvol[base].tail(limit)
        out = []
        for ts, px in c.items():
            t0 = int(ts.value // 1_000_000)
            out.append([t0, px, px, px, px, q[ts] / px, t0 + 86_400_000 - 1, q[ts], 0, 0, 0, 0])
        return out


def test_signal_pipeline():
    import signals
    cfg = Config.load()
    ex = FakeExchange()
    targets, info = signals.compute_targets(ex, cfg, log=lambda *a: None)
    assert 0 < info["n_targets"] <= cfg.top_n, info
    assert info["gross"] <= cfg.max_gross + 1e-6
    assert targets.get("UPCUSDT", 0) > 0 and targets.get("DNCUSDT", 0) < 0
    # the live path (last 300 bars) matches the full-history strategy on the same day
    W, _, _ = strategy.target_weights(ex.close, ex.qvol, signals.params_from(cfg))
    full = {f"{b}USDT": w for b, w in W.iloc[-1].items() if abs(w) > 1e-6}
    worst = max(abs(full.get(s, 0.0) - targets.get(s, 0.0)) for s in set(full) | set(targets))
    assert worst < 1e-3, f"live targets differ from the strategy by {worst}"
    print(f"  ✓ signal pipeline: {info['n_targets']} targets, gross {info['gross']}x, "
          f"{info['n_long']}L/{info['n_short']}S as-of {info['asof']}, matches the strategy")


def test_bybit_klines():
    """Bybit v5 klines must come back in Binance layout with quote volume at index 7."""
    from exchange import BybitFutures
    c = BybitFutures(dry_run=True)
    day = 86_400_000
    # Bybit returns newest first: [start, open, high, low, close, volume, turnover]
    c._pub = lambda path, params=None: {"list": [
        [str(2 * day), "11", "12", "10", "11.5", "100", "1150"],
        [str(1 * day), "10", "11", "9", "10.5", "200", "2100"]]}
    rows = c.klines("TESTUSDT", interval="1d", limit=2)
    assert [r[0] for r in rows] == [day, 2 * day], "rows must be oldest first"
    assert rows[0][4] == 10.5 and rows[0][7] == 2100.0, rows[0]
    assert rows[0][6] == 2 * day - 1, "close time = open time + 1 day - 1 ms"
    print("  ✓ bybit klines: Binance layout, oldest first, quote volume at index 7")


def test_small_account():
    """A coin whose minimum order is too big for the account is skipped; the book still
    holds top_n coins. A big account keeps it. Orders below minQty are never sent."""
    import signals
    cfg = Config.load()
    ex = FakeExchange()
    small, info_s = signals.compute_targets(ex, cfg, log=lambda *a: None, equity=200.0)
    big, info_b = signals.compute_targets(ex, cfg, log=lambda *a: None, equity=100_000.0)
    assert "UPCUSDT" not in small and info_s["skipped_small"] == 1, (small, info_s)
    assert big.get("UPCUSDT", 0) > 0 and info_b["skipped_small"] == 0
    assert len(small) == cfg.top_n, "the book should replace the skipped coin"
    client = MockClient()
    client._filters = {"SOLUSDT": {"minQty": 1.0, "minNotional": 5.0}}
    o = trader.reconcile({"SOLUSDT": 0.05}, 200.0, {}, {"SOLUSDT": 150.0}, client, cfg)
    assert not o, "an order below minQty must not be sent"
    print(f"  ✓ small account: $200 skips the $100-minimum coin and still holds {len(small)}; "
          f"orders below min qty are not sent")


class MockTelegram:
    enabled = False
    offset = None
    def __init__(self):
        self.sent = []
    def send(self, text, chat_id=None):
        self.sent.append(text)


def test_commands():
    import bot as botmod
    cfg = Config.load()
    cfg.api_key = ""
    import tempfile, os
    tmp = tempfile.mkdtemp()
    cfg.state_path = os.path.join(tmp, "state.json")
    b = botmod.EchoBot.__new__(botmod.EchoBot)
    b.cfg, b.ex, b.tg = cfg, FakeExchange(), MockTelegram()
    b.state = botmod.State(cfg.state_path)
    b.last_targets, b.last_info, b.log_lines, b.live_blocked = {}, {}, [], False
    for cmd in ["/help", "/risk", "/status", "/signal", "/weights", "/pause", "/resume", "/leverage 0.5"]:
        b.handle_command("1", cmd)
    assert not any("error" in t for t in b.tg.sent), b.tg.sent
    assert abs(cfg.leverage - 0.5) < 1e-12
    b.do_rebalance(force=True, source="selftest")   # no keys: computes targets only
    assert b.last_targets, "rebalance without keys should still compute targets"
    import shutil
    shutil.rmtree(tmp, ignore_errors=True)
    print(f"  ✓ commands: {len(b.tg.sent)} replies, rebalance without keys computes targets only")


def run():
    print("echobot 2.0.1 self-test (offline)")
    test_env_parsing()
    test_reconcile()
    test_flatten()
    test_strategy()
    test_signal_pipeline()
    test_bybit_klines()
    test_small_account()
    test_commands()
    print("ALL TESTS PASSED ✅")
