# what no past trade can prove about live orders, turned into "what if": far fewer limit orders filled, orders picked off while they wait, orders filled in part, and how long it takes to send them all. 0.30.0 with $200 on 2025-01..2026-11, as Bybit charges, funding put right (checks/fund_time.py)
# usage: live_holes.py make (every order filled only when the price goes so many bps through it, or never -> /dev/shm/l1/holes.npz) | live_holes.py run LEVEL,... (Max: all cases, the others: the main ones; needs /dev/shm/fr2_W.pkl, fr2_costs.npz of fund_time.py; HOLES_W=/dev/shm/l1/real_W.pkl: the same for what it held with Bybit's own turnover, after real_turnover.py) | live_holes.py orders
import os, sys, time; ARGS = sys.argv[1:]; sys.argv = ["x", "none"]; os.environ["FUND"] = "new"; sys.path[:0] = [os.path.dirname(os.path.abspath(__file__)), "."]
import numpy as np, pandas as pd, numba as nb, limits as L, rounds.k13 as K13, rounds.k2 as K2, rounds.d1 as D1, rounds.a6 as A6, fund_time as FT; from multiprocessing import get_context
OUT = "/dev/shm/l1/holes.npz"; MARK, FIRST, LAST = 57, 1, 15; THROUGH = (0., 5e-4, 1e-3, 2e-3, 9.); NAMES = ("a tick through", "5 bps through", "10 bps through", "20 bps through", "never")
@nb.njit(cache=True)
def fill(X, p0, tick, s, last, through, first):      # limits.fill for one side, with an order a tick better than the last price, moved every minute -> cost, filled in the book, its minute, and how far the price stood beyond the order at the end of that minute and five minutes later (share)
    n = len(p0); cost = np.zeros(n); lim = np.zeros(n, np.bool_); mins = np.zeros(n, np.int64); a = np.full(n, np.nan); b = np.full(n, np.nan)
    for k in range(n):
        p = p0[k]; tk = tick; P = p - s * tk; P = np.floor(P / tk + 1e-6) * tk if s > 0 else np.ceil(P / tk - 1e-6) * tk; done = False
        for m in range(first, first + last):
            x = X[k, m, 1 if s > 0 else 0]; c = X[k, m, 2]
            if x == x and (P - x) * s >= max(tk * .999, through * P):
                cost[k] = s * (P / p0[k] - 1); lim[k] = True; mins[k] = m; done = True
                if c == c: a[k] = s * (P - c) / P
                d = X[k, m + 5, 2]
                if d == d: b[k] = s * (P - d) / P
                break
            if c == c: p = c
            P = p - s * tk; P = np.floor(P / tk + 1e-6) * tk if s > 0 else np.ceil(P / tk - 1e-6) * tk
        if not done: cost[k] = s * (p / p0[k] - 1); mins[k] = first + last - 1
    return cost, lim, mins, a, b
def month(j):      # a coin's month: for each rule and side cost, how it was filled (0 not known, 1 in the book before the full hour, 2 in the book after it, 3 at market), and the two moves after the fill (first rule only)
    s, i, m = j; z = A6.A.minutes(s, m)
    if z is None: return None
    x, tick = z; c = pd.Series(x[:, 2]).ffill(limit=120).values.astype(float); t0, a0, b0, slip = _S; H = len(x) // 60; t = int((pd.Timestamp(m + "-01") - t0).total_seconds() // 3600) + np.arange(H); w = (t >= a0) & (t < b0); t, q = t[w], np.arange(H)[w] * 60
    if not len(t): return None
    p0 = np.r_[c, np.full(60, np.nan)][q + MARK + FIRST - 1]; ref = np.r_[c, np.full(60, np.nan)][q + MARK + A6.FIRST - 1]; ok = np.isfinite(p0) & np.isfinite(ref); C = np.full((len(THROUGH), 2, len(t)), np.nan, np.float32); F = np.zeros((len(THROUGH), 2, len(t)), np.int8); A = np.full((2, 2, len(t)), np.nan, np.float32)
    if ok.any():
        pad = np.vstack([x, np.full((90, 3), np.nan, x.dtype)]); W = np.stack([pad[b:b + FIRST + LAST + 6] for b in q[ok] + MARK]).astype(np.float32)
        for r, th in enumerate(THROUGH):
            for u, sd in enumerate((1., -1.)):
                f, lim, mins, a, b = fill(W, p0[ok], float(tick), sd, LAST, th, FIRST); C[r, u, ok] = f + sd * (p0[ok] / ref[ok] - 1) + np.where(lim, L.MAKER, L.TAKER + slip[t[ok], i]); F[r, u, ok] = np.where(lim, np.where(MARK + mins < 60, 1, 2), 3)
                if r == 0: A[0, u, ok], A[1, u, ok] = a, b
    return i, t, C, F, A
