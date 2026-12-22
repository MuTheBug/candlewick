# tenth search, after the test: is the result real? A second simulation written apart from the first (raw hourly closes, marked every hour, funding at its own stamps), other fill times, inputs cut in the middle of the test, and where the profit came from
import os, sys, numpy as np, pandas as pd
os.environ["END"], os.environ["FIRST"] = "2026-12-02", "2024-01-01"
import relearn as RL, old as O, engine as E, rounds.v3 as V3, rounds.v4 as V4, rounds.v8 as V8
from rounds.v5 import data
from rounds.v7 import mixed, MIX
A, B = pd.Timestamp("2024-01-01"), pd.Timestamp("2026-12-01"); f1 = lambda d: f"SR {O.sr(d):.2f} {(1 + d).prod() ** (30.4375 / len(d)) - 1:+.1%}/mo fall {(np.cumprod(1 + d.values) / np.maximum.accumulate(np.r_[1, np.cumprod(1 + d.values)])[1:] - 1).min():.0%}"
def weights():
    f = f"{E.D}/v10_w.npz"
    if os.path.exists(f): z = np.load(f); return z["mix"], z["eng"], z["bk"]
    Z = data(V8.END); Z.pop("X"); G = V3.G; eng = V4.run(mixed(MIX, "v8"), Z, 1.5, 0.); bk = V8.bookgrid(G); mix = V4.M.vt(G, .5 * bk + .5 * eng, .4, max_gross=3., max_w=.25, max_short=.05); np.savez_compressed(f, mix=mix, eng=eng, bk=bk); return mix, eng, bk
