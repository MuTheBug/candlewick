"""usage: bybit_checks.py causal | window | accounts | coins"""
import json, sys
import numpy as np
import engine as E, signals as S, live as V, final as F, bybit_search as B, accounts as A
mode = sys.argv[1]; f = F.FROZEN; cf = json.load(open("bybit_configs.json"))["frozen"]
def fin(W0, vt=f["vt"]): return S.vol_target(B.L, W0, V.net(B.L, W0), vt, max_gross=f["max_gross"], max_w=f["max_w"], max_short=f["max_short"])
def window(L, end, n):
    """the panel as a phone has it: the last n days only (ages come from the listing date, so they stay whole)"""
    a = end + 1 - n; X = {k: (v[a:end + 1] if k in ("dates",) or getattr(v, "ndim", 0) == 2 else v) for k, v in L.items() if k in ("close", "qv", "tbqv", "fsig", "rv", "age", "crypto", "syms", "dates", "tradable", "r", "high", "low")}
    keep = np.isfinite(X["close"][-1]); X = {k: (v[:, keep] if getattr(v, "ndim", 0) == 2 else v[keep] if k in ("crypto", "syms") else v) for k, v in X.items()}
    X["r"] = X["r"].copy(); X["r"][-1] = 0
    import pandas as pd; X["adv"] = np.nan_to_num(pd.DataFrame(np.where(X["qv"] > 0, X["qv"], np.nan)).rolling(30, min_periods=5).median().values) * B.LIQ
    return S.prep(X), keep
if mode == "causal":      # weights with 2025+ deleted must equal weights with it present
    B.init(E.SPLITS["valid"][1]); s0 = list(B.P["syms"]); a = sum(B.build(c) for c in cf[:12]); a = fin(a / 12); B.L = None; B.init(None)
    b = fin(sum(B.build(c) for c in cf[:12]) / 12); ix = [list(B.P["syms"]).index(s) for s in s0]; n = len(a)
    print("largest weight difference on shared days", np.abs(a[:n] - b[:n][:, ix]).max())
else:
    B.init(None); W0 = np.load(f"{E.D}/bybit_w0.npz")["W0"]; W = fin(W0)
if mode == "window":      # the last n days only, as the app downloads them, against the full history
    full = B.L; T = len(full["dates"])
    for n in (200, 250, 300):
        d, g = [], []
        for end in range(T - 3, T - 700, -140):
            B.L, keep = window(full, end, n); B.C.clear(); w = fin(sum(B.build(c) for c in cf) / len(cf))[-1]; x = W[end][keep]
            d.append(np.abs(w - x).sum() / np.abs(x).sum()); g.append(np.corrcoef(w, x)[0, 1])
        print(f"{n} days: weights off by {np.mean(d):.1%} of the book on average (max {np.max(d):.1%}), correlation {np.mean(g):.4f}", flush=True)
if mode == "accounts":
    B.P["btc"], B.P["eth"] = B.L["btc"], B.L["eth"]
    for money in map(float, sys.argv[2:]):
        o = []
        for sp in ("valid", "holdout"):
            x, h = A.run(B.P, W, E.mask(B.P, sp), money); st = E.stats(x); o.append(f"{sp} SR {st['sharpe']:.2f} CAGR {st['cagr']:.0%} DD {st['mdd']:.0%} worst day {x.min():.0%} ({h:.0f} coins)")
        print(f"${money:.0f}", " | ".join(o), flush=True)
if mode == "coins":
    rng = np.random.default_rng(0); import bybit_final as BF
    for i in range(3): BF.show(B.P, f"15% of coins missing #{i+1}", np.where(rng.random(W.shape[1]) < .15, 0, W), ("valid", "holdout"))
    for vt in (.2, .3, .4, .5, .6): BF.show(B.P, f"target volatility {vt:.0%}", fin(W0, vt), ("train", "valid", "holdout"))
