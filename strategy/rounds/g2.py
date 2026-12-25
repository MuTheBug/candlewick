# twentieth search (PROTOCOL20.md): each side's forecasts times a trust from its own record; the years as they were, and with the longs made worthless from a date on. Choosing years only.
# usage: UNI=all g2.py base | g2.py try NAME ...      (NAME from RULES; appends to data/g2.jsonl)
import os, sys, time, json; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.a3 as A3, rounds.z41 as Z41, rounds.g1 as G1, rounds.w21 as T, engine2 as E2, limits as L; from multiprocessing import get_context
MAX = dict(target=.8, eta=.02, mg=10., wide=.5, short=.1); SET = Z41.FROZEN["set"]; WHEN = {1: "2022-07-01", 2: "2024-05-01"}; USUAL = .7      # what usually comes true of a promise (g1.py: longs .71, shorts .65)
RULES = {      # hl: half-life of the record in days; n0: days of record it takes to weigh as much as the usual; lo, hi: floor and ceiling; which: the sides it is for; tilt: what one side loses the other gets
    "none": None, "longs off": dict(fixed=(0., 1.)), "longs half": dict(fixed=(.5, 1.)), "off, shorts x2": dict(fixed=(0., 2.)), "quarter, shorts x1.75": dict(fixed=(.25, 1.75)), "half, shorts x1.5": dict(fixed=(.5, 1.5)), "off, shorts x3": dict(fixed=(0., 3.)),
    "h30 n30": dict(hl=30, n0=30), "h60 n30": dict(hl=60, n0=30), "h60 n0": dict(hl=60, n0=0), "h60 n60": dict(hl=60, n0=60), "h30 n15": dict(hl=30, n0=15), "h120 n30": dict(hl=120, n0=30),
    "tilt h30 n30": dict(hl=30, n0=30, hi=2., which="LS", tilt=True), "tilt h60 n30": dict(hl=60, n0=30, hi=2., which="LS", tilt=True), "tilt h120 n30": dict(hl=120, n0=30, hi=2., which="LS", tilt=True), "tilt h60 n60": dict(hl=60, n0=60, hi=2., which="LS", tilt=True),
    "tilt L h60 n30": dict(hl=60, n0=30, tilt=True), "tilt L h30 n0 under .6": dict(hl=30, n0=0, tilt=True, dead=.6), "tilt L h60 n0 under .6": dict(hl=60, n0=0, tilt=True, dead=.6), "tilt L h60 n0 under .4": dict(hl=60, n0=0, tilt=True, dead=.4),
    "tilt L h20 n0 under .6": dict(hl=20, n0=0, tilt=True, dead=.6), "tilt L h30 n0 under .8": dict(hl=30, n0=0, tilt=True, dead=.8), "tilt LS h30 n0 under .6": dict(hl=30, n0=0, tilt=True, dead=.6, which="LS"), "tilt LS h30 n0 under .8": dict(hl=30, n0=0, tilt=True, dead=.8, which="LS"),
    "tilt L h30 under .6, 60 days": dict(hl=30, n0=0, tilt=True, dead=.6, win=60), "tilt L last 30 days under .6": dict(hl=1e9, n0=0, tilt=True, dead=.6, win=30), "tilt L last 45 days under .6": dict(hl=1e9, n0=0, tilt=True, dead=.6, win=45),
    "slack: none": dict(fixed=(1., 1.), book=dict(target=.5)), "slack: off, shorts x2": dict(fixed=(0., 2.), book=dict(target=.5)), "slack: tilt h30 n30": dict(hl=30, n0=30, hi=2., which="LS", tilt=True, book=dict(target=.5)), "slack: tilt L h30 n0 under .6": dict(hl=30, n0=0, tilt=True, dead=.6, book=dict(target=.5))}      # slack: less risk, so that the 10 times are seldom reached, as in 2026