def second(W, G, late=1, mult=1., band=.2):      # positions in dollars, hour by hour; an order fills at the close `late` hours after the decision; a coin that stops trading is closed at its last price
    n = 60624; sy = list(np.load(f"{E.D}/panel.npz", allow_pickle=True)["syms"]); col = [sy.index(s) for s in G["syms"]]; C = np.load(f"{E.D}/h_c.npy", mmap_mode="r"); F = np.load(f"{E.D}/h_fund.npy", mmap_mode="r"); h0 = int((A - pd.Timestamp("2020-01-01")).total_seconds() // 3600) - 1; c = np.array(C[h0 - 200:n][:, col], np.float64); fd = np.nan_to_num(np.array(F[h0 - 200:n][:, col], np.float64)); last = pd.DataFrame(c).ffill().values
    cash, q, eq0, out, pend = 1., np.zeros(len(col)), 1., [], {}; adv = G["adv"]; cost = lambda g: (5.5e-4 + np.clip(3e-4 * np.sqrt(1e8 / np.maximum(adv[g], 1e4)), 1e-4, 50e-4)) * mult
    for h in range(h0, n):      # h: index of the hour just closed; clock = h + 1 hours since 2020
        i = h - h0 + 200; p = last[i]; cash -= np.nansum(q * p * fd[i]) if h > h0 else 0.; eq = cash + np.nansum(q * p)
        if (h + 1) % 24 == 0: out.append((pd.Timestamp("2020-01-01") + pd.Timedelta(hours=h + 1 - 24), eq))
        if (h + 1) % 4 == 0: pend[h + late] = (h + 1) // 4 - 1
        if h in pend:
            g = pend.pop(h); ok = np.isfinite(c[i]); w = np.where(ok, np.nan_to_num(W[g]), 0.); cur = np.nan_to_num(q * p) / eq; d = w - cur; go = np.where(w == 0, cur != 0, (cur == 0) | (np.sign(cur) != np.sign(w)) | (np.abs(d) > band * np.abs(w))); d = np.where(go, d, 0.); cash -= eq * (np.abs(d) * cost(g)).sum() + eq * d.sum(); q = q + np.where(go, np.nan_to_num(eq * d / p), 0.); q[(w == 0) & go] = 0.
    s = pd.Series(dict(out)); return (s / s.shift(1).fillna(1.) - 1)[A:"2026-11-30"]
if __name__ == "__main__":
    G = V3.grid("2026-12-01"); mix, eng, bk = weights(); k = (G["t"] >= A) & (G["t"] < B)
    if sys.argv[1] == "sim":
        a = (1 + pd.Series(V4.M.sim(G, mix)["net"], G["t"])).resample("D", closed="left").prod() - 1; a = a[A:"2026-11-30"]; print("first simulation :", f1(a)); b = second(mix, G); j = a.index.intersection(b.index)
        for sh in (0, 1): print(f"second simulation: {f1(b)} | correlation of the days, shifted by {sh}: {np.corrcoef(a.values[: len(a) - sh], b.reindex(a.index).fillna(0).values[sh:])[0, 1]:.4f}")
        print("second, engine alone:", f1(second(eng, G)), "| app's book:", f1(second(bk, G)))
    elif sys.argv[1] == "late":
        for d in map(int, sys.argv[2:]): print(f"filled {d} h after the decision: half and half {f1(second(mix, G, d))} | engine alone {f1(second(eng, G, d))}", flush=True)
    elif sys.argv[1] == "cut":
        T = G["T"]; keep = {q: G[q] if isinstance(G[q], np.ndarray) else G[q].values for q in ("vol", "beta", "adv", "slip", "c", "r")}; sy = list(G["syms"]); g2 = V3.grid("2025-06-01"); n = g2["T"]; ix = [sy.index(s) for s in g2["syms"]]
        for q, v in keep.items(): x = g2[q] if isinstance(g2[q], np.ndarray) else g2[q].values; m = n - 60 if q == "r" else n; d = np.abs(np.nan_to_num(v[:m][:, ix], nan=-9.) - np.nan_to_num(x[:m], nan=-9.)); print(f"grid cut at 2025-06-01, {q}: largest difference {d.max():.2g}, rows that differ {int((d.max(1) > 1e-6).sum())}")
    else:
        for nm, w in (("half and half", mix), ("engine alone", eng)):
            s = V4.M.sim(G, w); H, r, pay, c = s["W"], G["r"], G["pay"], V4.M.FEE + G["slip"]; cur = np.vstack([np.zeros((1, H.shape[1])), H[:-1] * (1 + r[:-1]) / (1 + s["net"][:-1])[:, None]]); pnl = (H * (r - pay) - np.abs(H - cur) * c)[k]; tot = pnl.sum(); yrs = k.sum() / 6 / 365; d = (1 + pd.Series(s["net"], G["t"])).resample("D", closed="left").prod() - 1; d = d[A:"2026-11-30"]; rk = pd.DataFrame(np.where(np.abs(H[k]) > 0, G["adv"][k], np.nan)).rank(axis=1, ascending=False).values
            print(f"== {nm}: {f1(d)}; profit a year {tot / yrs:+.0%} of the account: price {(H * r)[k].sum() / yrs:+.0%}, funding {-(H * pay)[k].sum() / yrs:+.0%}, costs {-(np.abs(H - cur) * c)[k].sum() / yrs:.0%}; traded {s['turn'][k].mean() * 6:.2f} a day; {(np.abs(H[k]) > 1e-4).sum(1).mean():.0f} coins, gross {np.abs(H[k]).sum(1).mean():.2f}, net {H[k].sum(1).mean():+.2f}"); co = pd.Series(pnl.sum(0), G["syms"]).sort_values(ascending=False)
            print("  longs {:.0%}, shorts {:.0%}".format(pnl[H[k] > 0].sum() / tot, pnl[H[k] < 0].sum() / tot), "| size:", ", ".join(f"{n} {pnl[(rk > a) & (rk <= b)].sum() / tot:.0%}" for n, a, b in (("top 10", 0, 10), ("11-30", 10, 30), ("31-60", 30, 60), ("rest", 60, 999))), "| hour:", " ".join(f"{h:02d} {pnl[G['t'][k].hour == h].sum() / tot:.0%}" for h in range(0, 24, 4)), "| best coins:", ", ".join(f"{a} {b / tot:.1%}" for a, b in co.head(5).items()), "| worst:", ", ".join(f"{a} {b / tot:.1%}" for a, b in co.tail(3).items()), f"| {np.mean(co[co != 0] > 0):.0%} of {int((co != 0).sum())} coins made money")
            o = d.sort_values(); print("  worst days:", ", ".join(f"{a.date()} {b:.1%}" for a, b in o.head(5).items()), "| best:", ", ".join(f"{a.date()} {b:+.1%}" for a, b in o.tail(5).items()), "| without the 10 best days", f1(d.drop(o.index[-10:]))); m = (1 + d).groupby(d.index.strftime("%Y-%m")).prod() - 1; print("  months:", " ".join(f"{a[2:]} {b:+.0%}" for a, b in m.items()))