def make():
    global _S; t0 = time.time(); X, _ = K13.load(3); G = X["G"]; n, N = G["U"].shape; a0, b0 = (int(np.searchsorted(G["t"], pd.Timestamp(q))) for q in ("2025-01-01", "2026-12-01")); T0 = pd.Timestamp(G["t"][0]) - pd.Timedelta(hours=1); _S = (T0, a0, b0, (G["cost"] - L.TAKER).astype(np.float32)); C = np.full((len(THROUGH), 2, n, N), np.nan, np.float32); F = np.zeros((len(THROUGH), 2, n, N), np.int8); A = np.full((2, 2, n, N), np.nan, np.float32); J = [(s, i, str(m)) for m in pd.period_range("2024-12", "2026-11", freq="M") for i, s in enumerate(G["syms"])]
    with get_context("fork").Pool(int(os.environ.get("PROCS", 3))) as Q:
        for r in Q.imap_unordered(month, J, chunksize=20):
            if r is not None: i, t, c, f, a = r; C[:, :, t, i], F[:, :, t, i], A[:, :, t, i] = c, f, a
    old = K2.costs(3, MARK, FIRST)["cost"][0]; k = np.isfinite(C[0]) & np.isfinite(old); print("same as the test's own costs:", round(float((np.abs(C[0][k] - old[k]) < 1e-6).mean()), 5), "of", int(k.sum())); np.savez(OUT, C=C, F=F, A=A); print(round(time.time() - t0), "s")
def small(X, W, k, money, costs, part=None, seed=0, even=True):      # rounds/d1.small with orders filled in part: a share `part` of them gets only a random piece in the book; of the rest what is at least a smallest order goes at market (costs[2]), less than that is left undone
    G = X["G"]; cb, cs, mb, ms = costs; T = np.where((G["t"] >= pd.Timestamp("2025-01-01")) & (G["t"] < pd.Timestamp("2026-12-01")))[0]; N = W.shape[1]; lot = np.zeros(N); lot[G["btc"]], lot[G["eth"]] = .001, .01; q = np.zeros(N); out = []; g_ = np.random.default_rng(seed); left = []; num = []
    for t in T:
        px, mn = D1.Q.orders(G, t, lot); w = np.where(np.isfinite(G["pf"][t]), np.nan_to_num(W[t]), 0.); g = D1.pick(w, money, mn, lot > 0, k, q, 0.); d = g - q; grow = np.abs(g) > np.abs(q); same = (q != 0) & (np.sign(q) == np.sign(g)); far = np.abs(d) > .2 * np.abs(g)
        go = np.where(g == 0, q != 0, np.where(~same, True, far & (np.abs(d) >= np.where(grow, mn, mn)))); aim = np.where(grow & same & (np.abs(d) < mn), q + np.sign(g) * mn, g); new = np.where(go, np.where(lot > 0, np.sign(aim) * np.floor(np.abs(aim) / np.maximum(lot * px, 1e-9) + 1e-6) * lot * px, aim), q)
        if even and money <= 500: new = D1.fill(new, q, g, mn, go, same, .5, False, lot * px)
        e = new - q; num.append((e != 0).sum()); c = 0.
        if part:
            hit = (g_.random(N) < part) & (e != 0) & np.isfinite(mb[t]) & np.isfinite(ms[t]); u = g_.random(N); rest = np.where(hit, e * (1 - u), 0.); shut = (np.sign(new) != np.sign(q)) & (q != 0); market = hit & ((np.abs(rest) >= mn) | (new == 0)); undone = np.where(hit & ~market, rest, 0.); r_ = np.where(market, rest, 0.); new = new - undone; e = e - undone - r_; left.append(np.abs(undone).sum() / money); c = np.where(r_ > 0, r_ * mb[t], -r_ * ms[t]).sum()
        c += np.where(e > 0, e * cb[t], -e * cs[t]).sum(); pnl = (new * (G["r"][t] - G["pay"][t])).sum() - c; out.append(pnl / money); q = new * (1 + G["r"][t]) * (money / max(money + pnl, 1.))
    return pd.Series(out, G["t"][T]), np.array(num), float(np.mean(left)) if left else 0.
