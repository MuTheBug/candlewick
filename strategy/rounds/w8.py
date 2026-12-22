# eleventh search: how well stored forecasts rank the coins, on the same rows (decisions at 00:00, 04:00, ...). usage: w8.py NAME ...
import sys, numpy as np
from rounds.w2 import table, D, ic
Z = table(); k = (Z["ti"] + 1) % 4 == 0; Z = {q: (v[k] if len(v) == len(k) else v) for q, v in Z.items()}; P = {}
for n in sys.argv[1:]: p = P[n] = np.mean([np.load(f"{D}/w2_{q}.npy")[k] for q in n.split("+")], 0); print(f"{n[:40]:40s} IC over 4, 8, 12, 24, 48 h: " + " ".join(f"{ic(Z, p, h):.4f}" for h in (4, 8, 12, 24, 48)), flush=True)
