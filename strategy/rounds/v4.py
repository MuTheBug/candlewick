# tenth search, step 3b: trading only when the expected gain beats the cost. A coin's position moves only to the edge of its no-trade zone: (expected return -+ kappa x cost) / risk
import sys, numpy as np, pandas as pd, numba as nb, relearn as RL, ml as M, old as O
from rounds.v3 import G, grid, spread, show
@nb.njit(cache=True)
def zone(mu, sg, c, r, ok, kap, g):      # mu: expected return over a day; sg: daily volatility; c: cost of one trade; r: return until the next decision
    T, N = mu.shape; W = np.zeros((T, N)); w = np.zeros(N)
    for t in range(T):
        for i in range(N):
            if not ok[t, i]: w[i] = 0.; continue
            v = g * sg[t, i] ** 2; a = (mu[t, i] - kap * c[t, i]) / v; b = (mu[t, i] + kap * c[t, i]) / v
            if w[i] < a: w[i] = a
            elif w[i] > b: w[i] = b
        W[t] = w
        for i in range(N): w[i] *= 1 + r[t, i]
    return W
def neutral(x, U, b, vol):      # takes out the part that would bet on the market: weights 1/vol^2, exposure b
    q = np.where(U, 1 / vol ** 2, 0.); m = np.nan_to_num(x); k = (q * b * m).sum(1) / np.maximum((q * b * b).sum(1), 1e-12); return np.where(U, m - k[:, None] * b, 0.)
def mu_of(p, Z, smooth=0., late=1): x = spread(p * Z["vol"] * 24 ** .5, Z); U = np.isfinite(x) & G["tradable"]; x = np.where(U, x, 0.); x = pd.DataFrame(x).ewm(span=max(1., smooth * G["k"]), min_periods=1).mean().values if smooth else x; vol = G["vol"].values; vol = np.where(np.isfinite(vol), vol, 1.); return neutral(np.where(U, x, 0.), U, G["beta"].values, vol), U, vol
def run(p, Z, kap, smooth=0., vt=.4, g=20., raw=False):
    mu, U, vol = mu_of(p, Z, smooth); W = zone(mu, vol, (M.FEE + G["slip"]).astype(float), G["r"].astype(float), U, kap, g); return W if raw else M.vt(G, W, vt, max_gross=3., max_w=.25, max_short=.05)
if __name__ == "__main__":
    if sys.argv[1] == "cut":      # look-ahead: inputs built with 2023 cut off must equal those built with it
        import subprocess; a = np.load(f"{RL.D}/relearn_2023-01-01.npz", allow_pickle=True); b = np.load(f"{RL.D}/relearn_2024-01-01.npz", allow_pickle=True); f = lambda z: pd.Index(z["ti"].astype(np.int64) * 10000) + pd.Index(pd.factorize(np.r_[b["syms"], a["syms"]])[0][len(b["syms"]):] if z is a else np.arange(len(b["syms"])))[z["ci"]]; ia, ib = f(a), f(b); j = ib.get_indexer(ia); print("rows", len(ia), "missing in the longer table", int((j < 0).sum()), "extra there before 2023", int((b["ti"] <= a["ti"].max()).sum() - len(ia))); d = np.abs(np.nan_to_num(a["X"], nan=-99.) - np.nan_to_num(b["X"][j], nan=-99.)).max(0); print("largest difference by input:", {str(n): float(v) for n, v in zip(a["names"], d) if v > 1e-4} or "none above 0.0001")
    else:
        grid(); z = np.load(f"{RL.D}/relearn_2024-01-01.npz", allow_pickle=True); Z = {k: z[k] for k in ("ti", "ci", "syms", "vol")}; bk = pd.read_pickle(f"{RL.D}/u8_book_new.pkl")[1]
        for n in sys.argv[1:]:
            p = np.load(f"{RL.D}/v2_{n}.npy")
            for sm in (0., 1., 3.):
                for kap in (0., .5, 1., 2., 4.): x = show(f"{n}: smooth {sm:g} d, cost x{kap:g}", run(p, Z, kap, sm)); y = bk.reindex(x.index); print(f"{'':52s} correlation with the app's book {np.corrcoef(x, y)[0, 1]:+.2f}, half of each: SR {O.sr(x / x.std() + y / y.std()):.2f}")
