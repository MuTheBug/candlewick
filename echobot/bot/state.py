"""Persistent bot state (JSON on disk): transfer-adjusted P&L index, equity history, runtime flags."""
from __future__ import annotations
import json
import os
import time


class State:
    def __init__(self, path):
        self.path = path
        self.data = {
            "paused": False,
            "peak_equity": 0.0,            # legacy: raw equity peak (display only)
            "last_rebalance_date": None,
            "equity_history": [],          # [[iso_ts, equity, ret_index], ...]
            "tg_offset": None,
            "stopped_out": False,          # circuit breaker latched
            "last_summary_date": None,     # last daily check-in alert
            "throttled": False,            # trailing throttle engaged
            # --- transfer-adjusted P&L tracking ---
            "last_equity": None,           # equity at the previous observation
            "ret_index": 1.0,              # chained time-weighted return index
            "peak_index": 1.0,             # peak of ret_index (drawdown base)
            "net_transfers": 0.0,          # cumulative net deposits since pnl_since
            "pnl_baseline_equity": None,   # equity when P&L tracking began
            "pnl_since": None,             # date the $ P&L figure counts from
            "flow_anchor_ms": None,        # transaction-log high-water mark
            "tracking_since": None,        # when index tracking began (iso)
        }
        self.load()

    def load(self):
        if os.path.exists(self.path):
            try:
                with open(self.path) as f:
                    self.data.update(json.load(f))
            except (OSError, ValueError):
                pass
        return self

    def save(self):
        tmp = self.path + ".tmp"
        with open(tmp, "w") as f:
            json.dump(self.data, f, indent=2)
        os.replace(tmp, self.path)

    def update_equity(self, equity, net_flow):
        """Record an equity observation together with the net external cash flow
        since the previous one, chaining a transfer-adjusted return index
        (Modified Dietz, half-period flow weighting). Drawdown/throttle/breaker
        read this index, so deposits and withdrawals no longer look like P&L.
        Returns the current transfer-adjusted drawdown."""
        d = self.data
        e0 = d.get("last_equity")
        if e0 is not None and e0 > 0:
            denom = e0 + 0.5 * net_flow
            if denom > 0:
                r = (equity - net_flow - e0) / denom
                d["ret_index"] = (d.get("ret_index") or 1.0) * (1.0 + r)
        d["net_transfers"] = (d.get("net_transfers") or 0.0) + net_flow
        d["last_equity"] = equity
        d["ret_index"] = d.get("ret_index") or 1.0
        d["peak_index"] = max(d.get("peak_index") or 1.0, d["ret_index"])
        d["peak_equity"] = max(d.get("peak_equity", 0.0) or 0.0, equity)
        hist = d.setdefault("equity_history", [])
        hist.append([time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
                     round(equity, 4), round(d["ret_index"], 6)])
        d["equity_history"] = hist[-2000:]
        self.save()
        return self.true_drawdown()

    def true_drawdown(self):
        """Drawdown of the transfer-adjusted return index from its peak."""
        peak = self.data.get("peak_index") or 1.0
        idx = self.data.get("ret_index") or 1.0
        return (idx / peak - 1.0) if peak > 0 else 0.0

    def total_pnl(self, equity):
        """Absolute trading P&L: equity minus net deposits minus starting capital.
        Exact (no timing assumptions) — deposits/withdrawals cancel out."""
        base = self.data.get("pnl_baseline_equity")
        if base is None:
            return None
        return equity - base - (self.data.get("net_transfers") or 0.0)

    def __getitem__(self, k):
        return self.data.get(k)

    def __setitem__(self, k, v):
        self.data[k] = v
        self.save()
