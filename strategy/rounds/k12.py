# twenty-third search (PROTOCOL23.md, item 5): is it cheaper to be in the book before the full hour on Bybit too? Single trades of Bybit's public archive (and Binance's of the same coin-days beside them) for the orders of the frozen candidate in 2025-01..2026-12-21. The archive is asked slowly, one file at a time, each once; what it refuses is left out.
# before: the folder names of https://public.bybit.com/trading/, one a line with the slash -> /dev/shm/k1/k12_coins.txt
# usage: UNI=small DATA=data/new END=2026-12-22 k12.py orders | k12.py get COINDAYS -> /dev/shm/k1/k12.pkl | k12.py read
import gzip, io, os, re, sys, time; os.environ.setdefault("UNI", "small"); os.environ.setdefault("DATA", "data/new"); os.environ.setdefault("END", "2026-12-22"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, numba as nb, limits as L
from spread_sample import day, limit
OUT = "/dev/shm/k1"; HOST = "https://public.bybit.com/trading"; LATE = (0, 60, 120, 180, 240, 300); PAUSE = 3.      # seconds from minute 57: 60 is two minutes before the full hour, 300 two minutes after it
def orders():      # what the candidate trades, hour by hour, and what the app does
    import rounds.k10 as K, rounds.b1 as B1, rounds.a3 as A3, rounds.k2 as K2, rounds.z41 as Z41
    X, p = B1.load(3); X["B"] = "2026-12-22"; K2.KIND = "app"; m = K.FROZEN["mark"]; Y = K2.moved(X, 3, m, 1); q = K2.ahead({**Y, "A": "2024-11-01"}, m, "L"); g = X["G"]["t"] < np.datetime64("2025-01-01"); w = g & ~np.isfinite(q).any(1); q[w] = p[w]
    for n, x, f, kw in (("new", Y, q, dict(kap=K.FROZEN["kap"])), ("app", X, p, {})): W = np.nan_to_num(A3.trade(x, f, **{**Z41.FROZEN["set"], **K.LEVEL["Max"], **kw})); Q = L.run(x["G"], W, *x["P"]["limit"], .2, 1)[2]; np.savez(f"{OUT}/w3_{n}.npz", Q=Q.astype(np.float32), t=pd.DatetimeIndex(X["G"]["t"]).values, syms=np.array(x["G"]["syms"])); print(n, Q.shape, f"{np.abs(Q[~g]).sum() / (~g).sum() * 24:.1f}x a day", flush=True)
def jobs(n):
    z = np.load(f"{OUT}/w3_new.npz", allow_pickle=True); Q = z["Q"]; T = pd.DatetimeIndex(z["t"]); a, b = np.searchsorted(T, [pd.Timestamp("2025-01-01"), pd.Timestamp("2026-12-22")]); t, i = np.nonzero(np.abs(Q[a:b]) > 1e-5); t = t + a; x = pd.DataFrame({"at": T[t] + pd.Timedelta(minutes=57), "s": z["syms"][i], "q": Q[t, i].astype(float)}); x = x[~x.s.isin(["BTCUSDT", "ETHUSDT"]) & (x["at"].dt.hour < 23)]      # the last one of a day reaches into the next file
    x["d"] = x["at"].dt.strftime("%Y-%m-%d"); g = x.groupby(["s", "d"]); w = g.q.apply(lambda q: np.abs(q).sum()); r = np.random.default_rng(25); pick = r.choice(len(w), n, replace=False, p=(w / w.sum()).values); ix = g.indices; return [(*w.index[j], [(v.value // 10 ** 6, q) for v, q in x.iloc[ix[w.index[j]]][["at", "q"]].values.tolist()]) for j in pick]
def names(S, web):      # Binance's names -> Bybit's folders (1000SHIBUSDT is SHIB1000USDT there)
    core = lambda s: re.sub(r"^(1000000|100000|10000|1000|1M)|(1000000|100000|10000|1000)(?=USDT$)", "", s); by = {}; [by.setdefault(core(w), w) for w in web]; return {s: s if s in web else by.get(core(s)) for s in S}
def bybit(name, d):      # -> times (ms), prices, sizes, was the taker selling | "refused" | None
    import requests
    r = requests.get(f"{HOST}/{name}/{name}{d}.csv.gz", timeout=120)
    if r.status_code == 403: return "refused"
    if r.status_code != 200: return None
    x = pd.read_csv(io.BytesIO(gzip.decompress(r.content)), usecols=["timestamp", "side", "size", "price"]); t = (x.timestamp.values * 1000).astype(np.int64); o = np.argsort(t, kind="stable"); return t[o], x.price.values[o].astype(float), x["size"].values[o].astype(float), (x.side.values == "Sell")[o]
def step(p):      # the price step, from the prices of the day
    u = np.unique(np.round(p, 10)); d = np.diff(u); d = d[d > 1e-10]; m = d.min(); return float(m) if len(d) else np.nan
@nb.njit(cache=True)
def placed(t0, sd, tick, way, t, p, q, sold):      # a limit order for 15 minutes, moved every minute -> price paid against the last price, limit fill? best bid and ask as the last sale and the last purchase show them. way 0: a step better than the last price; 1: at the best price; 2: a step better than the best price where there is room, else at it. Alone at a new best price it is first in the queue, else last: only a trade through it fills it
    n = len(t); i = np.searchsorted(t, t0) - 1; u = p[i]; bid = ask = np.nan; k = i
    while k >= 0 and (np.isnan(bid) or np.isnan(ask)):
        if sold[k] and np.isnan(bid): bid = p[k]
        if not sold[k] and np.isnan(ask): ask = p[k]
        k -= 1
    if np.isnan(bid): bid = u - tick
    if np.isnan(ask): ask = u + tick
    if ask <= bid: (bid, ask) = (p[i], p[i] + tick) if sold[i] else (p[i] - tick, p[i])
    last = u; k = i + 1
    for m in range(15):
        own, far = (bid, ask) if sd > 0 else (ask, bid)
        if way == 0: P = last - sd * tick
        elif way == 1: P = own
        else: P = own + sd * tick if (far - own) * sd > 1.5 * tick else own
        first = (P - own) * sd > .5 * tick; stop = t0 + (m + 1) * 60000
        while k < n and t[k] < stop:
            x = (P - p[k]) * sd
            if x > .5 * tick or (first and x > -.5 * tick and sold[k] == (sd > 0)): return sd * (P / u - 1), True
            last = p[k]
            if sold[k]: bid = last; ask = max(ask, bid + tick)
            else: ask = last; bid = min(bid, ask - tick)
            k += 1
    return sd * ((ask if sd > 0 else bid) / u - 1), False
def one(x, rows):      # each order: size, last price at minute 57, then for each moment what the price did and what the limit order cost against that price (last in the queue, first in the queue), then the three places two minutes before and two minutes after the full hour
    t, p, q, sold = x; tick = step(p); o = []
    for t0, size in rows:
        sd = 1 if size > 0 else -1; i = np.searchsorted(t, t0)
        if i == 0 or t[-1] < t0 + 21 * 60000 or t[i - 1] < t0 - 30 * 60000: o.append(None); continue
        ref = p[i - 1]; r = [size, ref, tick / ref]
        for D in LATE:
            i = np.searchsorted(t, t0 + D * 1000); u = p[i - 1]; c = [limit(t, p, sold, t0 + D * 1000, u, tick, sd, e) for e in (False, True)]; a = sd * (u / ref - 1); r += [a] + [(1 + a) * (1 + y[0]) - 1 + (L.MAKER if y[2] else L.TAKER + 1e-4) for y in c]
        for D in (60, 300): i = np.searchsorted(t, t0 + D * 1000); a = sd * (p[i - 1] / ref - 1); r += [(1 + a) * (1 + c) - 1 + (L.MAKER if f else L.TAKER) for c, f in (placed(t0 + D * 1000, float(sd), tick, w, t, p, q, sold) for w in (0, 1, 2))]
        o.append(r)
    return o
if __name__ == "__main__":
    t0 = time.time(); f = os.environ.get("K12", f"{OUT}/k12.pkl")
    if ARGS[0] == "orders": orders(); print(round(time.time() - t0), "s")
    elif ARGS[0] == "get":
        J = jobs(int(ARGS[1])); web = re.findall(r"^([A-Z0-9]+USDT)/$", open(f"{OUT}/k12_coins.txt").read(), re.M); assert len(web) > 500, f"no list of coins ({len(web)})"; N = names({s for s, *_ in J}, set(web)); R = pd.read_pickle(f) if os.path.exists(f) else {}; print(len(J), "coin-days, not at Bybit by name:", sorted(s for s, v in N.items() if not v)[:20], flush=True); last = 0.
        for j, (s, d, rows) in enumerate(J):
            if (s, d) in R or not N[s]: continue
            time.sleep(max(0., last + PAUSE - time.time())); last = time.time()
            try: x = bybit(N[s], d)
            except Exception as e: x = None; print(s, d, type(e).__name__, flush=True)
            if x is None or isinstance(x, str): R[s, d] = x
            else: b = day(s, d); R[s, d] = dict(t=[a for a, _ in rows], by=one(x, rows), bi=one(b, rows) if b is not None else None, n=(len(x[0]), len(b[0]) if b is not None else 0))
            if j % 20 == 19: pd.to_pickle(R, f); v = list(R.values()); print(j + 1, "asked", len(v), "served", sum(isinstance(q, dict) for q in v), "refused", sum(isinstance(q, str) for q in v), "none", sum(q is None for q in v), round(time.time() - t0), "s", flush=True)
        pd.to_pickle(R, f); print("done", round(time.time() - t0), "s")
    elif ARGS[0] == "read":      # the rules of PROTOCOL23.md, item 5: read once, when every file was asked for
        R = pd.read_pickle(f); v = [(k, r) for k, r in R.items() if isinstance(r, dict)]; r, g, other, alone, when = [], [], [], 0, []
        for j, ((s, d), x) in enumerate(v):
            if x["bi"] is None: alone += 1; continue
            b = [(a, c) for a, c in zip(x["by"], x["bi"]) if a is not None and c is not None]
            if not b: alone += 1; continue
            m = np.median([np.log10(a[1] / c[1]) for a, c in b])
            if abs(m - round(m)) > np.log10(1.03): other.append((s, d)); continue      # another coin of the same name
            r += b; g += [j] * len(b); when += [d] * len(b)
        r = np.array(r, float); g = pd.factorize(np.array(g))[0]; when = np.array(when); print(f"{len(R)} coin-days asked for: {sum(isinstance(x, str) for x in R.values())} refused, {sum(x is None for x in R.values())} not there, {alone} without Binance's trades, {len(other)} another coin of the same name {sorted({s for s, _ in other})[:12]}; {len(r)} orders on {g.max() + 1} coin-days")
        w0 = np.minimum(np.abs(r[:, 0, 0]), .04); X = np.clip(r[:, :, 3:] * 1e4, -500, 500); T = {}
        def say(k, v, u):      # the mean of v, and v less u with its error over coin-days
            h = pd.factorize(g[k])[0]; w = w0[k]; d = np.bincount(h, w * (v - u)[k]) / w.sum(); m, e = d.sum(), d.std() * len(d) ** .5; return f"{np.average(v[k], weights=w):6.2f} ({m:+.2f} +- {e:.2f})", m / e if e else 0.
        for title, k in (("all", np.ones(len(r), bool)), ("2025", when < "2026"), ("2026", when >= "2026"), ("steps under 5 bps", r[:, 0, 2] < 5e-4), ("steps of 5 bps and more", r[:, 0, 2] >= 5e-4)):
            if not k.any(): continue
            print(f"{title}: {k.sum()} orders; seconds from minute 57: the price has gone the trade's way | a limit order costs, last in the queue | first in the queue; bps from the price at minute 57, against {LATE[5]} s (+- over coin-days)")
            for j, D in enumerate(LATE): print(f"   {D:4d} s: " + " || ".join(n + " " + " | ".join(say(k, X[:, e, 3 * j + c], X[:, e, 15 + c])[0] for c in range(3)) for e, n in ((0, "Bybit"), (1, "Binance"))))
            for q, D in ((18, 60), (21, 300)): print(f"   {D:4d} s, a step better than the last price | at the best price | a step better than the best price where there is room, else at it, against the first: " + " || ".join(n + " " + " | ".join(say(k, X[:, e, q + c], X[:, e, q])[0] for c in range(3)) for e, n in ((0, "Bybit"), (1, "Binance"))))
            if title == "all": T = {(n, what): say(k, X[:, e, a], X[:, e, b])[1] for e, n in ((0, "Bybit"), (1, "Binance")) for what, a, b in (("moment", 4, 16), ("place", 20, 18))}
        for what, text in (("moment", "two minutes before the full hour against two minutes after it"), ("place", "a step better than the best price against a step better than the last one")): print(f"{text}: t {T['Bybit', what]:+.2f} on Bybit, {T['Binance', what]:+.2f} on Binance: {'CONFIRMED' if T['Bybit', what] <= -2 else 'not confirmed'}")
