# fourteenth search: how much each coin will move, forecast from the same readings, instead of its usual size of the past weeks. usage: UNI=all z17.py fit [every=3 h=24] | z17.py test NAME[+NAME ...]
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, tails as TL, engine2 as E2, second_fit as SF, rounds.z10 as Z10
GR = ["base", "more", "more2-8760h"]; END, D = Z10.END, SF.D
def label(Z, H=24):      # log of the hourly moves' size over the next H hours against the usual size
    G = TL.base(E2.load(END)); r = np.nan_to_num(G["r"]) ** 2; c = np.vstack([np.zeros((1, r.shape[1])), np.cumsum(r, 0, dtype=np.float64)]); n = len(r); y = np.full(r.shape, np.nan); y[: n - H] = (c[H + 1:] - c[1: n - H + 1]) / H; o = .5 * np.log(np.maximum(y, 1e-10))[Z["ti"], Z["ci"]] - np.log(Z["vol"] / (24 ** .5 if np.nanmedian(Z["vol"]) > .02 else 1)); return np.clip(o, -2.5, 2.5).astype(np.float32)
def fit(H=24, every=3, rounds=200, first="2021-07-01", last="2024-01-01"):
    import lightgbm as lgb
    Z, X = SF.table(END); P, N = Z10.inputs(GR, Z); ti, y = Z["ti"], label(Z, H); print("label", np.nanpercentile(y, [5, 50, 95]).round(2), "vol", np.nanmedian(Z["vol"]), flush=True); out = np.full(len(ti), np.nan, np.float32); d = [x for x in pd.date_range(first, last, freq=f"{every}MS") if x < pd.Timestamp(last)]
    for a, b in zip(d, d[1:] + [None]): s, e = SF.row(a), SF.row(b) if b is not None else 10 ** 9; tr = np.where((ti < s - H - 2) & np.isfinite(y))[0]; te = np.where((ti >= s) & (ti < e))[0]; m = lgb.train({**SF.TREES, "num_leaves": 31, "feature_fraction": .25, "min_data_in_leaf": 2000}, lgb.Dataset(Z10.take(P, tr), y[tr], free_raw_data=True), rounds); out[te] = m.predict(Z10.take(P, te), num_threads=1); m.save_model(Z10.KEEP(f"risk{H}") + f"_{a.date()}.txt")
    k = np.isfinite(out) & np.isfinite(y); print(f"size of the next {H} h: explains {1 - np.var(y[k] - out[k]) / np.var(y[k]):.3f} of what the usual size leaves open; mean forecast {out[k].mean():.3f}, mean {y[k].mean():.3f}"); g = pd.Series(m.feature_importance("gain"), N); print((g / g.sum()).sort_values(ascending=False).head(15).round(3).to_dict()); np.save(f"{D}/z17_{END}_risk{H}.npy", out)
if __name__ == "__main__":
    t = time.time()
    if sys.argv[1] == "fit": fit(**{a.split("=")[0]: int(a.split("=")[1]) for a in sys.argv[2:]})
    if sys.argv[1] == "test":
        import rounds.z1 as Z1, rounds.z11 as Z11, rounds.z14 as Z14
        G, bk, P = Z11.start(); R = Z1.rows(); p = E2.onto(G, R, Z11.grab(sys.argv[2].split("+"))); U = Z1.universe(G, 400, 3e6); M = Z14.matrices(G, "2021-01-01", low=.05); q = E2.onto(G, R, np.load(f"{D}/z17_{END}_risk24.npy")); q = np.where(np.isfinite(q), q, np.nan); J = []
        def tr(a, b, c=0., q=q, **k):      # a: how far the risk follows the forecast size, b: how far the expected move does
            x = np.exp(a * np.nan_to_num(q)); H = {**G, "vol": G["vol"] * x}; return Z14.trade(H, bk, p / x * np.exp(b * np.nan_to_num(q)), U, *M, .7, share=.35, **k)
        J = [(f"risk {a:g}, expected move {b:g}", lambda a=a, b=b: tr(a, b)) for a, b in ((0., 0.), (.5, 0.), (1., 0.), (.5, .5), (1., .5), (1., 1.), (0., -.5), (.7, .3))]; Z1.go(G, P, J)
    print(round(time.time() - t), "s")
