# ninth search, second approach: how sure is "herd"? Best of the nine against luck (signs fixed beforehand), then its gain as a risk rule
import numpy as np, pandas as pd, old as O
from rounds.u12 import B, SIGN, HERE
S = [pd.read_pickle(f"{HERE}/data/u12_state_{k}.pkl") for k in ("old", "new")]; R = [pd.read_pickle(f"{HERE}/data/u12_{k}.pkl") for k in ("old", "new")]
Q = pd.concat([S[0][B[0][0]:B[0][1]].reindex(columns=S[1].columns), S[1][B[1][0]:B[3][1]]]); y = pd.concat([S[0]["net"][B[0][0]:B[0][1]]] + [S[1]["net"][a:b] for a, b in B[1:]]); y = pd.concat([(q - q.mean()) / q.std() for q in (y[a:b] for a, b in B)])
E = pd.DataFrame({k: g * (Q[k] - Q[k].mean()) * y for k, g in SIGN.items()}).fillna(0)
def boot(E, block, n=4000, seed=0): T = len(E); v = E.values; rg = np.random.default_rng(seed); s = rg.integers(0, T, (n, T // block + 1)); ix = ((s[:, :, None] + np.arange(block)) % T).reshape(n, -1)[:, :T]; m = np.stack([v[:, j][ix].mean(1) for j in range(v.shape[1])], 1); return m
for block in (20, 60):
    m = boot(E, block); mu = E.mean().values; sd = m.std(0); t = mu / sd; mx = ((m - mu) / sd).max(1); print(f"blocks of {block} days: " + ", ".join(f"{k} t {t[j]:+.1f} (alone p {np.mean((m[:, j] - mu[j]) / sd[j] >= t[j]):.4f}, best of nine p {np.mean(mx >= t[j]):.4f})" for j, k in enumerate(E.columns) if t[j] > 1))
print("correlation of herd with the others:", Q.corr("spearman")["herd"].round(2).to_dict())
for c in (1., 2.):
    P = {k: pd.concat([(R[0] if i == 0 else R[1])[k, c][a:b] for i, (a, b) in enumerate(B)]) for k in ("book", "herd")}
    for nm, q in (("all 107 months", slice(None)), ("the 66 months the book was not tuned on", None)):
        i = P["book"].index if q is not None else P["book"].index[(P["book"].index < "2020-07-01") | (P["book"].index >= "2024-01-01")]; a, b = P["book"][i], P["herd"][i]; g = pd.DataFrame({"g": b / b.std() - a / a.std()}); m = boot(g, 20)[:, 0]; e = lambda x: (lambda v: f"{v[-1] ** (30.4375 / len(v)) - 1:+.1%}/mo fall {(v / np.maximum.accumulate(np.r_[1, v])[1:] - 1).min():.0%} SR {O.sr(x):.2f}")(np.cumprod(1 + x.values * a.std() / x.std())); print(f"costs x{c:.0f}, {nm}: book {e(a)} | risk by herd, same volatility {e(b)} | gain {g.g.mean() * 365 ** .5:+.2f}, luck p {np.mean(m - g.g.mean() >= g.g.mean()):.3f}")
