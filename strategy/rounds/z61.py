# fifteenth search, for the app: the engine of 0.25.0 in C++ against its Python reference (appengine3.py), and the app's live path against real history. First: make build/z61
#   z61.py pack RUN.pkl FILE            a run of z60.py as plain numbers for `z61 window FILE OUT`
#   z61.py check RUN.pkl OUT            what that wrote against the Python: readings, forecasts, correlations, positions
#   z61.py windows DIR AT ...           the research's own window at past moments (START like 2026-12-01T01:00), for `live`
#   a moment with an e behind it (2026-11-03T16:00e): decided three minutes before that full hour, as from 0.30.0 on, with the candle of the last hour as it stands then
#   z61.py live PROGRAM DIR RUN ...     a stand-in for Bybit serves the real history in Bybit's format as it was at past moments; the app's own code downloads from it and decides. RUN: moments joined by commas, one program each, from nothing at the first one, then from what it keeps
import os; os.environ.setdefault("UNI", "all"); os.environ.setdefault("DATA", "data/new"); os.environ.setdefault("END", "2026-12-22")
import sys, json, glob, time, pickle, struct, subprocess, multiprocessing as mp, numpy as np, pandas as pd
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse, parse_qs
SOON = 57      # minutes into the hour at which an early decision is looked at
H, BAR, DAY, KEPT, NR = 3600000, 14400000, 86400000, 60, 211; COLS = ("raw", "h", "l", "qv", "fund", "interest", "accounts", "prem"); f4 = lambda x: np.asarray(x, "<f4").tobytes(); say = lambda *a: print(*a, flush=True)
def pack(W, p, held, out):      # W: appengine3.window, p: forecasts [decision, coin], held: the daily book [KEPT + 1 days, coin]
    n, N = W["n"], len(W["syms"]); days = (n + 23) // 24; at = int(pd.Timestamp(W["t"][-1]).timestamp()); o = [b"CWPORT02" if W.get("early") else b"CWPORT01", struct.pack("<qII", at, N, n)]; fin = np.isfinite(W["c"]); assert W["first"] % 24 == 0 and len(held) == KEPT + 1
    for j, s in enumerate(W["syms"]):
        b = s[:-4].encode(); m = np.array([W["U"][24 * q:24 * q + 24, j].any() for q in range(days)]); assert (W["U"][:, j] == (np.repeat(m, 24)[:n] & fin[:, j])).all(), s
        o += [struct.pack("<B", len(b)), b] + [f4(W[k][:, j]) for k in COLS[:-1]] + [f4(W["prem"][: n // 4, j]), struct.pack("<f", W["top"][j] if np.isfinite(W["top"][j]) else 0.), m.astype("u1").tobytes(), W["adv"][::24, j].astype("<f8").tobytes(), struct.pack("<d", at - float(W["age"][-1, j]) * 3600)]
    open(out, "wb").write(b"".join(o + [np.asarray(p, "<f4").tobytes(), np.asarray(held, "<f8").tobytes()]))
def unpack(f):      # the market of such a file, by coin
    b = open(f, "rb").read(); at, N, n = struct.unpack("<qII", b[8:24]); a = 24; days = (n + 23) // 24; o = {}
    for _ in range(N):
        l = b[a]; s = b[a + 1:a + 1 + l].decode() + "USDT"; a += 1 + l; c = {}
        for k in COLS: q = n // 4 if k == "prem" else n; c[k] = np.frombuffer(b, "<f4", q, a); a += 4 * q
        c["top"], = struct.unpack_from("<f", b, a); c["member"] = np.frombuffer(b, "u1", days, a + 4); c["adv"] = np.frombuffer(b, "<f8", days, a + 4 + days); a += 4 + 9 * days; c["listed"], = struct.unpack_from("<d", b, a); a += 8; o[s] = c
    return at, n, o
def check(run, out):
    import appengine3 as A, learn3 as L3
    d = pickle.load(open(run, "rb")); W = d["W"]; n, N = W["n"], len(W["syms"]); lo = 24 * (n // 24 - KEPT); F, Q = L3.read("data/full_model.bin"), L3.read("data/plain_model.bin")
    b = np.fromfile(out + ".x", np.uint32).reshape(-1, 2 + NR); h, c = b[:, 0].astype(int), b[:, 1].astype(int); X = b[:, 2:].copy().view("<f4"); hours = np.unique(h); Y, names, hi, ci = A.readings(W, hours); k1, k2 = h * N + c, (hi if np.isin(hi, hours).all() else hours[hi]) * N + ci; assert (np.sort(k1) == np.sort(k2)).all(); o1, o2 = np.argsort(k1), np.argsort(k2); X, Y = X[o1], Y[o2]
    u = np.nanstd(Y, 0) + 1e-12; miss = (np.isfinite(X) != np.isfinite(Y)).mean(0); e = np.nanmax(np.abs(X - Y), 0) / u; say("readings:", X.shape, "names alike", list(names) == F["names"], "| largest differences in their own spread:", [(names[i], float(np.round(e[i], 6))) for i in np.argsort(-np.nan_to_num(e))[:8]], "| known in one only:", [(names[i], float(np.round(miss[i], 4))) for i in np.argsort(-miss)[:8] if miss[i] > 0])
    a = np.sort(k2); g = a // N; p1, q1 = L3.predict(F, Y, g), L3.predict(Q, Y[:, A.plain(names)], g); p2, q2 = (x[g - (lo - 1), a % N] for x in np.fromfile(out + ".p", "<f4").reshape(2, n - lo + 1, N)); say("forecasts: largest difference", np.abs(p1 - p2).max(), np.abs(q1 - q2).max(), "of a spread of", p1.std(), q1.std())
    z = open(out + ".c", "rb").read(); at = 0; M = A.together(W, A.side(W, lo - 4)["whole"]["vol"], lo); e = []
    for T in M: m, = np.frombuffer(z, "<u4", 1, at); cc = np.frombuffer(z, "<u4", m, at + 4).astype(int); at += 4 + 4 * m; C = np.frombuffer(z, "<f4", m * m, at).reshape(m, m); at += 4 * m * m; R = T[np.ix_(cc, cc)].copy(); np.fill_diagonal(R, 0); e.append(np.abs(C - R).max())
    D = A.decide(W, d["p"], d["book"]); x = np.fromfile(out + ".w", "<f8"); y = D["weights"]; say("correlations: largest difference", max(e), "| positions differ by", np.abs(x[:N] - y).sum() / np.abs(y).sum(), "gross", np.abs(x[:N]).sum(), np.abs(y).sum(), "risk", D["risk"], "| the gross of every hour by", np.abs(np.abs(D["path"]).sum(1) - x[N:]).max()); z = np.fromfile(out + ".l", "<f8").reshape(2, -1)
    for v, x in zip((.8, 1.2), z): D = A.decide(W, d["p"], d["book"], **A.level(v)); y = D["weights"]; g = np.abs(D["path"]).sum(1); say(f"at {v}: positions differ by", np.abs(x[:N] - y).sum() / np.abs(y).sum(), "gross", np.abs(x[:N]).sum(), np.abs(y).sum(), "price", x[-1], D["price"], "| the gross of every hour by", np.abs(g - x[N:-1]).max(), "| hours at the cap", f"{(g > 9.99).mean():.0%}")
def market(s, t0, t1, liq, soon=()):      # one coin's rows: hourly, 4-hour and monthly candles, funding
    k = pd.read_parquet(f"data/new/raw/{s}.parquet", columns=["t", "o", "h", "l", "c", "qv"]).astype(dict(t=np.int64) | {c: float for c in ("o", "h", "l", "c", "qv")}); k = k[k.t <= t1]
    if not len(k) or k.t.iloc[-1] < t0: return s, None
    born = int(k.t.iloc[0]); k["qv"] *= liq; bars = lambda x, by: x.groupby(by).agg(t=("t", "first"), o=("o", "first"), h=("h", "max"), l=("l", "min"), c=("c", "last"), qv=("qv", "sum")); mo = pd.to_datetime(k.t, unit="ms").values.astype("datetime64[M]"); m = bars(k, mo); m["t"] = m.index.values.astype("datetime64[ms]").astype(np.int64); k = k[k.t >= t0]; g = bars(k, k.t // BAR * BAR); g["t"] = g.index
    f = f"data/new/fund/{s}.parquet"; fu = pd.read_parquet(f) if os.path.exists(f) else pd.DataFrame(dict(t=np.zeros(0, int), rate=np.zeros(0))); return s, dict(born=born, k={"60": k.to_numpy(float), "240": g.to_numpy(float), "M": m.to_numpy(float)}, fund=np.c_[fu.t // 60000 * 60000, fu.rate].astype(float), prem=np.zeros((0, 5)), oi=np.zeros((0, 2)), ls=np.zeros((0, 2)), part={w: q for w in soon if born < w for q in [part(s, w, liq)] if q})
def part(s, at, liq):      # high, low, close and turnover of the hour before `at` (ms) as they stand SOON minutes into it
    t = pd.Timestamp(at - H, unit="ms"); f, q = (f"data/{d}/{s}_{t:%Y-%m}.np{e}" for d, e in (("lim", "z"), ("m5", "y"))); j = (t.day - 1) * 24 + t.hour
    if not (os.path.exists(f) and os.path.exists(q)): return None
    x = np.load(f)["x"].reshape(-1, 3)[j * 60:j * 60 + SOON]; v = np.nan_to_num(np.asarray(np.load(q, mmap_mode="r")[j, 36:48], float)); c = x[np.isfinite(x[:, 2]), 2]; g, r = divmod(SOON, 5); return (float(np.nanmax(x[:, 0])), float(np.nanmin(x[:, 1])), float(c[-1]), float((v[:g].sum() + r / 5 * v[g - 1]) * liq)) if len(c) else None
def add(X, t0, t1, liq, z0):      # premium (mean of a bar's open, high, low and close: served as all four), open interest and accounts long as published at the end of each hour
    pr = np.load("data/new/prem4.npy", mmap_mode="r"); b = np.arange((t0 - z0) // BAR, min((t1 - z0) // BAR + 1, len(pr))); at = (z0 + b * BAR).astype(float); P = {}
    for j, s in enumerate(np.load("data/new/panel.npz", allow_pickle=True)["syms"]):
        if s in X: p = np.asarray(pr[b, j], float); k = np.isfinite(p); X[s]["prem"] = np.c_[at[k], np.repeat(p[k][:, None], 4, 1)]
    for f in sorted(glob.glob("data/new/oi/*.npz")):
        z = np.load(f, allow_pickle=True); d = pd.to_datetime(z["day"]).values.astype("datetime64[ms]").astype(np.int64); q = np.where((d + DAY > t0) & (d <= t1))[0]
        if len(q): v, sy = z["v"], z["sym"]
        for k in q: P.setdefault(str(sy[k]), []).append((d[k], v[k, :, :2]))
    for s, q in P.items():
        if s in X: q.sort(key=lambda a: a[0]); t = np.concatenate([d + H * np.arange(1, 25) for d, _ in q]).astype(float); v = np.concatenate([x for _, x in q]).astype(float); a, l = (v[:, i] > 0 for i in (0, 1)); X[s]["oi"] = np.c_[t[a], v[a, 0] * liq]; X[s]["ls"] = np.c_[t[l], v[l, 1]]
class Bybit(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"; X, now, asked = {}, 0, {}
    def log_message(self, *a): pass
    def send(self, result): b = json.dumps(dict(retCode=0, retMsg="OK", result=result)).encode(); self.send_response(200); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
    def rows(self, m, iv, q):      # newest first, up to `end`; the bar still open only as far as it is known
        d, now = m["prem"] if iv == "prem" else m["k"][iv], self.now; n = np.searchsorted(d[:, 0], min(int(q.get("end", now)), now), "right"); r = d[max(0, n - min(1000, int(q.get("limit", 200)))):n][::-1].copy()
        u = m["part"].get((now // H + 1) * H); u = np.array(u) if u else None      # of the hour that is running
        if len(r) and iv == "M" and pd.Timestamp(r[0, 0], unit="ms").strftime("%Y%m") == pd.Timestamp(now, unit="ms").strftime("%Y%m") or len(r) and u is not None and iv in ("60", "240") and r[0, 0] + (H if iv == "60" else BAR) > now:
            x = m["k"]["60"]; x = x[(x[:, 0] >= r[0, 0]) & (x[:, 0] + H <= now)][:, 2:]; x = x if u is None else np.vstack([x, u]); r[0, 2:] = (x[:, 0].max(), x[:, 1].min(), x[-1, 2], x[:, 3].sum()) if len(x) else (r[0, 1], r[0, 1], r[0, 1], 1e-3)
        elif len(r) and iv == "prem" and now % H > H // 2 and r[0, 0] + BAR > now: r[0, 1:] = .05      # nothing may come of a premium that is not finished
        elif len(r) and iv != "M" and r[0, 0] + (H if iv == "60" else BAR) > now: r[0, 2:5] = r[0, 1]; r[0, 5:] = 1e-3
        return r
    def between(self, d, q, most): a, b = np.searchsorted(d[:, 0], int(q["startTime"]), "left"), np.searchsorted(d[:, 0], min(int(q["endTime"]), self.now), "right"); return d[max(a, b - min(most, int(q.get("limit", 50)))):b][::-1]
    def do_GET(self):
        u = urlparse(self.path); q = {k: v[0] for k, v in parse_qs(u.query).items()}; m = self.X.get(q.get("symbol")); p = u.path.split("/")[-1]; Bybit.asked[p] = Bybit.asked.get(p, 0) + 1
        if p == "now": Bybit.now = int(q["t"]) * 1000; Bybit.asked = {}; return self.send({})
        if p == "asked": return self.send(Bybit.asked)
        if p == "instruments-info": return self.send(dict(nextPageCursor="", list=[dict(symbol=s, baseCoin=s[:-4], quoteCoin="USDT", status="Trading", contractType="LinearPerpetual", launchTime=str(x["born"]), fundingInterval=self.every(x["fund"]), priceFilter=dict(tickSize="0.0001"), lotSizeFilter=dict(qtyStep="0.001", minOrderQty="0.001", minNotionalValue="5")) for s, x in self.X.items() if self.alive(x)]))
        if p == "tickers": return self.send(dict(list=[dict(symbol=s, lastPrice=repr(float(x["k"]["60"][np.searchsorted(x["k"]["60"][:, 0], self.now - H, "right") - 1, 4])), **self.coming(x["fund"])) for s, x in self.X.items() if self.alive(x)]))
        if p == "kline": return self.send(dict(list=[[str(int(r[0]))] + [repr(float(v)) for v in r[1:5]] + ["0", repr(float(r[5]))] for r in self.rows(m, q["interval"], q)]))
        if p == "premium-index-price-kline": return self.send(dict(list=[[str(int(r[0]))] + [repr(float(v)) for v in r[1:]] for r in self.rows(m, "prem", q)]))
        if p == "open-interest": return self.send(dict(symbol=q["symbol"], list=[dict(openInterest=repr(float(v)), timestamp=str(int(t))) for t, v in self.between(m["oi"], q, 200)], nextPageCursor=""))
        if p == "account-ratio": return self.send(dict(list=[dict(symbol=q["symbol"], buyRatio=f"{v / (1 + v):.4f}", sellRatio=f"{1 / (1 + v):.4f}", timestamp=str(int(t))) for t, v in self.between(m["ls"], q, 500)]))      # four digits, as Bybit writes them
        if p == "history": d = m["fund"]; n = np.searchsorted(d[:, 0], min(int(q["endTime"]), self.now), "right"); return self.send(dict(list=[dict(symbol=q["symbol"], fundingRate=repr(float(r[1])), fundingRateTimestamp=str(int(r[0]))) for r in d[max(0, n - min(200, int(q.get("limit", 200)))):n][::-1]]))
        self.send_error(404)
    def coming(self, d): n = np.searchsorted(d[:, 0], self.now, "right"); return dict(nextFundingTime=str(int(d[n, 0])), fundingRate=repr(float(d[n, 1]))) if n < len(d) else {}
    def every(self, d): n = np.searchsorted(d[:, 0], self.now, "right"); return int(round((d[n - 1, 0] - d[n - 2, 0]) / H)) * 60 if n > 1 else 480      # minutes between two fundings
    def alive(self, x): k = x["k"]["60"]; n = np.searchsorted(k[:, 0], self.now - H, "right"); return n > 0 and k[n - 1, 0] > self.now - 3 * H and k[max(0, n - 24):n, 5].sum() > 0      # Bybit does not list a halted contract
def serve(X, port): Bybit.X = X; ThreadingHTTPServer.request_queue_size = 64; ThreadingHTTPServer(("127.0.0.1", port), Bybit).serve_forever()
def compare(W, C, n):      # what the app read against the research's window: hours known in one only / largest difference / differing
    off = {}; days = (n + 23) // 24; sy = list(W["syms"]); lately = {s for s in sy if s in C and C[s]["member"][-92:].any()}; since = n - 24 * (KEPT + 95)
    for i, s in enumerate(sy):
        if s not in C: continue
        c = C[s]; last = np.where(c["member"])[0]; stop = n if s in ("BTCUSDT", "ETHUSDT") else min(n, 24 * (last[-1] + 1) + 2) if len(last) else 0
        for k in COLS:
            if k not in COLS[:4] and s not in lately: continue
            x, y = np.asarray(W[k][: len(c[k]), i], float), c[k].astype(float); g = slice(n // 4 - 560, stop // 4) if k == "prem" else slice(max(n - 3500, 0), stop - 2) if k in ("interest", "accounts") else slice(max(since, 0), stop) if k == "fund" else slice(0, stop); x, y = x[g], y[g]; small = k in ("fund", "prem")
            if k in ("h", "l", "qv"): z = np.isfinite(W["raw"][:, i])[g]; x, y = np.where(z, x, np.nan), np.where(z, y, np.nan)
            if k in ("interest", "accounts"): x = np.where(x > 0, x, np.nan)
            if k == "fund": x, y = np.nan_to_num(x), np.nan_to_num(y)
            nan = np.isnan(x) != np.isnan(y); e = np.abs(x - y) / (1. if small else np.abs(x) + 1e-12); q = off.setdefault(k, [0, 0., 0, ""]); q[0] += int(nan.sum()); w = np.nanmax(e) if np.isfinite(e).any() else 0.; q[2] += int((e > (1e-7 if small else 1e-3 if k == "accounts" else 1e-5)).sum())
            if w > q[1]: q[1], q[3] = w, s
        u = np.array([W["U"][24 * d:24 * d + 24, i].any() for d in range(days)]); live = np.array([np.isfinite(W["c"][24 * d:24 * d + 24, i]).any() for d in range(days)]); q = off.setdefault("member", [0, 0., 0, ""]); q[0] += int((u[live] != (c["member"][live] > 0)).sum()); q = off.setdefault("adv", [0, 0., 0, ""]); a = W["adv"][::24, i]; e = np.abs(a - c["adv"]) / np.maximum(a, 1e6); q[2] += int((e > 1e-3).sum())
        if e.max() > q[1]: q[1], q[3] = e.max(), s
        t = W["top"][i] if np.isfinite(W["top"][i]) else 0.; q = off.setdefault("top", [0, 0., 0, ""]); e = abs(t - c["top"]) / max(t, 1e-12) if t or c["top"] else 0.; q[2] += e > 1e-5
        if e > q[1]: q[1], q[3] = e, s
    return "    hours or days only one has / largest difference / differing: " + ", ".join(f"{k} {q[0]}/{q[1]:.0e}{' ' + q[3] if q[1] > 1e-4 else ''}/{q[2]}" for k, q in off.items())
def held(j, W):      # the app's own daily book as the engine takes it: KEPT + 1 days up to today's (minutes before 00:00 that of the day before)
    path, col, today = np.array(j["book"]), {s: k for k, s in enumerate(j["coins"])}, (W["first"] + W["n"]) // 24; o = np.zeros((KEPT + 1, len(W["syms"]))); last = int(round(j["lastDay"] / 86400)); day0 = int(pd.Timestamp(W["t"][-1]).timestamp() // 86400)
    for i, s in enumerate(W["syms"]):
        if s[:-4] in col:
            for u in range(KEPT + 1):
                r = min(len(path) - 1, len(path) - 1 - (last - (day0 - KEPT + u - 1)))
                if 0 <= r < len(path): o[u, i] = path[r, col[s[:-4]]]
    return o
if __name__ == "__main__":
    a = sys.argv; secs = lambda w: int(pd.Timestamp(w.rstrip("e")).timestamp()); mark = lambda w: "e" * w.endswith("e")
    if a[1] == "pack": d = pickle.load(open(a[2], "rb")); lo = 24 * (d["W"]["n"] // 24 - KEPT); pack(d["W"], d["p"][lo - 1:], np.nan_to_num(np.asarray(d["book"], float))[lo - 1::24][: KEPT + 1], a[3])
    elif a[1] == "check": check(a[2], a[3])
    elif a[1] == "windows":
        import tails as TL, relearn as RL, rounds.w4 as W4, appengine3 as A; os.makedirs(a[2], exist_ok=True); G = TL.load(os.environ["END"], *TL.UNIS["all"]); D = G, RL.premium(G), W4.crowd_data(G)
        for w in a[3:]:
            i = (secs(w) - int(TL.T0.timestamp())) // 3600 - 1; W = A.window(*D, i)
            if mark(w): from rounds.k8 import unfinished; W, n = unfinished(W, i, SOON); W["early"] = True; say(n, "unfinished candles")
            W["t"] = np.array(W["t"]); pickle.dump(dict(W, liq=TL.LIQ, z0=int(TL.T0.timestamp()) * 1000), open(f"{a[2]}/{secs(w)}{mark(w)}.window", "wb"), protocol=5); say(w, W["raw"].shape)
    elif a[1] == "live":      # when DIR already holds the app's answers, only the comparison is made
        prog, dr = a[2:4]; runs = [[f"{secs(w)}{mark(w)}" for w in r.split(",")] for r in a[4:]]; at_ = lambda w: int(w.rstrip("e")); first = pickle.load(open(sorted(glob.glob(dr + "/*.window"))[0], "rb")); liq, z0 = float(first["liq"]), first["z0"]; del first; t = time.time()
        if not all(os.path.exists(f"{dr}/{q}/{r[-1]}.bin") for q, r in enumerate(runs)):
            hours = [1000 * at_(w) for r in runs for w in r]; soon = sorted({1000 * at_(w) for r in runs for w in r if mark(w)}); t0, t1 = min(hours) - 330 * DAY, max(hours) + H; sy = sorted(os.path.basename(f)[:-8] for f in glob.glob("data/new/raw/*USDT.parquet"))
            with mp.Pool(4) as ex: X = {s: x for s, x in ex.starmap(market, [(s, t0, t1, liq, soon) for s in sy], chunksize=16) if x}
            add(X, t0, t1, liq, z0); say(len(X), "coins traded in those months,", sum(len(x["oi"]) > 0 for x in X.values()), "with open interest", round(time.time() - t), "s"); servers, procs = [], []
            for q, r in enumerate(runs):
                o = f"{dr}/{q}"; os.makedirs(o + "/data", exist_ok=True); s = mp.Process(target=serve, args=(X, 8110 + q), daemon=True); s.start(); servers.append(s)
                procs.append(subprocess.Popen(f"sleep 1; exec {prog} live http://127.0.0.1:{8110 + q} {o} " + " ".join(map(str, r)), shell=True, env={**os.environ, "XDG_DATA_HOME": o + "/data"}, stdout=open(o + "/log", "w"), stderr=subprocess.STDOUT))
            for q, p in enumerate(procs): p.wait(); servers[q].terminate(); say(f"run {q}:\n  " + open(f"{dr}/{q}/log").read().strip().replace("\n", "\n  "), round(time.time() - t), "s")
            X.clear()
        seen = {}
        for q, r in enumerate(runs):
            for w in r:
                f = f"{dr}/{q}/{w}"
                if not os.path.exists(f + ".bin"): say(f"{pd.Timestamp(at_(w), unit='s')}{mark(w)} run {q}: not read, {json.load(open(f + '.json'))['error']}"); continue
                at, n, C = unpack(f + ".bin"); j = json.load(open(f + ".json"))
                if w in seen:      # the same moment read in another way: from nothing, or an hour or days at a time
                    f0, C0, j0 = seen[w]; d = {k: max((float(np.nanmax(np.abs(C[s][k].astype(float) - C0[s][k]))) if np.isfinite(C[s][k] - C0[s][k]).any() else 0.) for s in C if s in C0) for k in COLS}; one = {k: sum(int((np.isnan(C[s][k]) != np.isnan(C0[s][k])).sum()) for s in C if s in C0) for k in COLS}
                    say(f"{pd.Timestamp(at_(w), unit='s')}{mark(w)} run {q} against {f0}: coins alike {set(C) == set(C0)}, largest differences {d}, known in one only {one}, highest before {max(abs(C[s]['top'] - C0[s]['top']) / max(C0[s]['top'], 1e-12) for s in C if s in C0):.0e}, targets differ by {sum(abs(j['weights'].get(s, 0) - j0['weights'].get(s, 0)) for s in set(j['weights']) | set(j0['weights'])):.2e}")
                else: seen[w] = f"run {q}", C, j
                if os.path.exists(f"{dr}/{w}.window"):
                    W = pickle.load(open(f"{dr}/{w}.window", "rb")); say(f"{pd.Timestamp(at_(w), unit='s')}{mark(w)} run {q}: {len(C)} coins, {len(W['syms'])} in the research, only there {sorted(set(W['syms']) - set(C))[:12]}, only here {sorted(set(C) - set(W['syms']))[:12]}\n" + compare(W, C, n)); on = np.array([s in C for s in W["syms"]]); V = {k: v[..., on] if isinstance(v, np.ndarray) and k not in ("t",) and v.shape[-1:] == on.shape else v for k, v in W.items()}
                    pack(V, np.zeros((n - 24 * (n // 24 - KEPT) + 1, on.sum())), held(j, V), f + ".ref"); say("    " + subprocess.run([prog, "window", f + ".ref", f + ".refout"], capture_output=True, text=True).stdout.strip().replace("\n", "\n    ")); y = np.fromfile(f + ".refout.o", "<f8"); x = np.array([j["weights"].get(s, 0.) for s in V["syms"]]); extra = sum(abs(v) for s, v in j["weights"].items() if s not in set(V["syms"]))
                    say(f"    targets against the same engine on the research's window: differ by {np.abs(x - y).sum() + extra:.4f} of {np.abs(y).sum():.3f}, alike {np.corrcoef(x, y)[0, 1]:.5f}"); [os.remove(g) for g in glob.glob(f + ".ref*")]
