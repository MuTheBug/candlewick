# fifteenth search, for the app: how the models age. The app carries the models of one day and does not fit them anew itself, the test had new ones every month. The frozen candidate (z41.py) on 2025-01..2026-11 with models that are 0, 3, 6 and 12 months older than the test's.
# usage: UNI=all DATA=data/new END=2026-12-22 PHASE=0|1|2|3 z62.py make (the four at once) | UNI=all DATA=data/new z62.py show AGE
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd
AGES = (0, 3, 6, 12); FIRST, LAST = "2025-01-01", "2026-12-22"; TREES = (("qm_y8", 8), ("qn_y8", 8), ("qm_y12", 12), ("qn_y12", 12)); NETS = ("qmplace_net0", "qmplace_net1", "qm24place_net2", "qm24place_net3")
F = lambda phase, age: f"{os.path.dirname(os.path.dirname(os.path.abspath(__file__)))}/data/z62_{phase}_{age}.npy"
def make():
    import lightgbm as lgb, second_fit as SF, rounds.z10 as Z10, rounds.z43 as Z43, rounds.z60 as Z60
    t0 = time.time(); Z, _ = SF.table(Z10.END); P, _ = Z10.inputs(["base", "more", "more2-8760h"], Z); ti = Z["ti"]; out = {a: np.full(len(ti), np.nan, np.float32) for a in AGES}; ms = pd.date_range(FIRST, LAST, freq="MS"); phase = os.environ.get("PHASE", "0")
    for m, e in zip(ms, [*ms[1:], None]):
        te = np.where((ti >= SF.row(m)) & (ti < (SF.row(e) if e is not None else 10 ** 9)))[0]
        if not len(te): continue
        X = Z10.take(P, te).astype(np.float32); at = np.r_[np.unique(ti[te], return_index=True)[1], len(te)]; R = {}      # the places are the same for every age, the usual shapes are not
        for a in AGES:
            k = f"{m - pd.DateOffset(months=a):%Y-%m-01}"; f = lambda n, x: f"{Z10.KEEP(n)}_{k}.{x}"; T = np.mean([SF.daily(lgb.Booster(model_file=f(n, "txt")).predict(X, num_threads=1), h) for n, h in TREES], 0); J = lgb.Booster(model_file=f("qj_x24", "txt")).predict(X, num_threads=1); O = []
            for n in NETS:
                z = dict(np.load(f(n, "npz"))); s = z["same"]; r = s.tobytes()
                if r not in R: R[r] = Z43.places(X[:, ~s], at)
                o = Z60.net(z, np.hstack([SF.bell(X[:, s], z["knots"]), R[r]]).astype(np.float32), ti[te]); O.append(np.mean([SF.daily(o[:, SF.HS.index(h)], h) for h in (8, 12, 24)], 0))
            out[a][te] = .5 * T + .5 * np.mean(O, 0) + J
        print(phase, f"{m:%Y-%m}", len(te), "rows", round(time.time() - t0), "s", flush=True)
    for a in AGES: np.save(F(phase, a), out[a])
def show(age):
    import rounds.z33 as Z, rounds.z36 as Y, rounds.z41 as T
    t0 = time.time(); X = Z.load(3); one = Z.one; Z.one = lambda X, q, n, share: np.load(F(q[1:] or "0", age)); p = Z.forecast(X, "x"); Z.one = one; before = np.arange(len(p)) < int(np.searchsorted(X["G"]["t"], pd.Timestamp(X["A"]))); p[before] = Z.forecast(X, T.FROZEN["mix"])[before]; W = Y.trade(X, p, **T.FROZEN["set"]); a = int(np.searchsorted(X["G"]["t"], pd.Timestamp(X["A"])))
    y = pd.DataFrame(X["G"]["r"]).rolling(12, min_periods=12).sum().shift(-13).values / (X["G"]["vol"] * 12 ** .5); k = np.isfinite(p) & np.isfinite(y); k[:a] = False; q, z = pd.DataFrame(np.where(k, p, np.nan)[a::7]), pd.DataFrame(np.where(k, y, np.nan)[a::7]); ic = q.rank(axis=1).corrwith(z.rank(axis=1), axis=1); d = X["G"]["t"][a::7]
    print(f"models {age} months older: rank correlation with the next 12 hours {ic.mean():.4f}, by half-year " + " ".join(f"{v:.4f}" for v in ic.groupby([d.year * 2 + (d.month > 6)]).mean()), flush=True)
    for n, (s, _, _) in Z.judge(X, W).items(): s = s[:"2026-11-30"]; u = Z.stats(s); m = ((1 + s).groupby(s.index.strftime("%Y-%m")).prod() - 1) * 100; print(f"  {n}: {u[0]:+.1%} a month, Sharpe {u[1]:.2f}, worst fall {u[2]:.0%}, worst month {u[3]:+.0%} | by half-year " + " ".join(f"{((1 + x).prod() ** (30.4375 / len(x)) - 1) * 100:+.1f}" for _, x in s.groupby(s.index.year * 2 + (s.index.month > 6))) + " | " + " ".join(f"{v:.0f}" for v in m), round(time.time() - t0), "s", flush=True)
if __name__ == "__main__": make() if sys.argv[1] == "make" else [show(int(a)) for a in sys.argv[2:]]
