# fourteenth search: THE ONE TEST, 2024-01..2026-11, December to the 21st beside it. Run once, after the candidate is frozen in PROTOCOL14.md. usage: UNI=all DATA=data/new z20.py costs | test      UNI=all z20.py dry (2021-07..2023-12, to check the script itself)
import os, sys, time; os.environ.setdefault("UNI", "all"); DRY = len(sys.argv) > 1 and sys.argv[1] == "dry"; os.environ.setdefault("DATA", "data" if DRY else "data/new")
import numpy as np, pandas as pd, limits as L, engine2 as E2, second_trade as ST, rounds.w21 as T, rounds.z14 as Z14, rounds.z15 as Z15, rounds.z16 as Z16
from rounds.z1 import universe
A, B, END = ("2021-07-01", "2024-01-01", "2024-01-01") if DRY else ("2024-01-01", "2026-12-01", "2026-12-22"); RULES = [(0., 1, 15, 0.), (0., 1, 15, 2e-4)]; H = L.HOME; TAG = "dry" if DRY else "test"
NAMES = os.environ.get("NAMES", "qm_y8+qn_y8+qm_y12+qn_y12+qm_y24+qm_e24+qmplace_net0+qmplace_net1").split("+"); LEAST, TOP, LAM, SHARE, KAP, MG, STOP, LOOK, REST, EXTRA, DAYS = 3e6, 400, .7, .35, 1.4, 5., .3, 4, 24, .01, 5.
def forecasts(G):
    o = np.full(G["U"].shape, np.nan)
    for h in range(4):
        q = f"h{h}" if h else ""; z = np.load(f"{H}/s2a{q}_{END}_rows.npz", allow_pickle=True); p = E2.onto(G, {k: z[k] for k in ("ti", "ci", "syms")}, np.mean([np.load(f"{H}/z10a{q}_{END}_{n}.npy") for n in NAMES], 0)); o = np.where(np.isfinite(p), p, o)
    return o
def _cost(a): return Z16.part(_G, *a, RULES)
def costs(G, a, b):      # [hours from a to b, coins] for each rule
    from multiprocessing import get_context
    global _G; _G = {k: G[k] for k in ("t", "pf", "slip", "syms", "n")}; f = f"{H}/z20_{TAG}_costs.npz"
    if not os.path.exists(f):
        d = [str(x.date()) for x in pd.date_range(a, b, freq="MS")]; d += [b] if d[-1] != b else []
        with get_context("fork").Pool(3) as P: R = P.map(_cost, list(zip(d, d[1:])), chunksize=1)
        np.savez(f, syms=G["syms"], **{f"{s}{i}": np.vstack([r[i][j] for r in R]) for i in range(2) for j, s in enumerate("bs")})
    z = np.load(f, allow_pickle=True); assert list(z["syms"]) == list(G["syms"]); return [(z[f"b{i}"], z[f"s{i}"]) for i in range(2)]
