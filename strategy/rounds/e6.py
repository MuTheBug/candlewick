# nineteenth search: THE THREE TESTS of PROTOCOL19.md (second half), 2025-01..2026-11, December to the 21st beside it. Each is run once.
# usage: UNI=small DATA=data/new END=2026-12-22 e6.py T1 | T2 | T3 PARTS      (first: c2.py make; T2: c1.py .3 0 3 _600; T3: c1.py .5 0 3 _600; PARTS: the parts that are left, e.g. 123)
import os, sys, time; os.environ.setdefault("UNI", "small"); os.environ.setdefault("DATA", "data/new"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, tails as TL, rounds.c2 as C, rounds.d1 as D1, rounds.a3 as A3, rounds.z41 as Z41, rounds.z1 as Z1, engine2 as E2; from multiprocessing import get_context
A, B, LAST = "2025-01-01", "2026-12-22", "2026-11-30"; COSTS = ("limit", "2 bps through"); PARTS_OF_TIME = (("2025", "2025-01", "2025-12"), ("2026", "2026-01", LAST), ("Jun-Nov 2026", "2026-06", LAST))
def weights(X, p, floor, k, eta=0., risk=1.): return np.nan_to_num(A3.trade(X, p, eta=eta, **{**Z41.FROZEN["set"], "target": .4 * k * risk, "mg": 5. * k, "wide": .25 * k, "short": .05 * k, "least": floor, "top": 400 if floor >= 1e6 else 600})).astype(np.float32)
def grows(new, old): return float(Z41.alone(np.log1p(new) - np.log1p(old)))      # luck of the faster growth, blocks of 20 days
def seen(G, tag):      # where a run of c1.py had a forecast, on the simulator's hours and coins
    w = np.load(f"data/c1_{tag}.npz", allow_pickle=True); s = {x: i for i, x in enumerate(w["syms"])}; e = np.array([s[x] for x in G["syms"]]); a = int(np.searchsorted(G["t"], pd.Timestamp(A))); o = np.zeros(G["U"].shape, bool); k = min(len(o) - a, len(w["p"])); o[a:a + k] = np.isfinite(w["p"][:k][:, e]); return o
def one(j): n, W, k, money, kw, c = j; h, m, g = D1.small(_X, _W[W], k, money, A, B, costs=c, **kw); return n, money, c, D1.days(h), f"holds {g.mean():.2f}x (at most {g.max():.1f}), {m[0]:.0f} coins, {m[1]:.0f} orders and {m[2]:.1f}x a day"
def line(d): u = d[:LAST]; return f"{D1.month(u):+.1%} a month (" + ", ".join(f"{n} {D1.month(u[a:b]):+.1%}" for n, a, b in PARTS_OF_TIME) + f"), Sharpe {D1.sharpe(u):.2f}, worst fall {D1.fall(u):.0%}, worst day {u.min():.0%} | 1 to 21 December {(1 + d['2026-12':]).prod() - 1:+.1%}"
def months(d): m = d[:LAST].resample("MS").apply(lambda x: (1 + x).prod() - 1) * 100; return "\n".join(f"      {y}: " + " ".join(f"{v:+.0f}" for v in m[m.index.year == y]) for y in (2025, 2026))
def pair(O, money, name):      # the new one against the app
    ok = []
    for c in COSTS:
        a, b = O["app", money, c][0], O["new", money, c][0]; u, v = a[:LAST], b[:LAST]; p = grows(v, u); print(f"{name}, {c}\n   the app: {line(a)}\n            {O['app', money, c][1]}\n   the new: {line(b)}\n            {O['new', money, c][1]}\n   luck of the faster growth p {p:.4f}; at the app's worst fall {C.T.at(v, -D1.fall(u)):+.1%} against {D1.month(u):+.1%}", flush=True); ok.append({n: D1.month(v[x:y]) - D1.month(u[x:y]) for n, x, y in PARTS_OF_TIME} | dict(fall=D1.fall(u) - D1.fall(v), p=p))
    return ok
def go(J):
    with get_context("fork").Pool(3) as P: return {(n, m, c): (d, s) for n, m, c, d, s in P.imap_unordered(one, J)}
if __name__ == "__main__":
    t0 = time.time(); what = ARGS[0]; out = f"data/e6_{what}.pkl"; assert not os.path.exists(out), "the test has been run"
    if what == "T1":
        _X, p = C.load(("1",)); _W = {"app": weights(_X, p["1"], 1.5e6, 2.), "price": weights(_X, p["1"], 1.5e6, 2., .02)}; old = C.weights(_X, p["1"], 1.5e6, 2.); print("the app's own weights to the digit:", float(np.abs(old - _W["app"]).max()), round(time.time() - t0), "s", flush=True); assert np.abs(old - _W["app"]).max() < 1e-4
        O = go([(n, w, 2., 5000., {}, c) for n, w in (("app", "app"), ("new", "price")) for c in COSTS]); pd.to_pickle(O, out); r = pair(O, 5000., "T1: the price on every dollar held, $5,000 at Max"); ok = [all(x[n] > 0 for n, _, _ in PARTS_OF_TIME) and x["fall"] <= .05 and x["p"] <= .05 for x in r]; print("T1 PASSED:", all(ok), ok)
    if what == "T2":
        _X, p = C.load((".3_600",)); G = _X["G"]; W = weights(_X, p[".3_600"], 3e5, 1.); new, old = seen(G, ".3_600"), seen(G, ".5"); i = np.where(new, np.where(old, 1, 2), 0); i = pd.DataFrame(np.where(i == 0, np.nan, i)).ffill().fillna(1).values; fresh = i == 2; adv = G["adv"]; s = int(np.searchsorted(G["t"], pd.Timestamp(A))); O = {}
        print(f"coins a day with a forecast nobody has seen: 2025 {(new & ~old)[s:][G['t'][s:] < np.datetime64('2026-01-01')].sum(1).mean():.0f}, 2026 {(new & ~old)[s:][G['t'][s:] >= np.datetime64('2026-01-01')].sum(1).mean():.0f}", round(time.time() - t0), "s", flush=True)
        for c in COSTS:
            net, each, pos = Z41.held(G, W, *_X["P"][c]); day = lambda m: pd.Series(np.where(m, each, 0.).sum(1), G["t"]).resample("D").sum()[A:LAST]; O[c] = {"all": E2.day(G, net, A, B)}
            for n, m in (("coins nobody has seen", fresh), ("   of these from $0.3M to $0.5M", fresh & (adv < 5e5)), ("   of these over $0.5M", fresh & (adv >= 5e5)), ("coins seen before", ~fresh)): x = day(m); O[c][n] = x; print(f"{c}: {n}: {x.mean():+.3%} a day (2025 {x['2025'].mean():+.3%}, 2026 {x['2026'].mean():+.3%}), Sharpe {x.mean() / x.std() * 365 ** .5:.2f}, luck p {Z41.alone(x):.4f}, held {(np.abs(pos) * m)[s:].sum(1).mean():.2f} times the account", flush=True)
        pd.to_pickle(O, out); x = O["2 bps through"]["coins nobody has seen"]; print("T2 PASSED:", bool(x.mean() > 0 and Z41.alone(x) <= .05))
    if what == "T3":
        parts = ARGS[1]; tag = ".5_600" if "3" in parts else "1"; floor = 5e5 if "3" in parts else 1.5e6; _X, p = C.load(tuple(dict.fromkeys(("1", tag)))); eta = .02 if "1" in parts else 0.; _W = {"app": weights(_X, p["1"], 1.5e6, 2.), "new": weights(_X, p[tag], floor, 2., eta), "more": weights(_X, p[tag], floor, 2., eta, 1.5)}; print("books", round(time.time() - t0), "s", flush=True); even = lambda m: dict(even=.5) if "2" in parts and m * 2 <= 1000 else {}; O = go([(n, n, 2., m, even(m) if n == "new" else {}, c) for m in (200., 100., 500., 1000.) for n in ("app", "new") for c in COSTS] + [("more", "more", 2., 200., even(200.), c) for c in COSTS]); pd.to_pickle(O, out)
        for m in (100., 500., 1000., 200.): r = pair(O, m, f"${m:,.0f} at Max")
        print("$200 with half again the risk, for information:\n" + "\n".join(f"   {c}: {line(O['more', 200., c][0])}\n            {O['more', 200., c][1]}" for c in COSTS))
        print("   $200 at Max by month, limit orders, the app:\n" + months(O["app", 200., "limit"][0]) + "\n   the new:\n" + months(O["new", 200., "limit"][0])); ok = [x["2025"] >= -.03 and x["2026"] > 0 and x["Jun-Nov 2026"] > 0 and x["fall"] <= .05 and x["p"] <= .05 for x in r]; print("T3 PASSED:", all(ok), ok)
    print(round(time.time() - t0), "s")
