"""Inside-the-day overlay on the daily book. After the 01:00 UTC rebalance each coin is watched at every hourly close until 22:00 UTC
(23 h later at most). The first time it is up more than k of its own daily volatilities since the rebalance, one hour later:
  a short is closed; a long is multiplied by x; (test only) a liquid coin not held is bought for u of volatility.
The next daily rebalance puts everything back. Limits (coin 25%, sum 3x) hold inside the day too. Exact hourly funding. Extra trades pay `slip` x the usual cost."""
import numpy as np, pandas as pd, dev3 as D, engine as E, signals as SS
G = {}
def init(end="2025-01-01", start=None):
    D.init(end); P = D.P; T, N = D.W0.shape; full = {s: i for i, s in enumerate(np.load(f"{E.D}/panel.npz", allow_pickle=True)["syms"])}; j = [full[s] for s in P["syms"]]
    h, f = (np.load(f"{E.D}/h_{q}.npy", mmap_mode="r") for q in ("c", "fund")); X = np.full((T, N, 24), np.nan, np.float32); FH = np.zeros((T, N, 24), np.float32)
    for t in range(0 if start is None else int((P["dates"] < start).sum()) - 2, T - 2): a = (t + 1) * 24; X[t] = np.asarray(h[a + 1:a + 25][:, j]).T / P["exec"][t][:, None] - 1; FH[t] = np.nan_to_num(np.asarray(f[a + 1:a + 25][:, j]).T)
    X = pd.DataFrame(X.reshape(T * N, 24)).ffill(axis=1).fillna(0).values.reshape(T, N, 24)
    G.update(P=P, X=X, FH=FH, vol=D.L["vol"].values, c=E.FEE + P["slip"], U=np.asarray(SS.universe(D.L, 60)), W=D.fin(D.W0))
def run(k=1.5, cut=True, x=1., u=0., delay=1, slip=2., mult=1., band=.2, scale=1., cap=.25, gmax=3., rnd=None, W=None, grow=1., eq=0., lstop=0., cbs=None):
    P, X, FH, vol, c, U = (G[q] for q in ("P", "X", "FH", "vol", "c", "U")); V = (G["W"] if W is None else W) * scale; cap *= grow; gmax *= grow; T, N = V.shape; cur = np.zeros(N); net = np.zeros(T); nx = 0; gr = np.zeros(T); rg = np.random.default_rng(rnd or 0); tn = np.zeros(T)
    for t in range(T):
        tgt = np.where(P["tradable"][t], V[t], 0); go = (np.abs(tgt - cur) > band * np.maximum(np.abs(tgt), 1e-9)) | (tgt == 0) | (np.sign(tgt) != np.sign(cur)); new = np.where(go, tgt, cur)
        cost = np.abs(new - cur) @ (c[t] * mult if cbs is None else np.where(new > cur, cbs[0][t], cbs[1][t])); r = P["r"][t]; pnl = new * (r - P["fund"][t]); end = new * (1 + r); g = np.abs(new).sum(); tn[t] = np.abs(new - cur).sum()
        on = np.where(((new < 0) & cut) | ((new > 0) & ((x != 1) | (lstop > 0))) | (U[t] & (new == 0) & P["tradable"][t] & (u > 0)))[0]
        if len(on):
            z = X[t][on] / vol[t][on][:, None]; kk = np.full(len(on), float(k)) if not eq else np.where(new[on] < 0, eq / np.maximum(np.abs(new[on]) * vol[t][on], 1e-9), k); tr = z[:, :23 - delay] > kk[:, None]; tr = np.where((new[on] > 0)[:, None], z[:, :23 - delay] < -lstop, tr) if lstop else tr; hit = np.where(tr.any(1))[0]; e = tr.argmax(1) + delay; ev = sorted((e[q], on[q]) for q in hit)
            if rnd is not None and ev: s = np.sign(new); pool = {a: list(rg.permutation(on[s[on] == a])) for a in (-1, 0, 1)}; ev = [(h, pool[s[i]].pop()) for h, i in ev]   # control: same hours, same number of each kind, coins at random
            for h, i in ev:
                w = new[i]; to = 0. if w < 0 or lstop else min(w * x, max(cap, w)) if w > 0 else min(u / vol[t][i], cap)
                if to > w > -1e-12: to = w + max(0., min(to - w, gmax - g))
                p = X[t][i][h]; add = to - w; g += abs(to) - abs(w); pnl[i] += add * (r[i] - p) - add * FH[t][i][h + 1:].sum(); cost += abs(add) * (1 + p) * c[t][i] * slip * mult; end[i] += add * (1 + r[i]); nx += 1; tn[t] += abs(add)
        gr[t] = g; n = pnl.sum() - cost; net[t] = n; cur = end / max(1 + n, .05)
    return net, nx, gr, tn
def line(x, sp=D.SP):
    d = G["P"]["dates"]; o = []
    for a, b in sp: y = x[(d >= a) & (d < b)]; s = E.stats(y); o.append(f"{a[2:4]}-{int(b[2:4]) - 1}: SR {s['sharpe']:.2f} {s['cagr']:.0%} vol {s['vol']:.0%} DD {s['mdd']:.0%} wd {y.min():.1%}")
    return " | ".join(o)