def worthless(G, p, day, seed):      # from that day on what is forecast for the longs is handed to other coins: each coin gets the next one's in a fixed order drawn by lot (among those there are at the hour); the shorts keep theirs
    mu, ok, v = G1.promise(G, p); a = int(np.searchsorted(G["t"], pd.Timestamp(day))); r = np.random.default_rng(seed).permutation(p.shape[1]); m, k = mu[a:][:, r], ok[a:][:, r]; up = np.where(m > 0, m / v[a:][:, r], 0.); got = np.zeros_like(up)      # in units of each coin's usual move, as the forecasts are
    for i in range(len(up)): j = np.where(k[i])[0]; got[i, j] = up[i, np.roll(j, -1)]
    o = np.where(ok, mu / v, np.nan); q = np.zeros_like(got); q[:, r] = got; o[a:] = np.where(ok[a:], np.minimum(o[a:], 0.) + q, np.nan); return o
def trust(G, p, hl=60, n0=30, lo=0., hi=1., which="L", tilt=False, fixed=None, usual=USUAL, dead=1., win=0):      # one number an hour for the longs and one for the shorts, from bets whose day is over
    n = G["n"]
    if fixed: return np.full(n, fixed[0]), np.full(n, fixed[1])
    t, o = G1.sides(G, p); s = np.arange(3, n - 24, 4); w = np.zeros(4); W = 0.; a = .5 ** (1 / (6 * hl)); K = np.ones((n, 2)); o = np.nan_to_num(o)
    H = a ** np.arange(win * 6)[::-1] if win else None      # win: only the last so many days, as the app has them
    for i in range(len(s)):      # known from hour s + 24 on
        if win: x = o[max(0, i + 1 - win * 6):i + 1]; h = H[-len(x):]; w = h @ x; W = h @ (x[:, 1] + x[:, 3] > 0)
        else: w = w * a + o[i]; W = W * a + (o[i][1] + o[i][3] > 0)
        d = W / 6
        for q in (0, 1): K[s[i] + 24:min(n, s[i] + 28), q] = (d * (w[2 * q] / max(w[2 * q + 1], 1e-12)) / usual + n0) / (d + n0) if d + n0 > 0 and w[2 * q + 1] > 0 else 1.
    K[s[-1] + 28:] = K[s[-1] + 27] if s[-1] + 28 < n else 1.; K = np.clip(np.where(K < 1, np.minimum(K / dead, 1.), K), lo, hi)      # dead: below this share of the usual it starts to act
    for q, a in enumerate("LS"):
        if a not in which: K[:, q] = 1.
    if tilt: K = 2 * K / np.maximum(K.sum(1), 1e-9)[:, None]
    return K[:, 0], K[:, 1]
def apply(G, p, k): mu, ok, v = G1.promise(G, p); return np.where(ok, (np.maximum(mu, 0.) * k[0][:, None] + np.minimum(mu, 0.) * k[1][:, None]) / v, np.nan)
def one(j):
    n, k, seed, rule = j; rule = dict(rule or {}); bk = {**SET, **MAX, **rule.pop("book", {})}; X = _X[k]; G = X["G"]; p = _P[k] if seed is None else worthless(G, _P[k], WHEN[k], seed); K = trust(G, p, **rule) if rule else None; q = apply(G, p, K) if K else p; W = np.nan_to_num(A3.trade(X, q, **bk)); o = {}
    for c, (cb, cs) in X["P"].items(): net, _, _ = L.run(G, W, cb, cs, .2, 1); o[c] = E2.day(G, net, X["A"], X["B"])
    a, b = (int(np.searchsorted(G["t"], pd.Timestamp(x))) for x in (X["A"] if seed is None else WHEN[k], X["B"])); w = W[a:b]; return n, k, seed, o, (np.maximum(w, 0).sum(1).mean(), -np.minimum(w, 0).sum(1).mean(), np.mean(K[0][a:b]) if K else 1., np.mean(K[1][a:b]) if K else 1.)
