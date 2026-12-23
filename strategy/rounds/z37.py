# fifteenth search: the worst days of the book on 2021-07..2024-12, coin by coin. usage: UNI=all z37.py
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.z36 as Y, limits as L
Y.start()
for k, X in Z._X.items():
    G = X["G"]; W = Y.trade(X, Y.F[k][Y.MIX], a=1.); net, c, Q = L.run(G, W, *X["P"]["limit"], .2, 1); n, N = W.shape; pos = np.zeros((n, N)); q = np.zeros(N)
    for i in range(n): q = q + Q[i]; pos[i] = q; q = q * (1 + np.nan_to_num(G["r"][i]))
    g = pd.DataFrame(pos * np.nan_to_num(G["r"] - G["pay"]), G["t"], G["syms"]).loc[X["A"]:].resample("D").sum(); d = Z.E2.day(G, net, X["A"], X["B"]); e = (1 + d).cumprod(); f = e / e.cummax() - 1; print("stretch", k, "worst days")
    for t in d.nsmallest(8).index: h = g.loc[t].sort_values(); print("  ", t.date(), f"{d[t]:+.1%} (fall {f[t]:.1%}):", ", ".join(f"{s[:-4]} {v:+.1%}" for s, v in h.head(5).items()), "| best", ", ".join(f"{s[:-4]} {v:+.1%}" for s, v in h.tail(2).items()), "| coins that lost %d of %d" % ((h < 0).sum(), (h != 0).sum()))
    print("   worst falls end on", ", ".join(f"{t.date()} {f[t]:.1%}" for t in f.nsmallest(12).index)); m = (1 + d).resample("ME").prod() - 1; print("   months", " ".join(f"{x * 100:+.0f}" for x in m))
