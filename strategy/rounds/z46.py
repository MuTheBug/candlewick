# fifteenth search: limits for shorts by the chance of a jump (z40.py j), and sizes by how far a coin will move (z40.py v). 2021-07..2024-12, both fill rules. usage: UNI=all z46.py jump | size [MIX]
import sys, time
import numpy as np, rounds.z33 as Z, rounds.z36 as Y
B = "qm_y8+qn_y8+qm_y12+qn_y12+4*n:y8,y12,y24~1*qj_x24"; B0 = B.split("~")[0]
_J = []
def _do(i): tag, f = _J[i]; return tag, [Z.judge(X, f(k, X)) for k, X in Z._X.items()]
def go(J, procs=2, two=True):
    from multiprocessing import get_context
    _J[:] = J
    with get_context("fork").Pool(procs) as Q: [Y.show(*r, two=two) for r in Q.imap(_do, range(len(J)))]
def start(*mix):
    for k in (1, 2): Z._X[k] = Z.load(k); Y.F[k] = {}
    Y.add(*mix)
if __name__ == "__main__":
    t = time.time(); A = dict(a=1., share=.2)
    if sys.argv[1] == "jump":
        start(B, B0, "qj_j24"); go([(f"{n}, shorts {sh:.0%} x (.3% / chance)^{jp:g}, {lo:g} to {hi:g}", lambda k, X, m=m, sh=sh, jp=jp, lo=lo, hi=hi: Y.trade(X, Y.F[k][m], chance=Y.F[k]["qj_j24"], jp=jp, jlo=lo, jhi=hi, short=sh, **A)) for n, m, sh, jp, lo, hi in (("x", B, .05, 0, .3, 2), ("x", B, .05, .5, .3, 2), ("x", B, .05, 1., .2, 3), ("x", B, .07, .5, .3, 2), ("x", B, .1, .5, .3, 2), ("x", B, .1, 1., .2, 2), ("no x", B0, .05, .5, .3, 2), ("no x", B0, .07, .5, .3, 2), ("no x", B0, .1, 1., .2, 2))])
    if sys.argv[1] == "size":
        start(B, "qj_j24", "qj_v24"); U = {k: Y.F[k]["qj_v24"] / 24 ** 0 for k in (1, 2)}; m = np.nanmedian(U[1]); print("usual size", m); go([(f"sized by the forecast move^{sp:g}, chance^{jp:g}", lambda k, X, sp=sp, jp=jp: Y.trade(X, Y.F[k][B], chance=Y.F[k]["qj_j24"], jp=jp, size=U[k] / m, sp=sp, **A)) for sp, jp in ((0., .5), (.5, .5), (1., .5), (1.5, .5), (1., 0.))])
    print(round(time.time() - t), "s")
