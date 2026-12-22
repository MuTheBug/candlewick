"""The sixth search's bookkeeping: every variant's daily returns are stored, scored by year and judged together (White's reality check)."""
import os, glob, hashlib, numpy as np, pandas as pd, engine as E, trades as Tr
D0 = f"{E.D}/loop"; A, B, C = "2020-07-01", "2025-01-01", "2026-12-01"
def save(tag, x, cost=1): os.makedirs(D0, exist_ok=True); np.savez(f"{D0}/{hashlib.md5(f'{tag}|{cost}'.encode()).hexdigest()[:12]}.npz", tag=tag, cost=cost, x=np.asarray(x, np.float64))
def stored(cost=1): R = [np.load(f, allow_pickle=True) for f in sorted(glob.glob(f"{D0}/*.npz"))]; return {str(r["tag"]): r["x"] for r in R if int(r["cost"]) == cost}
def held(x): return pd.Series(x, pd.date_range("2020-01-02", periods=len(x)))            # row d is held from 01:00 on d+1
def sr(x): return x.mean() / max(x.std(), 1e-12) * 365 ** .5
def at(x, a, b, fall=.26):
    lo, hi = .05, 6.
    for _ in range(25):
        m = (lo + hi) / 2; lo, hi = (m, hi) if -Tr.rep(x.values * m, x.index, a, b)["dd"] < fall else (lo, m)
    return Tr.rep(x.values * lo, x.index, a, b)["month"]
def line(tag, x, base=None):
    x = held(x); y = [sr(x[f"{q}-07-01" if q == 2020 else f"{q}-01-01":f"{q}-12-31"][:C]) for q in range(2020, 2027)]; f, h = Tr.rep(x.values, x.index, A, C), Tr.rep(x.values, x.index, B, C); w = ""
    if base is not None: z = held(base); w = f" better in {sum(a > sr(z[f'{q}-07-01' if q == 2020 else f'{q}-01-01':f'{q}-12-31'][:C]) + 1e-9 for a, q in zip(y, range(2020, 2027)))}/7"
    print(f"{tag:46s} SR {f['sharpe']:.2f} | {' '.join(f'{v:+.1f}' for v in y)}{w} | same fall {at(x, A, C):+.1%}/mo | 25-26 SR {h['sharpe']:.2f} {h['month']:+.1%}/mo DD {h['dd']:.0%} worst {h['worst']:+.0%}, same fall {at(x, B, C):+.1%}/mo", flush=True)
def check(base, n=3000, block=20, cost=1):
    R = stored(cost); i0 = pd.date_range("2020-01-02", periods=len(base)); m = (i0 >= A) & (i0 < C); u = lambda x: x[m] / x[m].std(); K = [k for k in R if len(R[k]) == len(base)]; X = np.array([u(R[k]) - u(base) for k in K]); X = X[X.std(1) > 1e-9] if len(X) else X; K = [k for k in K if (u(R[k]) - u(base)).std() > 1e-9]; T = X.shape[1]; mu = X.mean(1); rg = np.random.default_rng(0); mx = np.empty(n)
    for j in range(n): s = rg.integers(0, T, T // block + 1); ix = ((s[:, None] + np.arange(block)) % T).ravel()[:T]; mx[j] = (X[:, ix].mean(1) - mu).max()
    o = np.argsort(-mu); print(f"reality check over {len(K)} variants:", "; ".join(f"{K[q]}: gain {mu[q] * 365 ** .5:+.2f} SR, p {np.mean(mx >= mu[q]):.3f}" for q in o[:4]), flush=True)
def spa(base, n=4000, block=20):   # Hansen's version: each variant's gain divided by its own uncertainty, so noisy bad ideas do not drown a steady good one
    R = stored(); i0 = pd.date_range("2020-01-02", periods=len(base)); m = (i0 >= A) & (i0 < C); u = lambda x: x[m] / x[m].std(); K = [k for k in R if len(R[k]) == len(base) and (u(R[k]) - u(base)).std() > 1e-9]; X = np.array([u(R[k]) - u(base) for k in K]); T = X.shape[1]; mu = X.mean(1); rg = np.random.default_rng(0); S = np.empty((n, len(K)))
    for j in range(n): s = rg.integers(0, T, T // block + 1); S[j] = X[:, ((s[:, None] + np.arange(block)) % T).ravel()[:T]].mean(1)
    sd = S.std(0); t = mu / sd; mx = ((S - mu) / sd).max(1); o = np.argsort(-t)
    print(f"studentized check over {len(K)} variants:", "; ".join(f"{K[q]}: t {t[q]:+.2f}, alone p {np.mean((S[:, q] - mu[q]) / sd[q] >= t[q]):.3f}, counting all p {np.mean(mx >= t[q]):.3f}" for q in o[:5]), flush=True)
