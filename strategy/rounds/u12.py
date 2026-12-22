# ninth search, second approach: does the kind of market (known the evening before) say when the app's book pays? `u12.py run` on each data set, then `u12.py show`
import sys, numpy as np, pandas as pd, old as O, engine as E, sleeves as Sl, split as Sp, trades as Tr
from rounds.t5 import sim
B = (("2017-12-01", "2020-06-30"), ("2020-07-01", "2023-12-31"), ("2024-01-01", "2024-12-31"), ("2025-01-01", "2026-11-30")); L4 = ("2017-20", "2020-23", "2024", "2025-26"); HERE = Sp.HERE
SIGN = {"spread": 1, "funding spread": 1, "own month": 1, "own quarter": 1, "market trending": 1, "turnover rising": 1, "stormy": -1, "herd": -1, "longs pay": -1}
def states(net):      # row d uses data up to 00:00 UTC ending row d; the book's own return only up to the day before (row d's is not known yet when d+1 is decided)
    P, L = O.D.P, O.D.L; ok = P["tradable"] & P["crypto"][None] & (P["age"] >= 30) & (P["adv"] >= 1e7) & np.isfinite(P["close"]); a = pd.DataFrame(np.where(ok, P["adv"], np.nan)); U = (a.rank(axis=1, ascending=False) <= 60).values; r, vol, lc, fs = L["ret"], L["vol"], L["lc"], L["fs"]; n = pd.Series(net); X = {}; m = lambda x: pd.DataFrame(np.asarray(x)).where(U)
    X["spread"] = m(lc.diff(20) / (vol * 20 ** .5)).std(axis=1); X["funding spread"] = m(fs.rolling(3, min_periods=1).mean()).std(axis=1); X["longs pay"] = m(fs.rolling(7, min_periods=3).mean()).mean(axis=1)
    X["own month"], X["own quarter"] = n.shift(1).rolling(20).sum(), n.shift(1).rolling(60).sum(); X["market trending"] = (lc[L["btc"]].diff(40) / (vol[L["btc"]] * 40 ** .5)).abs(); q = pd.DataFrame(P["qv"]).where(P["crypto"][None].repeat(len(U), 0)).sum(axis=1); X["turnover rising"] = np.log(q.rolling(5).mean() / q.rolling(60).mean())
    X["stormy"] = r[L["btc"]].rolling(20).std(); z = (r / vol.shift(1)).clip(-5, 5); zz = m(z); X["herd"] = (zz.mean(axis=1) ** 2).rolling(20).mean() / (zz ** 2).mean(axis=1).rolling(20).mean()
    if O.OLD: X.pop("funding spread"); X.pop("longs pay")
    return pd.DataFrame({k: v.replace([np.inf, -np.inf], np.nan).rolling(365, min_periods=90).rank(pct=True) for k, v in X.items()})
def run():
    Sl.start("all"); W = O.fin(O.D.W0); b = sim(W); X = states(b); d = pd.date_range(O.FIRST + pd.Timedelta(days=1), periods=len(b)); R = {("book", c): sim(W, c) for c in (1., 2.)}
    for k in X:
        s = X[k].fillna(.5).values; s = s if SIGN[k] > 0 else 1 - s; w = W * (.5 + s)[:, None]; w *= np.minimum(1, 3 / np.maximum(np.abs(w).sum(1, keepdims=True), 1e-9))
        for c in (1., 2.): R[k, c] = sim(w, c)
    X.index = d; X["net"] = b; X.to_pickle(f"{HERE}/data/u12_state_{'old' if O.OLD else 'new'}.pkl"); pd.to_pickle({k: pd.Series(v, d) for k, v in R.items()}, f"{HERE}/data/u12_{'old' if O.OLD else 'new'}.pkl")
def at(x, fall):
    x = np.asarray(x); f = lambda k: (lambda e: ((e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min(), e[-1]))(np.cumprod(1 + np.maximum(x * k, -.95))); lo, hi = .05, 6.
    for _ in range(40): c = (lo + hi) / 2; lo, hi = (c, hi) if -f(c)[0] < fall else (lo, c)
    return f(lo)[1] ** (30.4375 / len(x)) - 1
def show():
    S = [pd.read_pickle(f"{HERE}/data/u12_state_{k}.pkl") for k in ("old", "new")]; R = [pd.read_pickle(f"{HERE}/data/u12_{k}.pkl") for k in ("old", "new")]; pick = lambda Q, i: Q[0 if i == 0 else 1]
    print("book's Sharpe when the thing is in its lowest / middle / highest third, by period, and the slope's t (blocks of 20 days)")
    for k, g in SIGN.items():
        o = []
        for i, (a, b) in enumerate(B):
            q = pick(S, i)[a:b]
            if k not in q: o.append(f"{L4[i]}      no data        "); continue
            q = q[[k, "net"]].dropna(); t = [q["net"][(q[k] > l) & (q[k] <= h)] for l, h in ((-1, 1 / 3), (1 / 3, 2 / 3), (2 / 3, 1))]; y = q["net"] / q["net"].std(); e = ((q[k] - q[k].mean()) * (y - y.mean())).values; n = len(e) // 20 * 20; bl = e[:n].reshape(-1, 20).sum(1); o.append(f"{L4[i]} " + "/".join(f"{O.sr(v):+.1f}" if len(v) > 20 else "  . " for v in t) + f" t {e.sum() / max((bl ** 2).sum() ** .5, 1e-9):+.1f}")
        print(f"  {k:16s} expected {'+' if g > 0 else '-'} | " + " | ".join(o))
    for c in (1., 2.):
        print(f"risk 0.5-1.5x by it, costs x{c:.0f}: Sharpe and average month at the book's worst fall, by period")
        fall = [-(lambda e: (e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min())(np.cumprod(1 + pick(R, i)["book", c][a:b].values)) for i, (a, b) in enumerate(B)]
        for k in ["book"] + list(SIGN): print(f"  {k:16s} " + " | ".join((lambda x: f"{O.sr(x):.2f} {at(x, fall[i]):+.1%}")(pick(R, i)[k, c][a:b]) if (k, c) in pick(R, i) else "    .     " for i, (a, b) in enumerate(B)))
if __name__ == "__main__": show() if sys.argv[1] == "show" else run()
