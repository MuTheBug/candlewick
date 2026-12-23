# fifteenth search: the trading side again on 2021-07..2024-12 (z33.py). usage: UNI=all z34.py around | leverage
import sys, time
import numpy as np, rounds.z33 as Z, rounds.z14 as Z14, rounds.z16 as Z16, second_trade as ST, engine2 as E2, rounds.z1 as Z1
M8 = "qm_y8+qn_y8+qm_y12+qn_y12+qm_y24+qm_e24+qmplace_net0+qmplace_net1"
if __name__ == "__main__":
    t = time.time(); F = {}; f = lambda X: F[X["end"]]
    for k in (1, 2): X = Z._X[k] = Z.load(k); F[X["end"]] = Z.forecast(X, M8)
    if sys.argv[1] == "around": J = [("as frozen, no stop", {})] + [(f"{a} {v:g}", {a: v}) for a, v in (("kap", .7), ("kap", 1.), ("kap", 2.), ("lam", .5), ("lam", .85), ("lam", 1.), ("share", 0.), ("share", .2), ("share", .5), ("mg", 4.), ("mg", 7.), ("short", .03), ("short", .02), ("short", .1), ("wide", .1), ("wide", .05), ("least", 2e6), ("least", 5e6), ("least", 1e7), ("least", 2e7))]; Z.go([(n, lambda X, k=k: Z.weights(X, f(X), **k)) for n, k in J])
    if sys.argv[1] == "small": J = [(f"over ${a / 1e6:g}M, {n} coins, short {c:.0%}", dict(least=a, top=n, short=c)) for a, n, c in ((3e6, 400, .05), (2e6, 400, .05), (1.5e6, 400, .05), (1e6, 500, .05), (1e6, 500, .03), (1e6, 300, .05), (1e6, 200, .05))]; Z.go([(n, lambda X, k=k: Z.weights(X, f(X), **k)) for n, k in J])
    print(round(time.time() - t), "s")
