"""Engine sanity: hand-computed P&L, drift turnover, funding sign, and a causality test on real signals."""
import sys
import numpy as np, pandas as pd
import engine as E, signals as S

def toy():
    T, N = 4, 2
    ex = np.array([[100, 50], [110, 50], [121, 25], [121, 25.]])
    P = dict(tradable=np.ones((T, N), bool), slip=np.zeros((T, N)), fund=np.zeros((T, N)))
    r = np.zeros((T, N)); r[:-1] = ex[1:] / ex[:-1] - 1; P["r"] = r
    return P

def test_pnl_and_cost():
    P = toy(); W = np.zeros((4, 2)); W[0] = [1, 0]; W[1] = [0.5, -0.5]
    s = E.simulate(P, W)
    assert np.isclose(s["net"][0], 0.10 - 1 * E.FEE)
    assert np.isclose(s["turn"][1], 0.5 + 0.5)                       # drifted weight is exactly 1.0 -> 0.5
    assert np.isclose(s["price"][1], 0.5 * 0.1 + 0.5 * 0.5)
def test_funding_sign():
    P = toy(); P["fund"][0] = [0.001, 0]; W = np.zeros((4, 2)); W[0] = [1, 0]
    assert np.isclose(E.simulate(P, W)["fund"][0], -0.001)
    W[0] = [-1, 0]; assert np.isclose(E.simulate(P, W)["fund"][0], 0.001)
def test_band_matches_no_band():
    P = toy(); W = np.random.default_rng(0).normal(size=(4, 2))
    assert np.allclose(E.simulate(P, W, band=1e-12)["price"], E.simulate(P, W)["price"])
def test_causality():
    """scrambling everything after row k must not move any weight at or before k"""
    k = 1500
    def weights(P):
        P = S.prep(P); U = S.universe(P, 40); out = [S.trend(P, U), S.breakout(P, U)]
        out += [S.xs(P, U, f(P), smooth=3) for f in S.FACTORS.values()]
        return [S.vol_target(P, W, E.simulate(P, W)["net"])[: k + 1] for W in out]
    A = E.load(); a = weights(A); B = E.load(); rng = np.random.default_rng(1)
    for f in ("close", "high", "low", "qv", "tbqv", "rv", "fsig", "exec", "last", "fund", "ret_last4h"):
        X = B[f]; X[k + 1:] = X[k + 1:] * rng.uniform(0.5, 2, X[k + 1:].shape)
    B["r"][k:] = rng.normal(size=B["r"][k:].shape) * 0.05            # r[k] is only realised after k+1
    adv = pd.DataFrame(np.where(B["qv"] > 0, B["qv"], np.nan)).rolling(30, min_periods=5).median().values
    B["adv"] = np.nan_to_num(adv)
    for x, y in zip(a, weights(B)): assert np.allclose(x, y), "look-ahead!"

if __name__ == "__main__":
    want = sys.argv[1:]
    for n, f in list(globals().items()):
        if n.startswith("test_") and (not want or n in want): f(); print("ok", n)
