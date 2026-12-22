"""Coin Metrics community files (git clone --depth 1 https://github.com/coinmetrics/data) aligned to a panel -> <DATA>/cm.npz: cap, addr, mvrv [days x coins], and BTC/ETH exchange flows. CC BY-NC 4.0: not kept in this repository.   usage: fetch_cm.py FOLDER"""
import os, re, sys, numpy as np, pandas as pd, engine as E
ALIAS = {"avax": ["avaxc"], "bcc": ["bch"], "bchabc": ["bch"], "bchsv": ["bsv"], "pol": ["pol_eth"], "matic": ["matic", "matic_eth"], "ven": ["vet_eth"], "iost": ["iost"], "ae": ["ae_eth"], "zil": ["zil_eth", "zil"], "icx": ["icx_eth", "icx"], "aion": ["aion_eth"], "lrc": ["lrc_eth", "lrc"], "xzc": ["firo"], "luna2": ["luna"], "ronin": ["ron"]}
if __name__ == "__main__":
    R = os.path.join(sys.argv[1], "csv"); z = np.load(f"{E.D}/panel.npz", allow_pickle=True); di = pd.DatetimeIndex(z["dates"]).normalize(); C = ("CapMrktEstUSD", "CapMrktCurUSD", "AdrActCnt", "CapMVRVCur"); X = {c: np.full((len(di), len(z["syms"])), np.nan) for c in C}; n = 0
    for j, s in enumerate(z["syms"]):
        b = re.sub(r"^(1000000|1000|1M)(?=[A-Z])", "", s)[:-4].lower()
        for a in [b] + ALIAS.get(b, []):
            f = f"{R}/{a}.csv"
            if not os.path.exists(f): continue
            d = pd.read_csv(f, usecols=lambda q: q in C + ("time",), low_memory=False); d["time"] = pd.to_datetime(d["time"]); d = d.set_index("time").reindex(di); n += 1
            for c in C:
                if c in d: v = pd.to_numeric(d[c], errors="coerce").values; X[c][:, j] = np.where(np.isfinite(X[c][:, j]), X[c][:, j], v)
    fl = []
    for a in ("btc", "eth"): d = pd.read_csv(f"{R}/{a}.csv", usecols=["time", "FlowInExNtv", "FlowOutExNtv", "SplyExNtv"], low_memory=False); d["time"] = pd.to_datetime(d["time"]); d = d.set_index("time").reindex(di); fl.append(((d.FlowOutExNtv - d.FlowInExNtv) / d.SplyExNtv).values)
    np.savez_compressed(f"{E.D}/cm.npz", cap=np.where(np.isfinite(X["CapMrktCurUSD"]), X["CapMrktCurUSD"], X["CapMrktEstUSD"]), est=X["CapMrktEstUSD"], addr=X["AdrActCnt"], mvrv=X["CapMVRVCur"], flow=np.stack(fl, 1)); print(n, "files for", len(z["syms"]), "coins;", {k: int(np.isfinite(v).any(0).sum()) for k, v in X.items()})
