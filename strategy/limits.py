"""Twelfth test: what the app's trades cost when bought and sold with limit orders. A trade is (row t, coin, size as a share of the account, + bought, - sold); its window is the 240 minutes from the hour the decision was made at.
trades(G, W) -> the app's trades;  windows(G, tr) -> their minutes;  fill(w, side, ...) -> price paid against the price two minutes after the decision (+ worse), was it a limit fill, after how many minutes;  sim(G, W, ...) -> profit with separate costs for buying and selling"""
import os, numpy as np, pandas as pd, numba as nb, engine2 as E2
HOME = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data"); MAKER, TAKER = 2e-4, 5.5e-4
@nb.njit(cache=True)
def _run(W, r, pay, cb, cs, band, trade):      # as engine2._sim, with a cost for buying and one for selling; also returns what was traded
    T, N = W.shape; cur = np.zeros(N); net = np.zeros(T); Q = np.zeros((T, N), np.float32); cost = np.zeros(T)
    for t in range(T):
        g = 0.; k = 0.
        for i in range(N):
            x = W[t, i]; n = cur[i]
            if trade[t] and (abs(x - n) > band * max(abs(x), 1e-9) or x == 0 or (x > 0) != (n > 0)): n = x
            q = n - cur[i]; Q[t, i] = q; k += q * cb[t, i] if q > 0 else -q * cs[t, i]; g += n * (r[t, i] - pay[t, i]); cur[i] = n
        net[t] = g - k; cost[t] = k; e = max(1 + net[t], .05)
        for i in range(N): cur[i] *= (1 + r[t, i]) / e
    return net, cost, Q
