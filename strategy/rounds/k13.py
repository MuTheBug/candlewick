# for 0.30.0 (PROTOCOL23.md): the numbers the app shows of its levels, now that the book is decided before the full hour and the optimiser reckons with cheaper trades: the frozen candidate of rounds/k10.py with the app's own models (those of each January, learning as they go; 2021: fitted anew every month). Nothing is chosen by them.
# usage: UNI=all DATA=data/new END=2026-12-22 PART=1|2|3 k13.py make -> data/crash/k13_PART.pkl (large accounts at every level, small ones at Normal, Max and Extreme) | k13.py read | k13.py stake | PART=3 k13.py left (rounds/c3.py)
#   k13.py cost (what a dollar traded costs, for the app's card of its costs) | k13.py bybit [app] (the numbers at what Bybit's own trades say an order costs, rounds/k12.py; app: those of 0.29.0)
#   PART=1|2|3 k13.py held (what $200 held in the crash hours of rounds/b1.py), then k13.py crash (those hours minute by minute, rounds/b2.py; gets the minutes that are missing) | PART=1|2|3 k13.py replay EVERY (the app's replay of 60 days from nothing against the tested book, every so many hours; rounds/f1.py)
import os, sys, time, pickle; os.environ.setdefault("UNI", "all"); os.environ.setdefault("DATA", "data/new"); os.environ.setdefault("END", "2026-12-22"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, rounds.b1 as B1, rounds.a3 as A3, rounds.d1 as D1, rounds.k2 as K2, rounds.k10 as K, rounds.z41 as Z41, engine2 as E2; from multiprocessing import get_context
D = "data/crash/"; SIZES = {"Normal": (100., 200., 1000.), "Max": (100., 180., 200., 220., 500., 1000., 5000.), "Extreme": (100., 180., 200., 220., 500., 1000., 5000.)}
LEVEL = {**{n: dict(target=.4 * k, mg=5 * k, wide=.25 * k, short=.05 * k) for n, k in (("Low", .5), ("Medium", .75), ("Normal", 1.), ("High", 1.5))}, **K.LEVEL}; CAPS = {"Normal": 1., "Max": 2., "Extreme": 2.}
def load(part):      # the stretch as the candidate trades it; the weeks before it with the forecasts of the app as it was
    if part == 3: X, p = B1.load(3)
    else: X = K.G2.Z.load(part); p = np.load(f"/dev/shm/i7_{part}.npy").astype(float)
    K2.KIND = "app"; m = K.FROZEN["mark"]; Y = K2.moved(X, part, m, 1); q = K2.ahead({**Y, "A": "2024-11-01"} if part == 3 else Y, m, "L"); w = (X["G"]["t"] < np.datetime64(X["A"])) & ~np.isfinite(q).any(1); q[w] = p[w]; return {**Y, "G": {**Y["G"], "t": pd.DatetimeIndex(Y["G"]["t"]) + pd.Timedelta(minutes=60 - m)}}, q      # by the full hour a decision is made for
def book(l): return l, np.nan_to_num(A3.trade(_X, _p, **{**Z41.FROZEN["set"], **LEVEL[l], "kap": K.FROZEN["kap"]})).astype(np.float32)
def large(j): l, c = j; net, _, pos = Z41.held(_X["G"], _W[l], *_X["P"][c]); t = pd.DatetimeIndex(_X["G"]["t"]); w = (t >= _X["A"]) & (t < _X["B"]); return l, c, pd.Series(net[w], t[w]), np.abs(pos).sum(1)[w]
def held(j):      # what $200 held in a crash hour: the account from ten days before
    l, d = j; t = pd.Timestamp(d); seen = []; D1.small(_X, _W[l], 2., 200., str(t - pd.Timedelta(days=10)), str(t + pd.Timedelta(hours=1)), even=.5, look=seen); q = seen[-1] / 200.; i = np.where(q != 0)[0]; G = _X["G"]; n = int(np.searchsorted(G["t"], t)); return l, d, pd.DataFrame({"coin": [str(G["syms"][k]) for k in i], "q": q[i], "p": G["pf"][n][i]})
def late(j):      # a coin's month: the price at which its first orders go out (minute 58) against the one a minute later, at each decision
    s, i, m = j; z = K2.A6.A.minutes(s, m); G = _X["G"]
    if z is None: return None
    c = pd.Series(z[0][:, 2]).ffill(limit=120).values.astype(float); h = np.arange(len(c) // 60); k = h * 60 + K.FROZEN["mark"]; t = int((pd.Timestamp(m + "-01") - pd.Timestamp(G["t"][0])).total_seconds() // 3600) + h + 1; w = (t >= 0) & (t < G["n"]) & np.isfinite(c[k] / c[k + 1]); t, k = t[w], k[w]; return i, t, c[k] / c[k + 1] - 1, float(np.mean(np.abs(c[k + 1] / G["pf"][t, i] - 1) < 1e-6)) if len(t) else np.nan
def paid(j):      # what its trades cost against the first order's price, by year
    l, m = j; seen = []; h, k, g = D1.small(_X, _W[l], CAPS[l], m, _X["A"], _X["B"], look=seen, **(dict(even=.5) if m <= 500 and l != "Normal" else {})); G = _X["G"]; T = np.where((G["t"] >= pd.Timestamp(_X["A"])) & (G["t"] < pd.Timestamp(_X["B"])))[0]; q = np.stack(seen) / m; d = q - np.vstack([np.zeros(q.shape[1]), q[:-1] * (1 + G["r"][T[:-1]]) / (1 + h.values[:-1, None])]); d[np.abs(d) < 1e-7] = 0; y = pd.DatetimeIndex(G["t"][T]).year
    return l, m, {(n, v): (float(np.where(d > 0, d * cb[T], -d * cs[T])[y == v].sum() / np.abs(d[y == v]).sum() * 1e4), float(np.abs(d[y == v]).sum() / (y == v).sum() * 24)) for n in ("first", "limit") for cb, cs in [_X["P"][n]] for v in (2025, 2026)}
def _do(j): t, l = j; import rounds.f1 as F; return F.replay(_X, _p, t, l, 1., early=False)
def account(j): l, m = j; h, k, g = D1.small(_X, _W[l], CAPS[l], m, _X["A"], _X["B"], **(dict(even=.5) if m <= 500 and l != "Normal" else {})); return l, m, h, g, k
if __name__ == "__main__":
    t0 = time.time()
    if ARGS[0] in ("make", "left"):
        k = int(os.environ["PART"]); _X, _p = load(k); print("part", k, _X["A"], _X["B"], "rows without a forecast", int((~np.isfinite(_p[(pd.DatetimeIndex(_X["G"]["t"]) >= _X["A"]) & (pd.DatetimeIndex(_X["G"]["t"]) < _X["B"])]).any(1)).sum()), round(time.time() - t0), "s", flush=True)
        with get_context("fork").Pool(2) as Q: _W = dict(Q.imap_unordered(book, list(LEVEL) if ARGS[0] == "make" else ["Max", "Extreme"], chunksize=1))
        print("books", round(time.time() - t0), "s", flush=True)
        if ARGS[0] == "left": import rounds.c3 as C3; C3.left(_X["G"], _W); sys.exit()
        with get_context("fork").Pool(3) as Q: big = Q.map(large, [(l, c) for l in LEVEL for c in ("limit", "2 bps through")], chunksize=1); print("large", round(time.time() - t0), "s", flush=True); few = Q.map(account, [(l, m) for m in (5000., 200., 100., 1000., 500., 180., 220.) for l in SIZES if m in SIZES[l]], chunksize=1)
        pickle.dump(dict(large={(l, c): (h, g) for l, c, h, g in big}, small={(l, m): (h, g, k) for l, m, h, g, k in few}), open(D + f"k13_{k}.pkl", "wb")); print("done", round(time.time() - t0), "s")
    elif ARGS[0] == "cost":      # what a dollar traded cost in 2025 and 2026, fees included, against the price at which its first order went out ("first": how the app counts it) and as the backtest books it, against the price a minute later
        _X, _p = load(3); G = _X["G"]; off = np.zeros(G["pf"].shape); same = []
        with get_context("fork").Pool(3) as Q:
            for i, t, x, e in filter(None, Q.imap_unordered(late, [(s, i, str(m)) for m in pd.period_range(_X["A"], pd.Timestamp(_X["B"]) - pd.Timedelta(days=1), freq="M") for i, s in enumerate(G["syms"])], chunksize=20)): off[t, i] = x; same.append(e)
        cb, cs = _X["P"]["limit"]; _X["P"]["first"] = cb - off, cs + off; print("months", len(same), "with the simulator's price", np.nanmean(same), round(time.time() - t0), "s", flush=True)
        with get_context("fork").Pool(2) as Q: _W = dict(Q.imap_unordered(book, list(SIZES), chunksize=1))
        with get_context("fork").Pool(3) as Q:
            for l, m, o in Q.imap(paid, [(l, m) for l in SIZES for m in (200., 1000., 5000.)], chunksize=1): print(f"{l}, ${m:,.0f}: " + "; ".join(f"{v} {o['first', v][0]:.2f} bps ({o['limit', v][0]:.2f}), traded {o['first', v][1]:.1f}x a day" for v in (2025, 2026)), flush=True)
    elif ARGS[0] == "bybit":      # the same when each dollar traded costs as much more as it did in Bybit's own trades than in Binance's of the same days (rounds/k12.py: 7.41 against 6.33 bps two minutes before the full hour)
        was = "app" in ARGS; _X, _p = B1.load(3) if was else load(3); more = 1.3e-4 if was else 1.1e-4; cb, cs = _X["P"]["limit"]; _X["P"]["bybit"] = cb + more, cs + more      # app: 0.29.0, whose orders went out two minutes after the hour (10.81 against 9.52 bps)
        def book(l): return l, np.nan_to_num(A3.trade(_X, _p, **{**Z41.FROZEN["set"], **LEVEL[l], **({} if was else dict(kap=K.FROZEN["kap"]))})).astype(np.float32)
        def few(j): l, m, c = j; return l, m, c, D1.small(_X, _W[l], CAPS[l], m, _X["A"], _X["B"], costs=c, **(dict(even=.5) if m <= 500 and l != "Normal" else {}))[0]
        def say(n, h): d = E2.pd.Series(h).astype(float); d = ((1 + d).resample("D").prod() - 1)[:"2026-11-30"]; print(f"{n:24s} {D1.month(d):+.1%} a month (2026 {D1.month(d['2026']):+.1%}, Jun-Nov 2026 {D1.month(d['2026-06':]):+.1%}), Sharpe {D1.sharpe(d):.2f}, fall {D1.fall(d):.0%}", flush=True)
        with get_context("fork").Pool(2) as Q: _W = dict(Q.imap_unordered(book, list(LEVEL), chunksize=1))
        with get_context("fork").Pool(3) as Q:
            for l, c, h, _ in Q.imap(large, [(l, c) for l in LEVEL for c in ("limit", "2 bps through", "bybit")]): say(f"{l}, {c}", h)
            for l, m, c, h in Q.imap(few, [(l, m, c) for l in SIZES for m in (100., 200.) for c in ("limit", "bybit")]): say(f"{l}, ${m:,.0f}, {c}", h)
    elif ARGS[0] == "held":
        k = int(os.environ["PART"]); _X, _p = load(k)
        with get_context("fork").Pool(2) as Q: _W = dict(Q.imap_unordered(book, ["Max", "Extreme"], chunksize=1))
        with get_context("fork").Pool(3) as Q: pickle.dump({(l, d): x for l, d, x in Q.map(held, [(l, d) for l in ("Max", "Extreme") for d in B1.HOURS[k]], chunksize=1)}, open(D + f"k13_held_{k}.pkl", "wb")); print("done", round(time.time() - t0), "s")
    elif ARGS[0] == "replay":
        import rounds.f1 as F; F.SET = {**Z41.FROZEN["set"], "kap": K.FROZEN["kap"]}; k, every = int(os.environ["PART"]), int(ARGS[1]); _X, _p = load(k); G = _X["G"]; a, b = (int(np.searchsorted(G["t"], pd.Timestamp(_X[q]))) for q in "AB"); lo = max(a, _X["M"][1] + 1 + 24 * F.BACK); at = np.arange(lo, min(b, G["n"]), every); at = at[(at + 1) % 24 != 0]; F.ALL["Normal"] = {**LEVEL["Normal"], "eta": 0.}
        with get_context("fork").Pool(3) as Q:
            for l in ("Normal", "Max", "Extreme"):
                y = book(l)[1][at]; x = np.array(Q.map(_do, [(t, l) for t in at], chunksize=4)); gx, gy = np.abs(x).sum(1), np.abs(y).sum(1); move = np.nan_to_num(G["r"] - G["pay"])[at]; u, v = (x * move).sum(1), (y * move).sum(1); far = np.abs(x - y).sum(1) / np.maximum(gy, 1e-9); print(f"part {k}, {l:7s} {len(at)} replays: differs by {far.mean():.3f} on average, at most {far.max():.3f}; size {(gx / np.maximum(gy, 1e-9)).mean():.3f} of the tested, holds {gx.mean():.2f}x | {gy.mean():.2f}x; next hour {1e4 * u.mean():+.2f} | {1e4 * v.mean():+.2f} bps, alike {np.corrcoef(u, v)[0, 1]:.3f}", round(time.time() - t0), "s", flush=True)
    elif ARGS[0] == "crash":
        import rounds.b2 as B2; M = B2.M; H = {}; [H.update(pickle.load(open(D + f"k13_held_{k}.pkl", "rb"))) for k in (1, 2, 3)]; miss = sorted({(c, d[:10]) for (l, d), x in H.items() for c in x.coin if (c, d[:10]) not in M})
        if miss:
            with B1.ThreadPoolExecutor(4) as Q: got = dict(Q.map(B1.day, miss))
            print(len(miss), "days of minutes were missing,", sum(v is not None for v in got.values()), "found"); M.update(got); pickle.dump(M, open(D + "minutes.pkl", "wb"))
        def event(d, x): a = pd.Timestamp(d).hour * 60 - 1; Z = np.stack([M[s, d[:10]] for s in x.coin], 1)[a:a + 60]; p = x.p.values.astype(float); c = pd.DataFrame(Z[:, :, 3]).ffill().bfill().values; low = np.where(np.isfinite(Z[:, :, 2]), Z[:, :, 2], c); return c / p - 1, low / p - 1, x.q.values.astype(float)      # as b2.event, from the minute before the full hour on
        for l in ("Max", "Extreme"):
            EV = {d: event(d, x[[M.get((c, d[:10])) is not None for c in x.coin]]) for (n, d), x in H.items() if n == l}; print(f"{l}: {len(EV)} crash hours, {sum(len(e[2]) for e in EV.values())} of {sum(len(x) for (n, d), x in H.items() if n == l)} positions with minutes; nothing forced: held | lowest minute | lowest for five minutes | at the end")
            for d, (c, lo, q) in EV.items(): e = pd.Series(1 + c @ q); print(f"  {d}  {np.abs(q).sum():.1f}x  {e.min():.2f}  {e.rolling(5).max().min():.2f}  {e.iloc[-1]:.2f}")
            for wait in (0, 1, 2):
                for f in (.5, 1.):
                    X = [np.array([B2.run(c, lo, q, m, f, rule, wait) for m in range(0, len(c) - 2, 2)]) for rule in ("nothing", "the same share of every long") for c, lo, q in EV.values()]; n = len(EV); print(f"  {f:4.0%} of the shorts closed, longs cut {wait} min later | " + "; ".join(f"{t}: {min(v.min() for v in x):.2f} in the worst minute, {np.mean(np.concatenate(x) == 0):.1%} end at zero" for t, x in (("no guard", X[:n]), ("guard", X[n:]))), flush=True)
    else:
        R = [pickle.load(open(D + f"k13_{k}.pkl", "rb")) for k in (1, 2, 3)]; day = lambda h: (1 + h).resample("D").prod() - 1; deep = lambda h: ((1 + h).cumprod() / (1 + h).cumprod().cummax() - 1); now = lambda d: d["2025":"2026-11-30"]
        def say(n, H):      # H: hourly returns of the three stretches
            h = pd.concat(H); d = day(h); x = now(d); m = x.resample("MS").apply(lambda v: (1 + v).prod() - 1) * 100; f = deep(h); print(f"{n:28s} {D1.month(x):+.1%} a month (2026 {D1.month(x['2026']):+.1%}, Jun-Nov 2026 {D1.month(x['2026-06':]):+.1%}), Sharpe {D1.sharpe(x):.2f}, worst month {m.min():+.2f}%, fall {D1.fall(x):.0%}, worst day {x.min():.0%}; deepest hour by hour since July 2021 {f.min():.0%} ({f.idxmin():%d %b %Y}); 2022 {D1.month(d['2022']):+.0%}, 2023-24 {D1.month(d['2023':'2024']):+.0%} | " + " ".join(f"{v:.1f}" for v in m), flush=True)
        if ARGS[0] == "read":
            for l in LEVEL:
                for c in ("limit", "2 bps through"): say(l + (", 2 bps through" if c != "limit" else ""), [r["large"][l, c][0] for r in R])
            for l in SIZES:
                for m in SIZES[l]: say(f"{l}, ${m:,.0f}", [r["small"][l, m][0] for r in R])
            import rounds.b3 as B3; print("how often an emergency stop would have acted, and the final money as a multiple of what it is without")
            for line in (.3, .4, .5, .6):
                for l in ("Max", "Extreme"): print(f"  -{line:.0%} {l:7s}", "; ".join(f"${m:.0f} {len(w)}" + (f" ({v / (1 + r).prod():.2f}x, {', '.join(r.index[i].strftime('%b %Y') for i in w)})" if w else "") for m in SIZES[l] for r, g in [(pd.concat([q['small'][l, m][0] for q in R]).astype(float), np.concatenate([q['small'][l, m][1] for q in R]).astype(float))] for v, w in [B3.run(r.values, g, line)]))
        if ARGS[0] == "stake": import rounds.c3 as C3; C3.stake(A={l: {m: [r["small"][l, m][0] for r in R] for m in SIZES[l]} for l in ("Max", "Extreme")}, names=("Max", "Extreme"))
