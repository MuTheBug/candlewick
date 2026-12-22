# tenth search, for the app: the C++ port against the Python reference on real dates (and on the made-up market). usage: x9.py PROGRAM DIR SEED N
import sys, os, struct, subprocess, numpy as np, pandas as pd, tails as TL, relearn as RL, learn as L, appengine as A, engine as E, test_vector_learned as TV
from rounds.x3 import load, P
def dump(f, W, book):
    at = (W["t"][-1] - pd.Timestamp("1970-01-01")).total_seconds(); first = int(at) // 3600 - A.HOURS; day = (first + np.arange(A.HOURS)) // 24 - first // 24; D = day.max() + 1; one = np.array([np.where(day == k)[0][0] for k in range(D)]); N = len(W["syms"]); fl = lambda x: np.asarray(x, np.float32).tobytes(); raw = W["raw"]; mem = W["Uday"][one] if "Uday" in W else W["U"][one]
    with open(f, "wb") as o:
        o.write(struct.pack("<dii", at, N, D))
        for j in range(N): b = W["syms"][j].removesuffix("USDT").encode(); o.write(struct.pack("<i", len(b)) + b + struct.pack("<d", at - W["age"][-1, j] * 3600)); [o.write(fl(x[:, j])) for x in (raw, W["h"], W["l"], W["qv"], W["fund"], W["prem"])]; o.write(mem[:, j].astype(np.uint8).tobytes()); o.write(np.asarray(W["adv"][one, j], float).tobytes())
        o.write(np.asarray(book[-541:], float).tobytes())
def compare(f, W, d):
    b = np.fromfile(f + ".out", float, 4); N = len(W["syms"]); r = np.fromfile(f + ".out", np.uint8)[32:]; dd = np.frombuffer(r[: 4 * N * 8].tobytes(), float).reshape(4, N); X = np.frombuffer(r[4 * N * 8:].tobytes(), np.float32).reshape(N, 51); last = d["hi"] == A.HOURS - 1; Y = d["X"][last]; c = d["ci"][last]; e = np.abs(X[c] - Y) / np.maximum(np.abs(Y), 1e-3 if False else np.nanstd(Y, 0) + 1e-9); nan = (np.isnan(X[c]) != np.isnan(Y)).sum(); worst = np.nanmax(e, 0); k = worst.argsort()[::-1][:3]; m0, m1 = np.nan_to_num(d["mu"][-1]), np.nan_to_num(dd[1])
    print(f"{W['t'][-1]}: {N} coins, {len(c)} forecast (C++ {b[3]:.0f}), {b[2]:.2f} s | inputs: NaN differ {nan}, worst off {', '.join(f'{A.L.read.__name__ and names[i]} {worst[i]:.1e}' for i in k)} | forecasts off {np.abs(m0 - m1).max() / max(np.abs(m0).max(), 1e-12):.1e} of the largest | scales {b[0] / d['engine_scale'] - 1:+.1e} {b[1] / d['scale'] - 1:+.1e} | weights off {np.abs(dd[0] - d['weights']).sum():.1e} of {np.abs(d['weights']).sum():.2f}", flush=True)
if __name__ == "__main__":
    prog, dr = sys.argv[1:3]; F = L.read(f"{E.D}/engine_model.bin"); names = F["names"]; J = []; W = TV.market(); W["Uday"] = W["U"] | ~np.isfinite(W["c"]) & np.where(np.arange(24) == 23, np.arange(A.HOURS)[:, None] >= 3368, True); f = f"{dr}/m0"; B = TV.book(); dump(f, W, B); J.append((f, W, A.decide(W, F, B)))
    if int(sys.argv[4]):
        G, mix, eng, bk = load("test"); a, b = P["test"]; H = TL.load("2026-12-02"); pr = RL.premium(H); full = {s: i for i, s in enumerate(G["syms"])}; col = np.array([full.get(s, -1) for s in H["syms"]]); ts = np.sort(np.random.default_rng(int(sys.argv[3])).choice(np.where((G["t"] >= a) & (G["t"] < b))[0], int(sys.argv[4]), replace=False))
        for t in ts: i = 4 * t + 3; B = np.where(col >= 0, bk[t + 1 - A.HOURS // 4:t + 1][:, col], 0.); keep = H["U"][i + 1 - A.HOURS:i + 1].any(0) | (np.abs(B[-541:]) > 0).any(0); W = A.window(H, pr, i, keep); f = f"{dr}/m{t}"; dump(f, W, B[:, keep]); J.append((f, W, A.decide(W, F, B[:, keep])))
    subprocess.run([prog] + [j[0] for j in J], check=True); [compare(*j) for j in J]
