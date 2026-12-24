# fifteenth search, for the app: small accounts with the hourly engine. Bybit's smallest order is 5 USDT (BTC .001, ETH .01), so an account of 50 or 100 dollars cannot hold the hedge in BTC and ETH, nor small shorts, and bets on rising prices. Ways to keep the book even, chosen on 2021-07..2024-12; 2025-26 only to tell the user what to expect.
# usage: UNI=all z63.py choose HOW,HOW,... MONEY ... | UNI=all DATA=data/new z63.py test HOW,... MONEY ... | ... grow HOW,... MONEY ... (the profits stay in) | z63.py daily HOW,... MONEY ... (the daily book alone, market orders)
#        UNI=all DATA=data/new z63.py vector > ../tests/small_vector.inc (what the C++ must give for real books)      HOW: now | drop | add | both (taken, for the app: flow.cpp evenSides)
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, small_orders as SO, limits as L, rounds.z33 as Z, rounds.z36 as Y, rounds.z41 as T
pool = SO.pick
def pick(w, eq, mn, big, how, x0=.25, up=.1):      # small_orders.pick, then the two sides made even again: their difference as in the whole book
    out = pool(w, eq, mn, "pool", x0, big, up)
    if how == "now": return out
    t = w * eq; a = np.abs(t); lim = np.where((w > 0) | big, .25, np.maximum(.05, np.minimum(up, mn / eq))) * eq; gap = t.sum() - out.sum()
    if how in ("add", "both"):      # one smallest order more on the side that is short of its share, the largest that were left out first
        s = np.sign(gap); k = np.where((np.sign(t) == s) & (out == 0) & (mn <= lim * 1.001))[0]
        for i in k[np.argsort(-a[k])]:
            if abs(gap) < .5 * mn[i] or a[i] < .05 * mn[i]: break
            out[i] = s * mn[i]; gap -= s * mn[i]
    if how in ("drop", "both"):      # the smallest on the side that has too much go
        s = -np.sign(gap); k = np.where((np.sign(out) == s) & (np.abs(out) <= mn * 1.001))[0]
        for i in k[np.argsort(a[k])]:
            if abs(gap) < .5 * mn[i]: break
            gap += out[i]; out[i] = 0.
    return out
def orders(G, t, lot, least=5.1): p = np.nan_to_num(G["pf"][t]); return p, np.maximum(least, np.where(lot > 0, np.ceil(least / np.maximum(lot * p, 1e-9)) * lot * p, 0))      # what Bybit takes, in USDT
def small(G, W, cb, cs, money, a, b, how, band=.2, least=5.1, grow=False):      # as limits.small
    t4 = np.where((G["t"] >= a) & (G["t"] < b))[0]; N = W.shape[1]; lot = np.zeros(N); lot[G["btc"]], lot[G["eth"]] = .001, .01; first = money; q = np.zeros(N); out = []; held = 0; num = 0; nets = []
    for t in t4:
        p, mn = orders(G, t, lot, least); w = np.where(np.isfinite(G["pf"][t]), np.nan_to_num(W[t]), 0.); g = pick(w, money, mn, lot > 0, how); d = g - q; go = np.where(g == 0, q != 0, np.where((q == 0) | (np.sign(q) != np.sign(g)), True, (np.abs(d) >= mn) & (np.abs(d) > band * np.abs(g))))
        new = np.where(go, np.where(lot > 0, np.sign(g) * np.floor(np.abs(g) / np.maximum(lot * p, 1e-9) + 1e-6) * lot * p, g), q); e = new - q; c = np.where(e > 0, e * cb[t], -e * cs[t]).sum(); num += (e != 0).sum(); nets.append(new.sum() / money - w.sum())
        pnl = (new * (G["r"][t] - G["pay"][t])).sum() - c; out.append(pnl / money); held += (new != 0).sum(); q = new * (1 + G["r"][t]) * (1. if grow else money / max(money + pnl, 1.)); money += pnl * grow
        if money < 10: print("broke", G["t"][t]); break
    d = (1 + pd.Series(out, G["t"][t4[:len(out)]])).resample("D").prod() - 1; return d, held / len(t4), num / len(t4), np.mean(np.abs(nets))
