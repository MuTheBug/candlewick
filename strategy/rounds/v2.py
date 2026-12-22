# tenth search, step 2: the re-learning model on 2021-07..2023-12, each quarter predicted by a model fitted before it. usage: v2.py H BACK(0 = all) LATE NAME [key=value ...]
import sys, time, numpy as np, pandas as pd, relearn as RL
def table(Z, p, H, late=1):
    ti, y, c = Z["ti"], Z[f"y{H}_{late}"], Z["cost"]; k = np.isfinite(p) & np.isfinite(y); ti, y, c, p, v = ti[k], np.clip(y[k], -.6, 1.5), c[k], p[k], Z["vol"][k]; d = pd.DatetimeIndex(RL.TL.T0 + pd.to_timedelta(ti + 1, "h")); hy = d.year.values * 2 + (d.month.values > 6); z, r = RL.zr(p, ti), RL.zr(y / v, ti); o = []
    for h in np.unique(hy):
        j = hy == h; ic = pd.Series(z[j] * r[j]).groupby(ti[j]).mean() * 3; q = p * v * H ** .5; a = q[j] > 2 * c[j]; b = q[j] < -2 * c[j]; s = np.where(a, 1, np.where(b, -1, 0)); g = s * y[j]; n = int((s != 0).sum()); o.append(f"{h // 2}H{h % 2 + 1}: IC {ic.mean():+.3f}, top/bottom tenth {1e4 * y[j][z[j] > .8].mean():+.0f}/{1e4 * y[j][z[j] < -.8].mean():+.0f} bps, expected > round trip: {n / j.sum():.1%} {(1e4 * (g.sum() - 2 * (c[j] * (s != 0)).sum()) / max(n, 1)):+.0f} bps net")
    return o
if __name__ == "__main__":
    H, back, late, nm = int(sys.argv[1]), int(sys.argv[2]) or None, int(sys.argv[3]), sys.argv[4]; par = {a.split("=")[0]: float(a.split("=")[1]) if "." in a else int(a.split("=")[1]) for a in sys.argv[5:]}; trees = par.pop("trees", 200); z = np.load(f"{RL.D}/relearn_2024-01-01.npz", allow_pickle=True); Z = {k: z[k] for k in z.files}; t = time.time()
    p = RL.walk(Z, H, "2021-07-01", "2024-01-01", back, 3, trees, late, par); np.save(f"{RL.D}/v2_{nm}.npy", p); print(f"== {nm}: {H} h ahead, past {back or 'all'} months, {trees} trees, {par} | {time.time() - t:.0f} s\n  " + "\n  ".join(table(Z, p, H)), flush=True)
