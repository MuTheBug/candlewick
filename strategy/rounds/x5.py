# tenth search, for the app: it keeps no history of its own, so at each decision it replays the last days from nothing (positions 0, no volatility known). How many days does it take to land on the tested book? usage: x5.py build|test N1 N2 [N1 N2 ...] (days for the engine's own volatility, for the mix's)
import os, sys, numpy as np, pandas as pd, numba as nb, relearn as RL, ml as M, old as O, rounds.v3 as V3, rounds.v4 as V4
from rounds.x3 import load, P, f1
@nb.njit(cache=True)
def step(s, x, a):      # pandas ewm(adjust=True).std(bias=False), one value at a time. s: mean, cov, sum w, sum w2, w, n
    k = 1 - a
    if s[5] == 0: s[0] = x; s[1] = 0.; s[2] = 1.; s[3] = 1.; s[4] = 1.; s[5] = 1; return
    s[2] *= k; s[3] *= k * k; s[4] *= k; o = s[0]; w = s[4]; s[0] = (w * o + x) / (w + 1); s[1] = (w * (s[1] + (o - s[0]) ** 2) + (x - s[0]) ** 2) / (w + 1); s[2] += 1; s[3] += 1; s[4] += 1; s[5] += 1
@nb.njit(cache=True)
def sdev(s, need):
    if s[5] < need: return np.nan
    n = s[2] * s[2]; d = n - s[3]; return np.sqrt(n / d * s[1]) if d > 0 else np.nan
@nb.njit(cache=True)
def capped(w, k, major, mw, ms, mg):
    g = 0.
    for i in range(len(w)): lo = -mw if major[i] else -ms; x = min(max(w[i] * k, lo), mw); w[i] = x; g += abs(x)
    c = min(1., mg / max(g, 1e-9))
    for i in range(len(w)): w[i] *= c
@nb.njit(parallel=True, cache=True)
def replay(mu, sg, cost, r, pay, ok, bk, major, ts, n1, n2, kap, g, target, mw, ms, mg, ppy):
    N = mu.shape[1]; out = np.zeros((len(ts), N)); al = 1 - np.exp(-np.log(2.) / (30 * ppy)); need = 20 * ppy; ann = np.sqrt(365. * ppy); scale = np.zeros((len(ts), 2))
    for q in nb.prange(len(ts)):
        t = ts[q]; s0 = max(0, t - (n1 + n2) * ppy); w = np.zeros(N); A = np.zeros(6); B = np.zeros(6); x1 = np.nan; x2 = np.nan; y1 = np.nan; y2 = np.nan      # x1: P&L of the bar before; x2: of two bars before
        for u in range(s0, t + 1):
            if x2 == x2: step(A, x2, al)
            if y2 == y2: step(B, y2, al)
            gr = 0.
            for i in range(N):
                if not ok[u, i]: w[i] = 0.; continue
                v = g * sg[u, i] ** 2; a = (mu[u, i] - kap * cost[u, i]) / v; b = (mu[u, i] + kap * cost[u, i]) / v
                if w[i] < a: w[i] = a
                elif w[i] > b: w[i] = b
                gr += abs(w[i])
            e = w.copy(); k = sdev(A, need) * ann; k = min(target / k, 1e3) if k == k and k > 0 else 0.; capped(e, k, major, mw, ms, mg); m = .5 * bk[u] + .5 * e; pm = 0.; gm = 0.; pw = 0.
            for i in range(N): pw += w[i] * (r[u, i] - pay[u, i]); pm += m[i] * (r[u, i] - pay[u, i]); gm += abs(m[i])
            if u == t: kk = sdev(B, need) * ann; kk = min(target / kk, 1e3) if kk == kk and kk > 0 else 0.; capped(m, kk, major, mw, ms, mg); out[q] = m; scale[q, 0] = k; scale[q, 1] = kk
            x2 = x1; x1 = pw if gr > 0 else np.nan; y2 = y1; y1 = pm if gm > 0 and k > 0 else np.nan
            for i in range(N): w[i] *= 1 + r[u, i]
    return out, scale
def inputs(which, G, pre=None):
    from rounds.v7 import mixed, MIX
    z = np.load(f"{RL.D}/relearn_{'2024-01-01' if which == 'build' else '2026-12-02'}.npz", allow_pickle=True); Z = {k: z[k] for k in ("ti", "ci", "syms", "vol")}; mu, U, vol = V4.mu_of(mixed(MIX, pre or ("v5" if which == "build" else "v8")), Z); return mu, vol, (M.FEE + G["slip"]).astype(float), G["r"].astype(float), G["pay"].astype(float), U
def day(G, W, a, b, mult=1.): d = (1 + pd.Series(M.sim(G, W, mult=mult)["net"], G["t"])).resample("D", closed="left").prod() - 1; return d[pd.Timestamp(a):pd.Timestamp(b) - pd.Timedelta(days=1)]
if __name__ == "__main__":
    which = sys.argv[1]; G, mix, eng, bk = load(which); a, b = P[which]; I = inputs(which, G); major = np.zeros(len(G["syms"]), bool); major[[G["btc"], G["eth"]]] = True; ts = np.where((G["t"] >= a) & (G["t"] < b))[0]; full = day(G, mix, a, b); print(f"{which} as tested: {f1(full)}")
    for n1, n2 in zip(map(int, sys.argv[2::2]), map(int, sys.argv[3::2])):
        w, sc = replay(*I, bk.astype(float), major, ts, n1, n2, 1.5, 20., .4, .25, .05, 3., 6); W = np.zeros_like(mix); W[ts] = w; x = day(G, W, a, b); print(f"{which} replays {n1}+{n2} days: {f1(x)} | off by {(x - full).std() * 365 ** .5:.1%} a year, days' correlation {np.corrcoef(x, full)[0, 1]:.4f}, positions off by {np.abs(w - mix[ts]).sum(1).mean():.2f} of {np.abs(mix[ts]).sum(1).mean():.2f}", flush=True)
