# nineteenth search (PROTOCOL19.md, "orders at the best price"): where should the app's limit orders lie? Followed through the real best bid and ask with their sizes (Binance's bookTicker, published from 16 May 2023 to 30 March 2024) and through single trades, for the app's own trades of those months, on coin-days drawn at random by how much they trade.
# usage: UNI=all e7.py draw COINDAYS | python3 -I rounds/e7.py get SHARD NSHARDS COINDAYS [all] -> data/e7_SHARD.npz (the app's trades), data/e7all_SHARD.npz (orders both ways every ten minutes) | e7.py read | e7.py readall
import os, sys, time, glob, io, zipfile; os.environ.setdefault("UNI", "all"); sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import numpy as np, pandas as pd, numba as nb
MAKER, TAKER = 2., 5.5; HOME = os.path.join(os.getcwd(), "data"); FIRST = 60      # bps; seconds from the full hour to the order
# rule: (how, seconds between moves, minutes until the rest goes at market). how 0: the app (one tick better than the last price, never across); 1: the best price, a tick better than it where the gap between bid and ask has room; 2: the best price as it is; 3: as 1, but only when the gap is at least 3 ticks, else as 2
RULES = [(0, 60, 15), (0, 20, 15), (0, 5, 15), (1, 60, 15), (1, 20, 15), (1, 5, 15), (2, 60, 15), (2, 20, 15), (2, 5, 15), (3, 20, 15), (1, 20, 5), (1, 20, 30), (0, 60, 5), (0, 60, 30)]
@nb.njit(cache=True)
def follow(qt, bid, bq, ask, aq, tt, tp, tq, sold, t0, tick, side, how, every, last, late):      # one order of a size that does not matter. late: how old (ms) the prices are that it goes by. Orders in front of it: all that lie at its price when it comes there; they go by trades, and by what is shown shrinking below them
    end = t0 + last * 60000; i = np.searchsorted(qt, t0, side="right") - 1
    if i < 0: return np.nan, np.nan, -1.
    mid = (bid[i] + ask[i]) / 2; P = -1.; front = 0.; deep = False; j = np.searchsorted(tt, t0, side="right"); i0 = i; now = t0; nxt = t0
    while now < end:
        if now >= nxt:      # place or move
            k = max(np.searchsorted(qt, now - late, side="right") - 1, 0); b, a = bid[k], ask[k]; m = max(np.searchsorted(tt, now - late, side="right") - 1, 0); l = tp[m]; gap = round((a - b) / tick)
            if side > 0:
                if how == 0: p = min(l - tick, a - tick)
                elif how == 1: p = b + tick if gap >= 2 else b
                elif how == 2: p = b
                else: p = b + tick if gap >= 3 else b
            else:
                if how == 0: p = max(l + tick, b + tick)
                elif how == 1: p = a - tick if gap >= 2 else a
                elif how == 2: p = a
                else: p = a - tick if gap >= 3 else a
            k = np.searchsorted(qt, now, side="right") - 1; b, a = bid[k], ask[k]      # as the book is when it comes there; one that would cross is turned away and tried again at the next look
            if (side > 0 and p >= a - tick * .01) or (side < 0 and p <= b + tick * .01): p = -1.
            if p < 0: P = -1.
            elif abs(p - P) > tick * .5:
                P = p; best = b if side > 0 else a; d = (best - P) * side
                deep = d > tick * .5; front = 0. if d < -tick * .5 else (bq[k] if side > 0 else aq[k]) if not deep else np.inf
            nxt += every * 1000; i = k
        # what comes next: a quote, a trade, or the next look
        ta = qt[i + 1] if i + 1 < len(qt) else 1 << 62; tb = tt[j] if j < len(tt) else 1 << 62; n = min(ta, tb, nxt)
        if n >= end: break
        now = n
        if n == nxt and n < ta and n < tb: continue
        if ta <= tb:
            i += 1
            if P > 0:
                best, size, other = (bid[i], bq[i], ask[i]) if side > 0 else (ask[i], aq[i], bid[i])
                if (P - other) * side >= -tick * .01: return side * (P / mid - 1) * 1e4 + MAKER, (now - t0) / 1000, 1.      # the other side has come to it
                d = (best - P) * side
                if abs(d) <= tick * .5: front = min(front, size); deep = False
                elif d > tick * .5 and not deep: pass
                elif d < -tick * .5: front = 0.; deep = False
        else:
            if P > 0 and sold[j] == (side > 0):
                d = (P - tp[j]) * side
                if d > tick * .5: return side * (P / mid - 1) * 1e4 + MAKER, (now - t0) / 1000, 1.      # traded through it
                if d >= -tick * .5:
                    front -= tq[j]
                    if front < 0: return side * (P / mid - 1) * 1e4 + MAKER, (now - t0) / 1000, 1.
            j += 1
    k = np.searchsorted(qt, end, side="right") - 1; o = ask[k] if side > 0 else bid[k]; return side * (o / mid - 1) * 1e4 + TAKER, float(last * 60), 0.
