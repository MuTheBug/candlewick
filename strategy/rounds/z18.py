# fourteenth search: learning from the rows of every hour instead of every fourth. Only rows from July 2021 on exist for the hours between, so both ways learn from those; forecasts for 2022-07..2023-12. usage: UNI=all z18.py l h [rounds]
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, lightgbm as lgb, second_fit as SF, rounds.z10 as Z10
from rounds.z6 import ic
D, E = SF.D, "2024-01-01"; GR = ["base", "more", "more2-8760h"]
def table(h):
    H = f"h{h}" if h else ""; z = np.load(f"{D}/s2a{H}_{E}_rows.npz", allow_pickle=True); F = {"base": f"{D}/s2a{H}_{E}_X.npy", "more": f"{D}/z7a{H}_{E}_more.npy", "more2": f"{D}/z9a{H}_{E}_more2.npy"}; n2 = open(F["more2"].replace(".npy", ".names")).read().split("\n"); k = [i for i, x in enumerate(n2) if "8760h" not in x]; return {q: z[q] for q in z.files}, [np.load(F["base"], mmap_mode="r"), np.load(F["more"], mmap_mode="r"), np.asarray(np.load(F["more2"], mmap_mode="r")[:, k])]
if __name__ == "__main__":
    t0 = time.time(); l, h = sys.argv[1], int(sys.argv[2]); T = [table(i) for i in range(4)]; first = SF.row("2021-07-01"); d = [pd.Timestamp(x) for x in ("2022-07-01", "2023-01-01", "2023-07-01", "2024-01-01")]; Z0 = T[0][0]; out = {n: [np.full(len(T[i][0]["ti"]), np.nan, np.float32) for i in range(4)] for n in ("every 4 hours", "every hour", "every 2 hours")}
    for a, b in zip(d, d[1:]):
        s, e = SF.row(a), SF.row(b)
        for n, ph, bag in (("every 4 hours", (0,), .5), ("every 2 hours", (0, 2), .25), ("every hour", (0, 1, 2, 3), .125)):
            X, Y = [], []
            for i in ph: Z, P = T[i]; y = SF.label(Z, l, h); tr = np.where((Z["ti"] >= first) & (Z["ti"] < s - h - 2) & np.isfinite(y))[0]; X.append(Z10.take(P, tr)); Y.append(y[tr])
            m = lgb.train({**SF.TREES, "num_leaves": 31, "feature_fraction": .25, "bagging_fraction": bag, "num_threads": 2}, lgb.Dataset(np.vstack(X), np.concatenate(Y), free_raw_data=True), 200); del X, Y
            for i in range(4): Z, P = T[i]; te = np.where((Z["ti"] >= s) & (Z["ti"] < e))[0]; out[n][i][te] = m.predict(Z10.take(P, te), num_threads=2)
            print(a.date(), n, round(time.time() - t0), "s", flush=True)
    for n, o in out.items():
        for i in range(4):
            Z = T[i][0]; k = np.isfinite(o[i]); q = f"{D}/z10a{f'h{i}' if i else ''}_{E}_x{n.split()[-2] if n != 'every hour' else 1}_{l}{h}.npy"; p = SF.daily(o[i], h) * (np.asarray(T[i][1][0][:, SF.SHARE]) if l == "e" else 1); np.save(q, p.astype(np.float32)); w = Z["cost"] - 5.5e-4 < 3e-4 * (1e8 / 3e6) ** .5 * 1.0001; print(f"learned {n:14s} rows {i} h after the marks, over $3M: " + " ".join(f"{g} h rank {ic(Z['ti'][k & w], p[k & w], SF.label(Z, 'y', g)[k & w]):.4f} worth {Z10.worth(Z['ti'], p, SF.label(Z, 'y', g), k & w):.4f}" for g in (8, 12, 24)), flush=True)
