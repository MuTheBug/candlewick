# fifteenth search: the chance of a big jump. The forecasts learn from moves clipped at 4 times the usual one, so what lies beyond, the squeezes, is not in them. Two models on the same 211 readings (z21.py's classes), monthly:
# x: the part of the next 24 hours' move beyond 4 usual moves (up to 16), both ways: what the forecast leaves out; j: the chance of a move up of more than 3 usual ones; v: how far the coin will move, either way, against its usual move. usage: UNI=all [DATA=data/new END=2026-12-22] z40.py x|j|v FIRST LAST [seed=2]
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, lightgbm as lgb, second_fit as SF, rounds.z10 as Z10, rounds.z21 as Z21
END, D = Z10.END, SF.D; H = 24
def label(Z, l): u = Z["y24"] / (Z["vol"] * H ** .5); return (np.clip(u, -16, 16) - np.clip(u, -4, 4)) if l == "x" else np.minimum(np.abs(u), 6) if l == "v" else np.where(np.isfinite(u), (u > 3).astype(float), np.nan)
if __name__ == "__main__":
    t0 = time.time(); l, first, last = sys.argv[1:4]; kv = dict(a.split("=") for a in sys.argv[4:]); sd = int(kv.get("seed", 2)); nm = f"qj_{l}24"; PAR = {**Z21.PAR, "seed": sd, "bagging_seed": sd + 100, "feature_fraction_seed": sd + 200, "learning_rate": .03, "num_leaves": 15, **(dict(objective="binary") if l == "j" else {})}; Z, X = SF.table(END); ti, y = Z["ti"], label(Z, l); T = [Z21.table(i) for i in range(4)]; O = [np.full(len(t[0]), np.nan, np.float32) for t in T]; d = [x for x in pd.date_range(first, last, freq="MS") if x < pd.Timestamp(last)]; year = None; G = np.zeros(211)
    for a, b in zip(d, d[1:] + [None]):
        s, e = SF.row(a), SF.row(b) if b is not None else SF.row(last)
        f = f"{Z10.KEEP(nm)}_{a.date()}.txt"
        if "resume" in kv and os.path.exists(f): m = lgb.Booster(model_file=f)
        else:
            if a.year != year: full = None; full = lgb.Dataset(Z21.F(a.year), params=PAR).construct(); year = a.year
            tr = np.where((ti < s - H - 2) & np.isfinite(y))[0]; sub = full.subset(tr).construct(); sub.set_label(y[tr]); m = lgb.train(PAR, sub, 200); m.save_model(f); del sub; G += m.feature_importance("gain")
        if "fitonly" in kv: continue      # a helper: only the models of its months, which the whole run then finds
        for t, o in zip(T, O): te = np.where((t[0] >= s) & (t[0] < e))[0]; o[te] = m.predict(Z21.some(t, te), num_threads=1) if len(te) else 0
        print(nm, a.date(), round(time.time() - t0), "s", flush=True)
    if "fitonly" in kv: sys.exit()
    for i, o in enumerate(O): np.save(f"{D}/z10a{f'h{i}' if i else ''}_{END}_{nm}.npy", o)
    if "quiet" in kv: sys.exit()      # the test years: nothing is read
    P, N = Z10.inputs(Z21.GR, Z); print("readings that count:", ", ".join(f"{N[i]} {G[i] / G.sum():.0%}" for i in np.argsort(-G)[:14])); p = O[0]; k = np.isfinite(p) & np.isfinite(y)
    if l == "j": q = pd.qcut(p[k], 10, labels=False, duplicates="drop"); print("happened, by tenth of the forecast chance:", " ".join(f"{100 * y[k][q == i].mean():.2f}%" for i in range(10)), "| forecast", " ".join(f"{100 * p[k][q == i].mean():.2f}%" for i in range(10)))
    else: q = pd.qcut(p[k], 10, labels=False, duplicates="drop"); print("came true, by tenth of the forecast:", " ".join(f"{y[k][q == i].mean():+.3f}" for i in range(10)), "| forecast", " ".join(f"{p[k][q == i].mean():+.3f}" for i in range(10)))
