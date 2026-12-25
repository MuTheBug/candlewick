# nineteenth search (PROTOCOL19.md): a second stage from what the app works out anyway and the hourly gap to the index. 2021-07..2024-12 only.
# usage: UNI=all e2.py make K (once for K = 1, 2 -> /dev/shm/e2_K_*.npy) | e2.py look      (rounds/e1.py keep first)
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, rounds.e1 as E1
R = "/dev/shm/e2"; HS = (2, 4, 8, 12, 24, 48); LIVES = (6, 12, 24, 48)      # targets: the move of the next h hours a day, and the coming moves with weights that halve every so many hours
APP = ["qm_y8+qn_y8", "qm_y12+qn_y12", "n:y8", "n:y12", "n:y24", "qj_x24"]; MORE = ["qm_y24", "qm_e24", "n:y4", "n:y48", "n:e12", "n:e24", "qj_j24", "qj_v24", "qr20_y12", "qr40_y12", "qr160_y12", "qr40_y24", "qp_y8", "qp_y12", "qp_e24"]; LAGS = (1, 2, 3, 4, 6, 8, 12, 24); BACK = (1, 2, 4, 8, 24, 72)
lag = lambda x, k: np.vstack([np.full((k, x.shape[1]), np.nan), x[:-k]]); own, total = E1.own, E1.total
def later(z, life):      # sum of the coming hourly moves, each half as heavy as the one `life` hours before it, as a day's rate
    d = .5 ** (1 / life); r = np.nan_to_num(z["r"]).astype(np.float64); o = np.zeros_like(r); a = np.zeros(r.shape[1])
    for t in range(len(r) - 1, -1, -1): a = r[t] + d * a; o[t] = a
    return o * (1 - d) * 24 / z["vol"]
def columns(q, z):      # [(group, name, matrix)]
    import rounds.z33 as Z; X = Z.load(q); G = X["G"]; U = z["U"]; mix = own(z["mix"], U); yield "mix", "mix", mix
    for g, L in (("app", APP), ("more", MORE)):
        for n in L: yield g, n, own(Z.forecast(X, n), U)
    for k in LAGS: yield "lags", f"mix {k} h ago", lag(mix, k)
    b = np.where(np.isfinite(z["beta"]), z["beta"], 1.); mv = z["r"] - b * z["r"][:, [int(z["btc"])]]; lc = np.log(z["close"])
    for k in BACK: yield "moves", f"own move {k} h", own(np.clip(lag(total(mv, k), 1) / (z["vol"] * (k / 24) ** .5), -4, 4), U)
    x = np.log(z["pf"] / z["close"]); x = x - b * x[:, [int(z["btc"])]]; yield "minutes", "own move 2 min", own(np.clip(x / (z["vol"] * (2 / 1440) ** .5), -6, 6), U)
    for n, m in E1.readings(z).items(): yield "gap", n, own(np.clip(m, -3, 3), U)
    h = np.diff(lc, axis=0, prepend=np.nan); v24 = np.sqrt(total(h ** 2, 24) / 24) * 24 ** .5 / z["vol"]; v3 = np.sqrt(total(h ** 2, 3) / 3) * 24 ** .5 / z["vol"]; m = np.nanmean(np.where(U, h, np.nan), 1); all_ = lambda s: np.repeat(np.asarray(s, np.float64)[:, None], h.shape[1], 1); mk = pd.Series(np.nan_to_num(m)); usual = np.sqrt((mk ** 2).rolling(720, min_periods=100).mean())
    yield "state", "wild 24h", v24; yield "state", "wild 3h", v3; yield "state", "volatility", np.log(z["vol"]); yield "state", "turnover", np.log(np.maximum(z["adv"], 1e4)); yield "state", "beta", b; yield "state", "funding 24h", np.clip(total(z["fund"], 24) / z["vol"], -1, 1) * 10
    for k in (1, 4, 24): yield "state", f"market {k} h", all_(np.clip(mk.rolling(k).sum() / (usual * k ** .5), -5, 5))
    yield "state", "market wild 24h", all_(np.clip(np.sqrt((mk ** 2).rolling(24).mean()) / usual, 0, 5)); yield "state", "coins", all_(U.sum(1) / 100); s = np.where(U, z["mix"], np.nan); yield "state", "forecasts apart", all_(np.nanstd(s, 1))
