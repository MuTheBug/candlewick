# twenty-third search (PROTOCOL23.md, item 4): more to learn from. The models of a January from the rows of every hour (there since July 2021) instead of every fourth, and from other seeds; looked at on the year that follows, on the rows of every fourth hour, as they are (without learning).
# usage: UNI=all k9.py fit YEAR NAME H SEED every|fourth (trees; -> /dev/shm/k1/m_YEAR_NAMEh_SEED_every.txt) | k9.py look YEAR
import os, sys, time, glob; os.environ.setdefault("UNI", "all"); os.environ["END"] = "2024-01-01"; os.environ.pop("DATA", None); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, lightgbm as lgb, second_fit as SF, rounds.z21 as Z21
OUT = "/dev/shm/k1"
class Part(lgb.Sequence):
    batch_size = 50000
    def __init__(s, T, i): s.T, s.i = T, i
    def __len__(s): return len(s.i)
    def __getitem__(s, q): return Z21.some(s.T, s.i[q]).astype(np.float64)
def rows(h): z = np.load(f"{SF.D}/s2a{f'h{h}' if h else ''}_2024-01-01_rows.npz", allow_pickle=True); return {k: z[k] for k in ("ti", "y8", "y12", "y24", "vol")}
if __name__ == "__main__":
    t0 = time.time()
    if ARGS[0] == "fit":
        yr, nm, h, seed, way = int(ARGS[1]), ARGS[2], int(ARGS[3]), int(ARGS[4]), ARGS[5]; s = SF.row(f"{yr}-01-01"); S, Y = [], []
        for q in range(4 if way == "every" else 1): T, z = Z21.table(q), rows(q); y = np.clip(z[f"y{h}"] / (z["vol"] * h ** .5), -4, 4); i = np.where((T[0] < s - h - 2) & np.isfinite(y))[0]; S.append(Part(T, i)); Y.append(y[i])
        P = {**Z21.PAR, "seed": seed, "bagging_seed": seed + 100, "feature_fraction_seed": seed + 200, "num_threads": 2, "verbosity": -1}; P["bagging_fraction"] = P["bagging_fraction"] * len(Y[0]) / sum(map(len, Y)); g = np.random.default_rng(0); k = [np.sort(g.choice(len(p), min(len(p), 400000 // len(S)), replace=False)) for p in S]; ref = lgb.Dataset(np.vstack([p[i] for p, i in zip(S, k)]), np.zeros(sum(map(len, k)), np.float32), params=P).construct(); d = lgb.Dataset(S, np.concatenate(Y).astype(np.float32), reference=ref, params=P).construct(); print(sum(map(len, Y)), "rows, bagging", round(P["bagging_fraction"], 3), round(time.time() - t0), "s", flush=True); lgb.train(P, d, 200).save_model(f"{OUT}/m_{yr}_{nm}{h}_{seed}_{way}.txt"); print("fitted", round(time.time() - t0), "s", flush=True)
    else:      # the year's rows of every fourth hour: trees as the app has them against trees that learned from every hour, alone and in the mix (networks and jumps as they are)
        import rounds.a14 as A14
        yr = int(ARGS[1]); E = "2024-01-01" if yr < 2024 else "2026-12-22"
        if yr >= 2024: import rounds.i2 as I2
        T = Z21.table(0) if yr < 2024 else (lambda: (setattr(Z21, "END", E), Z21.table(0))[1])(); a, b = SF.row(f"{yr}-01-01"), SF.row(f"{yr + 1}-01-01"); i = np.where((T[0] >= a) & (T[0] < b))[0]; ti = T[0][i]; z = np.load(f"{SF.D}/s2a_{E}_rows.npz", allow_pickle=True); y = {h: np.clip(z[f"y{h}"] / (z["vol"] * h ** .5), -4, 4)[i] for h in (8, 12, 24)}; X = Z21.some(T, i)
        def old(n, w): at, p = A14.piece(0, 0, n, str(yr), w); o = np.full(len(T[0]), np.nan); o[at] = p; return o[i]
        trees = (("qm", 8, 2), ("qn", 8, 3), ("qm", 12, 2), ("qn", 12, 3)); A = {(n, h): old(f"{n}{h}", "0:4") for n, h, _ in trees}; N, J = old("nets", "0"), old("qj24", "0:4"); B = {}
        for n, h, sd in trees:
            f = f"{OUT}/m_{yr}_{n}{h}_{sd}_every.txt"
            if os.path.exists(f): B[n, h] = lgb.Booster(model_file=f).predict(X, num_threads=2)
        hr = pd.factorize(ti)[0]; mo = pd.DatetimeIndex(pd.Timestamp("2017-01-01") + pd.to_timedelta(ti + 1, unit="h")).month.values
        def ic(p, h):      # by months: correlation within the hours
            t = np.nan_to_num(y[h]); k = np.isfinite(p) & np.isfinite(y[h]); c = np.maximum(np.bincount(hr, k), 1); own = lambda x: np.where(k, x - (np.bincount(hr, np.where(k, x, 0)) / c)[hr], 0.); u, v = own(p), own(t); return np.array([(u[mo == m] * v[mo == m]).sum() / np.sqrt((u[mo == m] ** 2).sum() * (v[mo == m] ** 2).sum()) for m in range(1, 13)])
        say = lambda tag, p, q: print(f"{yr} {tag:22s} " + " | ".join(f"{h} h: {ic(p, h).mean():.4f} -> {ic(q, h).mean():.4f} ({(lambda d: d.mean() / d.std() * 12 ** .5)(ic(q, h) - ic(p, h)):+.1f})" for h in (8, 12, 24)), flush=True)
        for k in B: say(f"{k[0]} {k[1]} h", A[k], B[k])
        if len(B) == 4: m = lambda P: .5 * np.mean([P[n, h] * (24 / h) ** .5 for n, h, _ in trees], 0); say("the four trees", m(A), m(B)); say("the whole mix", m(A) + .5 * N + J, m(B) + .5 * N + J)
        elif B: k = list(B); m = lambda P: np.mean([P[q] * (24 / q[1]) ** .5 for q in k], 0); rest = [q for q in A if q not in B]; r = lambda P: .5 * np.mean([P[q] * (24 / q[1]) ** .5 for q in k] + [A[q] * (24 / q[1]) ** .5 for q in rest], 0) + .5 * N + J; say("those there", m(A), m(B)); say("the whole mix", r(A), r(B))
        print(round(time.time() - t0), "s")
