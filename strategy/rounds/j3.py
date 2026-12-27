# twenty-second search (PROTOCOL22.md, rule 3): the twelve schools as strategies of their own, by the textbook, nothing fitted: in while the setup is valid, out when it is reached or broken. Choosing years only.
# usage: UNI=all j3.py      (rounds/j1.py make 1, make 2 first)
import os, sys, time; os.environ.setdefault("UNI", "all"); sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, numba as nb
from concurrent.futures import ThreadPoolExecutor
R = "/dev/shm/j1"; COST = 5.8e-4
@nb.njit(cache=True, nogil=True)
def hold(ev, out, U, bars):      # in with an event (+1, -1), out after so many steps of 4 hours, when `out` says so, or when the coin leaves the universe; the other event turns it
    n, m = ev.shape; o = np.zeros((n, m), np.float32)
    for i in range(m):
        s = 0.; k = 0
        for t in range(n):
            if not U[t, i]: s = 0.; continue
            if s != 0 and (k >= bars or out[t, i]): s = 0.
            if ev[t, i] != 0 and ev[t, i] != s: s = ev[t, i]; k = 0
            elif ev[t, i] != 0: k = 0
            k += 1; o[t, i] = s
    return o
def books(g, U):      # g(school, reading, scale) -> matrix; the textbook's rules, name -> position (+1, 0, -1)
    W = {}; no = np.zeros(U.shape, bool); H = lambda ev, bars, out=no: hold(np.asarray(ev, np.float32), out, U, bars); S = np.sign; big = 10 ** 6
    for s, k in (("1 h", 1), ("4 h", 4), ("1 d", 24)):
        b = lambda n: max(n * k // 4, 1); a = lambda x: g("SMC", x, s); st, ob, fv, di, sw, ch, ot, eq = (a(x) for x in ("structure", "at an order block", "in a fair value gap", "discount against premium", "liquidity sweep", "change of character", "optimal entry", "equal highs against lows"))
        W["SMC", f"order block or gap with the structure, {s}"] = H(np.where((st > 0) & ((ob > 0) | (fv > 0)) & (di > 0), 1, np.where((st < 0) & ((ob < 0) | (fv < 0)) & (di < 0), -1, 0)), b(20)) * 1.; W["SMC", f"sweep, then change of character, {s}"] = H(np.where((sw > .3) & (ch > .5), 1, np.where((sw < -.3) & (ch < -.5), -1, 0)), b(20)); W["SMC", f"optimal entry, {s}"] = H(ot, b(20)); W["SMC", f"with the structure, {s}"] = st
        v = lambda x: g("VSA", x, s); q = v("all signals"); W["VSA", f"all signals, {s}"] = H(np.where(q >= 1, 1, np.where(q <= -1, -1, 0)), b(5)); W["VSA", f"stopping volume, climax, upthrust, shakeout, {s}"] = H(S(np.where(np.abs(v("stopping volume") + v("climax") + v("upthrust, shakeout")) >= 1, v("stopping volume") + v("climax") + v("upthrust, shakeout"), 0)), b(10)); x = v("no demand, no supply"); W["VSA", f"no demand, no supply, {s}"] = H(np.where(np.abs(x) >= 1, S(x), 0), b(5))
        i = lambda x: g("Ichimoku", x, s); W["Ichimoku", f"all five agree, {s}"] = S(np.where(np.abs(i("all agree")) > .99, i("all agree"), 0)); cr, cl, kj = i("Tenkan crosses Kijun"), i("price against the cloud"), i("price against Kijun"); W["Ichimoku", f"cross on the right side of the cloud, out at Kijun, {s}"] = H(np.where((cr > .9) & (cl > 0), 1, np.where((cr < -.9) & (cl < 0), -1, 0)), b(52), np.where(cr > 0, kj < 0, np.where(cr < 0, kj > 0, False))); W["Ichimoku", f"against the cloud, {s}"] = S(cl)
    W["SMC", "Asian range swept by London"] = g("SMC", "Asian range swept by London", "day")
    for s, n in (("1 d", 6), ("7 d", 42), ("30 d", 180)):
        a = lambda x: g("market profile", x, s); pl, ov, mv, ou = a("place in the value area"), a("value overlaps"), a("value moves"), a("outside value"); W["market profile", f"from the edge of value to its middle, {s}"] = H(np.where((ov > .5) & (pl < -.45), 1, np.where((ov > .5) & (pl > .45), -1, 0)), n, np.abs(pl) < .1); W["market profile", f"80% rule, {s}"] = a("back into value (80% rule)"); W["market profile", f"outside value, value follows, {s}"] = np.where((ou > 0) & (mv > 0), 1, np.where((ou < 0) & (mv < 0), -1, 0))
    for x in (1., 2.5, 6.):
        s = f"swings of {x:g}"; n = {1.: 18, 2.5: 60, 6.: 180}[x]; W["Dow", f"with the trend, {s}"] = S(g("Dow", "trend", s)); c = g("Dow", "trend confirmed by the averages", s); W["Dow", f"with the trend the averages confirm, {s}"] = np.where(c > .3, S(g("Dow", "trend", s)), 0)
        h = g("harmonics", "the best of the four", s); W["harmonics", f"Gartley, bat, butterfly, crab, {s}"] = H(np.where(np.abs(h) > .5, S(h), 0), n, np.abs(h) < .02); h = g("harmonics", "AB = CD", s); W["harmonics", f"AB = CD, {s}"] = H(np.where(np.abs(h) > .5, S(h), 0), n, np.abs(h) < .02); W["Wolfe", f"to the target line, {s}"] = g("Wolfe", "active", s)
        p = lambda y: g("pitchfork", y, s); l, w = p("at the line with the slope"), p("place between the lines"); W["pitchfork", f"from the outer line to the median, {s}"] = H(np.where(np.abs(l) > .5, S(l), 0), n, np.abs(w) < .1); W["pitchfork", f"break of the outer line, {s}"] = H(S(np.where(np.abs(p("outside")) > .25, p("outside"), 0)), n, np.abs(w) < .7)
    for s, n in (("30 d", 30), ("90 d", 60), ("180 d", 120)):
        a = lambda x: g("Gann", x, s); u, d = a("against the rising 1x1"), a("against the falling 1x1"); W["Gann", f"above or below both 1x1 lines, {s}"] = np.where((u > 0) & (d > 0), 1, np.where((u < 0) & (d < 0), -1, 0)); c = a("time cycle"); W["Gann", f"turn at a time cycle, {s}"] = H(np.where(np.abs(c) > .5, S(c), 0), n)
        if s == "90 d": q9 = g("Gann", "square of nine", s); W["Gann", "square of nine, eighths"] = np.where(q9 * a("nearest eighth") != 0, q9, 0)
    for x in (.25, .5, 1.):
        a = lambda y: g("point and figure", y, f"box {x:g}"); si, l45 = a("signal"), a("against the 45 degree line"); W["point and figure", f"double tops and bottoms, box {x:g}"] = si; W["point and figure", f"with the 45 degree line, box {x:g}"] = np.where(si * l45 > 0, si, 0); W["point and figure", f"triple tops and bottoms, box {x:g}"] = H(S(np.where(np.abs(a("triple top or bottom")) > .9, a("triple top or bottom"), 0)), 60, np.zeros(U.shape, bool)); r = lambda y: g("Renko", y, f"brick {x:g}"); W["Renko", f"with the bricks, {x:g}"] = S(r("bricks in a row")); W["Renko", f"three in a row, {x:g}"] = np.where(np.abs(r("bricks in a row")) > .29, S(r("bricks in a row")), 0)
    for s, n in (("4 h", 6), ("1 d", 6), ("3 d", 18), ("10 d", 60)): a = lambda x: g("order flow", x, s); b, d, k = a("absorption"), a("delta with the price"), a("stacked imbalances"); W["order flow", f"absorption, {s}"] = H(np.where(np.abs(b) > 1, S(b), 0), n); W["order flow", f"with buyers or sellers who move the price, {s}"] = np.where(np.abs(d) > 1, S(d), 0); W["order flow", f"stacked imbalances, {s}"] = S(np.where(np.abs(k) > .3, k, 0)); q = a("price against delta"); W["order flow", f"price and delta part, {s}"] = np.where(np.abs(q) > 2, S(q), 0)
    schools = list(dict.fromkeys(a for a, _ in W))
    for a in schools: W[a, "ALL ITS RULES TOGETHER"] = np.mean([np.nan_to_num(v) for (b, n), v in W.items() if b == a and not n.isupper()], 0)
    W["mix", "ALL TWELVE TOGETHER"] = np.mean([W[a, "ALL ITS RULES TOGETHER"] / max(np.abs(W[a, "ALL ITS RULES TOGETHER"][U]).mean(), 1e-9) for a in schools], 0); assert len(schools) == 12; return W
def rows(q, n):      # the readings of a stretch; once rounds/j4.py data has run they are in its table
    if os.path.exists(f"{R}_{q}_F.npy"): return np.load(f"{R}_{q}_F.npy", mmap_mode="r")
    F = np.load("/dev/shm/j4_raw.npy", mmap_mode="r"); return F[:n] if q == 1 else F[len(F) - n:]
def worth(q):
    z = dict(np.load(f"{R}_{q}.npz", allow_pickle=True)); e = dict(np.load(f"data/e1_{q}.npz", allow_pickle=True)); F = rows(q, len(z["t"])); N = {n: j for j, n in enumerate(z["names"])}; n4 = (len(e["t"]) - 3) // 4 + 1; shape = (n4, len(e["syms"])); k = (z["t"] - 3) // 4; U = np.zeros(shape, bool); U[k, z["i"]] = True; r = np.nan_to_num(e["r"]).astype(np.float64); c = np.vstack([np.zeros((1, r.shape[1])), np.cumsum(r, 0)]); at = 3 + 4 * np.arange(n4); r4 = c[np.minimum(at + 4, len(r))] - c[at]; t = pd.DatetimeIndex(e["t"][at]); live = (t >= str(e["A"])) & (t < str(e["B"])); iv = np.where(U, 1 / np.maximum(np.nan_to_num(e["vol"][at], nan=1e9), .005), 0.); M = {}
    def g(*n):
        if n not in M: o = np.zeros(shape, np.float32); o[k, z["i"]] = np.nan_to_num(F[:, N[" | ".join(n)]]); M[n] = o
        return M[n]
    W = books(g, U); M.clear()
    def one(a):
        (n, s), how = a; w = np.where(U, np.nan_to_num(s), 0.) * iv
        if how == "coins against each other": w = w - iv * (w.sum(1) / np.maximum(iv.sum(1), 1e-9))[:, None]
        x = (w * r4).sum(1); sd = pd.Series(x).ewm(halflife=180, min_periods=120).std().shift(2).values * (365 * 6) ** .5; f = np.nan_to_num(np.minimum(.4 / np.where(sd > 0, sd, np.nan), 10 / np.maximum(np.abs(w).sum(1), 1e-9))); w = w * f[:, None]; tr = np.abs(np.diff(w, axis=0, prepend=0.)).sum(1); G = pd.Series((w * r4).sum(1), t)[live].resample("D").sum(); net = pd.Series((w * r4).sum(1) - tr * COST, t)[live].resample("D").sum(); y = net.groupby(net.index.year); return (n, how), (net.mean() / net.std() * 365 ** .5, G.mean() / G.std() * 365 ** .5, np.expm1(np.log1p(np.maximum(net, -.9)).mean() * 30.4), tr[live].sum() / live.sum() * 6, [round(v.mean() / v.std() * 365 ** .5, 1) for _, v in y])
    with ThreadPoolExecutor(4) as ex: return dict(ex.map(one, [(i, h) for i in W.items() for h in ("coins against each other", "each coin by itself")]))
if __name__ == "__main__":
    t0 = time.time(); A, B = worth(1), worth(2); print("twelve schools by the textbook: Sharpe after costs (before them), a month at Normal's risk, turnover a day, years; 2021-07..2023-12 | 2024"); f = lambda v: f"{v[0]:+.2f} ({v[1]:+.2f}) {v[2]:+.1%} {v[3]:.1f}x {' '.join(f'{y:+.1f}' for y in v[4])}"
    for h in ("coins against each other", "each coin by itself"):
        L = sorted(((min(A[k][0], B[k][0]), k) for k in A if k[1] == h), key=lambda x: -x[0]); print(f"{h}: {sum(x > 1 for x, _ in L)} of {len(L)} over 1.0 in both"); keep = [k for _, k in L[:14]] + [k for _, k in L[14:] if k[0][1].isupper()]
        for k in keep: print(f"   {k[0][0]:17s}{k[0][1]:62s} {f(A[k])} | {f(B[k])}" + ("   <-" if min(A[k][0], B[k][0]) > 1 else ""))
    print(round(time.time() - t0), "s")
