# sixteenth search: models that keep themselves fresh. The app carries the models of one day; they lose a fifth of the profit in 3 months and two fifths in 12 (z62.py). Here the models of each January stay in use all year, and once a month only what sits in their leaves is moved towards what the last months say (the trees themselves stay).
# usage: UNI=all [DATA=data/new END=2026-12-22] a11.py leaves YEAR NAME H (in which leaf of each tree of the January model every row falls -> data/a11/leaf_<NAME><H>_<YEAR>.npz) | a11.py look NAME H WAY,WAY...   WAY: months:keep:pull[:every]
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, numba as nb, second_fit as SF, rounds.z10 as Z10
END, D = Z10.END, SF.D; OUT = f"{D}/a11"; BACK = 12
@nb.njit(cache=True)
def refit(L, a, b, ok, y, v, lr, keep, l2):      # L: [tree, row] the leaf, rows a to b where ok; v: [tree, leaf] what is in it; tree by tree, as boosting made them: new = keep x old + (1 - keep) x what these rows would put there now; l2: rows of "nothing changes" added to each leaf
    T = L.shape[0]; o = v.copy(); s = np.zeros(b - a)
    for t in range(T):
        G = np.zeros(v.shape[1]); C = np.zeros(v.shape[1]); l = L[t]
        for i in range(a, b):
            if ok[i]: k = l[i]; G[k] += y[i] - s[i - a]; C[k] += 1.
        for k in range(v.shape[1]): o[t, k] = keep * v[t, k] + (1 - keep) * (lr * G[k] + l2 * v[t, k]) / (C[k] + l2)
        w = o[t]
        for i in range(a, b): s[i - a] += w[l[i]]
    return o
@nb.njit(cache=True)
def total(L, a, b, v):
    o = np.zeros(b - a)
    for t in range(L.shape[0]):
        l = L[t]; w = v[t]
        for i in range(a, b): o[i - a] += w[l[i]]
    return o
@nb.njit(cache=True)
def online(L, ti, y, ok, v0, eta, back, h, start):      # the leaves learn as they go: whenever an outcome is known (h + 2 hours later), every leaf that spoke moves by eta x the error; and every hour all go back towards what they were by the share `back`. Forecasts from row `start` on
    n = L.shape[1]; T = L.shape[0]; v = v0.copy(); f = np.zeros(n); a = start; j = start; K = v.shape[1]; last = ti[start]
    while a < n:
        b = a
        while b < n and ti[b] == ti[a]: b += 1
        while j < a and ti[j] + h + 2 <= ti[a]:      # outcomes known by now
            if ok[j]:
                e = eta * (y[j] - f[j])
                for t in range(T): v[t, L[t, j]] += e
            j += 1
        if back > 0:
            g = back * (ti[a] - last)
            for t in range(T):
                for k in range(K): v[t, k] += g * (v0[t, k] - v[t, k])
        last = ti[a]
        for i in range(a, b):
            q = 0.
            for t in range(T): q += v[t, L[t, i]]
            f[i] = q
        a = b
    return f
def label(Z, nm, h):
    if nm == "qj": import rounds.z40 as Z40; return Z40.label(Z, "x")
    return SF.label(Z, "y", h)
