"""Hourly data for the fourth search: only liquid crypto perps, nothing after `end`. Row t = the hour that closes at t; a fill at row t is at that close."""
import numpy as np, pandas as pd, engine as E
LIQ, FEE = .35, 5.5e-4
def load(end="2024-01-01", top=60, floor=1e7, minage=30, start="2020-01-01"):
    n = int((pd.Timestamp(end) - pd.Timestamp("2020-01-01")) / pd.Timedelta(hours=1)); syms = np.load(f"{E.D}/panel.npz", allow_pickle=True)["syms"]; cr = np.array([s not in E.NOT_CRYPTO for s in syms])
    A = {k: np.load(f"{E.D}/h_{k}.npy", mmap_mode="r")[:n] for k in ("c", "h", "l", "qv", "fund")}; nd = n // 24
    dq = np.add.reduceat(np.asarray(A["qv"]), np.arange(0, n, 24), axis=0)[:nd]; adv = pd.DataFrame(np.where(dq > 0, dq, np.nan)).rolling(30, min_periods=5).median().shift(1).values * LIQ; age = np.cumsum(dq > 0, 0)
    ok = np.nan_to_num(adv) * ((age > minage) & cr[None] & (dq > 0)); rk = (-ok).argsort(1).argsort(1); U = (rk < top) & (ok >= floor); keep = U.any(0); keep[list(syms).index("BTCUSDT")] = True
    G = {k: np.asarray(v[:, keep]) for k, v in A.items()}; G["syms"] = syms[keep]; r = lambda x: np.repeat(x[:, keep], 24, 0); G["U"] = r(U); G["slip"] = np.clip(3e-4 * np.sqrt(1e8 / np.maximum(np.nan_to_num(r(adv)), 1e4)), 1e-4, 50e-4).astype(np.float32); G["adv"] = r(adv).astype(np.float32); G["rk"] = r(rk).astype(np.int16)
    G["t"] = pd.date_range("2020-01-01", periods=n, freq="h"); G["cost"] = G["slip"] + np.float32(FEE); G["btc"] = list(G["syms"]).index("BTCUSDT"); lc = np.log(pd.DataFrame(G["c"]).ffill(limit=6)).astype(np.float32); G["lc"] = lc.values; r1 = lc.diff().values; G["r"] = r1
    G["vol"] = np.sqrt((pd.DataFrame(r1) ** 2).rolling(24 * 20, min_periods=24 * 7).mean()).shift(1).values.astype(np.float32); G["U"] &= np.isfinite(G["vol"]) & np.isfinite(G["c"]) & (G["qv"] > 0); return G
