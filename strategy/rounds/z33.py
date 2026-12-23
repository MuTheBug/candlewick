# fifteenth search: the choosing years are now 2021-07..2024-12 (2024 was in the tests of the searches before). Two stretches side by side: 2021-07..2023-12 and 2024.
# usage: UNI=all z33.py make1 | UNI=all DATA=data/new z33.py make2   (once: everything the simulator needs -> data/z33_1.pkl, z33_2.pkl)      z33.py sets [key=value ...] MIX MIX ...   MIX as in z23.py: 2*qm_y12+qm_y8+n:y8,y12
import os, sys, time, pickle; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, limits as L, engine2 as E2, second_trade as ST, second_fit as SF, rounds.z1 as Z1, rounds.z16 as Z16, rounds.z20 as Z20
D = SF.D; NAMES = [f"{l}{h}" for l in "ye" for h in SF.HS]; BASE = dict(lam=.7, step=1, share=.35, kap=1.4, mg=5., wide=.25, short=.05, target=.4); LEAST = 3e6
NETS = ["qmplace_net0", "qmplace_net1", "qm24place_net2", "qm24place_net3"]      # networks behind "n:..."
KEEP = ("c", "live", "vol", "beta", "r", "pay", "pf", "cost", "U", "adv", "fund", "qv", "t")
def make(k):
    t = time.time(); end = ("2024-01-01", "2026-12-22", "2026-12-22")[k - 1]; A, B = (("2021-07-01", "2024-01-01"), ("2024-01-01", "2025-01-01"), ("2025-01-01", "2026-12-22"))[k - 1]; G = ST.grid(end); n0, s0 = G["n"], list(G["syms"]); bk = ST.book(G); a, b = (int(np.searchsorted(G["t"], pd.Timestamp(x))) for x in (A, B)); b = (b + 24) // 24 * 24; lo = max(0, (a + 1 - 24 * 150) // 24 * 24)
    if k == 1: C = Z16.costs(G)
    else: z = np.load(f"{L.HOME}/z20_test_costs.npz"); a0 = int(np.searchsorted(G["t"], pd.Timestamp("2024-01-01"))); C = {n: tuple(np.vstack([np.full((a0, G["U"].shape[1]), np.nan), z[f"{s}{i}"][: b - a0]]) for s in "bs") for i, n in enumerate(("limit", "2 bps through"))}      # k = 3: the test years, only for z41.py
    keep = Z1.universe(G, 500, 1e6)[a:b].any(0) | (np.abs(bk[a:b]) > 0).any(0); keep[[G["btc"], G["eth"]]] = True; g = Z20.cut(G, lo, keep); m = min(b, n0) - lo; g = {q: g[q][:m] for q in KEEP} | {"n": m, "syms": g["syms"]}; g["btc"], g["eth"] = [list(g["syms"]).index(s) for s in ("BTCUSDT", "ETHUSDT")]; P = {}
    for n, (cb, cs) in C.items(): x, y = (np.vstack([v, np.full((max(0, lo + m - len(v)), v.shape[1]), np.nan)])[lo:lo + m][:, keep] for v in (cb, cs)); P[n] = tuple(np.where(np.isfinite(v), v, g["cost"]) for v in (x, y))
    M = Z16.hourly(g, 5., start=str(g["t"][24 * 125].date())); X = dict(G=g, bk=bk[lo:lo + m][:, keep], P=P, M=M, A=A, B=B, lo=lo, keep=keep, n0=n0, syms0=s0, end=end); pickle.dump(X, open(f"{D}/z33_{k}.pkl", "wb"), protocol=5); print("stretch", k, g["U"].shape, "correlations", M[0].shape, round(time.time() - t), "s")
def load(k): return pickle.load(open(f"{D}/z33_{k}.pkl", "rb"))
def rows(X, h): q = f"h{h}" if h else ""; return q, np.load(f"{D}/s2a{q}_{X['end']}_rows.npz", allow_pickle=True)
def one(X, q, n, share):      # one forecast on the rows of a phase; n: "n:y8,y12" of the monthly networks
    if not n.startswith("n:"): return np.load(f"{D}/z10a{q}_{X['end']}_{n}.npy")
    O = [np.load(f"{D}/z10a{q}_{X['end']}_{k}_outs.npy", mmap_mode="r") for k in NETS]; return np.mean([SF.daily(np.asarray(k[:, NAMES.index(a)]), int(a[1:])) * (share() if a[0] == "e" else 1) for k in O for a in n[2:].split(",")], 0)
