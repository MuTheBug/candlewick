# twenty-third search (PROTOCOL23.md, item 2): where a limit order should stand. Best bid and ask (Binance bookTicker, 2023-05-16..2024-03-30) and the single trades of the same coin-days, drawn at random from what the app trades. Every way sends the same orders at the same moment; costs from the last price at that moment, fees included.
# An order that joins a price waits behind what rests there (the size shown then; nobody leaves before it: too strict); one that makes a new best price is first; one behind the best price is filled when a trade goes through it.
# usage: UNI=all [SEED=n] [MARK=58] k6.py get COINDAYS SHARD NSHARDS -> /dev/shm/k1/k6_SHARD.npz | k6.py read      (MARK=58: the book decided two minutes before the full hour, orders a minute before it)
import io, os, sys, time, glob, zipfile; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, numba as nb, rounds.z33 as Z, limits as L
from fetch import S, B
from spread_sample import day
MARK = int(os.environ.get("MARK", 0)); TAG = ("" if "SEED" not in os.environ else os.environ["SEED"] + "_") + (f"m{MARK}_" if MARK else ""); OUT = "/dev/shm/k1"; WAYS = [(w, e, d) for w in ("last", "join", "better") for e in (10, 60) for d in (300, 900)]      # where, moved every so many seconds, at market after so many
COLS = ["id", "bp", "bq", "ap", "aq", "t", "e"]
def quotes(s, d, T):      # only from five minutes before each of the moments T (ms) to 16 minutes after it; unpacked piece by piece, as a busy day has some gigabytes
    import pyarrow.csv as pc
    when = lambda x: int(x.split(b",")[5])
    for n in range(4):
        try:
            r = S.get(f"{B}/data/futures/um/daily/bookTicker/{s}/{s}-bookTicker-{d}.zip", timeout=180)
            if r.status_code == 404: return None
            r.raise_for_status(); z = zipfile.ZipFile(io.BytesIO(r.content)); keep, rest, first = [], b"", True
            with z.open(z.namelist()[0]) as g:
                while True:
                    c = g.read(1 << 24); x = rest + c
                    if not x: break
                    e = x.rfind(b"\n") + 1 if c else len(x); rest, x = x[e:], x[:e]
                    if first: x = x[x.find(b"\n") + 1:]; first = False
                    if x: q = x.rstrip(b"\n"); lo, hi = when(x[:x.find(b"\n")]), when(q[q.rfind(b"\n") + 1:]); any(lo <= t + 17 * 60000 and hi >= t - 360000 for t in T) and keep.append(x)
                    if not c: break
            raw = b"-\n" + b"".join(keep); del r, z, keep; break
        except Exception: time.sleep(1 + n)
    else: return None
    def find(t):      # where the first line at or after t begins
        lo, hi = raw.find(b"\n") + 1, len(raw)
        while hi - lo > 1:
            m = (lo + hi) // 2; o = raw.rfind(b"\n", 0, m) + 1; e = raw.find(b"\n", o); e = len(raw) if e < 0 else e
            if int(raw[o:e].split(b",")[5]) < t: lo = e + 1
            else: hi = o
            if lo >= hi: break
        return max(min(lo, len(raw)), 0)
    P = []
    for t in sorted(T): a = max(find(t - 300000), P[-1][1] if P else 0); b = find(t + 16 * 60000 + 1); (P.append((a, b)) if b > a else None)
    if not P: return None
    x = pc.read_csv(io.BytesIO(b"".join(raw[a:b] for a, b in P)), read_options=pc.ReadOptions(column_names=COLS), convert_options=pc.ConvertOptions(include_columns=["t", "bp", "bq", "ap", "aq"])); return [x[c].to_numpy() for c in ("t", "bp", "bq", "ap", "aq")]
@nb.njit(cache=True)
def follow(t0, sd, tick, way, every, last, qt, bp, bq, ap, aq, tt, tp, tq, sold):      # -> price paid against the last price, seconds, limit fill?
    i = np.searchsorted(tt, t0) - 1; j = np.searchsorted(qt, t0) - 1; u = tp[i]; end = t0 + last * 1000; now = t0; P = 0.; ahead = 0.; best = False
    k = i + 1; n = len(tt)
    while now < end:
        i = np.searchsorted(tt, now + 1) - 1; j = np.searchsorted(qt, now + 1) - 1; lp = tp[i]; b, a = bp[j], ap[j]; own, far, size = (b, a, bq[j]) if sd > 0 else (a, b, aq[j])
        if way == 0: X = lp - sd * tick; X = min(X, a - tick) if sd > 0 else max(X, b + tick)
        elif way == 1: X = own
        else: X = own + sd * tick if (far - own) * sd > 1.5 * tick else own
        if P == 0. or abs(X - P) > .5 * tick: P = X; d = (P - own) * sd / tick; best = d > -.5; ahead = 0. if d > .5 else size if best else 1e18      # behind the best price: only when a trade goes through
        stop = min(now + every * 1000, end); k = max(k, np.searchsorted(tt, now + 1))
        while k < n and tt[k] < stop:
            x = (P - tp[k]) * sd
            if x > .5 * tick: return sd * (P / u - 1), (tt[k] - t0) / 1000, True
            if x > -.5 * tick and sold[k] == (sd > 0):
                ahead -= tq[k]
                if ahead < 0: return sd * (P / u - 1), (tt[k] - t0) / 1000, True
            k += 1
        now = stop
    j = np.searchsorted(qt, end) - 1; return sd * ((ap[j] if sd > 0 else bp[j]) / u - 1), float(last), False