def fetch(kind, s, d):
    from fetch import S, B
    for n in range(4):
        try:
            r = S.get(f"{B}/data/futures/um/daily/{kind}/{s}/{s}-{kind}-{d}.zip", timeout=180)
            if r.status_code == 404: return None
            r.raise_for_status()
            if len(r.content) > 5e7: return None      # the few largest markets: a day of quotes does not fit beside the rest
            z = zipfile.ZipFile(io.BytesIO(r.content)); return z.read(z.namelist()[0])
        except Exception: time.sleep(1 + n)
    return None
def draw(n):      # coin-days of the app's trades (its positions on the choosing years: data/a1_K.npz), drawn by how much they trade -> data/e7_jobs.pkl
    import rounds.z33 as Z, limits as L, rounds.a3 as A3; V = []
    for k in (1, 2):
        X = Z.load(k); G = X["G"]; W = np.load(f"{Z.D}/a1_{k}.npz")["W"]; q = L.run(G, W, *X["P"]["limit"], .2, 1)[2]; at = pd.DatetimeIndex(G["t"]); q[(at < "2023-05-17") | (at >= "2024-03-30") | (at < X["A"]) | (at >= X["B"])] = 0; q[:, [G["btc"], G["eth"]]] = 0; t, i = np.nonzero(np.abs(q) > 1e-5); s = np.array(G["syms"])[i]; m = at.strftime("%Y-%m").values[t]; tk = {}
        for key in set(zip(s, m)): f = f"{L.HOME}/lim/{key[0]}_{key[1]}.npz"; tk[key] = float(np.load(f)["tick"]) if os.path.exists(f) else np.nan
        V.append(pd.DataFrame(dict(at=at[t], s=s, q=q[t, i], tick=[tk[a] for a in zip(s, m)], adv=G["adv"][t, i]))); print(k, len(t), "trades", flush=True); del X, G, W, q
    x = pd.concat(V); x = x[np.isfinite(x.tick)]; x["d"] = x["at"].dt.strftime("%Y-%m-%d"); g = x.groupby(["s", "d"]); w = g.q.apply(lambda q: np.abs(q).sum()); r = np.random.default_rng(19); pick = r.choice(len(w), n, replace=False, p=(w / w.sum()).values); ix = g.indices; pd.to_pickle([(*w.index[j], x.iloc[ix[w.index[j]]][["at", "q", "tick", "adv"]].values.tolist()) for j in pick], f"{HOME}/e7_jobs.pkl")
