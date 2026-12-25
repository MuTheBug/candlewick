# for 0.29.0 (nineteenth search, PROTOCOL19.md): the better Max and the level above it, "Extreme": half again the risk under Max's caps, the way the app runs them. Its replay of the last 60 days starts from no positions, no price and no idea of its own risk (rounds/z65.py): does it come to the positions that were tested, and which scale should the limits and the price go by in the first 20 days?
# usage: UNI=all DATA=data/new END=2026-12-22 f1.py replay early|dry|test EVERY SCALE[p] ...      (SCALE: times the level's yearly volatility; p: the price waits until the own risk is known)
#   f1.py months      (the numbers the app shows of these levels, as rounds/a22.py made those of the others: models of January 2025 that learn, until November 2026)
#   PART=1|2|3 f1.py small      (accounts of seven sizes from July 2021 to November 2026 with the filling up to $500, and what $200 held in the crash hours of rounds/b1.py; writes data/crash/f1_PART.pkl), then f1.py stop (how often the emergency stop would have acted, rounds/b3.py), f1.py crash (the crash hours minute by minute, rounds/b2.py), f1.py stake and f1.py left (rounds/c3.py)
import os, sys, time; os.environ.setdefault("UNI", "all"); os.environ.setdefault("DATA", "data/new"); os.environ.setdefault("END", "2026-12-22"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, rounds.b1 as B1, rounds.a3 as A3, rounds.z41 as Z41; from multiprocessing import get_context
BACK = 60; CAPS = dict(mg=10., wide=.5, short=.1); ALL = {"Max": dict(target=.8, eta=.02, **CAPS), "Extreme": dict(target=1.2, eta=.02, **CAPS), "Max until 0.28": dict(target=.8, eta=0., **CAPS)}; LEVEL = {k: v for k, v in ALL.items() if k in os.environ.get("LEVEL", "Max,Extreme").split(",")}; SET = Z41.FROZEN["set"]
def book(X, p, level): return np.nan_to_num(A3.trade(X, p, **{**SET, **ALL[level]}))
def replay(X, p, t, level, first, early=True, full=False):      # what the app would hold at hour t: 60 days from nothing (rounds/z65.py)
    a = 24 * ((t + 1) // 24 - BACK); lo = a - 4; G, n = X["G"], t + 1 - lo; pad = -(n - 3) % 4; C, t0 = X["M"]; d0 = (a - 1 - t0) // 24; s = slice(lo, t + 1); more = lambda x, v=None: np.concatenate([x, np.repeat(x[-1:] if v is None else np.full_like(x[-1:], v), pad, 0)])
    g = {k: more(v[s]) if isinstance(v, np.ndarray) and k in ("U", "adv", "vol", "beta", "cost", "pf") else more(v[s], 0) if k in ("r", "pay") else v for k, v in G.items() if k in ("U", "adv", "vol", "beta", "cost", "pf", "r", "pay", "btc", "eth", "syms")}; g["n"] = n + pad; k = {**SET, **ALL[level]}
    E, K = A3.trade(dict(G=g, bk=more(X["bk"][s]), M=(C[d0:], 3)), more(p[s], np.nan), first=first * k["target"], early=early, full=True, **k); return (E[n - 1], K[n - 1]) if full else E[n - 1]
def _do(q): t, l, f, e = q; return replay(_X, _p, t, l, f, e)
def account(j): l, m = j; h, _, g = D1.small(_X, _W[l], 2., m, _X["A"], _X["B"], **(dict(even=.5) if m <= 500 else {})); return l, m, h, g
def held(j):      # what $200 held in the crash hours: the account from ten days before
    l, d = j; t = pd.Timestamp(d); seen = []; D1.small(_X, _W[l], 2., 200., str(t - pd.Timedelta(days=10)), str(t + pd.Timedelta(hours=1)), even=.5, look=seen); q = seen[-1] / 200.; i = np.where(q != 0)[0]; G = _X["G"]; n = int(np.searchsorted(G["t"], t)); return l, d, pd.DataFrame({"coin": [str(G["syms"][k]) for k in i], "q": q[i], "p": G["pf"][n][i]})
if __name__ == "__main__" and ARGS[0] != "replay":
    import pickle, engine2 as E2, rounds.d1 as D1; t0 = time.time(); D = "data/crash/"
    if ARGS[0] == "months":
        import rounds.a22 as A22; X, p = B1.load(3); G = X["G"]
        for l in ALL:
            W = book(X, p, l)
            for r, (cb, cs) in X["P"].items(): net, _, _ = Z41.held(G, W, cb, cs); A22.say(f"{l}{'' if r == 'limit' else ', 2 bps through'}", E2.day(G, net, X["A"], X["B"]))
    if ARGS[0] == "small":
        k = int(os.environ["PART"]); _X, p = B1.load(k); _W = {l: book(_X, p, l).astype(np.float32) for l in LEVEL}; print("books", round(time.time() - t0), "s", flush=True)
        with get_context("fork").Pool(int(os.environ.get("PROCS", "3"))) as Q: H = Q.map(held, [(l, d) for l in LEVEL for d in B1.HOURS[k]], chunksize=1); R = Q.map(account, [(l, m) for m in (5000., 200., 100., 180., 220., 500., 1000.) for l in LEVEL], chunksize=1)
        pickle.dump(dict(held={(l, d): x for l, d, x in H}, runs={(l, m): (h, g) for l, m, h, g in R}), open(D + f"f1_{k}.pkl", "wb"))
    if ARGS[0] == "vector":      # the hour of a few days with the most to fill up, for the C++
        X, p = B1.load(3); W = book(X, p, "Max").astype(np.float32); G = X["G"]; plain = D1.fill; seen = []; lot = np.zeros(W.shape[1]); lot[G["btc"]], lot[G["eth"]] = .001, .01
        def spy(new, q, g, mn, go, same, even, cuts, step): o = plain(new, q, g, mn, go, same, even, cuts, step); seen.append((new.copy(), q.copy(), g.copy(), mn.copy(), go.copy(), o.copy())); return o
        D1.fill = spy; print("// made by strategy/rounds/f1.py: accounts at Max in USDT: what they held, what is wanted, what they hold after the usual changes and after filling up\nstruct FillBook { int coin; double price, held, want, after, filled; };")
        for n, (m, a, b) in enumerate(((100., "2025-05-01", "2025-05-08"), (200., "2025-05-06", "2025-05-08"), (500., "2026-02-10", "2026-02-12"))):
            seen.clear(); D1.small(X, W, 2., m, a, b, even=.5); T = np.where((G["t"] >= a) & (G["t"] < b))[0]; h = 20 + int(np.argmax([(x[0] != x[5]).sum() * (2 if (x[5] > x[0]).any() and (x[5] < x[0]).any() else 1) for x in seen[20:]])); new, q, g, mn, go, o = seen[h]; px = G["pf"][T[h]]; i = np.where((new != 0) | (q != 0) | (g != 0))[0]
            assert not (go & (new == q) & (g != 0))[i].any(), "a change that comes to nothing: the C++ would take the coin for free"; print(f"{m:.0f} USDT, {G['t'][T[h]]}: {len(i)} coins, {(new != q).sum()} changes, {(o != new).sum()} filled up, sides {g[g > 0].sum():.1f} / {g[g < 0].sum():.1f}, held {new[new > 0].sum():.1f} / {new[new < 0].sum():.1f}, then {o[o > 0].sum():.1f} / {o[o < 0].sum():.1f}", file=sys.stderr)
            print(f"inline constexpr double kFillMoney{n} = {m:g};\ninline constexpr FillBook kFillBook{n}[] = {{" + ", ".join(f"{{{0 if j == G['btc'] else 1 if j == G['eth'] else j + 2}, {px[j]:.10g}, {q[j]:.10g}, {g[j]:.10g}, {new[j]:.10g}, {o[j]:.10g}}}" for j in i) + "};")
        sys.exit()
    if ARGS[0] in ("stop", "crash"): R = [pickle.load(open(D + f"f1_{k}.pkl", "rb")) for k in (1, 2, 3)]
    if ARGS[0] == "stop":
        import rounds.b3 as B3; SIZES = (100., 180., 200., 220., 500., 1000., 5000.); A = {k: (pd.concat([r["runs"][k][0] for r in R]).astype(float), np.concatenate([r["runs"][k][1] for r in R]).astype(float)) for k in R[0]["runs"]}; fall = lambda r: ((1 + r).cumprod() / (1 + r).cumprod().cummax() - 1).min(); h = A["Max", 200.][0]
        print(f"{h.index[0]} to {h.index[-1]}: the deepest fall from a high (since 2025), and the worst day"); day = lambda r: ((1 + r).resample("D").prod() - 1)
        for l in LEVEL: print(f"  {l:7s}", "; ".join(f"${m:.0f} {fall(A[l, m][0]):.0%} ({fall(A[l, m][0]['2025':'2026-11-30']):.0%}), {day(A[l, m][0]).min():.0%}" for m in SIZES))
        for line in (.3, .4, .5, .6):
            print(f"stop at -{line:.0%}: how often it acted (and the final money, as a multiple of what it is without)")
            for l in LEVEL: print(f"  {l:7s}", "; ".join(f"${m:.0f} {len(w)}" + (f" ({v / (1 + r).prod():.2f}x, {', '.join(r.index[i].strftime('%b %Y') for i in w)})" if w else "") for m in SIZES for r, g in [A[l, m]] for v, w in [B3.run(r.values, g, line)]))
        print("2025 to November 2026, a month:"); [print(f"  {l:7s}", "; ".join(f"${m:.0f} {D1.month(day(A[l, m][0]['2025':'2026-11-30'])):+.1%} (2026 {D1.month(day(A[l, m][0]['2026':'2026-11-30'])):+.1%})" for m in SIZES)) for l in LEVEL]
    if ARGS[0] == "stake": R = [pickle.load(open(D + f"f1_{k}.pkl", "rb")) for k in (1, 2, 3)]; import rounds.c3 as C3; C3.stake(A={l: {m: [r["runs"][l, m][0] for r in R] for m in (100., 180., 200., 220., 500., 1000., 5000.)} for l in LEVEL}, names=tuple(LEVEL))
    if ARGS[0] == "left": import rounds.c3 as C3; X, p = B1.load(3); C3.left(X["G"], {l: book(X, p, l) for l in LEVEL})
    if ARGS[0] == "crash":
        import rounds.b2 as B2; M = B2.M
        for l in LEVEL:
            EV = {}
            for r in R:
                for (n, d), x in r["held"].items():
                    if n == l: x = x[[(c, d[:10]) in M and M[c, d[:10]] is not None for c in x.coin]]; EV[d] = B2.event(d, x)
            lost = [sum(len(x) for r in R for (n, d), x in r["held"].items() if n == l), sum(len(e[2]) for e in EV.values())]; print(f"{l}: twelve crash hours, {lost[1]} of {lost[0]} positions with minutes; nothing forced: held | lowest minute | lowest for five minutes | at the end")
            for d, (c, lo, q) in EV.items(): e = pd.Series(1 + c @ q); print(f"  {d}  {np.abs(q).sum():.1f}x  {e.min():.2f}  {e.rolling(5).max().min():.2f}  {e.iloc[-1]:.2f}")
            for wait in (0, 1, 2):
                for f in (.5, 1.):
                    X = [np.array([B2.run(c, lo, q, m, f, rule, wait) for m in range(0, len(c) - 2, 2)]) for rule in ("nothing", "the same share of every long") for c, lo, q in EV.values()]; n = len(EV); print(f"  {f:4.0%} of the shorts closed, longs cut {wait} min later | " + "; ".join(f"{t}: {min(v.min() for v in x):.2f} in the worst minute, {np.mean(np.concatenate(x) == 0):.1%} end at zero" for t, x in (("no guard", X[:n]), ("guard", X[n:]))), flush=True)
    print(round(time.time() - t0), "s")
if __name__ == "__main__" and ARGS[0] == "replay":
    t0 = time.time(); part, every = ARGS[1], int(ARGS[2]); _X, _p = B1.load({"early": 1, "dry": 2, "test": 3}[part]); G = _X["G"]; a, b = (int(np.searchsorted(G["t"], pd.Timestamp(_X[q]))) for q in "AB"); b = min(b, G["n"]); lo = max(a, _X["M"][1] + 1 + 24 * BACK); at = np.arange(lo, b, every); at = at[(at + 1) % 24 != 0]; print(part, len(at), "replays each", round(time.time() - t0), "s", flush=True)
    with get_context("fork").Pool(int(os.environ.get("PROCS", "4"))) as Q:
        for l in LEVEL:
            W = book(_X, _p, l); y = W[at]; gy = np.abs(y).sum(1); move = (G["r"] - G["pay"])[at]
            for s in ARGS[3:]:
                f, e = float(s.rstrip("p")), not s.endswith("p"); x = np.array(Q.map(_do, [(t, l, f, e) for t in at], chunksize=4)); gx = np.abs(x).sum(1); o = gx / np.maximum(gy, 1e-9); far = np.abs(x - y).sum(1) / np.maximum(gy, 1e-9); u, v = (x * move).sum(1), (y * move).sum(1)
                print(f"{l:7s} first {f:g} x volatility{'' if e else ', the price waits'}: differs by {far.mean():.3f} on average, at most {far.max():.3f}; size {o.mean():.3f} of the tested (5% to 95% {np.percentile(o, 5):.2f} to {np.percentile(o, 95):.2f}), holds {gx.mean():.2f}x | {gy.mean():.2f}x; next hour {1e4 * u.mean():+.2f} | {1e4 * v.mean():+.2f} bps, alike {np.corrcoef(u, v)[0, 1]:.3f}", round(time.time() - t0), "s", flush=True)
