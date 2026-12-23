# thirteenth search, for the app: the numbers its screens show, January 2025 to November 2026, as the app trades it (the app's way of y3.py, limit orders, the mended rule for small orders): every risk level, with and without the engines and the short guard; small accounts. A limit order counts as filled only when the price went 2 bps past it. usage: y5.py [levels|small]
import os, sys; os.environ.setdefault("DATA", "data/new")
import numpy as np, pandas as pd, numba as nb, limits as L, engine2 as E2, second_trade as ST
A, B, END = "2025-01-01", "2026-12-01", "2026-12-22"
@nb.njit(cache=True)
def hourly(W, r, pay, px, vol, cb, cs, mk, every, first, guard, k, slipx, band, scale, a, b):      # hour by hour: decided `first` hours after each full `every`; the guard: at the other full hours a short up more than k of its daily volatilities since the day's first rebalance is closed at slipx times the market's cost, until the next day's
    N = W.shape[1]; cur = np.zeros(N); ref = np.zeros(N); sv = np.zeros(N); cut = np.zeros(N); net = np.zeros(b - a); ncut = 0; turn = 0.
    for t in range(a, b):
        now = (t + 1) % every == first; new = (t + 1) % 24 == first; g = 0.; c = 0.
        if new: cut[:] = 0.
        for i in range(N):
            o = cur[i]; n = o
            if now:
                w = W[t, i] * scale
                if w != w or (cut[i] and w < 0): w = 0.
                if abs(w - o) > band * max(abs(w), 1e-9) or w == 0 or (w > 0) != (o > 0): n = w
                q = n - o; c += q * cb[t, i] if q > 0 else -q * cs[t, i]; turn += abs(q)
                if n != 0. and (new or n * o <= 0): ref[i] = px[t, i]; sv[i] = vol[t, i]
            elif guard and o < 0 and px[t, i] / ref[i] - 1 > k * sv[i]: n = 0.; cut[i] = 1.; ncut += 1; c += -o * mk[t, i] * slipx
            g += n * (r[t, i] - pay[t, i]); cur[i] = n
        x = g - c; net[t - a] = x; e = max(1 + x, .05)
        for i in range(N): cur[i] *= (1 + r[t, i]) / e
    return net, ncut, turn
def stats(d): e = np.cumprod(1 + d.values); m = ((1 + d).groupby(d.index.strftime("%Y-%m")).prod() - 1) * 100; return dict(month=(e[-1] ** (30.4375 / len(e)) - 1) * 100, worst=m.min(), best=m.max(), fall=(e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min() * 100, day=d.min() * 100, won=int((m > 0).sum()), n=len(m), months=m.round(1).tolist())
def line(s): return f"{s['month']:.1f}%/mo worst month {s['worst']:.1f} best {s['best']:.1f} fall {s['fall']:.1f} day {s['day']:.1f} won {s['won']}/{s['n']}"
if __name__ == "__main__":
    what = sys.argv[1] if len(sys.argv) > 1 else "levels"; G = ST.grid(END); z = np.load(f"{L.HOME}/y3_w.npz", allow_pickle=True); assert (z["syms"] == G["syms"]).all(); W = np.full((G["n"], len(G["syms"])), np.nan); W[4 * z["ts"] + 3] = z["w"]; W = np.nan_to_num(pd.DataFrame(W).ffill(limit=3).values); bk = ST.book(G); c = np.load(f"{L.HOME}/y2_costs.npz"); cb, cs = c["b1"].astype(float), c["s1"].astype(float); mk = L.TAKER + G["slip"].astype(float)
    a, b = (int(np.searchsorted(G["t"], pd.Timestamp(x))) for x in (A, B)); px = pd.DataFrame(G["pf"]).ffill().values; vol = np.nan_to_num(G["vol"], nan=.1); (db, ds), = L.matrix(G, A, B, [(0., 1, 15, 2e-4)], hours=(1,)); hours = pd.DatetimeIndex(G["t"][a:b])
    for nm, w, x, every, first in (("both engines", W, (cb, cs), 4, 0), ("daily book", bk, (db, ds), 24, 1)):
        if what == "levels":
            for lv, sc in (("Low", .5), ("Medium", .75), ("Normal", 1.), ("High", 1.5), ("Max", 2.)):
                for g in (False, True):
                    net, n, tn = hourly(w, G["r"], G["pay"], px, vol, *x, mk, every, first, g, 2., 2., .2, sc, a, b); d = (1 + pd.Series(net, hours)).resample("D").prod() - 1; s = stats(d); print(f"{nm} {lv:7s}{'guard' if g else '     '} {line(s)} | 2026 {stats(d['2026-01-01':])['month']:.1f}" + (f" | {n / len(d):.2f} cut a day, traded {tn / len(d):.2f} a day\n   {s['months']}" if sc == 1 else ""), flush=True)
        else:
            for money in (100., 200., 500., 1000., 2000.):
                for rule in ("now", "mended"): d, h, tn, num = L.small(G, w, *x, money, A, B, step=every, first=first, **L.RULE[rule]); s = stats(d); print(f"${money:,.0f} {nm} {rule:6s} {line(s)} | 2026 {stats(d['2026-01-01':])['month']:.1f} | {h:.0f} coins", flush=True)
