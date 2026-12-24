# the emergency stop (SAFEGUARDS.md): how often would it have acted, July 2021 to November 2026, hour by hour, by level of risk and size of the account, and what did that do to the money?
# usage: UNI=all DATA=data/new END=2026-12-22 PART=1|2|3 b3.py      then: b3.py read
import os, sys; READ = sys.argv[1:] == ["read"]
import pickle, numpy as np, pandas as pd
D = "data/crash/"; SIZES = (100., 180., 200., 220., 500., 1000., 5000.); LEVELS = ("Low", "Medium", "Normal", "High", "Max")
def run(r, g, line, off=24, cost=.001):      # closed at market when it is so far below its high at the end of an hour; started again a day later, measured anew
    v = hi = 1.; when = []; t = 0
    while t < len(r):
        v *= 1 + r[t]; hi = max(hi, v)
        if v <= hi * (1 - line): v *= 1 - cost * g[t]; hi = v; when.append(t); t += off
        t += 1
    return v, when
def one(job): n, m = job; h, P, _ = B1.small(X, BOOK[n], B1.K[n], m, X["A"], X["B"]); return n, m, h, np.abs(P).sum(1)
if __name__ == "__main__" and not READ:
    import multiprocessing as mp, rounds.b1 as B1
    k = int(os.environ["PART"]); X, p = B1.load(k); BOOK = {n: B1.book(X, p, B1.K[n]) for n in LEVELS}
    with mp.get_context("fork").Pool(4) as P: pickle.dump(P.map(one, [(n, m) for n in LEVELS for m in SIZES], chunksize=1), open(D + f"stop_{k}.pkl", "wb"))
if __name__ == "__main__" and READ:
    A = {}
    for k in (1, 2, 3):
        for n, m, h, g in pickle.load(open(D + f"stop_{k}.pkl", "rb")): A.setdefault((n, m), []).append((h, g))
    A = {k: (pd.concat([x[0] for x in v]).astype(float), np.concatenate([x[1] for x in v]).astype(float)) for k, v in A.items()}; h = A["Max", 200.][0]; fall = lambda r: ((1 + r).cumprod() / (1 + r).cumprod().cummax() - 1).min()
    print(f"{h.index[0]} to {h.index[-1]}: the deepest fall from a high")
    for n in LEVELS: print(f"  {n:7s}", "; ".join(f"${m:.0f} {fall(A[n, m][0]):.0%}" for m in SIZES))
    for line in (.3, .4, .5):
        print(f"stop at -{line:.0%}: how often it acted (and the final money, as a multiple of what it is without)")
        for n in LEVELS: print(f"  {n:7s}", "; ".join(f"${m:.0f} {len(w)}" + (f" ({v / (1 + r).prod():.2f}x, {', '.join(r.index[i].strftime('%b %Y') for i in w)})" if w else "") for m in SIZES for r, g in [A[n, m]] for v, w in [run(r.values, g, line)]))
