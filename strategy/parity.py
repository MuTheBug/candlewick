"""The app's C++ against this folder's Python, end to end: real 4-hour candles and funding in, today's weights out.
usage: parity.py   (needs data/; compiles strategy/parity.cpp with the app's src/auto/flow.cpp)"""
import json, os, subprocess, sys, tempfile
import numpy as np, pandas as pd
import engine as E, signals as S, live as V, final as F, bybit_search as B
from panel import T0, H
DAY, N = 24 * H, 300; HERE = os.path.dirname(os.path.abspath(__file__)); T = tempfile.mkdtemp()
subprocess.run(["g++", "-std=c++20", "-O2", f"-I{HERE}/../src", f"-I{HERE}/../third_party", "-o", f"{T}/parity", f"{HERE}/parity.cpp",
                f"{HERE}/../src/auto/flow.cpp", f"{HERE}/../src/auto/echo.cpp", f"{HERE}/../src/core/util.cpp"], check=True)
B.init(None); full = B.L; cf = json.load(open(f"{HERE}/bybit_configs.json"))["frozen"]; f = F.FROZEN; worst = 0
for end in [len(full["dates"]) - k for k in map(int, sys.argv[1:] or (3, 250, 700))]:
    a = end + 1 - N; idx = [j for j in range(len(full["syms"])) if np.isfinite(full["close"][a:end + 1, j]).any() and full["crypto"][j]]
    t0 = T0 + a * DAY; t1 = T0 + (end + 1) * DAY
    close = np.full((N, len(idx)), np.nan)      # listing days: the app counts 4-hour candles (3 or more), panel.py hours (12 or more)
    with open(f"{T}/in.txt", "w") as o:
        for i, j in enumerate(idx):
            s = full["syms"][j]; k = pd.read_parquet(f"{E.D}/raw/{s}.parquet"); k = k[(k.t >= t0 - 4 * H) & (k.t < t1) & (k.qv > 0)].astype({c: float for c in "ohlc"})
            g = k.groupby((k.t // (4 * H)) * 4 * H).agg(h=("h", "max"), l=("l", "min"), c=("c", "last"), q=("qv", "sum")); o.write(f"C {s[:-4]} {len(g)}\n")
            day = (g.index.values - t0) // DAY; n4 = pd.Series(day).value_counts(); last = dict(zip(day, g.c)); [close.__setitem__((d, i), last[d]) for d in n4.index if d >= 0 and n4[d] >= 3]
            o.writelines(f"{t // 1000} {r.h!r} {r.l!r} {r.c!r} {float(r.q) * B.LIQ!r}\n" for t, r in zip(g.index, g.itertuples()))
            u = pd.read_parquet(f"{E.D}/fund/{s}.parquet") if os.path.exists(f"{E.D}/fund/{s}.parquet") else None
            u = u.assign(t=(u.t // 60000) * 60000) if u is not None else None; u = u[(u.t >= t0) & (u.t < t1)] if u is not None else []
            o.write(f"F {len(u)}\n"); o.writelines(f"{t // 1000} {float(r)!r}\n" for t, r in (zip(u.t, u.rate) if len(u) else ()))
    L = {k: full[k][a:end + 1][:, idx] for k in ("close", "qv", "tbqv", "fsig", "rv", "high", "low")}; L.update(dates=full["dates"][a:end + 1], syms=full["syms"][idx], crypto=full["crypto"][idx])
    rule = (np.isfinite(close) != np.isfinite(L["close"])).sum(); L["close"] = close; L["tradable"] = np.isfinite(L["close"]); L["age"] = np.cumsum(L["tradable"], 0) + 1000 * L["tradable"][0]
    L["adv"] = np.nan_to_num(pd.DataFrame(np.where(L["qv"] > 0, L["qv"], np.nan)).rolling(30, min_periods=5).median().values) * B.LIQ
    nx = np.full_like(L["close"], np.nan); nx[:-1] = L["close"][1:]; L["r"] = np.nan_to_num(nx / L["close"] - 1); S.prep(L)
    B.L = L; B.C.clear(); W0 = sum(B.build(c) for c in cf) / len(cf)
    for vt in (0.2, f["vt"], 0.6, 0.8):
        out = subprocess.run([f"{T}/parity", f"{T}/in.txt", str(t1 // 1000), str(vt)], check=True, capture_output=True, text=True).stdout.split("\n")
        got = {l.split()[0]: float(l.split()[1]) for l in out if l and l[0] != "#"}; a_ = max(1, vt / f["vt"])
        w = S.vol_target(L, W0, V.net(L, W0), vt, max_gross=f["max_gross"] * a_, max_w=f["max_w"] * a_, max_short=f["max_short"] * a_)[-1]
        d = max(abs(w[i] - got[s[:-4]]) for i, s in enumerate(L["syms"])); worst = max(worst, d)
        print(L["dates"][-1].date(), "vol", vt, len(idx), "coins,", int((w != 0).sum()), "held,", rule, "listing days differ, gross", round(np.abs(w).sum(), 2), "| largest weight difference", f"{d:.1e}", "|", out[0], flush=True)
print("PARITY OK" if worst < 1e-6 else "PARITY FAILED"); sys.exit(worst >= 1e-6)
