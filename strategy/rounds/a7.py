# sixteenth search: how good are the forecasts made at half past, alone and together with those of the full hour (each cuts the past into other hours, so part of what is wrong with one is not wrong with the other)?
# usage: UNI=all a7.py good [MONTHS]
import sys, time
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.a6 as A6, rounds.z1 as Z1
def good(M=2):
    for k in (1, 2):
        V = A6.grid(k, M); X, G = V["X"], V["G"]; p0 = np.load(f"{Z.D}/a1_{k}.npz")["p"].astype(float); P = np.concatenate([p0[:, None], A6.ahead(X, M, X["end"])], 1); n, _, N = P.shape; p = P.reshape(n * M, N); U = np.repeat(Z1.universe(X["G"], 400, 1.5e6), M, 0); pf = pd.DataFrame(G["pf"]).ffill(limit=8).values; r = np.nan_to_num(G["r"] - G["pay"]); b = np.where(np.isfinite(G["beta"]), G["beta"], 1.); x = r - b * r[:, [G["btc"]]]; c = np.cumsum(np.vstack([np.zeros(N), x]), 0); v = G["vol"]; T = n * M; lag = lambda z, j: np.vstack([np.full((j, N), np.nan), z[:-j]]); have = np.isfinite(p[1::M]).any(1); have = np.repeat(have, M) & (np.arange(T) > 48)
        F = {"now": p, "half an hour old": lag(p, 1), "an hour old": lag(p, 2), "now + half an hour old": .5 * p + .5 * lag(p, 1), "now + an hour old": .5 * p + .5 * lag(p, 2), "now x2 + half + hour": .5 * p + .25 * lag(p, 1) + .25 * lag(p, 2), "the last four": .25 * (p + lag(p, 1) + lag(p, 2) + lag(p, 3)), "three full hours": (p + lag(p, 2) + lag(p, 4)) / 3}; ok = U & np.isfinite(v) & have[:, None] & np.all([np.isfinite(f) for f in F.values()], 0); print(f"stretch {k}: rows {ok.sum()}, months {have.sum() / M / 730:.1f}")
        for w, phase in (("decided at the full hour", 0), ("decided at half past", 1)):
            for nm, f in F.items():
                o = []
                for h in (1, 4, 12, 24):
                    e = np.minimum(np.arange(T) + h * M, T); y = c[e] - c[:T]; m = ok & (np.arange(T) % M == phase)[:, None] & (np.arange(T) < T - h * M)[:, None]; g = np.where(m, f, 0.); q = np.where(m, y / v, 0.); cnt = m.sum(1); s = lambda z: z - (z.sum(1) / np.maximum(cnt, 1))[:, None] * m; g, q = s(g), s(q); q = np.clip(q, -4 * (h / 24) ** .5 * 2, 4 * (h / 24) ** .5 * 2); o.append((g * q).sum() / np.sqrt((g * g).sum() * (q * q).sum()))
                print(f"  {w:26s} {nm:26s} " + " ".join(f"{z:.4f}" for z in o), flush=True)
if __name__ == "__main__":
    t = time.time(); print("correlation of forecast and what came over the next 1, 4, 12, 24 hours, among the coins"); good(); print(round(time.time() - t), "s")
