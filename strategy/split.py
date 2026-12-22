"""Splits the risk between sleeves by a fixed rule, walk-forward, and the correlation-aware sizing (PROTOCOL9.md). Weights are set for each calendar month from sleeve returns held up to two days before it."""
import os, numpy as np, pandas as pd, old as O, engine as E, sleeves as Sl
HERE = os.path.dirname(os.path.abspath(__file__)); RANKED = ("strength", "calm", "funding", "turnover", "reversal"); PRIOR, WORTH = .25, 2.
def history(end):      # daily returns of each sleeve alone by the day held, net of its own costs: the old years to 2020-06-30, then perps. Empty before its first position
    def one(d, e, first): z = np.load(f"{HERE}/data/{d}pool_{e}.npz", allow_pickle=True); x = pd.DataFrame(z["net"], pd.date_range(first, periods=len(z["net"])), z["names"]); return x.where((x != 0).cummax()), dict(zip(z["names"], z["fam"]))
    a, fa = one("old0/", "all", "2017-08-19"); b, fb = one("", end, "2020-01-02"); H = pd.concat([a[:"2020-06-30"].reindex(columns=b.columns), b["2020-07-01":]]); return H, pd.Series(fb)
def record(H, day, hl, fam=None):      # assumed Sharpe moved by the sleeve's own weighted record; correlations with the same weights
    x = H[:day - pd.Timedelta(days=2)]; x = x.iloc[-int(6 * hl * 365):]; w = .5 ** ((len(x) - 1 - np.arange(len(x))) / (hl * 365)); v = x.values; on = np.isfinite(v); z = np.where(on, v, 0); W = w[:, None] * on; n = W.sum(0); m = (W * z).sum(0) / np.maximum(n, 1e-9); s = np.sqrt((W * (z - m) ** 2).sum(0) / np.maximum(n, 1e-9)); sr = np.where(s > 0, m / np.maximum(s, 1e-12), 0) * 365 ** .5; ny = n / 365
    y = np.where(on, (z - m) / np.maximum(s, 1e-12), 0) * np.sqrt(w)[:, None]; o = (np.sqrt(w)[:, None] * on); C = (y.T @ y) / np.maximum(o.T @ o, 1e-9); C = np.where((on.astype(float).T @ on.astype(float)) >= 120, np.clip(C, -1, 1), 0); np.fill_diagonal(C, 1); p = np.full(len(sr), PRIOR)
    if fam is not None:      # a sleeve starts from its family's record: the mean Sharpe of the family's sleeves, itself starting from PRIOR
        for f in np.unique(fam): i = (fam == f) & (ny > 0); p[fam == f] = ((ny[i] * sr[i]).sum() / max(i.sum(), 1) + WORTH * PRIOR) / (ny[i].sum() / max(i.sum(), 1) + WORTH)
    return (ny * sr + WORTH * p) / (ny + WORTH), C
def best(mu, C, n=200):      # maximises w'mu - w'Cw/2 with w >= 0
    w = np.zeros(len(mu))
    for _ in range(n):
        o = w.copy()
        for i in range(len(mu)): w[i] = max(0., (mu[i] - C[i] @ w + C[i, i] * w[i]) / C[i, i])
        if np.abs(w - o).max() < 1e-7: break
    return w
def beyond(H, book, alive, hl=3., muB=2., shrink=.5, start="2020-07-01", fam=None):      # {month: sleeve weights per unit of the book}; the book is always held, a sleeve must pay for its overlap with it
    R = {}; J = H.copy(); J["book"] = book.reindex(H.index); f = None if fam is None else np.array(list(fam.reindex(H.columns)) + ["book"])
    for day in pd.date_range(start, H.index[-1], freq="MS"):
        on = alive(day); mu, C = record(J, day, hl, f); Q = (1 - shrink) * C[:-1, :-1] + shrink * np.eye(len(C) - 1); R[day] = np.where(on, best(np.where(on, mu[:-1] - muB * C[:-1, -1], -9), Q), 0) / muB
    return pd.DataFrame(R, H.columns).T
