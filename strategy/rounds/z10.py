# fourteenth search: models on every coin over $1M a day with any choice of readings. usage: UNI=all z10.py trees NAME y|e H GROUPS [every=6 seed=1 rounds=200 ...]   GROUPS: base,more,more2,group (or a group without some: more-same+premium)
#   -> data/z10_<END>_<NAME>_<l><H>.npy (a day's move in usual sizes) and how well it ranks: rank correlation with the next 12, 24, 48 h among the 100 most traded, all, and those under $3M; "worth": correlation of forecast and move, pooled (what bets in proportion to the forecast earn)
import os, sys, time
import numpy as np, pandas as pd, second_fit as SF
from rounds.z6 import ic
END = os.environ.get("END", "2024-01-01"); D = SF.D; A_ = "a" if SF.ALL else ""; H_ = SF.PH
FILES = {"base": f"{D}/{SF.NAME}_{END}_X.npy", "more": f"{D}/z7{A_}{H_}_{END}_more.npy", "more2": f"{D}/z9{A_}{H_}_{END}_more2.npy", "group": f"{D}/z9{A_}_{END}_group.npy", "more3": f"{D}/z30{A_}{H_}_{END}_more3.npy"}
def KEEP(n): os.makedirs(f"{D}/models", exist_ok=True); return f"{D}/models/z10{A_}_{END}_{n}"
def names(g, Z): return list(Z["names"]) if g == "base" else open(FILES[g].replace(".npy", ".names")).read().split("\n")
def inputs(groups, Z):
    P, N = [], []
    for g in groups:
        g, *no = g.split("-"); X = np.load(FILES[g], mmap_mode="r"); n = names(g, Z); k = [i for i, x in enumerate(n) if not any(all(w in x for w in q.split("+")) for q in no)]; P.append(X if len(k) == len(n) else np.asarray(X[:, k])); N += [n[i] for i in k]
    return P, N
def take(P, i):      # rows i of all tables side by side, piece by piece to stay small
    if len(i) < 300000: return np.hstack([np.asarray(p[i]) for p in P])
    o = np.empty((len(i), sum(p.shape[1] for p in P)), np.float32); a = 0
    for p in P:
        for k in range(0, len(i), 250000): o[k:k + 250000, a:a + p.shape[1]] = p[i[k:k + 250000]]
        a += p.shape[1]
    return o
def worth(ti, p, y, k): k = k & np.isfinite(p) & np.isfinite(y); g = pd.Series(ti[k]); a, b = pd.Series(p[k]), pd.Series(y[k]); a = a.values - a.groupby(g.values).transform("mean").values; b = b.values - b.groupby(g.values).transform("mean").values; return (a * b).sum() / np.sqrt((a * a).sum() * (b * b).sum())
def say(tag, Z, p, adv=None):
    ti = Z["ti"]; k = np.isfinite(p); slip = Z["cost"] - 5.5e-4; big = slip < 3e-4 * 10 ** .5; tiny = slip > 3e-4 * (1e8 / 3e6) ** .5 * 1.0001; Y = {h: SF.label(Z, "y", h) for h in (12, 24, 48)}
    print(f"{tag:44s} " + " | ".join(f"{n}: rank " + " ".join(f"{ic(ti[k & w], p[k & w], Y[h][k & w]):.4f}" for h in Y) + ", worth " + " ".join(f"{worth(ti, p, Y[h], k & w):.4f}" for h in Y) for n, w in (("over $10M", big), ("all", k), ("under $3M", tiny))), flush=True)
