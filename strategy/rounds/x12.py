# twelfth test: how to place the orders, chosen on 2021-07..2023-12 only. usage: x12.py trades | grid | ...
import os, sys, numpy as np, pandas as pd, limits as L, engine2 as E2, second_trade as ST
A, B = "2021-07-01", "2024-01-01"
def world():
    from rounds.v7 import mixed
    G = ST.grid(B); bk = ST.book(G); e = np.load(f"{E2.D}/relearn_{B}.npz", allow_pickle=True); return G, ST.app(G, bk, E2.onto(G, {k: e[k] for k in ("ti", "ci", "syms")}, mixed()))[0]
def save():
    G, W = world(); tr = L.trades(G, W, A, B); w = L.windows(G, tr); s = G["slip"][tr["t"], tr["i"]]; np.savez(f"{E2.D}/x12.npz", W=W.astype(np.float32), slip=s, adv=G["adv"][tr["t"], tr["i"]], day=np.asarray(G["t"][tr["t"]].values.astype("datetime64[D]")), hour=np.asarray(G["t"][tr["t"]].hour), syms=G["syms"], **tr, **w); q = np.abs(tr["q"]); print("trades", len(q), "a day", round(len(q) / 914, 1), "turnover a day", round(q.sum() / 914, 3), "| average slippage assumed", round((q * s).sum() / q.sum() * 1e4, 2), "bps | tick, share of the price: middle", round(float(np.nanmedian(w["tick"] / w["p0"])) * 1e4, 2), "bps, 90%", round(float(np.nanquantile(w["tick"] / w["p0"], .9)) * 1e4, 2))
class V:      # stands in for the grid where only the trades' own slippage is needed
    def __init__(s, z): s.z = z
def load(): z = np.load(f"{E2.D}/x12.npz", allow_pickle=True); return {k: z[k] for k in z.files}
def cost(z, off=0., every=1, last=30, through=0., slip=1.):
    c, lim, mins = L.fill(z["X"], z["p0"], z["tick"], np.sign(z["q"]), off, every, last, through); return c + np.where(lim, L.MAKER, L.TAKER + slip * z["slip"]), lim, mins, c
def line(tag, z, r, slip=1.):
    q = np.abs(z["q"]); a = q / q.sum(); base = L.TAKER + slip * z["slip"]; c, lim, mins, p = r; y = z["day"].astype("datetime64[Y]").astype(int) + 1970; t = q.sum() / 914 * 30.44; sv = [((base - c) * q)[y == k].sum() / q[y == k].sum() * 1e4 for k in (2021, 2022, 2023)]; print(f"{tag:46s} pays {(a * c).sum() * 1e4:5.2f} bps instead of {(a * base).sum() * 1e4:5.2f} (saves {' '.join(f'{x:+.1f}' for x in sv)} by year) = {((base - c) * a).sum() * t:+.2%} a month | limit fills {(a * lim).sum():.0%}, after {(a * mins * lim).sum() / (a * lim).sum():.0f} min; price {(a * p).sum() * 1e4:+.2f} bps: filled {(a * p * lim).sum() / (a * lim).sum() * 1e4:+.2f}, at market {(a * p * ~lim).sum() / max((a * ~lim).sum(), 1e-9) * 1e4:+.2f}", flush=True)
if __name__ == "__main__":
    if sys.argv[1] == "trades": save()
    if sys.argv[1] == "grid":
        z = load()
        for last in (5, 15, 30, 60, 120, 238):
            for every in (1, 5, 15, 300):
                if every < last or every == 300: line(f"until {last} min, moved every {every if every < 300 else 'never'}", z, cost(z, 0., every, last))
    if sys.argv[1] == "strict":      # what if an order needs the price to go further through it, and if market orders slip less
        z = load(); print("market orders slip as assumed")
        for th in (0., 2e-4, 5e-4, 1e-3): line(f"  15 min, every 1, price {th * 1e4:.0f} bps through", z, cost(z, 0., 1, 15, th)); line(f"  30 min, every 5, price {th * 1e4:.0f} bps through", z, cost(z, 0., 5, 30, th))
        print("market orders slip half as much")
        for th in (0., 2e-4, 5e-4, 1e-3): line(f"  15 min, every 1, price {th * 1e4:.0f} bps through", z, cost(z, 0., 1, 15, th, .5), .5)
        print("further from the price")
        for off in (2e-4, 5e-4, 1e-3, 2e-3): line(f"  15 min, every 1, order {off * 1e4:.0f} bps away", z, cost(z, off, 1, 15)); line(f"  60 min, every 15, order {off * 1e4:.0f} bps away", z, cost(z, off, 15, 60))
    if sys.argv[1] == "parts":      # who pays what: by liquidity, tick, hour, side; and how sure the average is
        z = load(); r = cost(z, 0., 1, 15); c = r[0]; q = np.abs(z["q"]); base = L.TAKER + z["slip"]; tk = z["tick"] / z["p0"]
        def cut(n, k): print(f"   {n:32s} {q[k].sum() / q.sum():4.0%} of the trading: market {(base * q)[k].sum() / q[k].sum() * 1e4:5.1f} bps, limit {(c * q)[k].sum() / q[k].sum() * 1e4:5.1f} (price {(r[3] * q)[k].sum() / q[k].sum() * 1e4:+.1f}, limit fills {(r[1] * q)[k].sum() / q[k].sum():.0%})")
        for a, b in ((0, 2e7), (2e7, 5e7), (5e7, 2e8), (2e8, 1e9), (1e9, 1e13)): cut(f"turnover ${a / 1e6:.0f}M to ${b / 1e6:.0f}M a day", (z["adv"] >= a) & (z["adv"] < b))
        for a, b in ((0, 5e-5), (5e-5, 1e-4), (1e-4, 2e-4), (2e-4, 5e-4), (5e-4, 1)): cut(f"tick {a * 1e4:.1f} to {b * 1e4:.1f} bps", (tk >= a) & (tk < b))
        for h in range(0, 24, 4): cut(f"{h:02d}:00 UTC", z["hour"] == h)
        cut("bought", z["q"] > 0); cut("sold", z["q"] < 0); s = ((base - c) * q); d = pd.Series(s, pd.DatetimeIndex(z["day"])).groupby(level=0).sum().reindex(pd.date_range(A, "2023-12-31"), fill_value=0.); rg = np.random.default_rng(0); n = len(d); k = rg.integers(0, n, (4000, n // 20 + 1)); bt = d.values[((k[:, :, None] + np.arange(20)) % n).reshape(4000, -1)[:, :n]].mean(1) * 30.44; print(f"   saving a month {d.mean() * 30.44:+.2%}, 95% between {np.quantile(bt, .025):+.2%} and {np.quantile(bt, .975):+.2%}; months with a saving {np.mean(d.groupby(d.index.strftime('%Y-%m')).sum() > 0):.0%}")