def slow(W, n): return pd.DataFrame(W).rolling(n, min_periods=1).mean().values
def months(H, fam, alive, rule, hl=1., shrink=.5):      # {first day: weights}, each mix scaled to the volatility of one sleeve over its last year
    R = {}; F = fam.reindex(H.columns).values
    for day in pd.date_range(H.index[0].replace(day=1) + pd.offsets.MonthBegin(1), H.index[-1], freq="MS"):
        on = alive(day)
        if not on.any(): continue
        eq = np.zeros(len(F))
        for f in np.unique(F[on]): i = on & (F == f); eq[i] = 1 / i.sum()
        if rule == "equal": w = eq
        else:
            mu, C = record(H, day, hl); mu = np.where(on, mu, 0)
            w = eq * np.maximum(mu, 0) if rule == "earned" else np.where(on, best(np.where(on, mu, -1), (1 - shrink) * C + shrink * np.eye(len(C))), 0)
        if w.sum() <= 0: w = eq
        x = np.nan_to_num(H[:day - pd.Timedelta(days=2)].values[-365:]) @ w; R[day] = w / max(x.std() * 365 ** .5 / .2, .1 * w.sum()) if len(x) > 40 else w / np.sqrt((w ** 2).sum())
    return pd.DataFrame(R, H.columns).T
RULES = {"equal": ("equal",), "earned 1y": ("earned", 1.), "earned 3y": ("earned", 3.), "optimiser 1y": ("optimiser", 1.), "optimiser 3y": ("optimiser", 3.)}
def aliver(end): z, X = Sl.load(end); g = pd.DataFrame(np.stack([np.abs(np.asarray(x)).sum(1) > 0 for x in X], 1), pd.date_range(O.FIRST + pd.Timedelta(days=1), periods=X.shape[1]), z["names"]); return lambda d: g.loc[d].values if d in g.index else np.zeros(g.shape[1], bool)
def total(X, names, M, only=None, fam=None):      # sum of the sleeves' books with the month's weights -> [day, coin]
    T = X.shape[1]; d = pd.date_range(O.FIRST + pd.Timedelta(days=1), periods=T); w = M.reindex(columns=names).reindex(d, method="ffill").fillna(0).values; out = np.zeros(X.shape[1:])
    for k in range(len(names)):
        if (only is None or fam[k] in only) and w[:, k].any(): out += w[:, k][:, None] * np.asarray(X[k])
    return out
def corr(t, i, Z, hl=60, win=250):      # correlation of coins i from standardised returns up to day t
    a = max(0, t - win + 1); z = Z[a:t + 1][:, i] * (.5 ** ((t - np.arange(a, t + 1)) / hl / 2))[:, None]; C = z.T @ z; d = np.sqrt(np.maximum(np.diag(C), 1e-9)); return C / d[:, None] / d
def aware(W, shrink=.5, hl=60):      # positions divided by the coins' correlation matrix, at the same expected risk as before
    L = O.D.L; vol = np.nan_to_num(L["vol"].values, nan=1e9); Z = np.clip(np.nan_to_num(L["ret"].values / np.where(vol > 1e8, 1e9, vol)), -5, 5); W = np.nan_to_num(W); out = np.zeros_like(W); b, e = L["btc"], L["eth"]
    for t in range(60, len(W)):
        i = np.where(W[t] != 0)[0]
        if len(i) < 5: out[t] = W[t]; continue
        i = np.union1d(i, [b, e]); C = corr(t, i, Z, hl); x = W[t, i] * vol[t, i]; y = np.linalg.solve((1 - shrink) * C + shrink * np.eye(len(i)), x); R = .9 * C + .1 * np.eye(len(i)); y *= np.sqrt(max(x @ R @ x, 1e-18) / max(y @ R @ y, 1e-18)); out[t, i] = y / vol[t, i]
    return out