def fit(Z, P, l, h, every=3, seed=1, rounds=200, fade=0, first="2021-07-01", last="2024-01-01", to=None, **par):      # to: where each refit is kept
    import lightgbm as lgb
    ti, y = Z["ti"], SF.label(Z, l, h); out = np.full(len(ti), np.nan, np.float32); par = {**SF.TREES, "seed": seed, "bagging_seed": seed + 100, "feature_fraction_seed": seed + 200, **par}; d = [x for x in pd.date_range(first, last, freq=f"{every}MS") if x < pd.Timestamp(last)]
    for a, b in zip(d, d[1:] + [None]): s, e = SF.row(a), SF.row(b) if b is not None else 10 ** 9; tr = np.where((ti < s - h - 2) & np.isfinite(y))[0]; te = np.where((ti >= s) & (ti < e))[0]; w = .5 ** ((s - ti[tr]) / 24 / 30.4 / fade) if fade else None; m = lgb.train(par, lgb.Dataset(take(P, tr), y[tr], weight=w, free_raw_data=True), rounds); out[te] = m.predict(take(P, te), num_threads=1); m.save_model(f"{to}_{a.date()}.txt") if to else None
    return SF.daily(out, h), m
class Rows:      # several tables side by side, read row by row from disk
    def __init__(self, P): self.P = P; self.shape = (P[0].shape[0], sum(p.shape[1] for p in P))
    def __getitem__(self, i): return take(self.P, i)
