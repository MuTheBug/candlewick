# fifteenth search: which horizons of trees and networks to mix, risk following the expected Sharpe (z36.py). 2021-07..2024-12, both fill rules. usage: UNI=all z44.py [key=value ...] MIX ...      (n:y8,y12: those outputs of the four networks, counted as one forecast)
import sys, time
import rounds.z33 as Z, rounds.z36 as Y
if __name__ == "__main__":
    t = time.time(); kw = {"a": 1.}; J = []; mixes = []
    for x in sys.argv[1:]:
        if "=" in x: k, v = x.split("="); kw = {**kw, k: float(v)}; continue
        J.append((" ".join([f"{k}={v:g}" for k, v in kw.items() if (k, v) != ("a", 1.)] + [x]), dict(kw), x)); mixes += [] if x in mixes else [x]
    for k in (1, 2): Z._X[k] = Z.load(k); Y.F[k] = {}
    Y.add(*mixes); print("forecasts", round(time.time() - t), "s", flush=True); Y.go(J); print(round(time.time() - t), "s")
