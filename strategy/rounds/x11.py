# tenth and thirteenth search, for the app: its live path against the backtest. A stand-in for Bybit serves the real history in Bybit's format, as it was at past moments; the app's own code (x11.cpp) downloads from it and decides, first from nothing, then 4 hours at a time
# from what it keeps. Compared with the Python reference (appengine2.py): every hour it read, and its targets. usage: x11.py PROGRAM DIR START:STEPS ...   (START like 2025-05-13T20:00; the runs go side by side)   first: make build/x11
import os; os.environ.setdefault("DATA", "data/new")
import sys, json, glob, pickle, subprocess, multiprocessing as mp, numpy as np, pandas as pd, tails as TL, relearn as RL, learn as L, learn2 as L2, appengine2 as A2, engine as E
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse, parse_qs
H, BAR, HOME = 3600000, 14400000, os.path.dirname(os.path.dirname(os.path.abspath(__file__))) + "/data"
def market(s, t0, t1):      # one coin's rows: hourly and 4-hour candles, funding
    k = pd.read_parquet(f"{E.D}/raw/{s}.parquet", columns=["t", "o", "h", "l", "c", "qv"]); born = int(k.t.iloc[0]); k = k[(k.t >= t0) & (k.t <= t1)]
    if not len(k): return s, None
    k = k.astype({c: float for c in ("o", "h", "l", "c", "qv")}); k["qv"] *= TL.LIQ; g = k.groupby(k.t // BAR * BAR).agg(o=("o", "first"), h=("h", "max"), l=("l", "min"), c=("c", "last"), qv=("qv", "sum")).reset_index(names="t"); f = f"{E.D}/fund/{s}.parquet"
    fu = pd.read_parquet(f) if os.path.exists(f) else pd.DataFrame(dict(t=np.zeros(0, int), rate=np.zeros(0))); return s, dict(born=born, k={H: k.to_numpy(float), BAR: g.to_numpy(float)}, fund=np.c_[fu.t // 60000 * 60000, fu.rate].astype(float), prem=np.zeros((0, 5)), oi=np.zeros((0, 2)), ls=np.zeros((0, 2)))
def add(X, t0, t1):      # premium (mean of a bar's open, high, low and close: served as all four), open interest and accounts long as published at the end of each hour
    pr = np.load(f"{E.D}/prem4.npy", mmap_mode="r"); z0 = int(TL.T0.timestamp()) * 1000; b = np.arange((t0 - z0) // BAR, min((t1 - z0) // BAR + 1, len(pr))); at = (z0 + b * BAR).astype(float)
    for j, s in enumerate(np.load(f"{E.D}/panel.npz", allow_pickle=True)["syms"]):
        if s in X: p = np.asarray(pr[b, j], float); k = np.isfinite(p); X[s]["prem"] = np.c_[at[k], np.repeat(p[k][:, None], 4, 1)]
    P = {}
    for f in sorted(glob.glob(f"{E.D}/oi/*.npz")):
        z = np.load(f, allow_pickle=True); d = pd.to_datetime(z["day"]).values.astype("datetime64[ms]").astype(np.int64); v, sy = z["v"], z["sym"]
        for k in np.where((d + 24 * H > t0) & (d <= t1))[0]: P.setdefault(str(sy[k]), []).append((d[k], v[k, :, :2]))
    for s, q in P.items():
        if s in X: q.sort(key=lambda a: a[0]); t = np.concatenate([d + H * np.arange(1, 25) for d, _ in q]).astype(float); v = np.concatenate([x for _, x in q]).astype(float); a, l = (v[:, i] > 0 for i in (0, 1)); X[s]["oi"] = np.c_[t[a], v[a, 0] * TL.LIQ]; X[s]["ls"] = np.c_[t[l], v[l, 1]]
class Bybit(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"; X, now = {}, 0
    def log_message(self, *a): pass
    def send(self, result): b = json.dumps(dict(retCode=0, retMsg="OK", result=result)).encode(); self.send_response(200); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
    def rows(self, d, iv, q):      # newest first, up to `end`, the bar still open only as far as it is known
        now = Bybit.now; n = np.searchsorted(d[:, 0], min(int(q.get("end", now)), now), "right"); r = d[max(0, n - min(1000, int(q.get("limit", 200)))):n][::-1].copy()
        if len(r) and r[0, 0] + iv > now: r[0, 2:5] = r[0, 1]; r[0, 5:] = 1e-3
        return r
    def between(self, d, q, most): a, b = np.searchsorted(d[:, 0], int(q["startTime"]), "left"), np.searchsorted(d[:, 0], min(int(q["endTime"]), Bybit.now), "right"); return d[max(a, b - min(most, int(q.get("limit", 50)))):b][::-1]
    def do_GET(self):
        u = urlparse(self.path); q = {k: v[0] for k, v in parse_qs(u.query).items()}; m = self.X.get(q.get("symbol")); p = u.path
        if p == "/test/now": Bybit.now = int(q["t"]) * 1000; return self.send({})
        if p == "/v5/market/instruments-info": return self.send(dict(nextPageCursor="", list=[dict(symbol=s, baseCoin=s[:-4], quoteCoin="USDT", status="Trading", contractType="LinearPerpetual", launchTime=str(x["born"]), priceFilter=dict(tickSize="0.0001"), lotSizeFilter=dict(qtyStep="0.001", minOrderQty="0.001", minNotionalValue="5")) for s, x in self.X.items() if self.alive(x)]))
        if p == "/v5/market/tickers": return self.send(dict(list=[dict(symbol=s, lastPrice=repr(float(x["k"][H][np.searchsorted(x["k"][H][:, 0], Bybit.now - H, "right") - 1, 4]))) for s, x in self.X.items() if self.alive(x)]))
        if p == "/v5/market/kline": iv = int(q["interval"]) * 60000; return self.send(dict(list=[[str(int(r[0]))] + [repr(float(v)) for v in r[1:5]] + ["0", repr(float(r[5]))] for r in self.rows(m["k"][iv], iv, q)]))
        if p == "/v5/market/premium-index-price-kline": return self.send(dict(list=[[str(int(r[0]))] + [repr(float(v)) for v in r[1:]] for r in self.rows(m["prem"], BAR, q)]))
        if p == "/v5/market/open-interest": return self.send(dict(symbol=q["symbol"], list=[dict(openInterest=repr(float(v)), timestamp=str(int(t))) for t, v in self.between(m["oi"], q, 200)], nextPageCursor=""))
        if p == "/v5/market/account-ratio": return self.send(dict(list=[dict(symbol=q["symbol"], buyRatio=f"{v / (1 + v):.4f}", sellRatio=f"{1 / (1 + v):.4f}", timestamp=str(int(t))) for t, v in self.between(m["ls"], q, 500)]))      # four digits, as Bybit writes them
        if p == "/v5/market/funding/history": d = m["fund"]; n = np.searchsorted(d[:, 0], min(int(q["endTime"]), Bybit.now), "right"); return self.send(dict(list=[dict(symbol=q["symbol"], fundingRate=repr(float(r[1])), fundingRateTimestamp=str(int(r[0]))) for r in d[max(0, n - min(200, int(q.get("limit", 200)))):n][::-1]]))
        self.send_error(404)
    def alive(self, x): k = x["k"][H]; n = np.searchsorted(k[:, 0], Bybit.now - H, "right"); return n > 0 and k[n - 1, 0] > Bybit.now - 3 * H and k[max(0, n - 24):n, 5].sum() > 0      # Bybit does not list a halted contract
def serve(X, port): Bybit.X = X; ThreadingHTTPServer(("127.0.0.1", port), Bybit).serve_forever()
HOURLY = ("raw", "h", "l", "qv", "fund", "interest", "accounts")
def read(f):
    b = open(f, "rb").read(); at = 0; o = {}; N = A2.HOURS
    while at < len(b):
        n, listed, D = np.frombuffer(b, float, 3, at); n, D = int(n), int(D); s = b[at + 24:at + 24 + n].decode() + "USDT"; at += 24 + n; x = np.frombuffer(b[at:at + 28 * N + N], np.float32); at += 29 * N; mem = np.frombuffer(b[at:at + D], np.uint8); at += D; wide = np.frombuffer(b[at:at + D], np.uint8); at += D; adv = np.frombuffer(b[at:at + 8 * D], float); at += 8 * D
        o[s] = {k: x[i * N:(i + 1) * N] for i, k in enumerate(HOURLY)} | dict(prem=x[7 * N:], member=mem, wide=wide, adv=adv, listed=listed)
    return o
def weights(j, sy): return np.array([j["weights"].get(s, 0.) for s in sy])
def compare(f, at, W, d):      # W, d: the reference's market and decision
    j = json.load(open(f + ".json")); C = read(f + ".bin"); sy = list(W["syms"]); N = A2.HOURS; first = int(at.timestamp()) // 3600 - N; day = (first + np.arange(N)) // 24 - first // 24; one = np.array([np.where(day == k)[0][0] for k in range(day.max() + 1)]); off, look = {}, slice(-2160 - 720, None)
    for i, s in enumerate(sy):
        if s not in C: continue
        c = C[s]
        for k in HOURLY + ("prem",):
            x, y = np.asarray(W[k][:, i], float), c[k].astype(float); g = {"prem": slice(-560, None), "fund": look, "interest": slice(-A2.CROWD, -1), "accounts": slice(-A2.CROWD, -1)}.get(k, slice(None)); x, y = x[g], y[g]; small = k in ("fund", "prem")
            if k in ("interest", "accounts") and not W["U"][-2160 - 24:, i].any(): continue      # not one of the 200 in these days: not asked for
            if k in ("h", "l", "qv"): z = np.isfinite(W["raw"][:, i]); x, y = np.where(z, x, np.nan), np.where(z, y, np.nan)
            if k in ("interest", "accounts"): x = np.where(x > 0, x, np.nan)
            if k == "fund": x, y = np.nan_to_num(x), np.nan_to_num(y)
            nan = np.isnan(x) != np.isnan(y); e = np.abs(x - y) / (1. if small else np.abs(x) + 1e-12); q = off.setdefault(k, [0, 0., 0, ""]); q[0] += int(nan.sum()); w = np.nanmax(e) if np.isfinite(e).any() else 0.; q[2] += int((e > (1e-7 if small else 1e-3 if k == "accounts" else 1e-5)).sum())
            if w > q[1]: q[1], q[3] = w, s
        for nm, u, m in (("top 100", W["U1"], c["member"]), ("top 200", W["U"], c["wide"])): u = u[one, i]; q = off.setdefault(nm, [0, 0., 0, ""]); live = np.isfinite(W["c"][one, i]); q[0] += int((u[live] != (m[live] > 0)).sum())
        q = off.setdefault("turnover rank", [0, 0., 0, ""]); a = W["adv"][one, i]; e = np.abs(a - c["adv"]) / np.maximum(a, 1e6); q[1] = max(q[1], e.max()); q[2] += int((e > 1e-3).sum())
    w = weights(j, sy); extra = sum(abs(v) for s, v in j["weights"].items() if s not in sy); r = d["weights"]; o = np.abs(w - r).sum() + extra; print(f"{at:%Y-%m-%d %H:%M} targets off by {o:.4f} of {np.abs(r).sum():.2f}, correlation {np.corrcoef(w, r)[0, 1]:.4f}, scale {j['scale']:.3f} ({d['scale']:.3f}), {j['eligible']} forecast ({(d['hi1'] == N - 1).sum()}), {j['failed']} failed {j['error']}\n    {j['note']}; the reference: known {d['looks']['known']:.1%}, alike {d['looks']['like']:.2f}, {len(d['looks']['odd'])} odd")
    print("    read against the reference (hours only one has / largest difference / differing): " + ", ".join(f"{k} {q[0]}/{q[1]:.0e}{' ' + q[3] if q[1] > 1e-4 else ''}/{q[2]}" for k, q in off.items())); return o
CUT = ("c", "live", "h", "l", "qv", "fund", "U", "adv", "age")
def part(T, U1, pr, crowd, lo, hi): P = {k: (v[lo:hi].copy() if k in CUT + ("t",) else v) for k, v in T.items()}; P["n"] = hi - lo; P["days"] = 1000 * np.isfinite(T["c"][lo + 23]); return P, U1[lo:hi].copy(), pr[lo // 4:hi // 4].copy(), [x[lo:hi].copy() for x in crowd]      # the hours one run needs
def seen(P, i, f):      # the reference with only what the app could see: the coins still listed, ranked anew, aged from their listing (the research counts the hours in its files, which miss a few days, and takes a new contract with an old ticker for the old one), and the app's own daily book
    T, U1, pr, crowd = P; j = json.load(open(f + ".json")); C = read(f + ".bin"); on = T["live"][i - 2:i + 1].any(0) & (T["qv"][i - 23:i + 1].sum(0) > 0); N = A2.HOURS; a = i + 1 - N; lo = (a // 24 - 40) * 24; R = {k: v[on] if k == "syms" else v[:, on].copy() if k in CUT else v for k, v in T.items()}; now = int(os.path.basename(f)); adv = R["adv"][lo:i + 1:24]; old = np.vstack([np.zeros((1, on.sum())), np.cumsum(np.isfinite(R["c"][23:i + 1:24]), 0)])[lo // 24:][: len(adv)] + T["days"][on]; V = {}
    for k, least, top in (("U", 3e6, 200), ("U1", 1e7, 100)): ok = (adv >= least) & (old >= 14); V[k] = np.zeros((len(R["c"]), on.sum()), bool); V[k][lo:i + 1] = np.repeat(ok & (np.where(ok, -adv, np.inf).argsort(1).argsort(1) < top), 24, 0)[: i + 1 - lo] & np.isfinite(R["c"][lo:i + 1])
    R["U"] = V["U"]; R["age"][i] = [(now - C[s]["listed"]) / 3600 if s in C else x for s, x in zip(R["syms"], R["age"][i])]; path = np.array(j["book"]); col = {s: k for k, s in enumerate(j["coins"])}; own = np.zeros((N // 4, on.sum())); q = 4 * np.arange(N // 4) + 4 + a; row = len(path) - 1 - ((i + 1) // 24 - q // 24)
    for k, s in enumerate(R["syms"]):
        if s[:-4] in col: own[row >= 0, k] = path[row[row >= 0], col[s[:-4]]]
    keep = (R["U"] | V["U1"])[a:i + 1].any(0) | (np.abs(own[-A2.ROWS:]) > 0).any(0); return A2.window(R, V["U1"], pr[:, on], i, keep, [x[:, on] for x in crowd]), own[:, keep], own[-1], R["syms"]
if __name__ == "__main__" and sys.argv[1] == "decide":      # one decision of the reference, in a process of its own
    F = L.read(f"{HOME}/engine_model.bin"), L2.read(f"{HOME}/second_model.bin"), L2.read(f"{HOME}/plain_model.bin")
    for f in sys.argv[2:]: W, book = pickle.load(open(f, "rb")); d = A2.decide(W, *F, book); pickle.dump({k: d[k] for k in ("weights", "engine_scale", "scale", "looks", "hi1")}, open(f + ".out", "wb"))
elif __name__ == "__main__":      # when DIR already holds the app's answers, only the comparison is made
    prog, dr = sys.argv[1:3]; runs = [(pd.Timestamp(a.rsplit(":", 1)[0]), int(a.rsplit(":", 1)[1])) for a in sys.argv[3:]]; ms = lambda t: int(t.timestamp()) * 1000; todo = [(q, k, a + pd.Timedelta(hours=4 * k), f"{dr}/{q}/{ms(a) // 1000 + 14400 * k}") for q, (a, n) in enumerate(runs) for k in range(n)]
    if not all(os.path.exists(x[3] + ".bin") for x in todo):
        t0, t1 = min(ms(a) for a, _ in runs) - 320 * 24 * H, max(ms(a) + n * BAR for a, n in runs); sy = sorted(os.path.basename(f)[:-8] for f in glob.glob(f"{E.D}/raw/*USDT.parquet")); procs, servers = [], []
        with mp.Pool(4) as ex: X = {s: x for s, x in ex.starmap(market, [(s, t0, t1) for s in sy], chunksize=16) if x}
        add(X, t0, t1); print(len(X), "coins traded in those months,", sum(len(x["oi"]) > 0 for x in X.values()), "with open interest", flush=True)
        for q, (a, n) in enumerate(runs):
            o = f"{dr}/{q}"; os.makedirs(o + "/data", exist_ok=True); s = mp.Process(target=serve, args=(X, 8110 + q), daemon=True); s.start(); servers.append(s)
            procs.append(subprocess.Popen(f"sleep 1; exec {prog} http://127.0.0.1:{8110 + q} {o} " + " ".join(str(ms(a) // 1000 + 14400 * k) for k in range(n)), shell=True, env={**os.environ, "XDG_DATA_HOME": o + "/data"}, stdout=open(o + "/log", "w"), stderr=subprocess.STDOUT))
        for q, p in enumerate(procs): p.wait(); servers[q].terminate(); print(f"run {q}:\n  " + open(f"{dr}/{q}/log").read().strip().replace("\n", "\n  "), flush=True)
        X.clear()
    import rounds.w4 as W4, second_trade as ST      # the reference
    END = "2026-12-22"; G = ST.grid(END); bk = ST.book(G)[3::4].astype(np.float32); T = TL.load(END, 200, 14, 3e6); U1 = A2.narrow(T); pr = RL.premium(T); crowd = W4.crowd_data(T); full = {s: i for i, s in enumerate(G["syms"])}; col = np.array([full.get(s, -1) for s in T["syms"]]); tG = G["t"][3::4]; del G; own, jobs = {}, []
    for q, (a, n) in enumerate(runs):
        i0 = int((a - TL.T0).total_seconds()) // 3600 - 1; assert T["t"][i0] == a; lo = ((i0 + 1) // 24 - 300) * 24; P = part(T, U1, pr, crowd, lo, i0 + 4 * n + 1)
        for k in range(n):
            f = todo[len(jobs)][3]; i = i0 + 4 * k; t = i // 4; assert tG[t] == T["t"][i]; b = np.where(col >= 0, bk[t + 1 - A2.HOURS // 4:t + 1][:, col], 0.); keep = (T["U"] | U1)[i + 1 - A2.HOURS:i + 1].any(0) | (np.abs(b[-A2.ROWS:]) > 0).any(0); pickle.dump((A2.window(T, U1, pr, i, keep, crowd), b[:, keep]), open(f + ".ref", "wb")); W, bw, last, sy = seen(P, i - lo, f); pickle.dump((W, bw), open(f + ".seen", "wb")); x = dict(zip(T["syms"], b[-1])); own[f] = last, np.array([x[s] for s in sy]); jobs.append(f)
    del T, U1, pr, crowd, bk, P; ps = [subprocess.Popen([sys.executable, __file__, "decide"] + [f + e for f in jobs[z::3] for e in (".ref", ".seen")], env={**os.environ, "NUMBA_NUM_THREADS": "1", "OMP_NUM_THREADS": "1"}) for z in range(3)]; assert not any(p.wait() for p in ps); res = []
    for q, k, at, f in todo:
        W, _ = pickle.load(open(f + ".ref", "rb")); o = compare(f, at, W, pickle.load(open(f + ".ref.out", "rb"))); W, _ = pickle.load(open(f + ".seen", "rb")); d = pickle.load(open(f + ".seen.out", "rb")); j = json.load(open(f + ".json")); w = weights(j, W["syms"]); s = np.abs(w - d["weights"]).sum() + sum(abs(v) for x, v in j["weights"].items() if x not in W["syms"]); a, b = own[f]; res.append((o, s))
        print(f"    with what the app can see: off by {s:.4f}, correlation {np.corrcoef(w, d['weights'])[0, 1]:.6f}, scale {j['scale']:.4f} ({d['scale']:.4f}), alike {d['looks']['like']:.4f}\n    the daily book: off by {np.abs(a - b).sum():.4f} of {np.abs(b).sum():.2f}, correlation {np.corrcoef(a, b)[0, 1]:.4f}", flush=True)
    print(f"{len(res)} decisions: largest difference {max(r[0] for r in res):.4f}, with what the app can see {max(r[1] for r in res):.4f}")