EVERY = [(0, 60, 15), (1, 60, 15), (2, 60, 15), (0, 30, 15), (1, 30, 15), (0, 15, 15), (1, 15, 15), (1, 5, 15), (2, 5, 15)]
def one(j, all_day=False):
    s, d, rows = j; a = fetch("bookTicker", s, d); b = fetch("aggTrades", s, d)
    if a is None or b is None: return []
    h = not a[:1].isdigit(); q = pd.read_csv(io.BytesIO(a), header=0 if h else None, names=["id", "b", "bq", "a", "aq", "t", "e"], usecols=["b", "bq", "a", "aq", "t"]); h = b[:3] == b"agg"; x = pd.read_csv(io.BytesIO(b), header=0 if h else None, names=["id", "p", "q", "f", "l", "t", "sold"], usecols=["p", "q", "t", "sold"]); q = q.sort_values("t", kind="stable"); Q = (q.t.values.astype(np.int64), *(q[c].values.astype(float) for c in ("b", "bq", "a", "aq"))); T = (x.t.values.astype(np.int64), x.p.values.astype(float), x.q.values.astype(float), x.sold.astype(str).str.lower().eq("true").values); o = []
    if all_day:      # [minute, side, tick bps, half the gap bps, turnover, then for prices 2 and 5 s old and each rule of EVERY: cost, seconds, filled]
        tick, adv = float(rows[0][2]), rows[0][3]; day0 = pd.Timestamp(d).value // 10 ** 6
        for mi in range(1, 1420, 10):
            t0 = day0 + mi * 60000; i = np.searchsorted(Q[0], t0) - 1
            if i < 0 or t0 + 16 * 60000 > min(Q[0][-1], T[0][-1]): continue
            for side in (1, -1):
                r = [mi, side, tick / Q[1][i] * 1e4, (Q[3][i] - Q[1][i]) / Q[1][i] * 1e4 / 2, adv]
                for late in (2000, 5000):
                    for how, every, last in EVERY: r += follow(*Q, *T, t0, tick, side, how, every, last, late)
                o.append(r)
        return o
    for at, size, tick, adv in rows:
        t0 = pd.Timestamp(at).value // 10 ** 6 + FIRST * 1000; i = np.searchsorted(Q[0], t0) - 1
        if i < 0 or t0 + 31 * 60000 > min(Q[0][-1], T[0][-1]): continue
        gap = (Q[3][i] - Q[1][i]) / tick; r = [pd.Timestamp(at).value // 10 ** 9, size, adv, gap, tick / Q[1][i] * 1e4, (Q[3][i] - Q[1][i]) / Q[1][i] * 1e4 / 2]
        for late in (1000, 5000):
            for how, every, last in RULES: r += follow(*Q, *T, t0, tick, 1 if size > 0 else -1, how, every, last, late)
        o.append(r)
    return o
if __name__ == "__main__":
    t = time.time()
    if sys.argv[1] == "draw": draw(int(sys.argv[2])); print(round(time.time() - t), "s")
    elif sys.argv[1] == "get":
        from concurrent.futures import ThreadPoolExecutor
        n, m, k = int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4]); J = pd.read_pickle(f"{HOME}/e7_jobs.pkl")[:k][n::m]; R = []; print(len(J), "coin-days,", sum(len(j[2]) for j in J), "trades", round(time.time() - t), "s", flush=True)
        with ThreadPoolExecutor(1) as ex:
            for q, r in enumerate(ex.map(lambda j: one(j, len(sys.argv) > 5), J)): R += [x + [q * m + n] for x in r]; q % 20 == 19 and print(q + 1, len(R), round(time.time() - t), "s", flush=True)
        np.savez(f"{HOME}/e7{sys.argv[5] if len(sys.argv) > 5 else ''}_{n}.npz", r=np.array(R, np.float32 if len(sys.argv) > 5 else float)); print("done", len(R), round(time.time() - t), "s")
    elif sys.argv[1] == "readall":
        r = np.vstack([np.load(f)["r"] for f in sorted(glob.glob(f"{HOME}/e7all_[0-9].npz"))]); day = r[:, -1].astype(int); J = pd.read_pickle(f"{HOME}/e7_jobs.pkl"); early = np.array([J[k][1] < "2023-11-01" for k in day]); n = len(EVERY); x = r[:, 5:-1].reshape(len(r), 2, n, 3); half = r[:, 3]; tk = r[:, 2]; wide = half * 2 / tk; NAMES = ("the app: a tick better than the last", "best price, a tick better if room", "best price as it is")
        def mean(v, k): m = pd.Series(np.clip(v[k], -300, 300)).groupby(day[k]).mean(); return m.mean(), m.std() / len(m) ** .5
        print(len(r), "orders on", len(np.unique(day)), "coin-days")
        for l, late in enumerate((2, 5)):
            print(f"prices {late} s old; cost in bps against the middle of the book, May-Oct 2023 | Nov 2023-Mar 2024 | gap of one tick | wider (against the app's rule +- its error); filled, seconds until then")
            for j, (how, every, last) in enumerate(EVERY): o = [f"{mean(x[:, l, j, 0], k)[0]:5.2f} ({mean(x[:, l, j, 0] - x[:, l, 0, 0], k)[0]:+.2f} +- {mean(x[:, l, j, 0] - x[:, l, 0, 0], k)[1]:.2f})" for k in (early, ~early, wide < 1.5, wide >= 1.5)]; print(f"   {NAMES[how]:36s} every {every:2d} s: " + " | ".join(o) + f"; {np.mean(x[:, l, j, 2] > 0):.0%}, {np.mean(x[:, l, j, 1]):.0f}")
    else:
        r = np.vstack([np.load(f)["r"] for f in sorted(glob.glob(f"{HOME}/e7_[0-9].npz"))]); at, size, adv, gap, tk, half, day = r[:, 0], r[:, 1], r[:, 2], r[:, 3], r[:, 4], r[:, 5], r[:, -1]; n = len(RULES); x = r[:, 6:-1].reshape(len(r), 2, n, 3); w = np.minimum(np.abs(size), .02); cut = pd.Timestamp("2023-11-01").value // 10 ** 9; NAMES = ("the app: a tick better than the last", "best price, a tick better if room", "best price as it is", "best price, a tick better from 3 ticks")
        def mean(v, k): u = v[k]; ww = w[k]; m = np.average(u, weights=ww); g = pd.DataFrame(dict(a=(u - m) * ww, d=day[k])).groupby("d").a.sum(); return m, float((g ** 2).sum() ** .5 / ww.sum())
        print(len(r), "trades on", len(np.unique(day)), f"coin-days; gap between bid and ask in ticks: 1 {np.mean(gap < 1.5):.0%}, 2 {np.mean((gap >= 1.5) & (gap < 2.5)):.0%}, more {np.mean(gap >= 2.5):.0%}; half of it {np.median(half):.1f} bps")
        for l, late in enumerate((1, 5)):
            print(f"prices {late} s old: all costs in bps against the middle of the book when the order begins: May-Oct 2023 | Nov 2023-Mar 2024 (against the app's rule +- its error); filled as limit orders, minutes until then")
            for j, (how, every, last) in enumerate(RULES):
                c = np.clip(x[:, l, j, 0], -400, 400); b = np.clip(x[:, l, 0, 0], -400, 400); o = []
                for k in (at < cut, at >= cut): m, _ = mean(c, k); d, e = mean(c - b, k); o.append(f"{m:5.2f} ({d:+.2f} +- {e:.2f})")
                print(f"   {NAMES[how]:38s} every {every:2d} s, {last:2d} min: " + " | ".join(o) + f"; {np.average(x[:, l, j, 2] > 0, weights=w):.0%}, {np.average(x[:, l, j, 1], weights=w) / 60:.1f}")
        print(round(time.time() - t), "s")
