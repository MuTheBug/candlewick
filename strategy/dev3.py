"""Shared by the third search: the frozen version's panel and book on the development years (2025+ is never loaded unless END is changed)."""
import numpy as np, pandas as pd
import engine as E, signals as S, live as V, bybit_search as B, roll
P = L = W0 = None
def init(end="2025-01-01"):
    global P, L, W0
    full = np.load(f"{E.D}/panel.npz", allow_pickle=True)["syms"]; B.init(end); P, L = B.P, B.L; ix = {s: i for i, s in enumerate(full)}
    W0 = np.load(f"{E.D}/bybit_w0.npz")["W0"][: len(P["dates"])][:, [ix[s] for s in P["syms"]]]; P["btc"], P["eth"] = L["btc"], L["eth"]
def fin(W, vt=.4): return roll.finish(L, W, vt, True, False)
SP = (("2020-07-01", "2023-01-01"), ("2023-01-01", "2025-01-01"), ("2020-07-01", "2025-01-01"))
def show(tag, W, base=None, spans=SP, out=True, **k):
    s = E.simulate(P, W, band=.2, **k); d = P["dates"]; o = []
    for a, b in spans: x = s["net"][(d >= a) & (d < b)]; st = E.stats(x); o.append(f"{a[2:4]}-{int(b[2:4]) - 1}: SR {st['sharpe']:.2f} {st['cagr']:.0%} DD {st['mdd']:.0%} wd {x.min():.1%}")
    if out: print(f"{tag:44s} " + " | ".join(o) + f" | turn {s['turn'].mean():.2f}", flush=True)
    return s["net"]
