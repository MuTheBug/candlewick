"""Hourly panels of the perps on stocks, metals, oil, indices and leveraged ETFs. Row t = the hour closing at t+1h; `end` cuts everything later."""
import numpy as np, pandas as pd, engine as E
def load(end="2026-09-01", start="2026-01-01", floor=1e7):
    z = np.load(f"{E.D}/panel.npz", allow_pickle=True)["syms"]; full = pd.date_range("2020-01-01", periods=len(np.load(f"{E.D}/h_c.npy", mmap_mode="r")), freq="h"); a, b = full.searchsorted(pd.Timestamp(start)), min(full.searchsorted(pd.Timestamp(end)), len(full)); m = np.array([s in E.NOT_CRYPTO for s in z])
    G = {k: np.asarray(np.load(f"{E.D}/h_{k}.npy", mmap_mode="r")[a:b][:, m]) for k in ("c", "h", "l", "qv", "fund")}; keep = (G["qv"] > 0).any(0); G = {k: v[:, keep] for k, v in G.items()}; G["syms"] = z[m][keep]; G["t"] = full[a:b]
    q = pd.DataFrame(G["qv"]).fillna(0); G["adv"] = (q.rolling(24 * 10, min_periods=72).mean().shift(1) * 24).values; G["age"] = (q > 0).cumsum().values; G["U"] = (G["adv"] >= floor) & (G["age"] > 96) & np.isfinite(G["c"]); G["lc"] = np.log(pd.DataFrame(G["c"]).ffill(limit=6)).values
    G["slip"] = np.clip(3e-4 * np.sqrt(1e8 / np.maximum(np.nan_to_num(G["adv"]) * .35, 1e4)), 1e-4, 50e-4); G["fund"] = np.nan_to_num(G["fund"]); r = pd.DataFrame(G["lc"]).diff(); G["vol"] = np.sqrt((r ** 2).rolling(240, min_periods=72).mean()).shift(1).values; return G