def forecast(X, mix, change=None):      # [hour, coin] on the stretch; change(ti, ci, p, phase) -> p: what is done to the rows first
    mix, *more = mix.split("~"); T, M = ([x.split("*") if "*" in x else ["1", x] for x in m] for m in (mix.split("+"), more)); o = None      # A+B~.5*C: the mean of A and B, and half of C on top
    for h in range(4):
        q, z = rows(X, h); f = lambda: np.asarray(np.load(f"{D}/s2a{q}_{X['end']}_X.npy", mmap_mode="r")[:, SF.SHARE]); p = sum(float(w) * one(X, q, n, f) for w, n in T) / sum(float(w) for w, _ in T) + sum(float(w) * one(X, q, n, f) for w, n in M); p = change(z["ti"], z["ci"], p, h) if change else p; at = {s: i for i, s in enumerate(X["syms0"])}; full = np.full((X["n0"], len(at)), np.nan); ci = np.array([at.get(s, -1) for s in z["syms"]])[z["ci"]]; k = np.isfinite(p) & (ci >= 0) & (z["ti"] < X["n0"]); full[z["ti"][k], ci[k]] = p[k]; full = full[X["lo"]:X["lo"] + X["G"]["n"]][:, X["keep"]]; o = full if o is None else np.where(np.isfinite(full), full, o)
    return o
def weights(X, p, least=LEAST, top=400, M=None, G=None, **k): G = G or X["G"]; return Z16.trade(G, X["bk"], p, Z1.universe(G, top, least), *(M or X["M"]), **{**BASE, **k})
def judge(X, W, band=.2, step=1): return {n: (lambda r: (E2.day(X["G"], r[0], X["A"], X["B"]), r[1], r[2]))(L.run(X["G"], W, *c, band, step)) for n, c in X["P"].items()}
def stats(d): e = np.cumprod(1 + d.values); m = (1 + d).groupby(d.index.strftime("%Y-%m")).prod() - 1; return e[-1] ** (30.4375 / len(e)) - 1, d.mean() / d.std() * 365 ** .5, (e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min(), m.min()
def show(tag, R):      # R: [judge(...) of stretch 1, of stretch 2]
    o = []
    for n in R[0]: d = [r[n][0] for r in R]; a = pd.concat(d); o.append(f"{n}: " + " | ".join("%s %+.1f%% %.2f %.0f%% %+.0f%%" % (y, *(v * s for v, s in zip(stats(x), (100, 1, 100, 100)))) for y, x in (("21-23", d[0]), ("2024", d[1]), ("ALL", a))))
    q = [np.abs(r["limit"][2]).sum() / len(r["limit"][0]) for r in R]; print(f"{tag[:70]:70s} " + " || ".join(o) + f" || {q[0]:.1f}, {q[1]:.1f} times a day", flush=True)
_X = {}
def _do(i): tag, f = _J[i]; return tag, [judge(X, f(X)) for X in _X.values()]
def go(J, procs=3):      # J: [(name, function of a stretch -> weights)]
    from multiprocessing import get_context
    global _J; _J = J; _X.update({k: load(k) for k in (1, 2) if k not in _X})
    with get_context("fork").Pool(procs) as Q: [show(*r) for r in Q.imap(_do, range(len(J)))]
if __name__ == "__main__":
    t = time.time()
    if sys.argv[1] in ("make1", "make2"): make(int(sys.argv[1][-1]))
    if sys.argv[1] == "sets":
        kw = {}; J = []
        for a in sys.argv[2:]:
            if "=" in a: k, v = a.split("="); kw = {**kw, k: float(v)}; continue
            J.append((" ".join([f"{k}={v:g}" for k, v in kw.items()] + [a]), lambda X, a=a, kw=kw: weights(X, forecast(X, a), **kw)))
        go(J)
    print(round(time.time() - t), "s")
