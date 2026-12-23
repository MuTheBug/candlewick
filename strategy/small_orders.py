"""Part C of PROTOCOL7.md: how a small account should round a book whose orders are too small. Judged first by how closely it follows the full book (tracking error), then by return.
usage: small_orders.py MONEY ..."""
import sys, numpy as np, pandas as pd, overlay as O, dev3 as D, engine as E, trades as Tr
def pick(w, eq, mn, how, x, big, up=0.):      # target weights -> dollar targets a small account can hold. big: BTC and ETH; up: a coin sold short may be one smallest order while that is at most this share of the account
    t = w * eq; a = np.abs(t); lim = np.where((w > 0) | big, .25, np.maximum(.05, np.minimum(up, mn / eq))) * eq      # rounding up never goes past the strategy's own limits (but for `up`)
    if how == "skip": return np.where(a >= mn, t, 0)
    if how == "round": return np.where(a >= mn, t, np.where(a >= x * mn, np.sign(t) * mn, 0))          # up to the smallest order when close to it
    out = np.where(a >= mn, t, 0.)                                                                    # "pool": what is too small on each side goes to the largest of them, one smallest order each
    for s in (1, -1):
        k = np.where((np.sign(t) == s) & (a < mn) & (a >= x * mn) & (mn <= lim * 1.001))[0]; k = k[np.argsort(-a[k])]; left = a[(np.sign(t) == s) & (a < mn)].sum()
        for i in k:
            if left < mn[i] * .5: break
            out[i] = s * mn[i]; left -= mn[i]
    return out
def run(P, W, m, money, how="skip", x=0., fee=5.5e-4, min_order=5., band=.2, fixed=True, hold=True):   # fixed: the account is always `money`, so every year is judged at this size
    r, f, slip, px = P["r"], P["fund"], P["slip"], P["exec"]; N = W.shape[1]; q = np.zeros(N); out = []; held = []; lot = np.zeros(N); lot[P["btc"]], lot[P["eth"]] = .001, .01; eq = money
    for t in np.where(m)[0]:
        w = np.where(P["tradable"][t], np.nan_to_num(W[t]), 0.); p = np.nan_to_num(px[t]); mn = np.maximum(min_order, lot * p); g = pick(w, eq, mn, how, x, lot > 0); d = g - q
        if how != "skip" and hold: keep = (g == 0) & (q != 0) & (np.sign(w) == np.sign(q)) & (np.abs(w) * eq >= .25 * mn) & (np.abs(q) <= 1.5 * mn); g = np.where(keep, q, g); d = g - q   # no daily in and out at the edge
        go = np.where(g == 0, q != 0, np.where((q == 0) | (np.sign(q) != np.sign(g)), True, (np.abs(d) >= mn) & (np.abs(d) > band * np.abs(g))))
        new = np.where(go, np.where(lot > 0, np.sign(g) * np.floor(np.abs(g) / np.maximum(lot * p, 1e-9) + 1e-6) * lot * p, g), q)
        c = (np.abs(new - q) * (fee + slip[t])).sum(); pnl = (new * (r[t] - f[t])).sum() - c; out.append(pnl / eq); held.append((new != 0).sum())
        if fixed: q = new * (1 + r[t]) * eq / max(eq + pnl, 1.)
        else: q = new * (1 + r[t]); eq += pnl
        if eq < 10: break
    return np.array(out), np.mean(held)
if __name__ == "__main__":
    O.init(None); P, W, d = D.P, O.G["W"], pd.date_range("2020-01-02", periods=len(D.P["dates"])); S2 = (("2020-07-01", "2025-01-01"), ("2025-01-01", "2026-12-01"))
    big = {s: run(P, W, (d >= s[0]) & (d < s[1]), 1e5)[0] for s in S2}
    print("$100,000           ", " | ".join(Tr.fmt(Tr.rep(big[s], d[(d >= s[0]) & (d < s[1])], *s)) for s in S2))
    for money in map(float, sys.argv[1:]):
        for how, x, hold in (("skip", 0, True), ("pool", .5, False), ("pool", .25, False), ("pool", 0., False)):
            o = []
            for s in S2: m = (d >= s[0]) & (d < s[1]); y, h = run(P, W, m, money, how, x, hold=hold); o.append(f"off by {(y - big[s]).std() * 365 ** .5:.1%} a year, {Tr.fmt(Tr.rep(y, d[m], *s))} ({h:.0f} coins)")
            print(f"${money:<6,.0f} {how:5s} {x:4.2f} {'' if hold else 'free':5s}", " | ".join(o), flush=True)
