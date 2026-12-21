"""The frozen settings recomputed every 8 hours on "days" that end at 00:00, 08:00 and 16:00 UTC, through the code the app mirrors.
usage: roll.py books END | show TAG(train|valid|holdout)"""
import json, os, sys
from concurrent.futures import ProcessPoolExecutor
import numpy as np, pandas as pd
import engine as E, signals as S, live as V, bybit_search as B, ml, search8 as Q
C = json.load(open("bybit_configs.json"))["frozen"]; END = {"train": "2024-01-01", "valid": "2025-01-01", "holdout": "2026-11-30"}
def init(end, off):
    raw0 = np.load
    if off:
        z = np.load(f"{E.D}/panel_o{off}.npz", allow_pickle=True); P = {k: z[k] for k in z.files}; P["dates"] = pd.DatetimeIndex(P["dates"]); n = int((P["dates"] < pd.Timestamp(end) - pd.Timedelta(days=1)).sum()); keep = np.isfinite(P["close"][:n]).any(0)
        P = {k: v[:n] if k == "dates" else v[keep] if k == "syms" else v[:n][:, keep] for k, v in P.items()}; rv = P.pop("rv4")
        P["adv"] = np.nan_to_num(pd.DataFrame(np.where(P["qv"] > 0, P["qv"], np.nan)).rolling(30, min_periods=5).median().values) * B.LIQ; P["age"] = np.cumsum(np.isfinite(P["close"]), 0); P["crypto"] = np.array([s not in E.NOT_CRYPTO for s in P["syms"]])
        B.P = P; L = V.live_panel(P, rv); L["high"], L["low"] = P["high"], P["low"]; B.L = L; B.C.clear()
    else: B.init(end)
def job(a): end, off, part = a; init(end, off); return sum(B.build(c) for c in C[part::2]) / 50, B.P["syms"], np.array(B.P["dates"])
def finish(L, W0, vt, scale=True, disp=True, win=240):
    x = S.vol_target(L, W0, V.net(L, W0), vt, max_gross=1e9, max_w=1e9); a = max(1., vt / .4) if scale else 1.
    if disp: x = x * boost(L, win)[:, None]
    lo = np.full(x.shape[1], -.05 * a); lo[[L["btc"], L["eth"]]] = -.25 * a; x = np.clip(x, lo, .25 * a); return x * np.minimum(1, 3 * a / np.maximum(np.abs(x).sum(1, keepdims=True), 1e-9))
def boost(L, win=240):   # 0.6 when funding is about the same everywhere, 1.4 when it differs most, against the last `win` days
    f = L["fs"].rolling(3, min_periods=1).mean().where(S.universe(L, 60)); return (.6 + .8 * f.std(axis=1).rolling(win, min_periods=60).rank(pct=True).fillna(.5)).values
def grid(G, Ws):         # three daily books -> the 8h clock, each held until the next one is due
    ix = {s: i for i, s in enumerate(G["syms"])}; W = np.zeros((G["T"], len(ix)))
    for off, (w, sy, d) in Ws.items():
        r = ((d - np.datetime64("2020-01-01")) / np.timedelta64(8, "h")).astype(int) + 2 + off // 8; g = r < G["T"]; c = np.array([ix.get(s, -1) for s in sy]); W[np.ix_(r[g], c[c >= 0])] = w[g][:, c >= 0]
    a, b = np.roll(W, 1, 0), np.roll(W, 2, 0); a[:1] = 0; b[:2] = 0; return (W + a + b) / 3      # the mean of the last three: smoother, a third of the trading
if __name__ == "__main__":
    tag = sys.argv[1]; end = END[tag]; sp = {"train": ("train",), "valid": ("train", "valid"), "holdout": ("holdout",)}[tag]
    G = ml.load(end, 8); f = f"{E.D}/roll_{tag}.npz"
    if not os.path.exists(f):
        with ProcessPoolExecutor(3) as ex: R = list(ex.map(job, [(end, o, p) for o in (0, 8, 16) for p in (0, 1)]))
        np.savez_compressed(f, **{f"{k}{o}": v for i, o in enumerate((0, 8, 16)) for k, v in zip("Wsd", (R[2 * i][0] + R[2 * i + 1][0], R[2 * i][1], R[2 * i][2]))})
    z = np.load(f, allow_pickle=True); Bk = {o: (z[f"W{o}"], z[f"s{o}"], z[f"d{o}"]) for o in (0, 8, 16)}
    Fin = {}; J = ([(v, s, d) for v in (.4, .6, .8) for s, d in ((False, False), (True, False), (True, True))] if tag == "train" else [(v, True, d) for v in (.4, .6, .8) for d in (False, True)])
    for o in (0, 8, 16): init(end, o); [Fin.setdefault(j, {}).update({o: (finish(B.L, Bk[o][0], *j),) + Bk[o][1:]}) for j in J]
    for j in J:
        s = Q.sim(G, grid(G, Fin[j])); print(f"vol {j[0]} {'limits scaled' if j[1] else 'limits fixed '} {'funding boost' if j[2] else '-':13s}", " | ".join(ml.line(G, s, *E.SPLITS[q]) for q in sp), flush=True)
    for v in (.4, .6): s = Q.sim(G, grid(G, Fin[(v, True, True)]), mult=2.); print(f"vol {v} boost, 2x costs", " | ".join(ml.line(G, s, *E.SPLITS[q]) for q in sp), flush=True)
