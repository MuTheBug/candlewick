# Does a method's reading predict the next day beyond Echo's trend strength? For every reading: the
# next day's return in units of the coin's volatility, regressed on Echo's strength and the reading
# over all tradable coins, with errors clustered by day. Then a ridge blend of all readings,
# refitted each year on the years before, traded as Echo's book. Prints 2020-04..2023-12 only.
#   python3 panelreg.py <echo data dir> <book readings prefix> <panel dir>
import sys
import numpy as np
from book import Book, stats
from books import load

B, a, names, j = load(*sys.argv[1:4]); T = 1461; D0 = 93                      # days 93..1460 = 2020-04-03..2023-12-31
el = B.elig[:T - 1] & np.isfinite(B.vol[:T - 1]) & (B.vol[:T - 1] > 1e-4); el[:D0] = False
y = np.where(el, (B.R[1:T] - B.F[1:T]) / np.where(el, B.vol[:T - 1], 1), 0.0); y = np.clip(y, -5, 5)
d, c = np.nonzero(el); Y = y[d, c]; E = B.trend[:T - 1][d, c]; ND = T - 1
X = np.stack([np.asarray(a[:T - 1, j, k], dtype=np.float32)[d, c] for k in range(len(names))], 1).astype(np.float64); X = np.nan_to_num(X)
sd = X.std(0); X /= np.where(sd > 0, sd, 1); E = E / E.std()


def ols(Z, Y, d):
    """Coefficients and t with day clusters."""
    G = Z.T @ Z; b = np.linalg.solve(G, Z.T @ Y); u = Y - Z @ b; S = np.zeros((ND, Z.shape[1]))
    for k in range(Z.shape[1]): S[:, k] = np.bincount(d, Z[:, k] * u, ND)
    V = np.linalg.solve(G, np.linalg.solve(G, S.T @ S).T); return b, b / np.sqrt(np.diag(V))


one = np.ones(len(Y)); b, t = ols(np.column_stack([one, E]), Y, d)
print(f'{len(Y)} coin-days. Echo strength alone: {b[1]:+.4f} of a day\'s volatility per standard deviation, t {t[1]:+.1f}')
yr = np.searchsorted([366, 731, 1096], d, side='right'); rows = []
for k, n in enumerate(names):
    if sd[k] == 0: continue
    Z = np.column_stack([one, E, X[:, k]]); b, t = ols(Z, Y, d)
    by = [ols(Z[yr == q], Y[yr == q], d[yr == q])[0][2] for q in range(4)]
    mu = (np.bincount(d, X[:, k], ND) / np.maximum(np.bincount(d, minlength=ND), 1))[d]; my = (np.bincount(d, Y, ND) / np.maximum(np.bincount(d, minlength=ND), 1))[d]
    me = (np.bincount(d, E, ND) / np.maximum(np.bincount(d, minlength=ND), 1))[d]
    bx, tx = ols(np.column_stack([E - me, X[:, k] - mu]), Y - my, d); rows.append((t[2], n, b[2], by, tx[1], np.corrcoef(E, X[:, k])[0, 1]))
rows.sort(key=lambda r: -r[0]); ts = np.array([r[0] for r in rows])
print(f'{len(rows)} readings: t above +2: {(ts > 2).sum()}, below -2: {(ts < -2).sum()}   (by luck about {0.0228 * len(rows):.0f} each)')
for r in rows[:22] + rows[-14:]:
    print(f'  {r[1]:32s} adds {r[2]:+.4f} (t {r[0]:+.1f})  coin against coin t {r[4]:+.1f}  corr with Echo {r[5]:+.2f}   by year ' + ' '.join(f'{x:+.3f}' for x in r[3]))

# the blend: ridge on every reading and Echo's strength, refitted each January on the past only
A0 = np.nan_to_num(np.stack([np.asarray(a[:, j, k], dtype=np.float32) for k in range(len(names))], 2)); el_all = B.elig
ec = B.run(B.trend); sh = lambda x, s: stats(x[s])[1]
for lam in (0.03, 0.3, 3.0):
    S = np.zeros_like(B.trend); Z = np.column_stack([E, X])
    for q in range(1, 4):
        cut = [0, 366, 731, 1096][q]; k = d < cut - 2; M = Z[k]; w = np.linalg.solve(M.T @ M + lam * len(M) * np.eye(M.shape[1]), M.T @ (Y[k] - Y[k].mean()))
        s = slice(cut, cut + 365); S[s] = B.trend[s] / B.trend[:T - 1][d, c].std() * w[0] + (A0[s] / np.where(sd > 0, sd, 1)) @ w[1:]
    k = np.abs(B.trend[366:T][el_all[366:T]]).mean() / np.abs(S[366:T][el_all[366:T]]).mean(); r = B.run(S); m = B.run(B.trend + S * k); Q = B.days('2021-01-01', '2023-12-31')
    print(f'ridge {lam}: 2021-23 the blend alone Sharpe {sh(r, Q):+.2f}, Echo {sh(ec, Q):+.2f}, Echo + 100% blend {sh(m, Q):+.2f}, half and half {sh((r + ec) / 2, Q):+.2f}   blend by year '
          + ' '.join(f'{sh(r, B.days(f"{y}-01-01", f"{y}-12-31")):+.2f}' for y in (2021, 2022, 2023)))
