# fifteenth search: how wild a coin is just now. A small model of the size of the next day's move, learned once from the rows before July 2021 and never again; it scales the labels of the trees (z21.py cond=1), so that wild hours do not drown the calm ones.
# usage: UNI=all [DATA=data/new END=2026-12-22] z56.py      -> data/z56[h1..3]_<END>.npy, 1 = usual
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, lightgbm as lgb, second_fit as SF
D = SF.D; END = os.environ.get("END", "2024-01-01"); MODEL = f"{D}/models/z56_size.txt"; MEAN = .5
def fit():
    z = np.load(f"{D}/s2a_2024-01-01_rows.npz", allow_pickle=True); X = np.load(f"{D}/s2a_2024-01-01_X.npy", mmap_mode="r"); u = np.minimum(np.abs(z["y24"] / (z["vol"] * 24 ** .5)), 6); k = np.flatnonzero((z["ti"] < SF.row("2021-07-01") - 26) & np.isfinite(u)); k = k[k < len(X)]; m = lgb.train(dict(objective="regression", num_leaves=15, learning_rate=.05, min_data_in_leaf=2000, feature_fraction=.4, bagging_fraction=.5, bagging_freq=1, lambda_l2=20., verbose=-1, seed=3, num_threads=2), lgb.Dataset(np.asarray(X[k]), u[k]), 100); m.save_model(MODEL); print("learned from", len(k), "rows, mean", u[k].mean()); return m
def size(i, end=END):      # for the rows i hours after the marks
    H = f"h{i}" if i else ""; f = f"{D}/z56{H}_{end}.npy"
    if not os.path.exists(f): m = lgb.Booster(model_file=MODEL); X = np.load(f"{D}/s2a{H}_{end}_X.npy", mmap_mode="r"); o = np.concatenate([m.predict(np.asarray(X[a:a + 200000]), num_threads=2) for a in range(0, len(X), 200000)]); np.save(f, (np.clip(o, .12, 6) / MEAN).astype(np.float32))
    return np.load(f)
if __name__ == "__main__":
    t = time.time()
    if not os.path.exists(MODEL): fit()
    for i in range(4): s = size(i)
    z = np.load(f"{D}/s2a_{END}_rows.npz", allow_pickle=True); s = size(0); u = z["y12"] / (z["vol"] * 12 ** .5); a, b = (("2021-07-01", "2024-01-01") if END[:4] == "2024" else ("2024-01-01", "2025-01-01")); k = (z["ti"] >= SF.row(a)) & (z["ti"] < SF.row(b) - 50) & np.isfinite(u); q = np.quantile(s[k], np.linspace(0, 1, 11)); print("by tenth: size", " ".join(f"{s[k][(s[k] >= c) & (s[k] <= d)].mean():.2f}" for c, d in zip(q, q[1:])), "| moves", " ".join(f"{np.clip(u[k], -4, 4)[(s[k] >= c) & (s[k] <= d)].std():.2f}" for c, d in zip(q, q[1:]))); print(round(time.time() - t), "s")
