# fifteenth search: fast and slow forecasts. A forecast's daily rate comes true 1.8 times over in the next 4 hours, 1.2 times over 12, 0.75 over 24: the optimiser knows one rate only. 2021-07..2024-12. usage: UNI=all z42.py first
import sys, time
import numpy as np, rounds.z33 as Z, rounds.z36 as Y
FAST = "qm_y8+qn_y8+qm_y12+qn_y12+4*n:y8,y12"; SLOW = "qm_y24+qm_e24+4*n:y24,y48,e24,e48"; SLOWER = "n:y48,e48"
_J = []
def _do(i): tag, f = _J[i]; return tag, [Z.judge(X, f(k, X)) for k, X in Z._X.items()]
def go(J, procs=3, two=False):
    from multiprocessing import get_context
    _J[:] = J
    with get_context("fork").Pool(procs) as Q: [Y.show(*r, two=two) for r in Q.imap(_do, range(len(J)))]
def blend(k, X, a, c0=6e-4, mixed=None):      # coins that cost more to trade listen more to the slow forecast: share of the fast one = a / (a + cost / c0)
    f, s = Y.F[k][FAST], Y.F[k][SLOW]; w = a / (a + X["G"]["cost"] / c0); return w * f + (1 - w) * s
def lasting(k, X, b, lo=.5, hi=2.5):      # the hurdle grows where the forecast fades fast: (rate of the next 8-12 hours / rate of the next two days)^b, against its middle value
    f, s = Y.F[k][FAST], Y.F[k][SLOW]; same = np.sign(f) == np.sign(s); q = np.where(same, np.abs(f) / np.maximum(np.abs(s), 1e-6), 99.); q = q / 1.3; return np.where(np.isfinite(q), np.clip(q, 1e-3, 1e3) ** b, 1.).clip(lo, hi)
if __name__ == "__main__":
    t = time.time(); Y.start(); Y.add(FAST, SLOW, SLOWER); M = Y.MIX
    for k in (1, 2): f, s, m = (Y.F[k][n] for n in (FAST, SLOW, M)); w = np.isfinite(m); print("size of fast, slow, the mix:", *[round(float(np.std(x[w])), 3) for x in (f, s, m)], "alike", round(float(np.corrcoef(f[w], s[w])[0, 1]), 2))
    A = dict(a=1.)
    if sys.argv[1] == "first":
        J = [("the mix as it is", lambda k, X: Y.trade(X, Y.F[k][M], **A)), ("fast and slow, half each", lambda k, X: Y.trade(X, (Y.F[k][FAST] + Y.F[k][SLOW]) / 2, **A)), ("fast only", lambda k, X: Y.trade(X, Y.F[k][FAST], **A)), ("slow only", lambda k, X: Y.trade(X, Y.F[k][SLOW], **A))]
        J += [(f"dear coins listen to the slow one, a {a:g}", lambda k, X, a=a: Y.trade(X, blend(k, X, a), **A)) for a in (.5, 1., 2.)] + [(f"hurdle by how long it lasts ^{b:g}, hurdle {kap:g}", lambda k, X, b=b, kap=kap: Y.trade(X, Y.F[k][M], hard=lasting(k, X, b), kap=kap, **A)) for b, kap in ((.5, 1.4), (1., 1.4), (1., 1.), (2., 1.4))]
        go(J)
    print(round(time.time() - t), "s")