def run(G, W, cb, cs=None, band=.2, step=4): return _run(np.nan_to_num(W), G["r"], G["pay"], cb, cb if cs is None else cs, band, (np.arange(G["n"]) + 1) % step == 0)
def trades(G, W, a, b, least=1e-5): Q = run(G, W, G["cost"])[2]; Q[(G["t"] < a) | (G["t"] >= b)] = 0; t, i = np.nonzero(np.abs(Q) > least); return {"t": t, "i": i, "q": Q[t, i].astype(float)}
def windows(G, tr):      # high, low, close of the 240 minutes, the last price before the order (two minutes in), the tick
    t, i = tr["t"], tr["i"]; n = len(t); X = np.full((n, 240, 3), np.nan, np.float32); tick = np.full(n, np.nan); p0 = G["pf"][t, i].copy(); at = pd.DatetimeIndex(G["t"][t]) ; m = at.strftime("%Y-%m").values; d = ((at.day - 1) * 6 + at.hour // 4).values; key = pd.Series(np.arange(n)).groupby([G["syms"][i], m]).indices; miss = 0
    for (s, mo), k in key.items():
        f = f"{HOME}/lim/{s}_{mo}.npz"
        if not os.path.exists(f): miss += len(k); continue
        z = np.load(f); X[k] = z["x"][d[k]]; tick[k] = z["tick"]
    c = X[:, 1, 2]; print("trades", n, "without minutes", miss, "| price two minutes in the same as the simulator's:", round(float(np.mean(np.abs(c / p0 - 1)[np.isfinite(c)] < 1e-6)), 5)); return {"X": X, "p0": p0, "tick": tick}
@nb.njit(cache=True)
def fill(X, p0, tick, side, off, every, last, through, first=2):      # side: +1 buy, -1 sell. off: how far from the last price (share of it), at least a tick. every: minutes between moves of the order. last: minutes until the rest goes at market. through: how far beyond the order the price must go (share), at least a tick
    n = len(p0); cost = np.zeros(n); lim = np.zeros(n, np.bool_); mins = np.zeros(n, np.int64)
    for k in range(n):
        s = side[k]; p = p0[k]; tk = tick[k] if tick[k] == tick[k] else p * 1e-4; d = max(off * p, tk); P = p - s * d; P = np.floor(P / tk + 1e-6) * tk if s > 0 else np.ceil(P / tk - 1e-6) * tk; done = False
        for m in range(first, min(first + last, 240)):
            j = 1 if s > 0 else 0; x = X[k, m, j]; g = max(tk * .999, through * P)
            if x == x and (P - x) * s >= g: cost[k] = s * (P / p0[k] - 1); lim[k] = True; mins[k] = m - first + 1; done = True; break
            c = X[k, m, 2]
            if c == c: p = c
            if (m - first + 1) % every == 0: d = max(off * p, tk); P = p - s * d; P = np.floor(P / tk + 1e-6) * tk if s > 0 else np.ceil(P / tk - 1e-6) * tk
        if not done: cost[k] = s * (p / p0[k] - 1); mins[k] = last
    return cost, lim, mins
def paid(G, tr, w, off=0., every=1, last=30, through=0., slip=1.):      # all costs of each trade: price against the reference, fees, slippage where it went at market
    c, lim, mins = fill(w["X"], w["p0"], w["tick"], np.sign(tr["q"]), off, every, last, through); return c + np.where(lim, MAKER, TAKER + slip * G["slip"][tr["t"], tr["i"]]), lim, mins, c
def matrix(G, a, b, rules, slip=1., hours=(0,), first=2):      # cost of buying and of selling each coin at each decision, for each rule (off, every, last, through): [n, coins] arrays; where there are no minutes, the market's cost. hours: which of the four hours of a window are decided on; first: minutes from the decision to the order
    at = {s: i for i, s in enumerate(G["syms"])}; mk = TAKER + slip * G["slip"].astype(float); O = [(mk.copy(), mk.copy()) for _ in rules]; lo, hi = np.searchsorted(G["t"], pd.Timestamp(a)), np.searchsorted(G["t"], pd.Timestamp(b)); T0 = E2.T0
    for m in [str(p) for p in pd.period_range(a, pd.Timestamp(b) - pd.Timedelta(days=1), freq="M")]:
        h0 = int((pd.Timestamp(m + "-01") - T0).total_seconds() // 3600) - 1      # the row decided at 00:00 of the first day
        for s, i in at.items():
            f = f"{HOME}/lim/{s}_{m}.npz"
            if not os.path.exists(f): continue
            z = np.load(f); X = z["x"]; tick = float(z["tick"]); any_ = np.isfinite(X[:, :, 2]).any(1)
            for h in hours:
                t = h0 + 4 * np.arange(len(X)) + h; k = (t >= lo) & (t < min(hi, G["n"])) & any_; t = t[k]
                if not len(t): continue
                k2 = np.isfinite(G["pf"][t, i]); t = t[k2]; x = X[k][k2]; p0 = G["pf"][t, i] if first == 2 else np.where(np.isfinite(x[:, 60 * h + first - 1, 2]), x[:, 60 * h + first - 1, 2], G["pf"][t, i]).astype(float); ref = p0 / G["pf"][t, i] - 1; tk = np.full(len(t), tick); sl = slip * G["slip"][t, i]
                for (off, every, last, th), (cb, cs) in zip(rules, O):
                    for s_, c_ in ((1., cb), (-1., cs)): c, lim, _ = fill(x, p0, tk, np.full(len(t), s_), off, every, last, th, 60 * h + first); c_[t, i] = c + s_ * ref + np.where(lim, MAKER, TAKER + sl)
    return O
RULE = {"now": dict(least=5.1, x0=.5, up=0., whole=100.), "mended": dict(least=5.1, x0=.25, up=.1, whole=0.)}      # how the app (0.23.0) rounds what is too small, and the mended way: a coin sold short may be one smallest order up to 10% of the account, from a quarter of an order on, at any size
def small(G, W, cb, cs, money, a, b, band=.2, least=5., x0=.5, up=0., whole=0., step=4, first=0):      # an account that stays at `money`: Bybit's smallest order (5 USDT; BTC .001, ETH .01), what is too small rounded as the app does it (small_orders.py, "pool"); decided `first` hours after each full `step`; returns daily profit and the coins held
    import small_orders as SO
    t4 = np.where((G["t"] >= a) & (G["t"] < b) & ((np.arange(G["n"]) + 1) % step == first))[0]; N = W.shape[1]; lot = np.zeros(N); lot[G["btc"]], lot[G["eth"]] = .001, .01; q = np.zeros(N); out = []; held = 0; turn = 0.; num = 0
    for t in t4:
        p = np.nan_to_num(G["pf"][t]); w = np.where(np.isfinite(G["pf"][t]), np.nan_to_num(W[t]), 0.); mn = np.maximum(least, lot * p); g = SO.pick(w, money, mn, "pool" if money >= whole else "skip", x0, lot > 0, up); d = g - q; go = np.where(g == 0, q != 0, np.where((q == 0) | (np.sign(q) != np.sign(g)), True, (np.abs(d) >= mn) & (np.abs(d) > band * np.abs(g)))); new = np.where(go, np.where(lot > 0, np.sign(g) * np.floor(np.abs(g) / np.maximum(lot * p, 1e-9) + 1e-6) * lot * p, g), q); e = new - q; c = np.where(e > 0, e * cb[t], -e * cs[t]).sum(); num += (e != 0).sum(); turn += np.abs(e).sum() / money
        x = np.prod(1 + G["r"][t:t + step], 0) - 1; pnl = (new * (x - G["pay"][t:t + step].sum(0))).sum() - c; out.append(pnl / money); held += (new != 0).sum(); q = new * (1 + x) * money / max(money + pnl, 1.)
    d = (1 + pd.Series(out, G["t"][t4])).resample("D").prod() - 1; return d, held / len(t4), turn / len(d), num / len(t4)
def grow(G, W, cb, cs, money, a, b, band=.2, least=5., x0=.5, up=0., whole=0.):      # as small(), but the profits stay in: what the account is worth after each decision
    import small_orders as SO
    t0 = G["t"]; N = W.shape[1]; lot = np.zeros(N); lot[G["btc"]], lot[G["eth"]] = .001, .01; eq = money; q = np.zeros(N); out = {}
    for t in np.where((t0 >= a) & (t0 < b) & ((np.arange(G["n"]) + 1) % 4 == 0))[0]:
        p = np.nan_to_num(G["pf"][t]); w = np.where(np.isfinite(G["pf"][t]), np.nan_to_num(W[t]), 0.); mn = np.maximum(least, lot * p); g = SO.pick(w, eq, mn, "pool" if eq >= whole else "skip", x0, lot > 0, up); d = g - q; go = np.where(g == 0, q != 0, np.where((q == 0) | (np.sign(q) != np.sign(g)), True, (np.abs(d) >= mn) & (np.abs(d) > band * np.abs(g)))); new = np.where(go, np.where(lot > 0, np.sign(g) * np.floor(np.abs(g) / np.maximum(lot * p, 1e-9) + 1e-6) * lot * p, g), q); e = new - q
        x = np.prod(1 + G["r"][t:t + 4], 0) - 1; eq += (new * (x - G["pay"][t:t + 4].sum(0))).sum() - np.where(e > 0, e * cb[t], -e * cs[t]).sum(); q = new * (1 + x); out[t0[t]] = eq
        if eq < 10: break
    return pd.Series(out)
