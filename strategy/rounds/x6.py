# tenth search, for the app: the mix hour by hour with the app's short guard (at each full hour a short up more than 2 of its daily volatilities since the daily rebalance is closed at twice the usual cost, until the next daily one) and the app's risk levels. usage: x6.py build|test [LATE]
import os, sys, numpy as np, pandas as pd, numba as nb, old as O, engine as E, ml as M
from rounds.x3 import load, P, f1
@nb.njit(cache=True)
def hourly(W, C, F, cost, vol, h0, h1, late, guard, k, slipx, band, mult, scale):      # C: last known price by hour, F: funding; grid g is decided at hour 4g+3 (its close) and filled `late` hours later
    N = W.shape[1]; q = np.zeros(N); ref = np.zeros(N); sv = np.zeros(N); cut = np.zeros(N); cash = 1.; out = np.zeros(h1 - h0); ncut = 0; turn = 0.
    for h in range(h0, h1):
        eq = cash
        for i in range(N):
            if q[i] != 0.: cash -= q[i] * C[h, i] * F[h, i]
        eq = cash
        for i in range(N):
            if q[i] != 0.: eq += q[i] * C[h, i]
        g = (h - late + 1) // 4 - 1; now = (h - late + 1) % 4 == 0 and g >= 0
        if now:
            new = (g + 1) % 6 == 0
            if new: cut[:] = 0.
            for i in range(N):
                p = C[h, i]
                if not p > 0.: continue
                w = W[g, i] * scale
                if w != w or (cut[i] and w < 0): w = 0.
                c = q[i] * p / eq; d = w - c
                go = c != 0. if w == 0. else (c == 0. or (c > 0) != (w > 0) or abs(d) > band * abs(w))
                if go:
                    cash -= eq * (abs(d) * cost[g, i] * mult + d); old = q[i]; q[i] = 0. if w == 0. else q[i] + eq * d / p; turn += abs(d)
                    if old * q[i] <= 0: ref[i] = p; sv[i] = vol[g, i]
                if new and q[i] != 0.: ref[i] = p; sv[i] = vol[g, i]
        elif guard:
            for i in range(N):
                if q[i] < 0 and C[h, i] / ref[i] - 1 > k * sv[i]: a = -q[i] * C[h, i]; cash -= a + a * cost[max(g, 0), i] * slipx * mult; q[i] = 0.; cut[i] = 1.; ncut += 1
        out[h - h0] = eq
    return out, ncut, turn
def prices(G): sy = list(np.load(f"{E.D}/panel.npz", allow_pickle=True)["syms"]); col = [sy.index(s) for s in G["syms"]]; n = G["T"] * 4; C = pd.DataFrame(np.array(np.load(f"{E.D}/h_c.npy", mmap_mode="r")[:n][:, col], np.float64)).ffill().values; F = np.nan_to_num(np.array(np.load(f"{E.D}/h_fund.npy", mmap_mode="r")[:n][:, col], np.float64)); return C, F
def days(e, a): s = pd.Series(e[23::24], pd.date_range(a, periods=len(e[23::24]))); return s / s.shift(1).fillna(1.) - 1
if __name__ == "__main__":
    which = sys.argv[1]; late = int(sys.argv[2]) if len(sys.argv) > 2 else 1; G, mix, eng, bk = load(which); a, b = P[which]; C, F = prices(G); h0 = int((pd.Timestamp(a) - pd.Timestamp("2020-01-01")).total_seconds() // 3600); h1 = min(int((pd.Timestamp(b) - pd.Timestamp("2020-01-01")).total_seconds() // 3600), len(C)); cost = (5.5e-4 + G["slip"]).astype(float); vol = np.nan_to_num(G["vol"].values, nan=.1)
    run = lambda W, guard, scale=1., mult=1.: hourly(W.astype(float), C, F, cost, vol, h0, h1, late, guard, 2., 2., .2, mult, scale); yrs = (h1 - h0) / 8760
    for nm, W in (("the app's book", bk), ("half and half", mix), ("engine alone", eng)):
        for g in (False, True): e, n, tn = run(W, g); print(f"{which}, {late} h late, {nm:15s} {'with guard' if g else 'no guard  '} {f1(days(e, a))}, worst day {days(e, a).min():.1%} | {n / yrs / 365:.2f} shorts closed a day, traded {tn / yrs / 365:.2f} a day", flush=True)
    for nm, sc in (("Low", .5), ("Medium", .75), ("Normal", 1.), ("High", 1.5), ("Max", 2.)):
        for g in (False, True): e, n, tn = run(mix, g, sc); d = days(e, a); d2 = d["2025-01-01":] if which == "test" else d; print(f"  {nm:7s}{' guard' if g else '      '} {f1(d2)}, worst day {d2.min():.1%}")
