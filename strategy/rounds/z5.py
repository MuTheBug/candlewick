# fourteenth search, idea 5: a look at every full hour between the decisions: close what went against the book by more than k of its daily volatilities. 2021-07..2023-12. usage: UNI=wide z5.py
import os, sys; os.environ.setdefault("UNI", "wide")
import numpy as np, pandas as pd, numba as nb, limits as L, engine2 as E2, second_trade as ST, rounds.z1 as Z1
from rounds.z1 import A, B, f1
@nb.njit(cache=True)
def hourly(W, r, pay, px, vol, cb, cs, mk, ks, kl, day, slipx, band, scale, a, b):      # ks, kl: how far a short may rise, a long fall (0: no guard); day: closed until the next day's first decision (else until the next decision), measured from that decision or from when it was opened
    N = W.shape[1]; cur = np.zeros(N); ref = np.zeros(N); sv = np.zeros(N); cut = np.zeros(N); net = np.zeros(b - a); ncut = 0
    for t in range(a, b):
        now = (t + 1) % 4 == 0; new = (t + 1) % 24 == 0 if day else now; g = 0.; c = 0.
        if new: cut[:] = 0.
        for i in range(N):
            o = cur[i]; n = o
            if now:
                w = W[t, i] * scale
                if w != w or (cut[i] and w * cut[i] > 0): w = 0.
                if abs(w - o) > band * max(abs(w), 1e-9) or w == 0 or (w > 0) != (o > 0): n = w
                q = n - o; c += q * cb[t, i] if q > 0 else -q * cs[t, i]
                if n != 0. and (new or n * o <= 0): ref[i] = px[t, i]; sv[i] = vol[t, i]
            elif o != 0 and ref[i] > 0:
                m = px[t, i] / ref[i] - 1
                if (o < 0 and ks > 0 and m > ks * sv[i]) or (o > 0 and kl > 0 and m < -kl * sv[i]): cut[i] = 1. if o > 0 else -1.; n = 0.; ncut += 1; c += abs(o) * mk[t, i] * slipx
            g += n * (r[t, i] - pay[t, i]); cur[i] = n
        x = g - c; net[t - a] = x; e = max(1 + x, .05)
        for i in range(N): cur[i] *= (1 + r[t, i]) / e
    return net, ncut
if __name__ == "__main__":
    G = ST.grid(B); bk, P, p1, p2 = ST.book(G), Z1.costs(G), Z1.first_engine(G), Z1.second_engine(G); p = Z1.both(p1, p2); a, b = (int(np.searchsorted(G["t"], pd.Timestamp(x))) for x in (A, B)); px = pd.DataFrame(G["pf"]).ffill().values; vol = np.nan_to_num(G["vol"], nan=.1); mk = L.TAKER + G["slip"].astype(float); hours = pd.DatetimeIndex(G["t"][a:b]); cb, cs = P["2 bps through"]
    V = {"100 over $10M": Z1.trade(G, bk, p, Z1.universe(G, 100, 1e7)), "200 over $3M, gross <= 5": Z1.trade(G, bk, p, Z1.universe(G, 200, 3e6), mg=5.)}
    for n, W in V.items():
        for ks, kl, day in ((0., 0., True), (1., 0., True), (1.5, 0., True), (2., 0., True), (3., 0., True), (1., 0., False), (2., 0., False), (0., 2., True), (2., 2., True), (3., 3., True), (1.5, 1.5, False)):
            net, c = hourly(W, G["r"], G["pay"], px, vol, cb, cs, mk, ks, kl, day, 2., .2, 1., a, b); d = (1 + pd.Series(net, hours)).resample("D").prod() - 1; d = d[A:"2023-12-31"]; y = " ".join(f"{(1 + d[str(q)]).prod() ** (30.4375 / len(d[str(q)])) - 1:+.1%}" for q in (2021, 2022, 2023)); print(f"{n:26s} shorts {ks:g} longs {kl:g} {'day' if day else '4 h'}: 2 bps through {f1(d)} day {d.min():.1%} | {y} | {c / len(d):.2f} cut a day", flush=True)
