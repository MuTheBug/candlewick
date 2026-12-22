"""One account, several daily books with days ending at different hours, simulated hour by hour (marks, funding, fills, short cut), reported by day at 01:00 UTC.
A book of clock `off` is decided at off:00, filled at the close of the hour after, held for 24 h. Short cut: up more than k daily volatilities since that fill -> closed one hour later at 2x the usual cost."""
import numpy as np, pandas as pd, numba as nb, engine as E, overlay as O, dev3 as D
@nb.njit(cache=True)
def sim(c, raw, f, W, vol, k_, off, k, band, mult, cslip, delay):
    A, Dn, N = W.shape; NH = len(c); pos = np.zeros((A, N)); ref = np.ones((A, N)); hit = np.full((A, N), -1); eq = 1.; day = np.zeros(NH // 24 + 2); base = 1.; nd = 0; cuts = 0
    for h in range(1, NH):
        for a in range(A):
            for i in range(N):
                x = pos[a, i]
                if x != 0.:
                    m = c[h, i] / c[h - 1, i] - 1 if c[h - 1, i] > 0 else 0.
                    eq += x * m - x * f[h, i]; pos[a, i] = x * (1 + m)       # the daily engine charges funding on the opening value; the difference is tiny
        for a in range(A):
            d = (h - off[a]) // 24 - 1; o = (h - off[a]) % 24
            if o == 0 and 0 <= d < Dn:
                for i in range(N):
                    t = W[a, d, i] * eq if raw[h, i] else 0.; x = pos[a, i]; hit[a, i] = -1; ref[a, i] = c[h, i]
                    if abs(t - x) > band * max(abs(t), 1e-9) or t == 0 or np.sign(t) != np.sign(x): eq -= abs(t - x) * k_[d, i] * mult; pos[a, i] = t
            elif k > 0 and 0 <= d < Dn and o <= 23:
                for i in range(N):
                    if pos[a, i] < 0:
                        if hit[a, i] < 0 and o <= 23 - delay and c[h, i] / ref[a, i] - 1 > k * vol[a, d, i]: hit[a, i] = o + delay
                        if hit[a, i] == o: eq -= abs(pos[a, i]) * k_[d, i] * cslip * mult; pos[a, i] = 0.; cuts += 1
        if h % 24 == 0: day[nd] = eq / base - 1; base = eq; nd += 1
    return day[:nd], cuts
G = {}
def init():
    O.init(None); P = D.P; full = {s: i for i, s in enumerate(np.load(f"{E.D}/panel.npz", allow_pickle=True)["syms"])}; sy = list(P["syms"]); j = [full[s] for s in sy]; T = len(P["dates"]); cost = E.FEE + P["slip"]
    bk = {0: (O.G["W"], D.fin(np.load(f"{E.D}/w0_f0.5.npz")["W0"]), O.G["vol"])}; ix = {s: i for i, s in enumerate(sy)}
    for off in (8, 16):
        z = np.load(f"{E.D}/off_{off}.npz", allow_pickle=True); q = np.array([ix[s] for s in z["syms"]]); out = []
        for n in ("W1", "W5", "vol"): x = np.zeros((T, len(sy))) if n != "vol" else np.full((T, len(sy)), 9.); y = z[n]; x[:len(y), q] = np.nan_to_num(y, nan=0. if n != "vol" else 9.); out.append(x)
        bk[off] = tuple(out)
    u = np.any([np.abs(b[w]).max(0) > 0 for b in bk.values() for w in (0, 1)], 0); raw = np.load(f"{E.D}/h_c.npy", mmap_mode="r")[:, np.array(j)[u]]; f = np.nan_to_num(np.load(f"{E.D}/h_fund.npy", mmap_mode="r")[:, np.array(j)[u]])
    G.update(c=pd.DataFrame(raw).ffill().fillna(0).values.astype(np.float64), raw=np.isfinite(raw), f=f.astype(np.float64), cost=cost[:, u], b={o: [x[:, u] for x in b] for o, b in bk.items()})
def run(offs=(0,), w=0, k=0., band=.2, mult=1., cslip=2., delay=1, scale=1.):
    W = np.stack([np.nan_to_num(G["b"][o][w]) for o in offs]) * scale / len(offs); v = np.stack([np.nan_to_num(G["b"][o][2], nan=9.) for o in offs])
    x, n = sim(G["c"], G["raw"], G["f"], W, v, G["cost"], np.array(offs), k, band, mult, cslip, delay); y = np.zeros(2526); y[:2524] = x[1:2525]; return y, n   # y[d]: 01:00 on day d+1 to 01:00 on d+2, as in the daily engine
