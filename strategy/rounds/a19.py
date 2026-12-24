# sixteenth search: THE ONE TEST, 2025-01..2026-11, December to the 21st beside it. Run once, after the candidate is frozen in PROTOCOL16.md. The app 0.25.0 with models that get old, against the same app whose models learn as they go.
# usage: UNI=all DATA=data/new END=2026-12-22 a19.py jobs [dry] (the runs of a13.py it needs) | a19.py test | a19.py dry (the same on 2024, a choosing year, to check the script)
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, engine2 as E2, rounds.w21 as T, rounds.z33 as Z, rounds.z36 as Y, rounds.z41 as Z41, rounds.a14 as A14
FROZEN = dict(trees="s1e-5:4", nets="au1e-4", jump="0:4"); OLD = dict(trees="0:4", nets="0", jump="0:4"); AGES = ("models of each January", "models of one January, two years"); NAMES = ("as they are", "learning")
def jobs(dry):      # each January's models over the years they are used in
    for on in (("2024", "2023-2024") if dry else ("2026", "2025-2026")): yield from [f"nets {on} 0,{FROZEN['nets']}"] + [f"trees {on} {n} {h} 0:4,{FROZEN['trees']}" for n in ("qm", "qn") for h in (12, 8)] + [f"trees {on} qj 24 0:4"]
def forecast(X, age, way, dry, fresh):      # for each year the files of the models that are in use then; the weeks before the first year, in which only the book's own risk is learned, are the same for all: the monthly models' (`fresh`)
    A, B = (2023, 2024) if dry else (2025, 2026); long = f"{A}-{B}"; use = {B: long if age == AGES[1] else str(B), **({} if dry else {A: long})}; o = np.array(fresh, float)
    def part(n, w, on, scale=1.):
        q = np.full(o.shape, np.nan, np.float32)
        for h in range(4): ti, ci = A14.where(X, h); at, p = A14.piece(0, h, n, on, w); m = np.isfinite(p) & (ci[at] >= 0); q[ti[at[m]], ci[at[m]]] = p[m] * scale
        return q
    yr = pd.DatetimeIndex(X["G"]["t"]).year.values
    for y, on in use.items():
        k = yr == y
        if k.any(): p = .5 * np.mean([part(n, way["trees"], on, (24 / h) ** .5) for n, h in A14.TREES], 0) + .5 * part("nets", way["nets"], on) + part("qj24", way["jump"], on); o[k] = p[k]
    return o
def run(dry):
    k = 2 if dry else 3; X = Z.load(k); G = X["G"]; F = {"new models every month": Z.forecast(X, Z41.FROZEN["mix"])}; F.update({f"{a}, {n}": forecast(X, a, w, dry, F["new models every month"]) for a in AGES for n, w in zip(NAMES, (OLD, FROZEN))}); R = {}; s = int(np.searchsorted(G["t"], pd.Timestamp(X["A"])))
    for n, p in F.items():
        q = np.isfinite(F["new models every month"][s:]) & G["U"][s:]; print(f"{n}: forecasts for {np.isfinite(p[s:])[q].mean():.4f} of what the monthly models forecast", flush=True); W = Y.trade(X, p, **Z41.FROZEN["set"])
        for r, (cb, cs) in X["P"].items(): net, each, pos = Z41.held(G, W, cb, cs); R[n + (", 2 bps through" if r != "limit" else "")] = E2.day(G, net, X["A"], X["B"])
    return R
def report(R, a, last, recent):
    two = lambda n: [n, n + ", 2 bps through"]; line = lambda x: f"{T.month(x):+.1%} a month, Sharpe {x.mean() / x.std() * 365 ** .5:.2f}, worst fall {-T.fall(x):.0%}, worst day {x.min():.0%}"
    for n in ["new models every month"] + [f"{a_}, {m}" for a_ in AGES for m in NAMES]: print(n, *[f"\n   {'limit' if i == 0 else '2 bps through'}: {line(R[q][a:last])} | " + " | ".join(f"{b[:7]}..{e[:7]} {T.month(R[q][b:e]):+.1%}" for b, e in recent) for i, q in enumerate(two(n))], flush=True)
    for g in AGES:
        for i in (0, 1): y, y0 = (R[two(f"{g}, {m}")[i]][a:last] for m in NAMES[::-1]); l = T.luck(y, y0); print(f"{g}, {'limit' if i == 0 else '2 bps through'}: learning makes {T.at(y, T.fall(y0)):+.1%} a month at the worst fall of the others ({T.month(y0):+.1%}); gain in Sharpe {l[0]:+.2f}, luck p {l[1]:.4f}; more in {np.mean([(1 + y[m]).prod() > (1 + y0[m]).prod() for m in sorted(set(y.index.strftime('%Y-%m')))]):.0%} of the months", flush=True)
if __name__ == "__main__":
    t = time.time(); what = sys.argv[1]; dry = "dry" in sys.argv; f = f"{Z.D}/a19_test.pkl"
    if what == "jobs": print("\n".join(jobs(dry))); sys.exit()
    if what == "test": assert "## The candidate, frozen" in open(f"{os.path.dirname(os.path.dirname(os.path.abspath(__file__)))}/PROTOCOL16.md").read(), "nothing frozen"; assert not os.path.exists(f), "the test has been run"
    R = run(dry); dry or pd.to_pickle(R, f)
    if dry: report(R, "2024-01-01", "2024-12-31", [("2024-01-01", "2024-06-30"), ("2024-07-01", "2024-12-31")])
    else:
        report(R, "2025-01-01", "2026-11-30", [("2025-01-01", "2025-06-30"), ("2025-07-01", "2025-12-31"), ("2026-01-01", "2026-05-31"), ("2026-06-01", "2026-11-30")]); print("1 to 21 December 2026, not part of the test:", " | ".join(f"{n} {(1 + x['2026-12-01':'2026-12-21']).prod() - 1:+.1%}" for n, x in R.items() if "2 bps" not in n))
        for n in R:
            if "2 bps" not in n: M = ((1 + R[n]).groupby(R[n].index.strftime("%Y-%m")).prod() - 1) * 100; print(n, *[f"\n   {y}: " + " ".join(f"{v:+.0f}" for v in M[M.index.str[:4] == str(y)]) for y in (2025, 2026)])
    print(round(time.time() - t), "s")
