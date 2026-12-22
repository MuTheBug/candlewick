# ninth search, after its test (exploring only): sleeve weights from all periods but one, held through that one. Each sleeve may also be turned around (at its own costs). Scored on the three periods the app's book was not tuned on
import sys, numpy as np, pandas as pd, old as O, engine as E, sleeves as Sl, split as Sp, trades as Tr
from rounds.t5 import F, sim, vt
B = (("2017-12-01", "2020-06-30"), ("2020-07-01", "2023-12-31"), ("2024-01-01", "2024-12-31"), ("2025-01-01", "2026-11-30")); HERE = Sp.HERE
def rets(k):
    o, n = (np.load(f"{HERE}/data/{d}pool_all.npz", allow_pickle=True) for d in ("old0/", "")); a = pd.DataFrame(o[k], pd.date_range("2017-08-19", periods=len(o[k])), o["names"]); b = pd.DataFrame(n[k], pd.date_range("2020-01-02", periods=len(n[k])), n["names"]); return pd.concat([a[B[0][0]:B[0][1]].reindex(columns=b.columns), b[B[1][0]:B[3][1]]])
def weights(p, flip, worth=2., shrink=.5, book=None, muB=2.):      # posterior Sharpe from every day outside period p (assumed 0, worth two years), then the best mix; with a book: only what a sleeve brings beyond it
    N, G = rets("net"), rets("gross"); N = N.where((N != 0).cummax()); G = G.where(N.notna()); X = pd.concat([N, (N - 2 * G).add_prefix("-")], axis=1) if flip else N; out = ~((X.index >= B[p][0]) & (X.index <= B[p][1])); x = X[out]; ny = x.notna().sum() / 365; mu = (ny * x.mean() / x.std() * 365 ** .5 / (ny + worth)).fillna(0).values; z = ((x - x.mean()) / x.std()).fillna(0).values; C = z.T @ z / np.maximum((x.notna().T.astype(float) @ x.notna().astype(float)).values, 200)
    if book is not None: b = book[book.index.isin(x.index)].reindex(x.index); c = np.array([np.corrcoef(z[:, i], (b - b.mean()).fillna(0))[0, 1] if z[:, i].any() else 0 for i in range(z.shape[1])]); mu = mu - muB * c
    w = Sp.best(mu, (1 - shrink) * C + shrink * np.eye(len(C))); w = pd.Series(w, X.columns); return (w[N.columns] - (w[["-" + n for n in N.columns]].values if flip else 0)) / (muB if book is not None else 1)
def run():
    Sl.start("all"); z, X = Sl.load("all"); nm = list(z["names"]); m, d = vt(O.D.W0, .2), pd.date_range(O.FIRST + pd.Timedelta(days=1), periods=len(O.D.W0)); bk = pd.concat([pd.read_pickle(f"{HERE}/data/u8_book_{k}.pkl")[1][a:b] for k, a, b in (("old", *B[0]), ("new", B[1][0], B[3][1]))]); R = {}
    for p in ((0,) if O.OLD else (2, 3)):
        for t, fl, b in (("sleeves only", 0, None), ("sleeves only, may turn around", 1, None), ("book + what they add", 0, bk), ("book + what they add, may turn around", 1, bk)):
            w = weights(p, fl, book=b); s = sum(w[n] * np.asarray(X[k], float) for k, n in enumerate(nm) if abs(w[n]) > 1e-9); W = F(s if b is None else m + s)
            for c in (1., 2.): R[t, p, c] = pd.Series(sim(W, c), d)[B[p][0]:B[p][1]]
            if p == 3 and t in ("sleeves only, may turn around", "book + what they add, may turn around"): print(t, "- largest weights for 2025-26:", w.reindex(w.abs().sort_values(ascending=False).index).head(14).round(2).to_dict())
            if b is None: y = pd.Series(sim(F(.5 * m + .5 * vt(s, .2))), d)[B[p][0]:B[p][1]]; R[f"half book, half {t}", p, 1.] = y; R[f"half book, half {t}", p, 2.] = pd.Series(sim(F(.5 * m + .5 * vt(s, .2)), 2.), d)[B[p][0]:B[p][1]]
    pd.to_pickle(R, f"{HERE}/data/u9_{'old' if O.OLD else 'new'}.pkl")
def show():
    R = {**pd.read_pickle(f"{HERE}/data/u9_old.pkl"), **pd.read_pickle(f"{HERE}/data/u9_new.pkl")}; bo, bn = (pd.read_pickle(f"{HERE}/data/u8_book_{k}.pkl") for k in ("old", "new"))
    for p, q in ((0, bo), (2, bn), (3, bn)):
        for c in (1., 2.): R["the app's book", p, c] = q[c][B[p][0]:B[p][1]]
    for t in ["the app's book"] + [t for t in dict.fromkeys(k[0] for k in R) if t != "the app's book"]:
        for c in (1., 2.):
            L = [R[t, p, c] for p in (0, 2, 3)]; y = pd.concat(L); e = np.cumprod(1 + y.values); g = ""
            if t == "the app's book": base = y if c == 1 else base
            elif c == 1: a = y.values / y.std() - base.values / base.std(); rg = np.random.default_rng(0); N = len(a); s = rg.integers(0, N, (5000, N // 20 + 1)); bt = a[((s[:, :, None] + np.arange(20)) % N).reshape(5000, -1)[:, :N]].mean(1); g = f" | gain {a.mean() * 365 ** .5:+.2f}, luck p {np.mean(bt - a.mean() >= a.mean()):.2f}, corr {np.corrcoef(y, base)[0, 1]:.2f}"
            print(f"{(t if c == 1 else '   at 2x costs'):52s} " + " | ".join(f"{O.sr(q):.2f} {Tr.rep(q.values, q.index, str(q.index[0])[:10], '2027-01-01')['month']:+.1%}" for q in L) + f" || 66 months {e[-1] ** (1 / 66) - 1:+.1%}/mo SR {O.sr(y):.2f} fall {(e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min():.0%}{g}")
if __name__ == "__main__": show() if sys.argv[1] == "show" else run()
