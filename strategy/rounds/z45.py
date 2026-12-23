# fifteenth search: the fast learner of z31.py (ridge on the readings' places, updated every day, forgetting with a half-life of days) for the rows at and between the marks. usage: UNI=all [DATA END] z45.py FIRST LAST H:HALFLIFE:RIDGE ...   -> data/z10a[h]_<END>_qr<HALFLIFE>_y<H>.npy
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, second_fit as SF, rounds.z10 as Z10, rounds.z31 as Z31
END, D = Z10.END, SF.D
def grab(h, a, b): H = f"h{h}" if h else ""; x = np.asarray(np.load(f"{D}/z38{H}_{END}_place.npy", mmap_mode="r")[a:b]).astype(np.float32); return np.where(x == 255, 0., (x + .5) / 31.5 - 1).astype(np.float32)
if __name__ == "__main__":
    t0 = time.time(); first, last = SF.row(sys.argv[1]), SF.row(sys.argv[2]); Z, X = SF.table(END); ti = Z["ti"]; J = [(int(a), float(b), float(c)) for a, b, c in (x.split(":") for x in sys.argv[3:])]; TI = [np.load(f"{D}/s2a{f'h{h}' if h else ''}_{END}_rows.npz", allow_pickle=True)["ti"] for h in range(4)]; O = {j: [np.full(len(t), np.nan, np.float32) for t in TI] for j in J}; Y = {h: Z31.centre(ti, np.where(np.isfinite(SF.label(Z, "y", h)), SF.label(Z, "y", h), np.nan)) for h in {j[0] for j in J}}; p = np.load(f"{D}/z38_{END}_place.npy", mmap_mode="r").shape[1]; A = {j: np.zeros((p, p)) for j in J}; b = {j: np.zeros(p) for j in J}; q = {j: 0 for j in J}
    for d in range((ti[0] + 1) // 24, (last + 1) // 24):
        w = {}
        for j in J:
            h, hl, rg = j; a = .5 ** (1 / hl); e = int(np.searchsorted(ti, d * 24 - 1 - h - 2)); A[j] *= a; b[j] *= a
            if e > q[j]: k = slice(q[j], e); x = grab(0, q[j], e); g = np.isfinite(Y[h][k]); x = x[g]; A[j] += x.T @ x; b[j] += x.T @ Y[h][k][g]; q[j] = e
            if d * 24 - 1 >= first and np.trace(A[j]) > 0: w[j] = np.linalg.solve(A[j] + rg * np.trace(A[j]) / p * np.eye(p), b[j])
        if w:
            for m, t in enumerate(TI):
                u, v = np.searchsorted(t, d * 24 - 1), np.searchsorted(t, d * 24 + 23)
                if v > u: x = grab(m, u, v); [O[j][m].__setitem__(slice(u, v), x @ w[j]) for j in J]
    for j in J: [np.save(f"{D}/z10a{f'h{m}' if m else ''}_{END}_qr{j[1]:g}_y{j[0]}.npy", SF.daily(o, j[0]).astype(np.float32)) for m, o in enumerate(O[j])]
    print("done", [o.shape for o in O[J[0]]], round(time.time() - t0), "s")
