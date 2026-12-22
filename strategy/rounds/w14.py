# eleventh search, step 1 again: what to hold and when to trade. The value of holding a coin = sum over horizons of weight x forecast of the whole move to that horizon; trade when it beats the cost once.
# usage: w14.py STEP NAMES4 NAMES8 NAMES12 NAMES24 NAMES48 [a,b,c,d,e ...]   (without weights: coordinate search from today's)
import sys, time, numpy as np, engine2 as E2, rounds.w3 as W3, rounds.w11 as W11
from rounds.w2 import A, B
HS = (4, 8, 12, 24, 48); NO = np.zeros((0, 1, 1), np.float32)
def cut(G, a): k = G["n"]; return {q: (v[a:] if isinstance(v, np.ndarray) and v.ndim and v.shape[0] == k or q == "t" else v) for q, v in G.items() if q not in ("r4", "at")} | {"n": k - a}
class Policy:
    def __init__(s, names, e=False):
        G = W3.setup(); a = 24 * ((E2.pd.Timestamp(A) - E2.T0).days - 7); s.C = []
        for H, n in zip(HS, names):
            if n in ("", "-"): s.C.append(None); continue
            mu, U, v = E2.neutral(G, W11.blend(G, n) * G["vol"]); s.C.append((mu[a:] * H / 24).astype(np.float64)); s.U = U[a:]; s.v = v[a:]
        s.G = cut(G, a); s.cost = s.G["cost"].astype(float); s.bk = G["bk"][a:]; s.major = E2.major(G); s.seen = {}
    def run(s, th, step, g=20.): mu = sum(x * c for x, c in zip(th, s.C) if c is not None and x); return E2.whole(mu, s.v, s.cost, s.G["r"], s.G["pay"], s.U, NO, 1, 1., g, step, s.major, .4, .25, .05, 3., True, 6, .2, 0.)[0].astype(float)
    def score(s, th, step, show=False):
        k = (tuple(np.round(th, 4)), step)
        if k not in s.seen or show:
            e = s.run(th, step); o = []
            for m in (1., 2.): x = E2.sim(s.G, e, m, step=step); d = E2.day(s.G, x["net"], A, B); o += [d.mean() / d.std() * 365 ** .5]; (E2.say(" ".join(f"{y:.2f}" for y in th) + f" every {step}h", d, x, s.G, A, B) if show and m == 1 else None)
            s.seen[k] = o
        return s.seen[k]
if __name__ == "__main__":
    step = int(sys.argv[1]); P = Policy(sys.argv[2:7]); f = lambda th: np.mean(P.score(th, step)); t = time.time(); L = [np.array([float(x) for x in a.split(",")]) for a in sys.argv[7:]]
    if L:
        for th in L: o = P.score(th, step, True); print("   2x costs", round(o[1], 2), flush=True)
    else:
        th = np.array([0., 0., 2 / 3, 1 / 3, 1 / 6]) / 1.5; best = f(th); print("start", th.round(2), np.round(P.score(th, step), 2), flush=True)
        for r in range(3):
            old = best
            for i in range(-1, 5):
                for m in ((.7, 1.4) if i < 0 else (-.25, -.12, .12, .25)):
                    x = th * m if i < 0 else th.copy()
                    if i >= 0:
                        if P.C[i] is None: continue
                        x[i] = x[i] + m
                        if x[i] < -.3: continue
                    q = f(x)
                    if q > best + .02: best, th = q, x
            print(f"round {r}: weights 4, 8, 12, 24, 48 h", th.round(2), "Sharpe at 1x, 2x costs", np.round(P.score(th, step), 2), len(P.seen), "tried", round(time.time() - t), "s", flush=True)
            if best < old + .03: break
        P.score(th, step, True)
