# tenth search, for the app: its live path against the backtest. A stand-in for Bybit serves the real history in Bybit's format, as it was at past moments; the app's own code (x11.cpp) downloads from it and decides, first from nothing, then 4 hours at a time
# from what it keeps. Compared with the Python reference: every hour it read, and its targets. usage: x11.py PROGRAM DIR START:STEPS ...   (START like 2025-05-13T20:00; the runs go side by side)
import sys, os, io, contextlib, json, glob, subprocess, multiprocessing as mp, numpy as np, pandas as pd, tails as TL, relearn as RL, learn as L, appengine as A, engine as E
from concurrent.futures import ThreadPoolExecutor
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse, parse_qs
H, BAR = 3600000, 14400000
def market(s, t0, t1):      # one coin's rows: hourly and 4-hour candles, funding, premium
    k = pd.read_parquet(f"{E.D}/raw/{s}.parquet", columns=["t", "o", "h", "l", "c", "qv"]); born = int(k.t.iloc[0]); k = k[(k.t >= t0) & (k.t <= t1)]
    if not len(k): return s, None
    k = k.astype({c: float for c in ("o", "h", "l", "c", "qv")}); k["qv"] *= TL.LIQ; g = k.groupby(k.t // BAR * BAR).agg(o=("o", "first"), h=("h", "max"), l=("l", "min"), c=("c", "last"), qv=("qv", "sum")).reset_index(names="t"); f, p = f"{E.D}/fund/{s}.parquet", f"{E.D}/prem/{s}.parquet"
    fu = pd.read_parquet(f) if os.path.exists(f) else pd.DataFrame(dict(t=np.zeros(0, int), rate=np.zeros(0))); pr = pd.read_parquet(p) if os.path.exists(p) else None; cut = lambda d: d[(d.t >= t0) & (d.t <= t1)]
    return s, dict(born=born, k={H: k.to_numpy(float), BAR: g.to_numpy(float)}, fund=np.c_[fu.t // 60000 * 60000, fu.rate].astype(float), prem=cut(pr)[["t", "o", "h", "l", "c"]].to_numpy(float) if pr is not None else np.zeros((0, 5)))
class Bybit(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"; X, now = {}, 0
    def log_message(self, *a): pass
    def send(self, result): b = json.dumps(dict(retCode=0, retMsg="OK", result=result)).encode(); self.send_response(200); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
    def rows(self, d, iv, q):      # newest first, up to `end`, the bar still open only as far as it is known
        now = Bybit.now; n = np.searchsorted(d[:, 0], min(int(q.get("end", now)), now), "right"); r = d[max(0, n - min(1000, int(q.get("limit", 200)))):n][::-1].copy()
        if len(r) and r[0, 0] + iv > now: r[0, 2:5] = r[0, 1]; r[0, 5:] = 1e-3
        return r
    def do_GET(self):
        u = urlparse(self.path); q = {k: v[0] for k, v in parse_qs(u.query).items()}; m = self.X.get(q.get("symbol")); p = u.path
        if p == "/test/now": Bybit.now = int(q["t"]) * 1000; return self.send({})
        if p == "/v5/market/instruments-info": return self.send(dict(nextPageCursor="", list=[dict(symbol=s, baseCoin=s[:-4], quoteCoin="USDT", status="Trading", contractType="LinearPerpetual", launchTime=str(x["born"]), priceFilter=dict(tickSize="0.0001"), lotSizeFilter=dict(qtyStep="0.001", minOrderQty="0.001", minNotionalValue="5")) for s, x in self.X.items() if self.alive(x)]))
        if p == "/v5/market/tickers": return self.send(dict(list=[dict(symbol=s, lastPrice=repr(float(x["k"][H][np.searchsorted(x["k"][H][:, 0], Bybit.now - H, "right") - 1, 4]))) for s, x in self.X.items() if self.alive(x)]))
        if p == "/v5/market/kline": iv = int(q["interval"]) * 60000; return self.send(dict(list=[[str(int(r[0]))] + [repr(float(v)) for v in r[1:5]] + ["0", repr(float(r[5]))] for r in self.rows(m["k"][iv], iv, q)]))
        if p == "/v5/market/premium-index-price-kline": return self.send(dict(list=[[str(int(r[0]))] + [repr(float(v)) for v in r[1:]] for r in self.rows(m["prem"], BAR, q)]))
        if p == "/v5/market/funding/history": d = m["fund"]; n = np.searchsorted(d[:, 0], min(int(q["endTime"]), Bybit.now), "right"); return self.send(dict(list=[dict(symbol=q["symbol"], fundingRate=repr(float(r[1])), fundingRateTimestamp=str(int(r[0]))) for r in d[max(0, n - min(200, int(q.get("limit", 200)))):n][::-1]]))
        self.send_error(404)
    def alive(self, x): k = x["k"][H]; n = np.searchsorted(k[:, 0], Bybit.now - H, "right"); return n > 0 and k[n - 1, 0] > Bybit.now - 3 * H and k[max(0, n - 24):n, 5].sum() > 0      # Bybit does not list a halted contract
def serve(X, port): Bybit.X = X; ThreadingHTTPServer(("127.0.0.1", port), Bybit).serve_forever()
def read(f):
    b = open(f, "rb").read(); at = 0; o = {}
    while at < len(b):
        n, listed, D = np.frombuffer(b, float, 3, at); n, D = int(n), int(D); s = b[at + 24:at + 24 + n].decode() + "USDT"; at += 24 + n; x = np.frombuffer(b[at:at + 5 * 4 * A.HOURS + A.HOURS], np.float32); at += 21 * A.HOURS; mem = np.frombuffer(b[at:at + D], np.uint8); at += D; adv = np.frombuffer(b[at:at + 8 * D], float); at += 8 * D
        o[s] = dict(raw=x[:A.HOURS], h=x[A.HOURS:2 * A.HOURS], l=x[2 * A.HOURS:3 * A.HOURS], qv=x[3 * A.HOURS:4 * A.HOURS], fund=x[4 * A.HOURS:5 * A.HOURS], prem=x[5 * A.HOURS:], member=mem, adv=adv, listed=listed)
    return o
def compare(f, at, W, d):      # W, d: the reference's market and decision
    j = json.load(open(f + ".json")); C = read(f + ".bin"); sy = list(W["syms"]); first = int(at.timestamp()) // 3600 - A.HOURS; day = (first + np.arange(A.HOURS)) // 24 - first // 24; one = np.array([np.where(day == k)[0][0] for k in range(day.max() + 1)]); off, look = {}, slice(-2160 - 720, None)
    for i, s in enumerate(sy):
        if s not in C: continue
        c = C[s]
        for k in ("raw", "h", "l", "qv", "fund", "prem"):
            x, y = np.asarray(W[k][:, i], float), c[k].astype(float); g = (slice(-560, None) if k == "prem" else look) if k in ("fund", "prem") else slice(None); x, y = x[g], y[g]
            if k in ("h", "l", "qv"): z = np.isfinite(W["raw"][:, i]); x, y = np.where(z, x, np.nan), np.where(z, y, np.nan)
            if k == "fund": x, y = np.nan_to_num(x), np.nan_to_num(y)
            nan = np.isnan(x) != np.isnan(y); e = np.abs(x - y) / (np.abs(x) + 1e-12 if k not in ("fund", "prem") else 1.); q = off.setdefault(k, [0, 0., 0, ""]); q[0] += int(nan.sum()); w = np.nanmax(e) if np.isfinite(e).any() else 0.; q[2] += int((e > (1e-5 if k not in ("fund", "prem") else 1e-7)).sum())
            if w > q[1]: q[1], q[3] = w, s
        u = W["U"][one, i]; q = off.setdefault("top 100", [0, 0., 0, ""]); live = np.isfinite(W["c"][one, i]); q[0] += int((u[live] != (c["member"][live] > 0)).sum()); q = off.setdefault("turnover rank", [0, 0., 0, ""]); a = W["adv"][one, i]; e = np.abs(a - c["adv"]) / np.maximum(a, 1e6); q[1] = max(q[1], e.max()); q[2] += int((e > 1e-3).sum())
    w = np.array([j["weights"].get(s, 0.) for s in sy]); extra = sum(abs(v) for s, v in j["weights"].items() if s not in sy); r = d["weights"]; print(f"{at:%Y-%m-%d %H:%M} targets off by {np.abs(w - r).sum() + extra:.4f} of {np.abs(r).sum():.2f}, correlation {np.corrcoef(w, r)[0, 1]:.4f}, scale {j['scale']:.3f} ({d['scale']:.3f}), {j['eligible']} forecast ({len(d['ci'][d['hi'] == A.HOURS - 1])}), {j['failed']} failed {j['error']}")
    print("    read against the reference (hours only one has / largest difference / differing): " + ", ".join(f"{k} {q[0]}/{q[1]:.0e}{' ' + q[3] if q[1] > 1e-4 else ''}/{q[2]}" for k, q in off.items()), flush=True); return np.abs(w - r).sum() + extra
def part(T, pr, lo, hi):      # the hours one run needs, so that every process stays small
    P = {k: v[lo:hi].copy() if hasattr(v, "shape") and len(v) == len(T["t"]) else v for k, v in T.items()}; P["days"] = 1000 * np.isfinite(T["c"][lo + 23]); return P, pr[lo // 4:hi // 4].copy()
def seen(T, pr, i, f):      # the reference with only what the app could see: the coins still listed, ranked anew, aged from their listing (the research counts the hours in its files, which miss a few days, and takes a new contract with an old ticker for the old one), and the app's own daily book
    j = json.load(open(f + ".json")); C = read(f + ".bin"); on = T["live"][i - 2:i + 1].any(0) & (T["qv"][i - 23:i + 1].sum(0) > 0); a = i + 1 - A.HOURS; lo = (a // 24 - 40) * 24; R = {k: v[on] if k == "syms" else v[:, on].copy() if k in ("c", "live", "h", "l", "qv", "fund", "U", "adv", "age") else v for k, v in T.items()}; now = int(os.path.basename(f))
    adv = R["adv"][lo:i + 1:24]; old = np.vstack([np.zeros((1, on.sum())), np.cumsum(np.isfinite(R["c"][23:i + 1:24]), 0)])[lo // 24:][: len(adv)] + T["days"][on]; ok = (adv >= 1e7) & (old >= 14); U = ok & (np.where(ok, -adv, np.inf).argsort(1).argsort(1) < 100); R["U"][lo:i + 1] = np.repeat(U, 24, 0)[: i + 1 - lo] & np.isfinite(R["c"][lo:i + 1]); R["age"][i] = [(now - C[s]["listed"]) / 3600 if s in C else x for s, x in zip(R["syms"], R["age"][i])]
    path = np.array(j["book"]); col = {s: k for k, s in enumerate(j["coins"])}; own = np.zeros((A.HOURS // 4, on.sum())); q = 4 * np.arange(A.HOURS // 4) + 4 + a; row = len(path) - 1 - ((i + 1) // 24 - q // 24)
    for k, s in enumerate(R["syms"]):
        if s[:-4] in col: own[row >= 0, k] = path[row[row >= 0], col[s[:-4]]]
    keep = R["U"][a:i + 1].any(0) | (np.abs(own[-541:]) > 0).any(0); W = A.window(R, pr[:, on], i, keep); d = A.decide(W, L.read(f"{E.D}/engine_model.bin"), own[:, keep]); w = np.array([j["weights"].get(s, 0.) for s in W["syms"]]); print(f"    with what the app can see: off by {np.abs(w - d['weights']).sum():.4f}, correlation {np.corrcoef(w, d['weights'])[0, 1]:.6f}, scale {j['scale']:.4f} ({d['scale']:.4f})"); return np.abs(w - d["weights"]).sum(), own[-1], R["syms"]
def reference(q, k, at, f):      # what the backtest makes of this moment, against what the app made of it
    T, pr, B = REF[q]; i = int(np.where(T["t"] == np.datetime64(at))[0][0]); book = B[k:k + A.HOURS // 4]; keep = T["U"][i + 1 - A.HOURS:i + 1].any(0) | (np.abs(book[-541:]) > 0).any(0); W = A.window(T, pr, i, keep); o = io.StringIO()
    with contextlib.redirect_stdout(o): off = compare(f, at, W, A.decide(W, L.read(f"{E.D}/engine_model.bin"), book[:, keep])); same, own, sy = seen(T, pr, i, f); b = dict(zip(T["syms"], book[-1])); b = np.array([b[s] for s in sy]); print(f"    the daily book: off by {np.abs(own - b).sum():.4f} of {np.abs(b).sum():.2f}, correlation {np.corrcoef(own, b)[0, 1]:.4f}")
    return q, k, off, same, o.getvalue().rstrip()
if __name__ == "__main__":      # when DIR already holds the app's answers, only the comparison is made
    prog, dr = sys.argv[1:3]; runs = [(pd.Timestamp(a.rsplit(":", 1)[0]), int(a.rsplit(":", 1)[1])) for a in sys.argv[3:]]; ms = lambda t: int(t.timestamp()) * 1000; todo = [(q, k, a + pd.Timedelta(hours=4 * k), f"{dr}/{q}/{ms(a) // 1000 + 14400 * k}") for q, (a, n) in enumerate(runs) for k in range(n)]
    if not all(os.path.exists(x[3] + ".bin") for x in todo):
        t0, t1 = min(ms(a) for a, _ in runs) - 320 * 24 * H, max(ms(a) + n * BAR for a, n in runs); sy = sorted(os.path.basename(f)[:-8] for f in glob.glob(f"{E.D}/raw/*USDT.parquet")); procs, servers = [], []
        with mp.Pool(4) as ex: X = {s: x for s, x in ex.starmap(market, [(s, t0, t1) for s in sy], chunksize=16) if x}
        print(len(X), "coins traded in those months", flush=True)
        for q, (a, n) in enumerate(runs):
            o = f"{dr}/{q}"; os.makedirs(o + "/data", exist_ok=True); s = mp.Process(target=serve, args=(X, 8110 + q), daemon=True); s.start(); servers.append(s)
            procs.append(subprocess.Popen(f"sleep 1; exec {prog} http://127.0.0.1:{8110 + q} {o} " + " ".join(str(ms(a) // 1000 + 14400 * k) for k in range(n)), shell=True, env={**os.environ, "XDG_DATA_HOME": o + "/data"}, stdout=open(o + "/log", "w"), stderr=subprocess.STDOUT))
        for q, p in enumerate(procs): p.wait(); servers[q].terminate(); print(f"run {q}:\n  " + open(f"{dr}/{q}/log").read().strip().replace("\n", "\n  "), flush=True)
        X.clear()
    from rounds.x3 import load
    G, mix, eng, bk = load("test"); T = TL.load(f"{max(a + pd.Timedelta(hours=4 * n) for a, n in runs) + pd.Timedelta(days=2):%Y-%m-%d}"); pr = RL.premium(T); full = {s: i for i, s in enumerate(G["syms"])}; col = np.array([full.get(s, -1) for s in T["syms"]]); REF = []
    for a, n in runs: i = int((a - TL.T0).total_seconds()) // 3600 - 1; t = (i - 3) // 4; assert G["t"][t] == a and T["t"][i] == a; REF.append((*part(T, pr, ((i + 1) // 24 - 300) * 24, i + 4 * n + 1), np.where(col >= 0, bk[t + 1 - A.HOURS // 4:t + n][:, col], 0.)))
    del G, mix, eng, bk, T, pr
    with mp.get_context("fork").Pool(3) as ex: res = sorted(ex.starmap(reference, todo, chunksize=1))
    for r in res: print(r[4])
    print(f"{len(res)} decisions: largest difference {max(r[2] for r in res):.4f}, with what the app can see {max(r[3] for r in res):.4f}")
