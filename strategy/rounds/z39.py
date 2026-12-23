# fifteenth search: what the big jumps cost, on 2021-07..2024-12. usage: UNI=all z39.py
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.z36 as Y, limits as L
Y.start()
for k, X in Z._X.items():
    G = X["G"]; W = Y.trade(X, Y.F[k][Y.MIX], a=1.); net, c, Q = L.run(G, W, *X["P"]["limit"], .2, 1); n, N = W.shape; pos = np.zeros((n, N)); q = np.zeros(N)
    for i in range(n): q = q + Q[i]; pos[i] = q; q = q * (1 + np.nan_to_num(G["r"][i]))
    t = G["t"]; d = t.floor("D"); u = pd.DataFrame(pos * np.nan_to_num(G["r"] - G["pay"]), t).loc[X["A"]:].resample("D").sum(); mv = pd.DataFrame(np.log1p(np.nan_to_num(G["r"])), t).loc[X["A"]:].resample("D").sum(); mv = np.expm1(mv); p0 = pd.DataFrame(pos, t).loc[X["A"]:].resample("D").first(); v = pd.DataFrame(np.where(np.isfinite(G["vol"]), G["vol"], np.nan), t).loc[X["A"]:].resample("D").first(); D = len(u); tot = u.values.sum() / D * 100
    print("stretch", k, f"profit a day before costs {tot:.2f}%")
    for side, m in (("short", p0.values < -1e-4), ("long", p0.values > 1e-4)):
        print("  ", side, " | ".join(f"{lo:+.0%}..{hi:+.0%}: {(u.values[g].sum() / D * 100):+.3f}% ({g.sum() / D:.2f} a day)" for lo, hi in ((-1, -.3), (-.3, -.15), (-.15, 0), (0, .15), (.15, .3), (.3, .5), (.5, 1), (1, 99)) for g in [m & (mv.values >= lo) & (mv.values < hi)]))
    s = (p0.values < -1e-4) & np.isfinite(v.values); z = mv.values / v.values; print("   shorts that jumped by 30% or more: usual move a day before", np.nanquantile(v.values[s & (mv.values > .3)], [.1, .25, .5, .75, .9]).round(3), "all shorts", np.nanquantile(v.values[s], [.1, .25, .5, .75, .9]).round(3))
