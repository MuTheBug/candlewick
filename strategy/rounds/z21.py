# fourteenth search: the trees for the one test, fitted anew every month of 2024-01..2026-12, light on memory: every reading is put into its 63 classes once, with limits from the rows before the year only (one file a year, with the rows up to its end).
# usage: UNI=all [DATA=data/new END=2026-12-22] z21.py bins YEAR | z21.py trees y|e H FIRST LAST [NAME=qm] [seed=2] [goss=1] [window=MONTHS] [fade=MONTHS] [every=7D]      -> data/z10a[h1..3]_<END>_<NAME>_<l><H>.npy for the rows at and between the 4-hour marks; models kept, so that it can go on where it stopped
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, lightgbm as lgb, second_fit as SF, rounds.z10 as Z10
END, D = Z10.END, SF.D; NO = "-open-accounts" if os.environ.get("NOOI") else ""; GR = ["base" + NO, "more", "more2-8760h" + NO]; F = lambda year: f"{D}/z21{'n' if NO else ''}_{END}_{year}_bins.bin"      # NOOI=1: without open interest and accounts, candles and funding only, as the app reads them
PAR = {**SF.TREES, "num_leaves": 31, "feature_fraction": .25, "seed": 2, "bagging_seed": 102, "feature_fraction_seed": 202, "bin_construct_sample_cnt": 400000}
class Rows(lgb.Sequence):
    batch_size = 50000
    def __init__(self, P): self.P = P
    def __len__(self): return len(self.P[0])
    def __getitem__(self, i): return np.hstack([np.asarray(p[i], np.float64) for p in self.P])
def table(h):      # the rows h hours after the marks: hour, coin, the three tables
    H = f"h{h}" if h else ""; z = np.load(f"{D}/s2a{H}_{END}_rows.npz", allow_pickle=True); n2 = open(f"{D}/z9a{H}_{END}_more2.names").read().split("\n"); k = np.array([i for i, x in enumerate(n2) if "8760h" not in x and not (NO and ("open" in x or "accounts" in x))]); kb = np.array([i for i, x in enumerate(z["names"]) if not (NO and ("open" in x or "accounts" in x))]); X = np.load(f"{D}/s2a{H}_{END}_X.npy", mmap_mode="r"); return z["ti"], X, np.load(f"{D}/z7a{H}_{END}_more.npy", mmap_mode="r"), np.load(f"{D}/z9a{H}_{END}_more2.npy", mmap_mode="r"), k, kb
def some(T, i): _, a, b, c, k, kb = T; x = np.asarray(a[i]); return np.hstack([x if len(kb) == x.shape[1] else x[:, kb], np.asarray(b[i]), np.asarray(c[i])[:, k]])
if __name__ == "__main__":
    t0 = time.time(); say = lambda *a: print(*a, round(time.time() - t0), "s", flush=True)
    if sys.argv[1] == "bins":
        Z, X = SF.table(END); P, N = Z10.inputs(GR, Z); ti = Z["ti"]; yr = int(sys.argv[2]); f = F(yr); old = np.where(ti < SF.row(f"{yr}-01-01") - 50)[0]; n = int(np.searchsorted(ti, SF.row(f"{yr + 1}-01-01"))); assert (np.diff(ti) >= 0).all(); P = [p[:n] for p in P]; i = np.sort(np.random.default_rng(0).choice(old, min(len(old), 400000), replace=False)); ref = lgb.Dataset(Z10.take(P, i), np.zeros(len(i), np.float32), params=PAR).construct(); say("limits from", len(i), "of", len(old), "rows"); full = lgb.Dataset(Rows(P), np.zeros(n, np.float32), reference=ref, params=PAR).construct(); say("rows", full.num_data(), "readings", full.num_feature()); os.path.exists(f) and os.remove(f); full.save_binary(f); say(yr, "kept", os.path.getsize(f) >> 20, "MB")
    if sys.argv[1] == "trees":
        l, h, first, last = sys.argv[2], int(sys.argv[3]), *sys.argv[4:6]; kv = dict(a.split("=") for a in sys.argv[6:] if "=" in a); nm = f"{([a for a in sys.argv[6:] if '=' not in a] + ['qm'])[0]}_{l}{h}"; sd = int(kv.get("seed", 2)); PAR.update(seed=sd, bagging_seed=sd + 100, feature_fraction_seed=sd + 200, **(dict(data_sample_strategy="goss", bagging_freq=0, bagging_fraction=1.) if "goss" in kv else {})); Z, X = SF.table(END); ti, y = Z["ti"], SF.label(Z, l, h); T = [table(i) for i in range(4)]; O = [np.full(len(t[0]), np.nan, np.float32) for t in T]; d = [x for x in pd.date_range(first, last, freq=kv.get("every", "MS")) if x < pd.Timestamp(last)]; year = None; win = float(kv.get("window", 0)) * 730; cond = "cond" in kv
        if cond: import rounds.z56 as Z56; SZ = [Z56.size(i, END) for i in range(4)]; u = Z[f"y{h}"] / (Z["vol"] * h ** .5) if l == "y" else Z[f"e{h}"]; y = np.clip(u / SZ[0], -4, 4)      # moves against how wild the coin is just now
        fade = float(kv.get("fade", 0)) * 730
        for a, b in zip(d, d[1:] + [None]):
            s, e = SF.row(a), SF.row(b) if b is not None else 10 ** 9; f = f"{Z10.KEEP(nm)}_{a.date()}.txt"
            if os.path.exists(f): m = lgb.Booster(model_file=f)
            else:
                if a.year != year: full = None; full = lgb.Dataset(F(a.year), params=PAR).construct(); year = a.year; say(year, "rows", full.num_data())
                tr = np.where((ti < s - h - 2) & (ti >= (s - win if win else 0)) & np.isfinite(y))[0]; sub = full.subset(tr).construct(); sub.set_label(y[tr]); sub.set_weight(.5 ** ((s - ti[tr]) / fade)) if fade else None; m = lgb.train(PAR, sub, 200); m.save_model(f); del sub
            for q, (t, o) in enumerate(zip(T, O)): te = np.where((t[0] >= s) & (t[0] < e))[0]; o[te] = m.predict(some(t, te), num_threads=1) * (SZ[q][te] if cond else 1) if len(te) else 0
            say(nm, a.date())
        for i, (t, o) in enumerate(zip(T, O)): p = SF.daily(o, h); p = p * np.asarray(t[1][:, SF.SHARE]) if l == "e" else p; np.save(f"{D}/z10a{f'h{i}' if i else ''}_{END}_{nm}.npy", p.astype(np.float32))
        say("done")
