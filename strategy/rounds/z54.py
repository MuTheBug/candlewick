# fifteenth search: the order book. A ridge regression on readings of the book, fitted anew every month on the months before, forecasts what the mix leaves open; and trees on the same readings. Judged on 2023-04..2023-12 and 2024.
# usage: UNI=all z54.py make | look | trade ...
import os, sys, time, glob
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.z36 as Y, rounds.z51 as S, rounds.z52 as B, rounds.z53 as K
D = Z.D; HS = (1, 2, 4, 8, 12, 24); FROM = "2023-01"
def shells(O):      # [hour, coin, which, side, shell]: money within 1%, from 1 to 2, 2 to 3, 3 to 5, and all of 5%
    v = np.where(O > 0, O, np.nan); o = np.empty((*O.shape[:2], 2, 2, 5), np.float32)
    for s, ix in enumerate(((4, 3, 2, 0), (5, 6, 7, 9))): c = [v[..., j] for j in ix]; o[:, :, :, s, 0] = c[0]; o[:, :, :, s, 1] = c[1] - c[0]; o[:, :, :, s, 2] = c[2] - c[1]; o[:, :, :, s, 3] = c[3] - c[2]; o[:, :, :, s, 4] = c[3]
    return np.where(o > 0, o, np.nan)
def readings(O, G):      # {name: matrix}
    m = shells(O); adv = np.maximum(G["adv"], 1e5) / 1440; L = {}; NAMES_ = ("0-1%", "1-2%", "2-3%", "3-5%", "0-5%"); lg = np.log(m); del m
    for w, q in ((0, "hour"), (1, "now")):
        for j, n in enumerate(NAMES_): L[f"lean {n} {q}"] = lg[:, :, w, 0, j] - lg[:, :, w, 1, j]
    for j, n in enumerate(NAMES_):
        x = L[f"lean {n} hour"].astype(np.float64); d, wk = K.mean(x, 24), K.mean(x, 168); L[f"lean {n} day"] = d; L[f"lean {n} week"] = wk; L[f"lean {n} now less day"] = L[f"lean {n} now"] - d; L[f"lean {n} 4h less day"] = K.mean(x, 4) - d
    for s, side in enumerate(("buy", "sell")):
        for j in (0, 4): x = (lg[:, :, 0, s, j] - np.log(adv)).astype(np.float64); d = K.mean(x, 24); L[f"{side} money {NAMES_[j]}"] = d; L[f"{side} money {NAMES_[j]} now less day"] = lg[:, :, 1, s, j] - np.log(adv) - d; L[f"{side} money {NAMES_[j]} day less week"] = d - K.mean(x, 168)
    return L
def make(k):
    t0 = time.time(); z = dict(np.load(f"{D}/z51_{k}.npz")); X = Z.load(k); G = X["G"]; O = K.books(X, [f for f in glob.glob(f"{B.HOME}/*.npz") if (os.path.basename(f) < "2024") == (k == 1) or os.path.basename(f)[:7] == "2023-12"]); L = readings(O, G); del O; t, i = z["t"], z["i"]; w = z["mo"] >= FROM; t, i = t[w], i[w]; have = np.isfinite(L["lean 0-5% hour"][t, i]); t, i = t[have], i[have]; U = np.zeros(G["pf"].shape, bool); U[t, i] = True; F = np.zeros((len(t), len(L)), np.float32)
    for j, (n, x) in enumerate(L.items()): lo, hi = np.nanquantile(x[t, i][::7], (.005, .995)); x = np.clip(x, lo, hi); F[:, j] = np.nan_to_num(S.own(x, U)[t, i])
    ys = np.stack([np.clip(S.own(S.ahead(X, h), U), -4, 4)[t, i] for h in HS], 1).astype(np.float32); np.savez(f"{D}/z54_{k}.npz", t=t, i=i, F=F, Y=ys, mo=z["mo"][w][have], names=np.array(list(L)), mix=z["F"][w][have][:, 0]); print(k, F.shape, round(time.time() - t0), "s", flush=True)
def load(): return [dict(np.load(f"{D}/z54_{k}.npz")) for k in (1, 2)]
def walk(T, j, lam=.01, cols=None, first=3, net=True):      # month by month: what the readings say about the move that the mix leaves open (net) -> [forecast of each stretch] in usual moves over the horizon
    c = np.arange(T[0]["F"].shape[1]) if cols is None else np.array(cols); sd = np.sqrt((T[0]["F"].astype(np.float64) ** 2).mean(0)); GA = np.zeros((len(c), len(c))); GB = np.zeros(len(c)); n = 0; mm = my = 0.; out = []; months = 0; b = None
    for z in T:
        P = np.full(len(z["t"]), np.nan, np.float32); e = np.flatnonzero(np.r_[True, z["mo"][1:] != z["mo"][:-1]]); e = np.r_[e, len(z["mo"])]
        for a, q in zip(e, e[1:]):
            F = (z["F"][a:q][:, c] / sd[c]).astype(np.float64)
            if months >= first: b = np.linalg.solve(GA / n + lam * np.eye(len(c)), GB / n); P[a:q] = F @ b
            m = np.searchsorted(z["t"][a:q], z["t"][q - 1] - HS[j]); y = np.nan_to_num(z["Y"][a:a + m, j].astype(np.float64)); x = z["mix"][a:a + m].astype(np.float64); mm += x @ x; my += x @ y; y = y - x * (my / mm if net else 0.); GA += F[:m].T @ F[:m]; GB += F[:m].T @ y; n += m; months += 1
        out.append(P)
    return out, b
def quality(T, P, j, with_mix=True):      # worth of the mix, of the book's forecast, and of both (weights from the first stretch)
    o = []; w0 = None
    for z, p in zip(T, P):
        k = np.isfinite(p) & np.isfinite(z["Y"][:, j]); a, b, y = z["mix"][k].astype(np.float64), p[k].astype(np.float64), z["Y"][k, j].astype(np.float64)
        if w0 is None: w0 = np.linalg.lstsq(np.stack([a, b], 1), y, rcond=None)[0]
        d = pd.Series((b - a * (a @ b) / (a @ a)) * y).groupby(z["t"][k] // 24).sum(); o.append(f"mix {S.worth(a, y):.4f}, book {S.worth(b, y):.4f} (t beyond the mix {d.sum() / np.sqrt((d ** 2).sum()):.1f}), both {S.worth(a * w0[0] + b * w0[1], y):.4f}")
    return " | ".join(o)
if __name__ == "__main__":
    t0 = time.time()
    if sys.argv[1] == "make": [make(k) for k in (1, 2)]
    if sys.argv[1] == "look":
        T = load()
        for j, h in enumerate(HS):
            for lam in ((.01,) if h not in (4,) else (.001, .01, .1, 1.)): P, b = walk(T, j, lam); print(f"next {h} h, {lam:g}: " + quality(T, P, j), flush=True)
            if h == 4: print("   " + ", ".join(f"{n} {v:+.3f}" for v, n in sorted(zip(b, T[0]["names"]), key=lambda x: -abs(x[0]))[:14]))
    print(round(time.time() - t0), "s")
