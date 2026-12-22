"""Runs the usual code on the years before perps (old_panel.py). Set DATA=data/old0 (or old8, old16) before starting python; on the normal data it changes nothing.
Turnover floor there: $1M a day of Binance spot instead of $10M of Bybit perps; slippage from the spot turnover itself."""
import json, os, numpy as np, pandas as pd, engine as E, signals as S, live as V, bybit_search as B, dev3 as D, trades as Tr
OLD = os.path.basename(os.path.normpath(E.D)).startswith("old"); FIRST = pd.Timestamp("2017-08-18" if OLD else "2020-01-01")
A0, A1, A2 = "2017-12-01", "2019-04-01", "2020-07-01"; SPAN = ((A0, A2), (A0, A1), (A1, A2)) if OLD else (("2020-07-01", "2026-12-01"), ("2020-07-01", "2025-01-01"), ("2025-01-01", "2026-12-01")); YEARS = (2018, 2019, 2020) if OLD else range(2020, 2027)
def _old(P): a = P["adv"]; P["slip"] = np.clip(3e-4 * np.sqrt(1e8 / np.maximum(a, 1e4)), 1e-4, 50e-4); P["adv"] = a * 10; return P
if OLD: B.bybitify = _old
CFG = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "bybit_configs.json")))["frozen"]
NOFUND = dict(w_carry=0, w_dcarry=0); RANK = dict(a_trend=0); TREND = {k: 0 for k in CFG[0] if k.startswith("w_")}
def held(x): return pd.Series(np.asarray(x), pd.date_range(FIRST + pd.Timedelta(days=1), periods=len(x)))       # row d is held from 01:00 on d+1
def _job(a):
    if B.L is None: B.init(None)
    p, n, ov = a; ov = dict(ov); tx = ov.pop("trend_x", 1.); r = [B.build({**c, "a_trend": c["a_trend"] * tx, **ov}) for c in CFG[p::n]]; return sum(w for w in r if w is not None)
def books(ovs, workers=3, n=3):      # {name: overrides of the 50 settings} -> {name: mean book}
    from concurrent.futures import ProcessPoolExecutor
    with ProcessPoolExecutor(workers) as ex: R = list(ex.map(_job, [(p, n, o) for o in ovs.values() for p in range(n)]))
    return {k: sum(R[i * n:(i + 1) * n]) / len(CFG) for i, k in enumerate(ovs)}
def init(W0=None):
    B.init(None); D.P, D.L = B.P, B.L; D.P["btc"], D.P["eth"] = D.L["btc"], D.L["eth"]; D.W0 = W0
def fin(W, vt=.4): return D.fin(W, vt)
def sr(x): return x.mean() / max(x.std(), 1e-12) * 365 ** .5
def yearly(x): x = held(x); return [sr(x[f"{y}-01-01":f"{y}-12-31"][SPAN[0][0]:str(pd.Timestamp(SPAN[0][1]) - pd.Timedelta(days=1))[:10]]) for y in YEARS]
def line(tag, x, sp=None): h = held(x); print(f"{tag:42s} " + " | ".join(Tr.fmt(Tr.rep(h.values, h.index, *s)) for s in (sp or SPAN)) + " | by year " + " ".join(f"{v:+.1f}" for v in yearly(x)), flush=True)