def cost(name):      # -> buying, selling, and the same at market after 15 minutes
    r, extra, miss, seed = CASES[name]; o = []
    for u, sg in ((0, -1.), (1, 1.)):
        c = _P[u] + (_C[r, u] - _C[0, u]) + sg * _pay * (_late(r, u).astype(float) - _late(0, u)); never = _P[u] + (_C[-1, u] - _C[0, u]) + sg * _pay * (_late(-1, u).astype(float) - _late(0, u)); c, never = (np.where(np.isfinite(x), x, _P[u]) for x in (c, never))
        if extra: c = c + np.where(_Z, extra[1], extra[0]) * 1e-4 * ((_F[r, u] == 1) | (_F[r, u] == 2))
        if miss: c = np.where(np.random.default_rng([seed, u]).random(c.shape) < miss, never, c)
        o += [(c, never)]
    return o[0][0], o[1][0], o[0][1], o[1][1]
def _late(r, u): return _F[r, u] >= 2
CASES = {"as the test has it": (0, None, 0., 0), "picked off: +1 bps, zone +3": (0, (1., 3.), 0., 0), "picked off: +2 bps, zone +5.5": (0, (2., 5.5), 0., 0), "picked off: +3 bps, zone +8": (0, (3., 8.), 0., 0), "10% more miss, by chance": (0, None, .1, 1), "20% more miss, by chance": (0, None, .2, 1), "20% more miss, other chance": (0, None, .2, 2), "filled only 5 bps through": (1, None, 0., 0), "filled only 10 bps through": (2, None, 0., 0), "filled only 20 bps through": (3, None, 0., 0), "none filled in the book": (4, None, 0., 0), "20% miss and +2/+5.5 bps": (0, (2., 5.5), .2, 1), "every order 3 bps dearer": (0, (3., 3.), 0., 0), "every order 5 bps dearer": (0, (5., 5.), 0., 0), "every order 8 bps dearer": (0, (8., 8.), 0., 0), "a quarter filled in part": (0, None, 0., 0), "half filled in part": (0, None, 0., 0)}
def account(j): l, n = j; h, k, left = small(_X, _W[l], K13.CAPS[l], 200., cost(n), {"a quarter filled in part": .25, "half filled in part": .5}.get(n), even=l != "Normal"); return l, n, h, k, left      # the app fills up each side by whole smallest orders at Max and above only
if __name__ == "__main__":
    t0 = time.time()
    if ARGS[0] == "make": make(); sys.exit()
    _X, _ = K13.load(3); G = _X["G"]; _W = pd.read_pickle(os.environ.get("HOLES_W", "/dev/shm/fr2_W.pkl")); z = np.load("/dev/shm/fr2_costs.npz"); _P = [z["b"].astype(float), z["s"].astype(float)]; _pay = G["pay"]; T = pd.DatetimeIndex(G["t"])
    use = np.max([np.abs(np.nan_to_num(w)).max(0) for w in _W.values()], 0) > 0; use[[G["btc"], G["eth"]]] = True; rows = np.where((T >= "2024-12-31") & (T < "2026-12-01"))[0]; rows = slice(rows[0], rows[-1] + 1); to = np.cumsum(use) - 1      # only the coins that are ever held, only the time that counts
    G = {k: (v[rows][:, use] if isinstance(v, np.ndarray) and v.ndim == 2 else v) for k, v in G.items()}; G.update(t=T[rows], n=len(T[rows]), syms=np.array(G["syms"])[use], btc=int(to[G["btc"]]), eth=int(to[G["eth"]])); T = T[rows]; _X = {"G": G}; _W = {k: np.nan_to_num(w[rows][:, use]) for k, w in _W.items()}; _P = [p[rows][:, use] for p in _P]; _pay = G["pay"]; _Z = FT.zone(G["syms"]); print(f"{int(use.sum())} coins, {len(T)} hours", flush=True)
    if ARGS[0] == "run":
        z = np.load(OUT); _C, _F, A = (z[k][:, :, rows][:, :, :, use] for k in "CFA"); w = (T >= "2025-01-01") & (T < "2026-12-01"); Q = np.nan_to_num(_W["Max"]); q = np.abs(np.diff(Q, axis=0, prepend=0.)) * w[:, None]; s = np.diff(Q, axis=0, prepend=0.) > 0; side = lambda x: np.where(s, x[0], x[1]); base = side(_F[0]); print("orders of Max, weighed by size (Jun-Nov 2026 behind):"); late = T >= "2026-06-01"
        for r, n in enumerate(NAMES): f = side(_F[r]); ok = (base > 0) & (q > 0); g = (f == 1) | (f == 2); c = np.nan_to_num(side(_C[r])); print(f"   {n:16s} filled in the book {(q * g * ok).sum() / (q * ok).sum():.0%} ({(q * g * ok)[late].sum() / (q * ok)[late].sum():.0%}), cost before Bybit's extras {(q * c * ok).sum() / (q * ok).sum() * 1e4:.2f} bps ({(q * c * ok)[late].sum() / (q * ok)[late].sum() * 1e4:.2f})")
        for k, n in enumerate(("at the end of the minute it was filled in", "five minutes later")):
            a = side(A[k]); ok = np.isfinite(a) & (q > 0); print(f"   how far the price stands beyond a filled order {n}: {(q * np.nan_to_num(a) * ok).sum() / (q * ok).sum() * 1e4:+.2f} bps, zone coins {(q * np.nan_to_num(a) * ok)[:, _Z].sum() / (q * ok)[:, _Z].sum() * 1e4:+.2f}, others {(q * np.nan_to_num(a) * ok)[:, ~_Z].sum() / (q * ok)[:, ~_Z].sum() * 1e4:+.2f}  (all of it is in the test)")
        few = [n for n in CASES if n in os.environ["ONLY"].split("|")] if os.environ.get("ONLY") else [n for n in CASES if n in ("as the test has it", "picked off: +2 bps, zone +5.5", "20% more miss, by chance", "filled only 10 bps through", "20% miss and +2/+5.5 bps", "half filled in part")]; J = [(l, n) for l in ARGS[1].split(",") for n in (CASES if l == "Max" and not os.environ.get("ONLY") else few)]
        with get_context("fork").Pool(int(os.environ.get("PROCS", 3))) as Q_:
            for l, n, h, k, left in Q_.imap(account, J): print(FT.tell(f"{l:8s}$200 {n}", h) + (f"; left undone {left:.1%} of the account" if left else ""), flush=True)
    if ARGS[0] == "orders":
        _C = None; J = [(l, m) for l in ("Max", "Extreme") for m in (200., 1000., 5000., 20000.)]
        def count(j): l, m = j; return l, m, small(_X, _W[l], K13.CAPS[l], m, (*_P, *_P))[1]
        with get_context("fork").Pool(int(os.environ.get("PROCS", 3))) as Q_:
            for l, m, k in Q_.imap(count, J): print(f"{l:8s}${m:<6.0f} orders an hour: usual {np.median(k):.0f}, mean {k.mean():.0f}, one hour in 20 over {np.percentile(k, 95):.0f}, most {k.max()}; sent in {np.percentile(k, 95) * .11:.0f} s, at most {k.max() * .11:.0f} s", flush=True)
    print(round(time.time() - t0), "s")
