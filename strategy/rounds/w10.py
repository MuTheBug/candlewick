# eleventh search: labels without what the peers explain. For each row: what the coin did beyond all the others over the next H hours, in units of its own usual size. usage: w10.py END
import sys, time, numpy as np, pandas as pd, tails as TL, engine2 as E2
from rounds.w2 import D, HS, ahead
from rounds.w4 import inverse
def precision(G, hl=180, s=.4):      # one inverse correlation matrix a day, from 4-hour moves up to its 00:00: yields (rows, coins, P)
    U, v = G["U"], G["vol"]; n, N = U.shape; lc = np.log(G["c"][3::4]); r4 = np.diff(lc, axis=0, prepend=np.nan); vl = np.vstack([np.full((1, N), np.nan), v[3::4][:-1]]) * 2; ok = np.isfinite(r4) & np.isfinite(vl); C = E2.corr(np.where(ok, np.clip(r4 / vl, -5, 5), 0.), ok, float(hl), 6, s)
    for d in range(1, n // 24 + (n % 24 > 0)):      # decisions from 00:00 (row 24 d - 1) to 23:00
        a, b = d * 24 - 1, min(n, d * 24 + 23); act = np.where(U[a:b].any(0))[0]
        if len(act) >= 5 and d < len(C): yield a, b, act, inverse(C[d][np.ix_(act, act)].astype(float))
if __name__ == "__main__":
    t = time.time(); end = sys.argv[1]; G = TL.base(E2.load(end)); z = np.load(f"{D}/w2_{end}{E2.TAG}.npz", allow_pickle=True); hi, ci = z["ti"], z["ci"]; m2 = np.array(E2.minutes(G, ["m2"])["m2"]); c = pd.DataFrame(G["c"]).ffill(limit=72).values; pf = np.full(c.shape, np.nan); pf[:-1] = np.where(np.isfinite(m2[1:]), m2[1:], c[:-1]); pf = np.where(np.isfinite(c), pf, np.nan); L = list(precision(G)); o = {}
    for H in HS:
        y = ahead(pf, G["fund"], H) / (G["vol"] * H ** .5); y = np.clip(y, -8, 8); e = np.full(y.shape, np.nan, np.float32)
        for a, b, act, P in L: x = y[a:b][:, act]; e[a:b, act] = np.where(np.isfinite(x), np.nan_to_num(x) @ P / np.sqrt(np.diag(P)), np.nan)
        o[f"e{H}"] = e[hi, ci]; print(H, "h: label spread", round(float(np.nanstd(o[f"e{H}"])), 3), "| its correlation with the label without the market", round(float(pd.Series(o[f"e{H}"]).corr(pd.Series(z[f"y{H}"] / z["vol"] / H ** .5))), 3))
    np.savez(f"{D}/w10_{end}{E2.TAG}.npz", **o); print(round(time.time() - t), "s")
