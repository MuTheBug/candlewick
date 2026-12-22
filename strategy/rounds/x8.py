# tenth search, for the app: rounding for small accounts at six rebalances a day; judged first by how closely it follows the full book. usage: x8.py build|test MONEY
import sys, numpy as np, pandas as pd, engine as E, old as O
from rounds.x3 import load, small, P, f1
if __name__ == "__main__":
    which, money = sys.argv[1], float(sys.argv[2]); G, mix, eng, bk = load(which); a, b = P[which]; W = np.load(f"{E.D}/x7_w.npz")["W"] if which == "test" else mix; big, _ = small(G, W, a, b, 1e6)
    for nm, how, x, hold in (("as in the app now", "pool", .5, False), ("the same, small ones stay", "pool", .5, True), ("drops what is too small", "skip", 0., True), ("up from a quarter, stay", "pool", .25, True)): d, h = small(G, W, a, b, money, how, x, hold); print(f"{which} ${money:,.0f} {nm:28s} off by {(d - big).std() * 365 ** .5:.1%} a year | {f1(d)} | {h:.0f} coins", flush=True)