def places(Z, P, N, same=None):      # each reading's place among the coins of the hour, kept on disk; which readings differ between coins
    ti = Z["ti"]; X = Rows(P); u, c0 = np.unique(ti, return_index=True)
    if same is None: k = np.random.default_rng(0).choice(len(u) - 1, 60, replace=False); Q = [X[np.arange(c0[q], c0[q + 1])].astype(np.float64) for q in k]; same = np.nanmean([np.nanstd(q, 0) for q in Q], 0) < 1e-3 * np.nanstd(np.vstack(Q), 0)
    own = np.where(~same)[0]
    import hashlib; f = f"{D}/z10{A_}{H_}_{END}_place_{hashlib.md5('|'.join(N[i] for i in own).encode()).hexdigest()[:8]}.npy"
    if not os.path.exists(f):
        from rounds.z43 import places as quick      # the same places, without pandas
        g = f"{f}.{os.getpid()}.tmp"; R = np.lib.format.open_memmap(g, "w+", np.float16, (len(ti), len(own))); b = np.r_[c0[::max(1, len(u) // 24)], len(ti)]
        for a, e in zip(b, b[1:]): x = X[np.arange(a, e)][:, own].astype(np.float32); q = ti[a:e]; R[a:e] = quick(x, np.r_[np.unique(q, return_index=True)[1], len(q)])
        R.flush(); del R; os.replace(g, f)
    return same, np.load(f, mmap_mode="r")
def seen(Z, P, N, see, same=None):      # what the network gets: readings in their usual shape, and as places
    ti = Z["ti"]; X = Rows(P)
    if see == "raw": return X, np.zeros((len(ti), 0), np.float32), np.zeros(0, bool)
    same, R = places(Z, P, N, same); return (Rows([np.vstack([X[np.arange(a, min(a + 200000, len(ti)))][:, same] for a in range(0, len(ti), 200000)])]) if see == "place" else X), R, same
def fit_nets(Z, P, N, seed, every=3, first="2021-07-01", last="2024-01-01", see="both", say_=True, to=None, resume=0, **par):      # the small network of second_fit.py on any readings. see: both (each reading in its usual shape, and its place among the coins of the hour), raw, place (readings that are the same for all coins of an hour always in their usual shape)
    import jax, gc
    t0 = time.time(); ti = SF.TI[0] = Z["ti"]; opt = {**SF.NET, **par}; HS = SF.HS; Y = np.stack([SF.label(Z, "y", h) for h in HS] + [SF.label(Z, "e", h) for h in HS], 1).astype(np.float32); X, R, same = seen(Z, P, N, see)
    out = np.full((len(ti), Y.shape[1]), np.nan, np.float32); f = jax.jit(SF.net); d = [x for x in pd.date_range(first, last, freq=f"{every}MS") if x < pd.Timestamp(last)]
    for a, b in zip(d, d[1:] + [None]):
        s, e = SF.row(a), SF.row(b) if b is not None else 10 ** 9; tr = np.where(ti < s - 50)[0]; te = np.where((ti >= s) & (ti < e))[0]
        if resume and os.path.exists(f"{to}_{a.date()}.npz"): z = np.load(f"{to}_{a.date()}.npz"); K, sd = z["knots"], z["sd"]; Q = {k: z[k] for k in z.files if k not in ("knots", "sd", "see", "same")}
        else: K = SF.knots(X[tr[:: max(1, len(tr) // 60000)]]); sd = np.nanstd(Y[tr], 0); t1, p1, x1, m1 = SF.rows_of(X, R, tr, K); y1 = Y[tr] / sd; Q = SF.fit_net_rows(x1, t1, p1, m1, y1, seed, **opt); np.savez(f"{to}_{a.date()}.npz", knots=K, sd=sd, see=see, same=same, **{k: np.asarray(v) for k, v in Q.items()}) if to else None; del x1, y1; gc.collect()
        t2, p2, x2, m2 = SF.dense(X, R, te, K, np.float32)
        out[te] = np.concatenate([np.asarray(f(Q, x2[q:q + 128], m2[q:q + 128])) for q in range(0, len(x2), 128)])[t2, p2] * sd; say_ and print("  net", seed, a.date(), X.shape[1] + R.shape[1], "inputs", round(time.time() - t0), "s", flush=True)
    return out
def mean(o, share): return np.mean([SF.daily(o[:, SF.HS.index(h)], h) for h in SF.OUT] + [SF.daily(o[:, 5 + SF.HS.index(h)], h) * share for h in SF.OUT], 0)
if __name__ == "__main__" and sys.argv[1] == "net":      # z10.py net NAME SEED GROUPS [every=6 see=both h1=96 ...]
    t0 = time.time(); nm, seed, gr = sys.argv[2], int(sys.argv[3]), sys.argv[4].split(","); num = lambda x: float(x) if "." in x else int(x) if x.isdigit() else x; kv = {a.split("=")[0]: num(a.split("=")[1]) for a in sys.argv[5:]}; Z, X = SF.table(END); P, N = inputs(gr, Z); o = fit_nets(Z, P, N, seed, to=KEEP(f"{nm}_net{seed}"), **kv); p = mean(o, np.asarray(X[:, SF.SHARE])); np.save(f"{D}/z10{A_}_{END}_{nm}_net{seed}.npy", p.astype(np.float32)); say(f"{nm} net {seed} ({len(N)} inputs) {' '.join(sys.argv[5:])}", Z, p); print("  ", round(time.time() - t0), "s", flush=True)
elif __name__ == "__main__" and sys.argv[1] == "apply":      # PHASE=1|2|3 z10.py apply GROUPS NAME[:NAME ...]: the kept models (q2_y12, q2_e24, ...) on the rows between the 4-hour marks -> data/z10ah<PHASE>_<END>_<NAME>.npy
    import lightgbm as lgb, glob
    t0 = time.time(); Z, X = SF.table(END); P, N = inputs(sys.argv[2].split(","), Z); ti = Z["ti"]
    for nm in sys.argv[3].split(":"):
        F = sorted(glob.glob(KEEP(nm) + "_????-??-??.txt")); d = [pd.Timestamp(f[-14:-4]) for f in F]; out = np.full(len(ti), np.nan, np.float32); l, h = nm.split("_")[-1][0], int(nm.split("_")[-1][1:])
        for f, a, b in zip(F, d, d[1:] + [None]): te = np.where((ti >= SF.row(a)) & (ti < (SF.row(b) if b is not None else 10 ** 9)))[0]; out[te] = lgb.Booster(model_file=f).predict(take(P, te), num_threads=1) if len(te) else 0
        p = SF.daily(out, h); p = p * np.asarray(X[:, SF.SHARE]) if l == "e" else p; np.save(f"{D}/z10{A_}{H_}_{END}_{nm}.npy", p.astype(np.float32)); say(f"{nm} {H_}", Z, p); print("  ", round(time.time() - t0), "s", flush=True)
elif __name__ == "__main__" and sys.argv[1] == "apply_net":      # [PHASE=1|2|3] z10.py apply_net GROUPS NAME_netSEED[:...]: the kept networks once more, all ten outputs (y, e at 4, 8, 12, 24, 48 h) -> data/z10a[h<PHASE>]_<END>_<NAME>_outs.npy
    import glob, jax
    t0 = time.time(); Z, X_ = SF.table(END); P, N = inputs(sys.argv[2].split(","), Z); ti = SF.TI[0] = Z["ti"]; f_ = jax.jit(SF.net)
    for nm in sys.argv[3].split(":"):
        F = sorted(glob.glob(KEEP(nm) + "_????-??-??.npz")); d = [pd.Timestamp(f[-14:-4]) for f in F]; z = np.load(F[0]); see = str(z["see"]); X, R, _ = seen(Z, P, N, see, z["same"] if see != "raw" else None); out = np.full((len(ti), 10), np.nan, np.float32)
        for f, a, b in zip(F, d, d[1:] + [None]):
            te = np.where((ti >= SF.row(a)) & (ti < (SF.row(b) if b is not None else 10 ** 9)))[0]; z = np.load(f)
            if len(te): t2, p2, x2, m2 = SF.dense(X, R, te, z["knots"], np.float32); Q = {k: z[k] for k in z.files if k not in ("knots", "sd", "see", "same")}; out[te] = np.concatenate([np.asarray(f_(Q, x2[q:q + 128], m2[q:q + 128])) for q in range(0, len(x2), 128)])[t2, p2] * z["sd"]
        np.save(f"{D}/z10{A_}{H_}_{END}_{nm}_outs.npy", out); p = mean(out, np.asarray(X_[:, SF.SHARE])); np.save(f"{D}/z10{A_}{H_}_{END}_{nm}.npy", p.astype(np.float32)) if H_ else None; say(f"{nm} {H_}", Z, p); print("  ", round(time.time() - t0), "s", flush=True)
elif __name__ == "__main__" and sys.argv[1] == "say":      # z10.py say NAME[+NAME ...] ...: means of stored forecasts
    Z, X = SF.table(END); [say(a[:44], Z, np.mean([np.load(f"{D}/z10{A_}_{END}_{n}.npy") for n in a.split("+")], 0)) for a in sys.argv[2:]]
elif __name__ == "__main__":
    t0 = time.time(); nm, l, h, gr = sys.argv[2], sys.argv[3], int(sys.argv[4]), sys.argv[5].split(","); num = lambda x: x if x.count("-") == 2 else float(x) if "." in x else int(x); kv = {a.split("=")[0]: num(a.split("=")[1]) for a in sys.argv[6:]}; Z, X = SF.table(END); P, N = inputs(gr, Z); p, m = fit(Z, P, l, h, to=KEEP(f"{nm}_{l}{h}"), **kv); p = p * np.asarray(X[:, SF.SHARE]) if l == "e" else p; np.save(f"{D}/z10{A_}_{END}_{nm}_{l}{h}.npy", p.astype(np.float32)); say(f"{nm} {l}{h} ({len(N)} inputs) {' '.join(sys.argv[6:])}", Z, p)
    g = pd.Series(m.feature_importance("gain"), N); g = g / g.sum(); at = np.cumsum([0] + [len(inputs([x], Z)[1]) for x in gr]); print("   by group:", ", ".join(f"{x} {g.iloc[a:b].sum():.0%}" for x, a, b in zip(gr, at, at[1:])), "| looks at:", ", ".join(f"{i} {v:.1%}" for i, v in g.sort_values(ascending=False).head(30).items()), "|", round(time.time() - t0), "s", flush=True)
