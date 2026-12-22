# ninth search, building years only: 150 of the 2,900 trial settings drawn at random, so a book nobody picked: the fair yardstick for 2020-2023. -> data/core_2024-01-01_random.npz
import json, glob, numpy as np, old as O, engine as E, sleeves as Sl, core as C, bybit_search as B
from concurrent.futures import ProcessPoolExecutor
def job(p):
    if B.L is None: Sl.start("2024-01-01")
    return sum(w for w in (C.build(c) for c in S[p::9]) if w is not None)
R = sorted((json.loads(l) for f in sorted(glob.glob(f"{E.D}/bybit_search_*.jsonl")) for l in open(f)), key=lambda r: json.dumps(r["cfg"], sort_keys=True)); S = [R[i]["cfg"] for i in np.random.default_rng(9).choice(len(R), 150, replace=False)]
if __name__ == "__main__":
    with ProcessPoolExecutor(3) as ex: W = sum(ex.map(job, range(9))) / len(S)
    np.savez_compressed(f"{E.D}/core_2024-01-01_random.npz", W0=W); print("median Sharpe of the 150 alone:", round(float(np.median([r["sharpe"] for r in R if r["cfg"] in S])), 2), "| of all", len(R), round(float(np.median([r["sharpe"] for r in R])), 2))