def values(m): d = m.dump_model()["tree_info"]; T = len(d); v = np.zeros((T, 64)); [[v.__setitem__((t, q["leaf_index"]), q["leaf_value"]) for q in walk(d[t]["tree_structure"])] for t in range(T)]; return v
def walk(q): return [q] if "leaf_value" in q else walk(q["left_child"]) + walk(q["right_child"])
def worth(ti, p, y): return Z10.worth(ti, p, y, np.ones(len(p), bool))
def look(nm, h, ways, yr):
    lr = .03 if nm == "qj" else .05; z = np.load(f"{OUT}/leaf_{nm}{h}_{yr}.npz"); q, L, v, y = z["ti"], np.ascontiguousarray(z["L"].T), z["v"], np.nan_to_num(z["y"].astype(np.float64)); fine = np.isfinite(z["y"]); ms = list(pd.date_range(f"{yr}-01-01", f"{yr + 1}-01-01", freq="MS")); O = {"of January": z["old"].copy(), "anew every month": z["fresh"]}; at = lambda r: int(np.searchsorted(q, r)); now = q >= SF.row(ms[0]); O["of January"][~now] = np.nan; e0 = np.abs(total(L, 0, 1000, v) - z["old"][:1000]).max(); assert e0 < 1e-5, e0; R = {}
    for w in ways:
        if w[0] == "o": eta, months = (float(x) for x in w[1:].split(":")); g = at(SF.row(ms[0])); o = online(L, q, y, fine, v, eta, 1 / (months * 730) if months else 0., h, g).astype(np.float32); o[:g] = np.nan; O[w] = o; continue
        a_, keep, l2 = (float(x) for x in w.split(":")[:3]); o = np.full(len(q), np.nan, np.float32)
        for a, b in zip(ms, ms[1:]): s = SF.row(a); i, j = at(s), at(SF.row(b)); o[i:j] = total(L, i, j, v if a == ms[0] else refit(L, at(s - a_ * 730), at(s - h - 2), fine, y, v, lr, keep, l2))
        O[w] = o
    H1 = q < SF.row(ms[6]); Y = {k: z[f"y{k}"] for k in (4, 12, 24)}
    for k, p in O.items(): R[k, yr] = [worth(q[now & g], p[now & g], Y[hh][now & g]) for hh in Y for g in (H1, ~H1)] + [np.nansum(p * Y[12]) / np.nansum(np.where(np.isfinite(p * Y[12]), p, 0) ** 2)]
    return R
if __name__ == "__main__":
    t = time.time(); what = sys.argv[1]
    if what == "leaves":
        import lightgbm as lgb, rounds.z21 as Z21
        os.makedirs(OUT, exist_ok=True); yr, nm, h = int(sys.argv[2]), sys.argv[3], int(sys.argv[4]); Z, _ = SF.table(END); P, N = Z10.inputs(Z21.GR, Z); ti = Z["ti"]; y = label(Z, nm, h); ms = list(pd.date_range(f"{yr}-01-01", f"{yr + 1}-01-01", freq="MS")); book = lambda a: lgb.Booster(model_file=f"{Z10.KEEP(f'''{nm}_{'x' if nm == 'qj' else 'y'}{h}''')}_{a.date()}.txt"); old = book(ms[0]); i = np.where((ti >= SF.row(ms[0] - pd.DateOffset(months=BACK))) & (ti < SF.row(ms[-1])))[0]; X = Z10.take(P, i).astype(np.float32); q = ti[i]; fresh = np.full(len(i), np.nan, np.float32); print("rows", X.shape, round(time.time() - t), "s", flush=True)
        for a, b in zip(ms, ms[1:]): te = np.where((q >= SF.row(a)) & (q < SF.row(b)))[0]; fresh[te] = book(a).predict(X[te], num_threads=1)
        L = np.vstack([old.predict(X[k:k + 100000], pred_leaf=True, num_threads=1).astype(np.uint8) for k in range(0, len(X), 100000)]); np.savez(f"{OUT}/leaf_{nm}{h}_{yr}.npz", i=i, ti=q, L=L, v=values(old), y=y[i], fresh=fresh, old=old.predict(X, num_threads=1).astype(np.float32), **{f"y{k}": SF.label(Z, "y", k)[i] for k in (4, 12, 24)}); print(yr, nm, h, L.shape, round(time.time() - t), "s", flush=True)
    if what == "look":
        from multiprocessing import get_context
        nm, h = sys.argv[2], int(sys.argv[3]); ways = sys.argv[4].split(","); YR = (2022, 2023, 2024)
        with get_context("fork").Pool(3) as P: R = dict(kv for r in P.starmap(look, [(nm, h, ways, yr) for yr in YR]) for kv in r.items())
        print(f"{nm} {h} h: worth over 4, 12, 24 hours (January to June / July to December), slope over 12")
        for k in ["of January", "anew every month"] + ways: print(f"{k:20s} " + " | ".join(f"{yr}: " + " ".join(f"{R[k, yr][2 * j]:.4f}/{R[k, yr][2 * j + 1]:.4f}" for j in range(3)) + f" {R[k, yr][6]:.2f}" for yr in YR) + " | mean of the second halves " + " ".join(f"{np.mean([R[k, yr][2 * j + 1] for yr in YR]):.4f}" for j in range(3)), flush=True)
    print(round(time.time() - t), "s")