def month(d): return np.expm1(np.log1p(d).mean() * 30.4375)
def go(names, seeds=(None, 1, 2, 3), procs=4):
    global _X, _P; _X = {k: Z.load(k) for k in (1, 2)}; _P = {k: np.load(f"{Z.D}/a1_{k}.npz")["p"].astype(float) for k in (1, 2)}; J = [(n, k, s, RULES[n]) for n in names for k in (1, 2) for s in seeds]
    with get_context("fork").Pool(procs) as Q:
        for n, k, s, o, h in Q.imap_unordered(one, sorted(J, key=lambda j: j[1]), chunksize=1):
            with open(f"{Z.D}/g2.jsonl", "a") as f: f.write(json.dumps(dict(n=n, k=k, s=s, h=[round(float(x), 3) for x in h], d0=str(o["limit"].index[0].date()), d={c: [round(float(v), 6) for v in x.values] for c, x in o.items()})) + "\n")
def read():
    R = {}
    for l in open(f"{Z.D}/g2.jsonl"): z = json.loads(l); R[z["n"], z["k"], z["s"]] = ({c: pd.Series(v, pd.date_range(z["d0"], periods=len(v))) for c, v in z["d"].items()}, z["h"])
    return R
def tell(names=None, cost="limit", base="none"):
    R = read(); names = names or list(dict.fromkeys(n for n, _, _ in R)); slack = [n for n in names if n.startswith("slack")]; names = [n for n in names if n not in slack]
    if slack: base == "none" and tell_(R, slack, cost, "slack: none")
    if names: tell_(R, names, cost, base)
def tell_(R, names, cost, base):
    print(end=""); print("as it was: a month, Sharpe, worst fall, a month at the worst fall without a rule | longs worthless from " + ", ".join(WHEN.values()) + " on: a month, saved of what that costs")
    for n in names:
        o = []
        for k in (1, 2):
            if (n, k, None) not in R: continue
            d0, d = R[base, k, None][0][cost], R[n, k, None][0][cost]; at = T.at(d, T.fall(d0)); S = [s for m, q, s in R if m == n and q == k and s is not None]; x = f"{month(d):+.1%} {d.mean() / d.std() * 365 ** .5:.2f} {-T.fall(d):.0%} {at:+.1%} ({np.log1p(at) / np.log1p(month(d0)) - 1:+.1%})"
            if S: w = WHEN[k]; full = np.log1p(d0[w:]).mean(); u = np.mean([np.log1p(R[base, k, s][0][cost][w:]).mean() for s in S]); v = np.mean([np.log1p(R[n, k, s][0][cost][w:]).mean() for s in S]); f = np.mean([T.fall(R[n, k, s][0][cost][w:]) for s in S]); x += f" | {np.expm1(v * 30.4375):+.1%} (as it was {np.expm1(full * 30.4375):+.1%}), saved {(v - u) / (full - u):+.0%}, fall {-f:.0%}, long {np.mean([R[n, k, s][1][0] for s in S]):.1f}x short {np.mean([R[n, k, s][1][1] for s in S]):.1f}x, trust {np.mean([R[n, k, s][1][2] for s in S]):.2f} {np.mean([R[n, k, s][1][3] for s in S]):.2f}"
            h = R[n, k, None][1]; o.append(f"   {'2021-23' if k == 1 else '2024   '}: {x}; as it was long {h[0]:.1f}x short {h[1]:.1f}x, trust {h[2]:.2f} {h[3]:.2f}")
        print(n + "\n" + "\n".join(o))
if __name__ == "__main__":
    t0 = time.time()
    if ARGS[0] == "base": go(["none", "longs off"])
    if ARGS[0] == "try": go(ARGS[1:])
    tell(None if ARGS[0] == "tell" and len(ARGS) < 2 else ARGS[1:] if ARGS[0] != "base" else None); print(round(time.time() - t0), "s")