def make(q):
    t0 = time.time(); z = dict(np.load(f"{E1.D}/e1_{q}.npz", allow_pickle=True)); U = z["U"]; w = U & np.isfinite(z["mix"]) & (z["t"] >= np.datetime64(z["A"].item()))[:, None]; w[len(w) - 73:] = False; t, i = np.nonzero(w); C = []; O = None
    for k, (g, n, m) in enumerate(columns(q, z)):
        if O is None: O = np.lib.format.open_memmap(f"{R}_{q}_F.npy", "w+", np.float32, (len(t), 70))
        O[:, k] = np.nan_to_num(m[t, i]); C.append((g, n))
    Y = {f"y{h}": own(E1.ahead(z, h), w) for h in HS} | {f"d{l}": own(later(z, l), w) for l in LIVES}
    np.savez(f"{R}_{q}.npz", t=t.astype(np.int32), i=i.astype(np.int32), cols=np.array(C), mo=pd.DatetimeIndex(z["t"]).strftime("%Y-%m").values.astype("U7")[t], shape=np.array(w.shape), **{n: np.clip(y[t, i], -4 * (1 if n[0] == "y" else 3), 4 * (1 if n[0] == "y" else 3)).astype(np.float32) for n, y in Y.items()}); print(q, len(t), "rows", len(C), "columns", round(time.time() - t0), "s", flush=True)
class T:      # one stretch
    def __init__(s, q): z = np.load(f"{R}_{q}.npz"); s.z = {k: z[k] for k in z.files}; s.F = np.load(f"{R}_{q}_F.npy", mmap_mode="r"); s.cols = [tuple(c) for c in s.z["cols"]]; s.mo = s.z["mo"]; s.t = s.z["t"]; b = np.flatnonzero(np.r_[True, s.mo[1:] != s.mo[:-1]]); s.b = list(zip(b, np.r_[b[1:], len(s.mo)]))
WAIT = dict(y2=2, y4=4, y8=8, y12=12, y24=24, y48=48, d6=24, d12=48, d24=72, d48=72)      # hours until a target is known (the halving ones: nearly)
def grams(S, names, sd=None):      # per month: products of all columns, and with every target; the last rows, whose target is not known when the month ends, are left out
    n = len(S[0].cols); sd = sd if sd is not None else np.sqrt((np.asarray(S[0].F[:, :n], np.float64)[::7] ** 2).mean(0)) + 1e-12; out = []
    for q, s in enumerate(S):
        for a, e in s.b:
            F = np.asarray(s.F[a:e, :n], np.float64) / sd; tt = s.t[a:e]; g = {}
            for y in names: m = int(np.searchsorted(tt, tt[-1] - WAIT[y])); g[y] = (F[:m].T @ s.z[y][a:a + m].astype(np.float64), m)
            m = int(np.searchsorted(tt, tt[-1] - 24)); out.append((q, a, e, F[:m].T @ F[:m], m, g))
    return out, sd
def walk(S, Q, sd, cols, y, lam=.02, fade=0, first=2):      # ridge regression month by month on everything before
    c = np.array(cols); A = np.zeros((len(c),) * 2); B = np.zeros(len(c)); n = nb = 0.; P = [np.full(len(s.t), np.nan, np.float32) for s in S]; b = None
    for m, (q, a, e, g, k, gy) in enumerate(Q):
        if m >= first: b = np.linalg.solve(A / n + lam * np.eye(len(c)), B / nb); P[q][a:e] = np.asarray(S[q].F[a:e][:, c], np.float32) @ (b / sd[c]).astype(np.float32)
        f = .5 ** (1 / fade) if fade else 1.; A = A * f + g[np.ix_(c, c)]; B = B * f + gy[y][0][c]; n = n * f + k; nb = nb * f + gy[y][1]
    return P, b
def worth(a, b): return float((a * b).sum() / np.sqrt((a * a).sum() * (b * b).sum()))
def quality(S, P, ys=("y4", "y12", "y24")): return " | ".join(" ".join(f"{worth(p[w], s.z[y][w]):.4f}" for y in ys) for s, p in zip(S, P) for w in [np.isfinite(p) & (s.mo >= "2021-10")])
if __name__ == "__main__":
    t0 = time.time()
    if sys.argv[1] == "make": make(int(sys.argv[2]))
    if sys.argv[1] == "look":
        S = [T(1), T(2)]; C = S[0].cols; Q, sd = grams(S, list(WAIT)); at = lambda *g: [k for k, (a, _) in enumerate(C) if a in g]; print("ready", round(time.time() - t0), "s; worth over 4, 12, 24 hours, 21-23 | 2024", flush=True); print("the mix  ", quality(S, [np.asarray(s.F[:, 0]) for s in S]), flush=True)
        for g in (("mix", "gap"), ("mix", "app"), ("mix", "app", "lags"), ("mix", "app", "lags", "moves"), ("mix", "app", "lags", "moves", "minutes"), ("mix", "app", "lags", "moves", "minutes", "gap"), ("mix", "app", "lags", "moves", "minutes", "gap", "more"), ("mix", "app", "lags", "moves", "minutes", "more")):
            for y in (("y12", "d12") if g[-1] != "gap" else ("y4", "y12", "d6", "d12", "d24")): P, b = walk(S, Q, sd, at(*g), y); print(f"{'+'.join(g):44s} {y:4s}", quality(S, P), flush=True)
        c = at("mix", "app", "lags", "moves", "minutes", "gap"); P, b = walk(S, Q, sd, c, "d12"); print(", ".join(f"{C[k][1]} {v:+.3f}" for k, v in zip(c, b)))
    print(round(time.time() - t0), "s")
