# eleventh search, step 2: the caps inside the optimiser, with and without what moves together. usage: w6.py NAMES corr,corr,.. kap,kap,..
import sys, numpy as np, engine2 as E2, rounds.w3 as W3
from rounds.w2 import table, A, B
G = W3.setup(); Z = table(); p = np.mean([np.load(f"{E2.D}/w2_{q}.npy") for q in sys.argv[1].split("+")], 0); mu, U, v = W3.mu_of(Z, p)
if "check" in sys.argv: a = W3.trade(mu, v, U, 4, 1.5); b = E2.build(G, mu, v, U, 4, 1.5, None, False); print("one pass equals the steps apart:", np.abs(a - b)[G["t"] >= A].max())
for cs in map(float, sys.argv[2].split(",")):
    c = E2.corrs(G, s=cs) if cs >= 0 else None; m = E2.onto(G, Z, p * Z["vol"] * 24 ** .5); full = np.where(U, np.nan_to_num(m), 0.)
    for kap in map(float, sys.argv[3].split(",")):
        for nm, x in (("", mu),) + ((("market left in", full),) if cs >= 0 else ()): W3.show(f"corr {cs:g} x{kap:g} {nm}", E2.build(G, x, v, U, 4, kap, c), 4)
