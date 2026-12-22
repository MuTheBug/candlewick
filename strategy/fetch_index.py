"""Hourly closes of the index price (the average of several exchanges) and of Binance spot for every perp that has a spot market, coin-margined funding, stablecoin pairs.
-> data/index/<SHARD>.npz: syms, idx[hours x coins], spot[hours x coins] (float32, from 2020-01-01), shard 0 also data/cmfund.npz and data/stable.npz.   usage: fetch_index.py SHARD NSHARDS"""
import io, os, re, sys, numpy as np, pandas as pd
from concurrent.futures import ThreadPoolExecutor
from fetch import listing, get, klines, funding, D
T0 = pd.Timestamp("2020-01-01").value // 10 ** 6; NH = (pd.Timestamp("2026-12-01") - pd.Timestamp("2020-01-01")).days * 24
def close(keys, ex, t0=T0, nh=NH):
    a = np.full(nh, np.nan, np.float32)
    for r in ex.map(get, keys): d = klines(r); t = d["t"].values.astype("int64"); t = np.where(t > 10 ** 14, t // 1000, t); i = (t - t0) // 3600_000; m = (i >= 0) & (i < nh); a[i[m]] = d["c"].values[m].astype(np.float32)
    return a
def K(p): return [k for k in listing(p) if k.endswith(".zip") and k[-11:-4] >= "2020-01"]
if __name__ == "__main__":
    i, n = int(sys.argv[1]), int(sys.argv[2]); os.makedirs(f"{D}/index", exist_ok=True); z = np.load(f"{D}/spot_qv.npz", allow_pickle=True); syms = z["syms"]; have = [s for j, s in enumerate(syms) if np.isfinite(z["qv"][:, j]).any()]; mine = have[i::n]; spot = set(q.split("/")[-2] for q in listing("data/spot/monthly/klines/", "/")); X, Y, bad = [], [], 0
    with ThreadPoolExecutor(16) as ex:
        for s in mine:
            b = re.sub(r"^(1000000|1000|1M)(?=[A-Z])", "", s); b = b if b in spot else s
            try: X.append(close(K(f"data/futures/um/monthly/indexPriceKlines/{s}/1h/"), ex)); Y.append(close(K(f"data/spot/monthly/klines/{b}/1h/"), ex))
            except Exception as e: bad += 1; X = X[:len(Y)]; X.append(np.full(NH, np.nan, np.float32)); Y.append(np.full(NH, np.nan, np.float32)); print("FAIL", s, repr(e)[:100], flush=True)
        np.savez(f"{D}/index/{i}.npz", syms=np.array(mine), idx=np.stack(X, 1), spot=np.stack(Y, 1)); print(i, len(mine), "coins, failed", bad, flush=True)
        if i == 0:
            pre = "data/futures/cm/monthly/fundingRate/"; nm = [q.split("/")[-2] for q in listing(pre, "/")]; di = pd.date_range("2020-01-01", "2026-11-30"); F = np.full((len(di), len(nm)), np.nan)
            for j, s in enumerate(nm):
                k = [q for q in listing(f"{pre}{s}/") if q.endswith(".zip")]
                if k: f = pd.concat([funding(r) for r in ex.map(get, k)]); g = f.groupby(pd.to_datetime(f["t"], unit="ms").dt.normalize())["rate"].sum(); p = di.get_indexer(g.index); F[p[p >= 0], j] = g.values[p >= 0]
            np.savez_compressed(f"{D}/cmfund.npz", names=np.array(nm), rate=F); a0 = pd.Timestamp("2017-08-18").value // 10 ** 6; nh = NH + 866 * 24; o = {}
            for s in ("USDCUSDT", "TUSDUSDT", "PAXUSDT", "BUSDUSDT", "FDUSDUSDT", "EURUSDT", "USDCUSDT"): o[s] = close([k for k in listing(f"data/spot/monthly/klines/{s}/1h/") if k.endswith(".zip")], ex, a0, nh)
            np.savez_compressed(f"{D}/stable.npz", **o); print("coin-margined funding", len(nm), "stable pairs", len(o), flush=True)
