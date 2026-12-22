# ninth search, after its test: the app's real book in the same blocks, and every sleeve alone in all four periods (looking back, so it proves nothing)
import sys, numpy as np, pandas as pd, old as O, engine as E, sleeves as Sl, split as Sp, trades as Tr
B = (("2017-12-01", "2020-06-30"), ("2020-07-01", "2023-12-31"), ("2024-01-01", "2024-12-31"), ("2025-01-01", "2026-11-30")); HERE = Sp.HERE
if sys.argv[1] == "book":
    Sl.start("all"); x = {c: O.held(E.simulate(O.D.P, O.fin(O.D.W0), band=.2, cost_mult=c)["net"]) for c in (1., 2.)}; pd.DataFrame(x).to_pickle(f"{HERE}/data/u8_book_{'old' if O.OLD else 'new'}.pkl")
    if O.OLD: np.save(f"{E.D}/core_ret.npy", x[1.].values)      # the anchor's own record before perps, read by u3, u5, u6, u7
else:
    bo, bn = (pd.read_pickle(f"{HERE}/data/u8_book_{k}.pkl") for k in ("old", "new")); co, cn = (pd.read_pickle(f"{HERE}/data/u7_{k}.pkl") for k in ("old", "new"))
    for c in (1, 2):
        T = {n: [q[a:b] for (q, (a, b)) in ((o, B[0]), (w, B[2]), (w, B[3]))] for n, o, w in (("the app's book", bo[c], bn[c]), ("book + half the sleeves", co[f"candidate|{c}"], cn[f"candidate|{c}"]))}
        for n, t in T.items():
            y = pd.concat(t); e = np.cumprod(1 + y.values); print(f"costs x{c} {n:24s} " + " | ".join(Tr.fmt(Tr.rep(q.values, q.index, str(q.index[0])[:10], "2027-01-01")) for q in t) + f" || 66 months {e[-1] ** (1 / 66) - 1:+.1%}/mo SR {O.sr(y):.2f} fall {(e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min():.0%}")
        a, b = (pd.concat(t) for t in T.values()); g = b.values / b.std() - a.values / a.std(); rg = np.random.default_rng(0); N = len(g); s = rg.integers(0, N, (5000, N // 20 + 1)); bt = g[((s[:, :, None] + np.arange(20)) % N).reshape(5000, -1)[:, :N]].mean(1); print(f"          gain in Sharpe {g.mean() * 365 ** .5:+.2f}, luck p {np.mean(bt - g.mean() >= g.mean()):.3f}")
    zo, zn = (np.load(f"{HERE}/data/{d}pool_all.npz", allow_pickle=True) for d in ("old0/", "")); R = {}
    for k in ("net", "gross"):
        o = pd.DataFrame(zo[k], pd.date_range("2017-08-19", periods=len(zo[k])), zo["names"]); w = pd.DataFrame(zn[k], pd.date_range("2020-01-02", periods=len(zn[k])), zn["names"]); R[k] = pd.DataFrame({i: (o if i == 0 else w)[a:b].apply(lambda x: O.sr(x[x != 0]) if (x != 0).sum() > 100 else np.nan) for i, (a, b) in enumerate(B)}).reindex(zn["names"])
    f = pd.Series(zn["fam"], zn["names"]); n, g = R["net"], R["gross"]; print("\nSharpe after costs: 2017-20, 2020-23, 2024, 2025-26 (before costs)")
    for q in Sl.FAM:
        i = f.index[f == q]; print(f"-- {q}: mean {' '.join(f'{v:+.2f}' for v in n.loc[i].mean())}  (before {' '.join(f'{v:+.2f}' for v in g.loc[i].mean())})")
        for s in i: print(f"   {s:28s} " + " ".join(f"{v:+5.1f}" if v == v else "    ." for v in n.loc[s]) + "   (" + " ".join(f"{v:+5.1f}" if v == v else "    ." for v in g.loc[s]) + ")" + ("   up in all" if (n.loc[s].dropna() > 0).all() else ""))
    print("rank correlation of the sleeves' Sharpe between periods:"); print(n.corr("spearman").round(2).to_string())
