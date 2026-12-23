# fourteenth search: what new forecasts earn, 2021-07..2023-12. usage: UNI=wide z8.py trees
import os, sys; os.environ.setdefault("UNI", "wide")
import numpy as np, limits as L, engine2 as E2, second_trade as ST, rounds.z1 as Z1
from rounds.z1 import A, B, D
def load(names, pre): return np.mean([np.load(f"{D}/{pre}_{B}_{n}.npy") for n in names], 0)
if __name__ == "__main__":
    G = ST.grid(B); bk, P, p1 = ST.book(G), Z1.costs(G), Z1.first_engine(G); R = Z1.rows(); on = lambda v: E2.onto(G, R, v); T, N = load(Z1.T_, "s2"), load(Z1.N_, "s2"); us, all3 = Z1.universe(G, 100, 1e7), Z1.universe(G, 200, 3e6); what = sys.argv[1]
    if what == "trees":
        t24, n24 = load(("y24", "e24"), "s2"), load(("bm_y24", "bm_e24"), "z7"); C = {"old trees, 24 h": t24, "new trees, 24 h": n24, "old trees 24 h + nets": .5 * t24 + .5 * N, "new trees 24 h + nets": .5 * n24 + .5 * N, "all old trees + nets (the app)": .5 * T + .5 * N, "all old trees + new + nets": (T + n24 + N) / 3}
        J = [(f"{u}: {n}{', and the first engine' if w else ''}", lambda v=v, w=w, U=U, mg=mg: Z1.trade(G, bk, Z1.both(p1, on(v)) if w else on(v), U, mg=mg)) for u, U, mg in (("100 over $10M", us, 3.), ("200 over $3M, 5x", all3, 5.)) for n, v in C.items() for w in (False, True)]
        Z1.go(G, P, J)
