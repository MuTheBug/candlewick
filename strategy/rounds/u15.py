# ninth search, second approach: herd at other day ends (08:00, 16:00), on every other sleeve, and on a dozen old coins only (would a clean test with so few coins be able to see it?)
import sys, numpy as np, pandas as pd, old as O, engine as E, sleeves as Sl, bybit_search as BS
from rounds.t5 import sim
from rounds.u12 import B, HERE, at
from rounds.u14 import herd
FEW = "BTC LTC XRP DOGE DASH XMR VTC MAID DGB ETH XEM XLM DCR ETC REP ZEC".split(); L4 = ("2017-20", "2020-23", "2024", "2025-26")
def mix(coins=60): return np.mean([herd(n, coins) for n in (10, 20, 40)], 0)      # the middle of the range: mean rank over 10, 20 and 40 days
def scaled(W, h): w = W * (1.5 - h)[:, None]; return w * np.minimum(1, 3 / np.maximum(np.abs(w).sum(1, keepdims=True), 1e-9))
def slope(x, h, a, b):
    q = pd.DataFrame({"x": x, "h": h})[a:b].dropna(); y = q.x / q.x.std(); e = ((q.h - q.h.mean()) * (y - y.mean())).values; n = len(e) // 20 * 20; bl = e[:n].reshape(-1, 20).sum(1); t = [q.x[(q.h > l) & (q.h <= u)] for l, u in ((-1, 1 / 3), (1 / 3, 2 / 3), (2 / 3, 1.01))]; return e.sum() / max((bl ** 2).sum() ** .5, 1e-9), "/".join(f"{O.sr(v):+.1f}" if len(v) > 20 else "  . " for v in t)
def report(tag, W, h, d):
    P = [(0, *B[0])] if O.OLD else [(i, *B[i]) for i in (1, 2, 3)]; x, y, x2, y2 = (pd.Series(v, d) for v in (sim(W), sim(scaled(W, h)), sim(W, 2.), sim(scaled(W, h), 2.))); hs = pd.Series(h, d); o = []
    for i, a, b in P: f = -(lambda e: (e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min())(np.cumprod(1 + x[a:b].values)); t, s = slope(x, hs, a, b); o.append(f"{L4[i]}: thirds {s} t {t:+.1f}, Sharpe {O.sr(x[a:b]):.2f} -> {O.sr(y[a:b]):.2f} (2x costs {O.sr(x2[a:b]):.2f} -> {O.sr(y2[a:b]):.2f}), same fall {at(x[a:b], f):+.1%} -> {at(y[a:b], f):+.1%}")
    print(f"{tag:26s} " + " | ".join(o), flush=True)
m = sys.argv[1] if __name__ == "__main__" else ""
if m == "clock":
    import roll as R; off = int(sys.argv[2])
    if O.OLD: O.init(np.load(f"{E.D}/bybit_w0.npz")["W0"]); W = O.fin(O.D.W0)
    else:      # the same returns and slippage as engine.load and bybitify give for days that end at 00:00
        R.init("2026-12-02", off); P = BS.P; ex, ln = P["exec"], np.full_like(P["exec"], np.nan); nx = ln.copy(); nx[:-1], ln[:-1] = ex[1:], P["last"][1:]; P["tradable"] = np.isfinite(ex); P["r"] = np.where(P["tradable"], np.where(np.isfinite(nx), nx, np.where(np.isfinite(ln), ln, ex)) / ex - 1, 0.); P["slip"] = np.clip(3e-4 * np.sqrt(1e8 / np.maximum(P["adv"], 1e4)), 1e-4, 50e-4); O.D.P, O.D.L = P, BS.L; W = np.load(f"{E.D}/off_{off}.npz")["W1"]
    report(f"days end {off:02d}:00", W, mix(), pd.date_range(O.FIRST + pd.Timedelta(days=1), periods=len(W)))
elif m == "app": Sl.start("all"); W = O.fin(O.D.W0); report("days end 00:00", W, mix(), pd.date_range(O.FIRST + pd.Timedelta(days=1), periods=len(W)))
elif m == "few":
    BS.init(None); BS.P["crypto"] = np.array([s[:-4] in FEW for s in BS.P["syms"]]); BS.L["crypto"] = BS.P["crypto"]; O.D.P, O.D.L = BS.P, BS.L; O.D.P["btc"], O.D.P["eth"] = O.D.L["btc"], O.D.L["eth"]; W0 = sum(w for w in (BS.build(dict(c, w_carry=0, w_dcarry=0)) for c in O.CFG[::3]) if w is not None); print("coins in use:", int(np.median((np.abs(W0) > 0).sum(1)[200:])), end=" "); W = O.fin(W0); report("a dozen old coins", W, mix(), pd.date_range(O.FIRST + pd.Timedelta(days=1), periods=len(W)))
elif m == "sleeves":
    from rounds.u9 import rets
    G = rets("gross"); G = G.where((G != 0).cummax()); f = pd.Series(np.load(f"{HERE}/data/pool_all.npz", allow_pickle=True)["fam"], G.columns); h = pd.concat([pd.read_pickle(f"{HERE}/data/u12_state_old.pkl")["herd"][:"2020-06-30"], pd.read_pickle(f"{HERE}/data/u12_state_new.pkl")["herd"]["2020-07-01":]]); print("each family before costs, equal sleeves: Sharpe in the lowest/middle/highest third of herd, and t")
    for k in Sl.FAM: print(f"  {k:10s} " + " | ".join((lambda r: f"{r[1]} t {r[0]:+.1f}")(slope(G[f.index[f == k]].mean(axis=1), h, a, b)) if G[f.index[f == k]][a:b].notna().any().any() else "     no data      " for a, b in B))
