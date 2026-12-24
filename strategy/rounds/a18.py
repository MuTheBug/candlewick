# sixteenth search: once an hour, but at another minute than the full hour. Prices go on the trade's way for a quarter of an hour after a full hour more than after half past (many trade on the hour); who decides at quarter to is there before them. Here a whole stretch is moved to hours that end MARK minutes after the full hour, and everything else is as it was.
# usage: UNI=all a18.py show MARK,MARK,...     (forecasts from a5.py MARK, prices and costs from a6.py make 2:MARK)
import sys, time, os
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.a3 as A3, rounds.a6 as A6, rounds.a14 as A14, rounds.a17 as A17
def moved(X, k, mark):      # the stretch with hours that end `mark` minutes later: returns from there to there, costs there; volatility, correlations and the other engine's wishes as known at the full hour before
    G = X["G"]; z = np.load(f"{Z.D}/a6_{k}_2{'' if mark == 30 else f'_{mark}'}.npz"); pf = np.where(np.isfinite(z["pf"][:, 0]), z["pf"][:, 0], G["pf"]); r = np.zeros_like(G["r"]); r[:-1] = pf[1:] / pf[:-1] - 1; back = G["pf"][1:] / G["pf"][:-1] - 1; whole = np.isfinite(r[:-1]) & np.isfinite(back); r[:-1] = np.where(whole, r[:-1], G["r"][:-1]); r[-1] = G["r"][-1]
    P = {n: tuple(np.where(np.isfinite(z["cost"][i, u, :, 0]), z["cost"][i, u, :, 0], c[u]).astype(np.float64) for u in (0, 1)) for i, (n, c) in enumerate(X["P"].items())}; return {**X, "P": P, "G": {**G, "r": np.nan_to_num(r), "pf": np.where(np.isfinite(G["pf"]), pf, np.nan), "t": pd.DatetimeIndex(G["t"]) + pd.Timedelta(minutes=mark)}}
def forecasts(X, mark): A6.MARKS[2] = [mark]; return A6.ahead(X, 2, X["end"])[:, 0]
if __name__ == "__main__":
    t = time.time(); marks = [int(x) for x in sys.argv[2].split(",")]
    for m in marks:
        for k in (1, 2):
            X = Z.load(k); p = np.load(f"{Z.D}/a1_{k}.npz")["p"].astype(float) if m == 0 else forecasts(X, m); Z._X[k] = X if m == 0 else moved(X, k, m); A14._P[k]["f"] = p
        print("made", m, round(time.time() - t), "s", flush=True); A17.go([(f"{m} minutes after the hour; {o}", "f", kw) for o, kw in (("0.25.0's optimiser", A17.OLD), ("price and hurdle by worth", {}))], 2)
    print(round(time.time() - t), "s")