if __name__ == "__main__":
    t0 = time.time(); test = sys.argv[1] in ("test", "days", "grow", "vector")
    if sys.argv[1] == "vector":
        X = Z.load(3); G = X["G"]; W = np.nan_to_num(Y.trade(X, Z.forecast(X, T.FROZEN["mix"]), **T.FROZEN["set"])); N = W.shape[1]; lot = np.zeros(N); lot[G["btc"]], lot[G["eth"]] = .001, .01; names = ["BTC", "ETH"]
        print("// made by strategy/rounds/z63.py: real books, and what accounts of 60, 100 and 200 USDT hold of them (share of the account)\nstruct SmallBook { int coin; double price, want, at60, at100, at200; };")
        for n, day in enumerate(("2025-06-17 05:00", "2026-03-10 14:00")):
            t = int(np.searchsorted(G["t"], pd.Timestamp(day))); p, mn = orders(G, t, lot); w = np.where(np.isfinite(G["pf"][t]), np.nan_to_num(W[t]), 0.); g = [pick(w, m, mn, lot > 0, "both") / m for m in (60., 100., 200.)]
            print(f"inline constexpr SmallBook kSmallBook{n}[] = {{" + "".join(f"{', ' if j else ''}{{{0 if i == G['btc'] else 1 if i == G['eth'] else j + 2}, {p[i]:.10g}, {w[i]:.10g}, {g[0][i]:.10g}, {g[1][i]:.10g}, {g[2][i]:.10g}}}" for j, i in enumerate(np.where(w != 0)[0])) + "};")
        sys.exit()
    hows = sys.argv[2].split(","); money = [float(x) for x in sys.argv[3:]]; R = {}
    if sys.argv[1] == "daily":
        import overlay as O, dev3 as D, trades as Tr
        O.init(None); P, W, d = D.P, O.G["W"], pd.date_range("2020-01-02", periods=len(D.P["dates"]))
        for m in money:
            for h in hows:
                SO.pick = lambda w, eq, mn, how, x, big, up=0.: pick(w, eq, mn, big, h)
                for s in (("2020-07-01", "2025-01-01"), ("2025-01-01", "2026-12-01")): k = (d >= s[0]) & (d < s[1]); y, held = SO.run(P, W, k, m, "pool", .25, hold=False); print(f"${m:<6,.0f}{h:5s} {s[0][:4]}", Tr.fmt(Tr.rep(y, d[k], *s)), f"({held:.0f} coins)", flush=True)
        sys.exit()
    for k in (3,) if test else (1, 2):
        X = Z.load(k); G = X["G"]; W = np.nan_to_num(Y.trade(X, Z.forecast(X, T.FROZEN["mix"]), **T.FROZEN["set"])); last = "2026-12-01" if test else X["B"]
        for m in money:
            for h in hows: d, held, num, net = small(G, W, *X["P"]["2 bps through" if "x" in h else "limit"], m, X["A"], last, h.strip("x"), grow=sys.argv[1] == "grow"); u = Z.stats(d); sys.argv[1] == "days" and print(m, h, (d.sort_values()[:6] * 100).round(1).to_dict()); R.setdefault((m, h), []).append(f"{u[0]:+.1%} Sharpe {u[1]:.2f} fall {u[2]:.0%} worst month {u[3]:+.0%} worst day {d.min():.0%} ({held:.0f} coins, {num:.0f} an hour, off balance {net:.2f}), months " + " ".join(f"{v * 100:.1f}" for v in (1 + d).groupby(d.index.strftime("%Y-%m")).prod() - 1) + (f" ${m:,.0f} became ${m * (1 + d).prod():,.0f}" if sys.argv[1] == "grow" else ""))
    for (m, h), o in R.items(): print(f"${m:<6,.0f}{h:5s}", " | ".join(o), flush=True)
    print(round(time.time() - t0), "s")