def cut(G, lo, k): return {q: (v[lo:][:, k] if np.ndim(v) == 2 and len(v) == G["n"] else v[lo // 4:][:, k] if q == "r4" else v[k] if q in ("syms", "at") else v[lo:] if q == "t" else v) for q, v in G.items()} | {"n": G["n"] - lo}      # only the rows from lo on (a multiple of 24) and the coins k
def path(G, lo, hi):      # highs, lows, closes of the twelve 5-minute stretches after each row from lo to hi, read from the minute files
    from fetch_minutes import FIELDS
    n, N = hi - lo, len(G["syms"]); o = [np.full((12, n, N), np.nan, np.float32) for _ in range(3)]; ix = [[FIELDS.index(f"{k}{m}") for m in range(5, 61, 5)] for k in "hlc"]; t0 = int((G["t"][lo] - E2.T0).total_seconds() // 3600)      # the hour that starts at row lo's time
    for i, s in enumerate(G["syms"]):
        for m in pd.period_range(G["t"][lo], G["t"][hi - 1], freq="M"):
            f = f"{E2.D}/m5/{s}_{m}.npy"
            if not os.path.exists(f): continue
            x = np.load(f, mmap_mode="r"); h0 = int((m.start_time - E2.T0).total_seconds() // 3600) - t0; a, b = max(0, -h0), min(len(x), n - h0)
            if b > a:
                y = np.asarray(x[a:b])
                for q in range(3): o[q][:, h0 + a:h0 + b, i] = y[:, ix[q]].T
    return o
def made():      # the candidate's daily profit under both rules, with and without the stop
    t = time.time(); G = ST.grid(END); p = forecasts(G); U = universe(G, TOP, LEAST); bk = ST.book(G); print("grid", G["U"].shape, round(time.time() - t), "s", flush=True)
    have = np.isfinite(p) & U; first = np.where(have.any(1))[0][0]; keep = have.any(0) | (np.abs(bk[first:]) > 0).any(0); keep[[G["btc"], G["eth"]]] = True; end = END if not DRY else B; C = costs(G, A, end); a = int(np.searchsorted(G["t"], pd.Timestamp(A))); b = int(np.searchsorted(G["t"], pd.Timestamp(end))); print("coins", keep.sum(), "costs", round(time.time() - t), "s", flush=True)
    lo = max(0, (first + 1 - 24 * 150) // 24 * 24); g = cut(G, lo, keep); g["btc"], g["eth"] = [list(g["syms"]).index(s) for s in ("BTCUSDT", "ETHUSDT")]; p, U, bk = p[lo:][:, keep], U[lo:][:, keep], bk[lo:][:, keep]; a, b = a - lo, b - lo; del G
    M = Z16.hourly(g, DAYS, start=str((g["t"][24 * 125]).date())); print("correlations", M[0].shape, round(time.time() - t), "s", flush=True); W = np.nan_to_num(Z16.trade(g, bk, p, U, *M, LAM, step=1, share=SHARE, kap=KAP, mg=MG)); del M; np.savez_compressed(f"{H}/z20_{TAG}_w.npz", W=W[a:b].astype(np.float32), syms=g["syms"], t0=str(g["t"][a])); X = path(g, a, b); print("positions, paths", round(time.time() - t), "s", flush=True)
    R = {}; E = {}; vol = np.nan_to_num(g["vol"], nan=.1); s = lambda x: x[a:b]; f64 = lambda x: np.asarray(x, float)
    for i, r in enumerate(("", ", 2 bps through")):
        cb, cs = (f64(x[:, keep]) for x in C[i])
        for n, xs in (("THE CANDIDATE", STOP), ("  without the stop", 0.)): net, hits, paid = Z15.follow(s(W), s(g["r"]), s(g["pay"]), s(g["pf"]), *X, cb, cs, xs, 0., s(vol), 0., REST, EXTRA, .2, 0, b - a, 1, LOOK); d = (1 + pd.Series(net, g["t"][a:b])).resample("D").prod() - 1; R[n + r] = d[A:]; E[n + r] = hits / len(d)
    w = W[a:b]; print(f"stops a day {E['THE CANDIDATE']:.2f}; coins held {(np.abs(w) > 1e-4).sum(1).mean():.0f}, gross {np.abs(w).sum(1).mean():.1f}, net {w.sum(1).mean():+.2f}; {round(time.time() - t)} s", flush=True); return R
def line(R, parts, last):
    print("Sharpe, average month, months won, worst month, worst fall; average month at the worst fall of the app 0.24.0")
    for k, x in R.items():
        ref = "the app 0.24.0" + (", 2 bps through" if "2 bps" in k else ""); r = []
        for t, a, b in parts: y, y0 = x[a:b], R[ref][a:b]; M = (1 + y).groupby(y.index.strftime("%Y-%m")).prod() - 1; r.append(f"{t}: {y.mean() / y.std() * 365 ** .5:.2f} {T.month(y):+.1%} {np.mean(M > 0):.0%} {M.min():+.0%} {-T.fall(y):+.0%}; {T.at(y, T.fall(y0)):+.1%}")
        u, v = x[A:last], R[ref][A:last]; gn = T.luck(u, v); print(f"{k:34s} " + " | ".join(r) + ("" if k == ref else f" | gain {gn[0]:+.2f}, luck p {gn[1]:.4f}, likeness {np.corrcoef(u, v)[0, 1]:.2f}"), flush=True)
def months(R, names, years):
    for n in names: M = ((1 + R[n]).groupby(R[n].index.strftime("%Y-%m")).prod() - 1) * 100; print(n, *[f"\n   {y}: " + " ".join(f"{v:+.0f}" for v in M[M.index.str[:4] == str(y)]) for y in years])
if __name__ == "__main__":
    if DRY: R = made(); [print(f"{n:34s}", __import__("rounds.z1", fromlist=["f1"]).f1(x)) for n, x in R.items()]
    elif sys.argv[1] == "costs": t = time.time(); C = costs(ST.grid(END), A, B); print("costs of every hour kept:", C[0][0].shape, round(time.time() - t), "s")
    elif sys.argv[1] == "test":
        f = f"{H}/z20_test.pkl"; assert not os.path.exists(f), "the test has been run"; o = pd.read_pickle(f"{H}/y2_test.pkl"); R = {"the app 0.24.0": o["THE CANDIDATE"], "the app 0.24.0, 2 bps through": o["THE CANDIDATE, 2 bps through"], **made()}; pd.to_pickle(R, f); line(R, (("2024", "2024-01-01", "2024-12-31"), ("2025-01..2026-11", "2025-01-01", "2026-11-30")), "2026-11-30"); months(R, ("the app 0.24.0", "THE CANDIDATE", "THE CANDIDATE, 2 bps through"), (2024, 2025, 2026)); print("(December to the 21st)")