def jobs(n):
    V = []
    for k in (1, 2): X = Z.load(k); G = X["G"]; Q = np.load(f"{OUT}/w_{k}_{MARK}_1.npz" if MARK else f"{Z.D}/a1_{k}.npz")["Q"]; t, i = np.nonzero(np.abs(Q) > 1e-5); V.append(pd.DataFrame({"at": pd.DatetimeIndex(G["t"])[t] + pd.Timedelta(minutes=MARK), "s": np.array(G["syms"])[i], "q": Q[t, i].astype(float)}))
    x = pd.concat(V, ignore_index=True); x = x[(x["at"] >= "2023-05-17") & (x["at"] < "2024-03-30") & ~x.s.isin(["BTCUSDT", "ETHUSDT"])]; x["d"] = x["at"].dt.strftime("%Y-%m-%d"); g = x.groupby(["s", "d"]); w = g.q.apply(lambda q: np.abs(q).sum()); r = np.random.default_rng(int(os.environ.get('SEED', 24))); pick = r.choice(len(w), n, replace=False, p=(w / w.sum()).values); ix = g.indices; return [(*w.index[j], x.iloc[ix[w.index[j]]][["at", "q"]].values.tolist()) for j in pick]
def one(a):
    s, d, rows = a; f = f"{L.HOME}/lim/{s}_{d[:7]}.npz"
    if not os.path.exists(f): return []
    x = day(s, d); T0 = [pd.Timestamp(at).value // 10 ** 6 + (60000 if MARK else 120000) for at, _ in rows]; q = quotes(s, d, T0) if x is not None else None
    if q is None: return []
    t, p, z, sold = x; tick = float(np.load(f)["tick"]); qt, bp, bq, ap, aq = q; o = np.argsort(qt, kind="stable"); qt, bp, bq, ap, aq = (np.ascontiguousarray(v[o]) for v in (qt.astype(np.int64), bp.astype(float), bq.astype(float), ap.astype(float), aq.astype(float))); R = []
    for at, size in rows:
        t0 = pd.Timestamp(at).value // 10 ** 6 + (60000 if MARK else 120000); sd = 1. if size > 0 else -1.; i, j = np.searchsorted(t, t0), np.searchsorted(qt, t0)
        if i == 0 or j == 0 or t[-1] < t0 + 15 * 60000 or qt[j - 1] < t0 - 300000: continue
        r = [size, p[i - 1], (ap[j - 1] - bp[j - 1]) / p[i - 1], tick / p[i - 1], sd * ((ap[j - 1] if sd > 0 else bp[j - 1]) / p[i - 1] - 1) + L.TAKER]
        for w, e, l in WAYS: c, n, m = follow(t0, sd, tick, ("last", "join", "better").index(w), e, l, qt, bp, bq, ap, aq, t, p, z, sold); r += [c + (L.MAKER if m else L.TAKER), n, float(m)]
        R.append(r)
    return R
if __name__ == "__main__":
    t0 = time.time()
    if ARGS[0] == "get":
        from concurrent.futures import ThreadPoolExecutor
        n, i, m = map(int, ARGS[1:4]); J = jobs(n)[i::m]; R = []; print(len(J), "coin-days", round(time.time() - t0), "s", flush=True)
        with ThreadPoolExecutor(int(os.environ.get('PROCS', 2))) as ex:
            for q, r in enumerate(ex.map(one, J)):
                R += [(*x, q * m + i) for x in r]
                if q % 10 == 9: np.savez(f"{OUT}/k6_{TAG}{i}.npz", r=np.array(R, float)); print(q + 1, len(R), round(time.time() - t0), "s", flush=True)
        np.savez(f"{OUT}/k6_{TAG}{i}.npz", r=np.array(R, float)); print("done", len(R), round(time.time() - t0), "s", flush=True)
    else:
        V = [np.load(f)["r"] for f in sorted(f for f in glob.glob(f"{OUT}/k6_*.npz") if (f"_m{MARK}_" in f if MARK else "_m" not in f))]; r = np.vstack([np.c_[v[:, :-1], v[:, -1] + 1e5 * q] for q, v in enumerate(V)]); w = np.minimum(np.abs(r[:, 0]), .02); g = pd.factorize(r[:, -1])[0]; x = r[:, 5:-1].reshape(len(r), len(WAYS), 3); c = np.clip(x[:, :, 0] * 1e4, -300, 300); base = WAYS.index(("last", 60, 900)); av = lambda v: np.average(v, weights=w); rel = r[:, 2] / r[:, 3]
        print(f"{len(r)} orders on {g.max() + 1} coin-days; spread {av(r[:, 2]) * 1e4:.2f} bps, price step {av(r[:, 3]) * 1e4:.2f} bps, spread of one step in {av(rel < 1.5):.0%}; at market at once {av(np.clip(r[:, 4] * 1e4, -300, 300)):.2f} bps")
        for name, k in (("all", rel > 0), ("spread of one step", rel < 1.5), ("wider", rel >= 1.5)):
            print(name, k.sum()); wk = w * k
            for j, (a, e, l) in enumerate(WAYS): d = np.bincount(g, wk * (c[:, j] - c[:, base])) / wk.sum(); print(f"   {dict(last='a step better than the last price', join='at the best price', better='a step better than the best price')[a]:34s} every {e:2d} s, market after {l // 60:2d} min: {np.average(c[:, j], weights=wk):5.2f} bps ({d.sum():+.2f} +- {d.std() * len(d) ** .5:.2f}), {np.average(x[:, j, 2], weights=wk):.0%} filled, {np.average(x[:, j, 1], weights=wk):.0f} s")
