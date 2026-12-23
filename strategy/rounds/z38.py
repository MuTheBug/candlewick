# fifteenth search: trees that see only the place of each reading among the coins of the hour (as the networks that did best in 2024), not its size; the 26 readings that are the same for all coins as they are.
# usage: UNI=all [DATA=data/new END=2026-12-22] z38.py make (places in 63 steps for the rows at and between the marks) | z38.py bins YEAR | z38.py trees y|e H FIRST LAST NAME [seed=2] [label=place] ...
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, numba as nb, lightgbm as lgb, second_fit as SF, rounds.z10 as Z10, rounds.z21 as Z21
END, D = Z10.END, SF.D; F = lambda year: f"{D}/z38_{END}_{year}_bins.bin"; PAR = Z21.PAR
def parts(h): _, X, a, b, k = Z21.table(h); return [X, a, b], [np.arange(X.shape[1]), np.arange(a.shape[1]), k]      # the three tables and which of their columns are used: 211 in all
def common():      # which of the 211 are the same for all coins of an hour (as in the networks' files)
    f = f"{D}/z38_same.npy"
    if not os.path.exists(f):
        import glob; z = [np.load(x, allow_pickle=True) for x in sorted(glob.glob(f"{D}/models/*place_net0_2023-*.npz") + glob.glob(f"{D}/**/*qmplace_net0*2023-*.npz", recursive=True))[:1]]; np.save(f, z[0]["same"])
    return np.load(f)
@nb.njit(cache=True)
def seats(x, at, o):      # x: rows sorted by hour, at: where the hours begin; o: 0..62, 255 where missing; equal values share the middle place
    v = np.empty(4000, np.float32); ix = np.empty(4000, np.int64)
    for j in range(x.shape[1]):
        for h in range(len(at) - 1):
            n = 0
            for i in range(at[h], at[h + 1]):
                if np.isfinite(x[i, j]): v[n] = x[i, j]; ix[n] = i; n += 1
                else: o[i, j] = 255
            if n == 0: continue
            q = np.argsort(v[:n]); a = 0
            while a < n:
                b = a
                while b + 1 < n and v[q[b + 1]] == v[q[a]]: b += 1
                p = min(62, int(((a + b) / 2 + .5) / n * 63))
                for m in range(a, b + 1): o[ix[q[m]], j] = p
                a = b + 1
def tables(h):      # [readings that are the same for all, places]; hour of the rows; the share beyond the peers
    H = f"h{h}" if h else ""; z = np.load(f"{D}/s2a{H}_{END}_rows.npz", allow_pickle=True); return [np.load(f"{D}/z38{H}_{END}_all.npy", mmap_mode="r"), np.load(f"{D}/z38{H}_{END}_place.npy", mmap_mode="r")], z["ti"]
def grab(P, i): a = np.asarray(P[1][i]).astype(np.float64); a[a == 255] = np.nan; return np.hstack([np.asarray(P[0][i], np.float64), a])
class Rows(lgb.Sequence):
    batch_size = 50000
    def __init__(self, P, n): self.P, self.n = P, n
    def __len__(self): return self.n
    def __getitem__(self, i): return grab(self.P, slice(i.start, min(i.stop, self.n)) if isinstance(i, slice) else i)
