# fifteenth search, beside the one test: the frozen candidate with small accounts (Bybit's smallest order is 5 USDT), at other levels of risk, and followed every 5 minutes inside the hours. After the test for 2025-26.
# usage: UNI=all [DATA=data/new] z58.py early|dry|test small [MONEY ...] | levels [Low ...] | path      (early: 2021-07..2023, dry: 2024, test: 2025-26; Low=: below Normal risk the limits shrink with it too, as in the app)
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, limits as L, engine2 as E2, rounds.z20 as Z20, rounds.z33 as Z, rounds.z36 as Y, rounds.z41 as T
C = T.FROZEN
def say(tag, d): print(f"{tag:34s} " + " | ".join("%s %+.1f%% Sharpe %.2f fall %.1f%% worst month %+.1f%%" % (y, *(v * s for v, s in zip(Z.stats(x), (100, 1, 100, 100)))) + f" worst day {x.min():.1%}, months " + " ".join(f"{v * 100:.1f}" for v in (1 + x).groupby(x.index.strftime("%Y-%m")).prod() - 1) for y, x in PARTS(d)), flush=True)
def PARTS(d): return [("2021-07..2023", d)] if sys.argv[1] == "early" else [("2024", d["2024-01-01":"2024-12-31"])] if DRY else [("2025-01..2026-11", d["2025-01-01":"2026-11-30"])]
if __name__ == "__main__":
    t0 = time.time(); DRY = sys.argv[1] != "test"; assert DRY or os.path.exists(f"{Z.D}/z41_test.pkl"), "first the test"; X = Z.load({"early": 1, "dry": 2, "test": 3}[sys.argv[1]]); G = X["G"]; p = Z.forecast(X, C["mix"]); W = np.nan_to_num(Y.trade(X, p, **C["set"])); a, b = (int(np.searchsorted(G["t"], pd.Timestamp(X[q]))) for q in "AB"); b = min(b, G["n"])
    if sys.argv[2] == "small":
        for m in map(float, sys.argv[3:] or ("200", "1000", "5000")):
            for r in ("limit", "2 bps through"): d, held, turn, num = L.small(G, W, *X["P"][r], m, X["A"], X["B"], step=1, **L.RULE["mended"]); say(f"${m:,.0f}" + (", 2 bps through" if r != "limit" else f" ({held:.0f} coins, {num:.0f} orders an hour)"), d)
    if sys.argv[2] == "levels":
        for n, k in (("Low", .5), ("Medium", .75), ("Normal", 1.), ("High", 1.5), ("Max", 2.)):
          if sys.argv[3:] and n not in [q.strip("=") for q in sys.argv[3:]]: continue
          for even in [q.endswith("=") for q in sys.argv[3:] if q.strip("=") == n] or [False]:
            s = {**C["set"], "target": .4 * k, **({"mg": 5 * k, "wide": .25 * k, "short": .05 * k} if k > 1 or even else {})}; w = Y.trade(X, p, **s)
            for r in ("limit", "2 bps through"): net, _, _ = L.run(G, w, *X["P"][r], .2, 1); say(f"{n}{'=' * even}, x{k:g}" + (", 2 bps through" if r != "limit" else f", gross {np.abs(w[a:b]).sum(1).mean():.1f}"), E2.day(G, net, X["A"], X["B"]))
    if sys.argv[2] == "path":      # the worst 5 minutes inside the hours
        net, each, pos = T.held(G, W, *X["P"]["limit"]); eq = np.cumprod(1 + net); worst = []
        for m in pd.period_range(X["A"], pd.Timestamp(X["B"]) - pd.Timedelta(days=1), freq="M"):
            lo, hi = max(a, int(np.searchsorted(G["t"], m.start_time))), min(b, int(np.searchsorted(G["t"], (m + 1).start_time)))
            if hi <= lo: continue
            H_, L_, C_ = Z20.path(G, lo, hi); q = pos[lo:hi]; pf = G["pf"][lo:hi]; x = np.nan_to_num(C_ / pf - 1); at = (x * q[None]).sum(2); bad = (np.where(q > 0, np.nan_to_num(L_ / pf - 1), np.nan_to_num(H_ / pf - 1)) * q[None]).sum(2)      # bad: every coin bought at its lowest and every coin sold short at its highest of the same 5 minutes
            worst.append(pd.DataFrame({"by 5 minutes": at.min(0), "all at their worst": bad.min(0), "hour": net[lo:hi], "gross": np.abs(q).sum(1)}, G["t"][lo:hi]))
        w = pd.concat(worst); e = np.cumprod(1 + w["hour"]); before = e.shift(1, fill_value=1.); top = np.maximum(np.maximum.accumulate(before), 1.); print("worst fall on hourly closes", f"{(e / np.maximum.accumulate(e) - 1).min():.1%}", "| followed every 5 minutes", f"{(before * (1 + w['by 5 minutes']) / top - 1).min():.1%}", "| all at their worst at once", f"{(before * (1 + w['all at their worst']) / top - 1).min():.1%}"); print((w.sort_values("by 5 minutes").head(8) * [100, 100, 100, 1]).round(1).to_string())
    print(round(time.time() - t0), "s")