if __name__ == "__main__":
    t0 = time.time(); say = lambda *a: print(*a, round(time.time() - t0), "s", flush=True)
    if sys.argv[1] == "make":
        same = common()
        for h in range(4):
            H = f"h{h}" if h else ""; T, K = parts(h); ti = np.load(f"{D}/s2a{H}_{END}_rows.npz", allow_pickle=True)["ti"]; assert (np.diff(ti) >= 0).all(); cols = [(q, c) for q, k in enumerate(K) for c in k]; assert len(cols) == len(same); own = [c for c, s in zip(cols, same) if not s]; al = [c for c, s in zip(cols, same) if s]; u, c0 = np.unique(ti, return_index=True); at = np.r_[c0, len(ti)]; O = np.lib.format.open_memmap(f"{D}/z38{H}_{END}_place.npy", "w+", np.uint8, (len(ti), len(own))); A = np.lib.format.open_memmap(f"{D}/z38{H}_{END}_all.npy", "w+", np.float32, (len(ti), len(al))); edge = np.r_[np.arange(0, len(u), max(1, len(u) // 24)), len(u)]
            for a, b in zip(edge, edge[1:]):
                if b > a: s = slice(at[a], at[b]); B = [np.asarray(x[s], np.float32) for x in T]; o = np.empty((at[b] - at[a], len(own)), np.uint8); seats(np.stack([B[q][:, c] for q, c in own], 1), at[a:b + 1] - at[a], o); O[s] = o; A[s] = np.stack([B[q][:, c] for q, c in al], 1)
            O.flush(); A.flush(); say("hours after the mark", h, O.shape, A.shape)
    if sys.argv[1] == "bins":
        P, ti = tables(0); yr = int(sys.argv[2]); f = F(yr); old = np.where(ti < SF.row(f"{yr}-01-01") - 50)[0]; n = int(np.searchsorted(ti, SF.row(f"{yr + 1}-01-01"))); i = np.sort(np.random.default_rng(0).choice(old, min(len(old), 400000), replace=False)); ref = lgb.Dataset(grab(P, i), np.zeros(len(i), np.float32), params=PAR).construct(); full = lgb.Dataset(Rows(P, n), np.zeros(n, np.float32), reference=ref, params=PAR).construct(); say("rows", full.num_data(), "readings", full.num_feature()); os.path.exists(f) and os.remove(f); full.save_binary(f); say(yr, "kept", os.path.getsize(f) >> 20, "MB")
    if sys.argv[1] == "trees":
        l, h, first, last, name = sys.argv[2], int(sys.argv[3]), *sys.argv[4:7]; kv = dict(a.split("=") for a in sys.argv[7:]); nm = f"{name}_{l}{h}"; sd = int(kv.get("seed", 2)); PAR.update(seed=sd, bagging_seed=sd + 100, feature_fraction_seed=sd + 200, **{k: float(kv[k]) for k in ("feature_fraction", "lambda_l2", "learning_rate") if k in kv}, **{k: int(kv[k]) for k in ("num_leaves", "min_data_in_leaf") if k in kv}); rounds = int(kv.get("rounds", 200)); Z, X = SF.table(END); ti, y = Z["ti"], SF.label(Z, l, h); T = [tables(i) for i in range(4)]; O = [np.full(len(t[1]), np.nan, np.float32) for t in T]; d = [x for x in pd.date_range(first, last, freq="MS") if x < pd.Timestamp(last)]; year = None
        for a, b in zip(d, d[1:] + [None]):
            s, e = SF.row(a), SF.row(b) if b is not None else SF.row(last); f = f"{Z10.KEEP(nm)}_{a.date()}.txt"
            if os.path.exists(f): m = lgb.Booster(model_file=f)
            else:
                if a.year != year: full = None; full = lgb.Dataset(F(a.year), params=PAR).construct(); year = a.year; say(year, "rows", full.num_data())
                tr = np.where((ti < s - h - 2) & np.isfinite(y))[0]; sub = full.subset(tr).construct(); sub.set_label(y[tr]); m = lgb.train(PAR, sub, rounds); m.save_model(f); del sub
            for t, o in zip(T, O): te = np.where((t[1] >= s) & (t[1] < e))[0]; o[te] = m.predict(grab(t[0], te), num_threads=1) if len(te) else 0
            say(nm, a.date())
        for i, (t, o) in enumerate(zip(T, O)): p = SF.daily(o, h); H = f"h{i}" if i else ""; p = p * np.asarray(np.load(f"{D}/s2a{H}_{END}_X.npy", mmap_mode="r")[:, SF.SHARE]) if l == "e" else p; np.save(f"{D}/z10a{H}_{END}_{nm}.npy", p.astype(np.float32))
        say("done")
