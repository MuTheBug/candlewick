# sixteenth search: an app that never gets new models but learns as it goes, hour by hour. The nine models of each January stay in use all year; every outcome, when it is known, moves the leaves that spoke (trees) or all weights by one small step (networks). a11.py and a12.py looked at the forecasts, here they are made for every hour, to be traded.
# usage (YEAR: 2024, or 2023-2024 for the models of January 2023 used until the end of 2024; QUIET=1 says nothing about how good they are): UNI=all [DATA=data/new END=2026-12-22] a13.py trees YEAR NAME H ETA:EVERY[:PULL],... | nets YEAR STEP,...      -> data/a13/<phase>_<NAME><H>_<YEAR>_<way>.npy: forecasts for the rows of that year; ETA 0: the January model as it is; EVERY: learn from the rows of every hour (1) or of every fourth (4); s in front: the safe step of a15.py; c: that, with the outcomes from the closes of the hours (a20.py); cn: that, with the errors the leaves make as they are by now, from the first hour the fit has not seen (as in the app); networks: au in front: the short way of a12.py; @big or @small behind (twenty-fourth search): only the rows of coins that trade $10M a day and more on Bybit, or only those of the others, teach
import os, sys, time; os.environ.setdefault("UNI", "all"); os.environ.setdefault("XLA_FLAGS", "--xla_cpu_multi_thread_eigen=false intra_op_parallelism_threads=1"); os.environ.setdefault("JAX_PLATFORMS", "cpu")
import numpy as np, pandas as pd, numba as nb, second_fit as SF, rounds.z10 as Z10, rounds.z21 as Z21, rounds.a11 as A11, rounds.a15 as A15
END, D = Z10.END, SF.D; OUT = os.environ.get("A13_OUT", f"{D}/a13")
class Hours:      # the rows of all four phases of a year in the order of the hours
    def __init__(s, yr, before=8, last=None):      # before: days before the year, for the networks' first steps; last: the last year the models of `yr` are used in
        s.T = [Z21.table(h) for h in range(4)]; a, b = SF.row(f"{yr}-01-01") - 24 * before, SF.row(f"{(last or yr) + 1}-01-01"); s.k = [np.where((t[0] >= a) & (t[0] < b))[0] for t in s.T]; ti = np.concatenate([t[0][k] for t, k in zip(s.T, s.k)]); ph = np.concatenate([np.full(len(k), q) for q, k in enumerate(s.k)]); s.o = np.argsort(ti, kind="stable"); s.ti = ti[s.o]; s.ph = ph[s.o]; s.at = np.concatenate(s.k)[s.o]; s.first = SF.row(f"{yr}-01-01"); s.n = len(ti)
    def readings(s, i):      # of the rows i (in the order of the hours)
        X = np.empty((len(i), 211), np.float32)
        for q in range(4):
            m = s.ph[i] == q
            if m.any(): X[m] = Z21.some(s.T[q], s.at[i[m]])
        return X
    def rows(s, f):      # a column of the four tables of rows
        o = np.full(s.n, np.nan, np.float32)
        for q in range(4): z = np.load(f"{D}/s2a{f'h{q}' if q else ''}_{END}_rows.npz", allow_pickle=True); m = s.ph == q; o[m] = f(z)[s.at[m]]
        return o
    def closes(s, h):      # the outcomes as the app can know them (a20.py): rows of every fourth hour only
        z = np.load(f"{D}/s2a_{END}_rows.npz", allow_pickle=True); y = np.load(f"{D}/a20_{END}.npz")[f"y{h}"]; m = s.ph == 0; o = np.full(s.n, np.nan, np.float32); o[m] = np.clip(y / (z["vol"] * h ** .5), -4, 4)[s.at[m]]; return o
    def size(s, yr):      # which rows are of coins that trade $10M a day and more, on Bybit's scale
        import rounds.z33 as Z, rounds.a14 as A14
        X = Z.load(1 if yr < 2024 else 2 if yr == 2024 else 3); o = np.zeros(s.n, bool); assert X["end"] == END
        for q in range(4): t, c = A14.where(X, q); k = s.ph == q; t, c = t[s.at[k]], c[s.at[k]]; o[k] = (c >= 0) & (np.nan_to_num(X["G"]["adv"][np.maximum(t, 0), np.maximum(c, 0)]) >= 1e7)
        return o
    def save(s, name, p):
        os.makedirs(OUT, exist_ok=True)
        for q in range(4): m = (s.ph == q) & (s.ti >= s.first); np.savez(f"{OUT}/{q}_{name}.npz", at=s.at[m].astype(np.int32), p=p[m].astype(np.float32))
def kept(yr, n): return f"{D}/models/z10a_{'2024-01-01' if yr < 2024 else '2026-12-22'}_{n}_{yr}-01-01"      # the model of a January, whichever table is read
def label(nm, h): return (lambda z: A11.label(z, nm, h)) if nm == "qj" else (lambda z: np.clip(z[f"y{h}"] / (z["vol"] * h ** .5), -4, 4))
if __name__ == "__main__":
    t = time.time(); what, (yr, last) = sys.argv[1], (lambda y: (int(y[0]), int(y[-1])))(sys.argv[2].split("-")); on = sys.argv[2]
    if what == "trees":
        import lightgbm as lgb
        nm, h = sys.argv[3], int(sys.argv[4]); ways = sys.argv[5].split(","); H = Hours(yr, 1, last); m = lgb.Booster(model_file=kept(yr, f"{nm}_{'x' if nm == 'qj' else 'y'}{h}") + ".txt"); v = A11.values(m); L = np.empty((len(v), H.n), np.uint8)
        for a in range(0, H.n, 100000): i = np.arange(a, min(a + 100000, H.n)); L[:, i] = m.predict(H.readings(i), pred_leaf=True, num_threads=1).T
        y = H.rows(label(nm, h)).astype(np.float64); fine = np.isfinite(y); y = np.nan_to_num(y); print(yr, nm, h, "rows", H.n, round(time.time() - t), "s", flush=True); Y = {q: H.rows(label("", q)) for q in (4, 12)}; late = H.ti >= SF.row(f"{last}-07-01"); big = H.size(yr) if "@" in sys.argv[5] else None
        for way in ways:
            w, _, who = way.partition("@"); eta, ev, pull = (float(x) for x in (w.lstrip("csn") + ":0").split(":")[:3]); yy, ff = (y, fine) if w[0] != "c" else (lambda q: (np.nan_to_num(q), np.isfinite(q)))(H.closes(h).astype(np.float64)); ff = ff & (big == (who == "big")) if who else ff; p = A15.online(L, H.ti, yy, ff, v, eta, .1, 0., 0., h, int(np.searchsorted(H.ti, H.first - (h + 2 if "n" in w else 0))), int(ev), np.zeros(99999), "n" in w)[0] if w[0] in "sc" else A11.online(L, H.ti, y, fine & ((H.ti + 1) % int(ev) == 0), v, eta, 1 / (pull * 730) if pull else 0., h, int(np.searchsorted(H.ti, H.first))) if eta else A11.total(L, 0, H.n, v); H.save(f"{nm}{h}_{on}_{way}", p); os.environ.get("QUIET") or print(f"   {w:12s} worth over 4, 12 hours " + " ".join("/".join(f"{Z10.worth(H.ti, p, Y[q], g & (H.ti >= H.first)):.4f}" for g in (~late, late)) for q in Y), round(time.time() - t), "s", flush=True)
    if what == "nets":
        import jax, jax.numpy as jnp, rounds.a12 as A12
        H = Hours(yr, last=last); nets = [dict(np.load(kept(yr, n) + ".npz", allow_pickle=True)) for n in (("qmplace_net0", "qmplace_net1", "qmplace_net2", "qmplace_net3") if yr < 2024 else ("qmplace_net0", "qmplace_net1", "qm24place_net2", "qm24place_net3"))]; u = np.arange(H.ti[0], H.ti[-1] + 1); at = np.searchsorted(H.ti, np.r_[u, u[-1] + 1]); g = H.ti - u[0]; c = np.arange(H.n) - at[g]; C = np.diff(at).max(); assert all((n["same"] == nets[0]["same"]).all() and (n["knots"] == nets[0]["knots"]).all() for n in nets); sd = nets[0]["sd"]; f = lambda P, x, m: SF.net(P, x[None], m[None])[0]
        Y = np.stack([H.rows(label("", q)) for q in SF.HS] + [H.rows(lambda z, q=q: np.clip(z[f"e{q}"], -4, 4)) for q in SF.HS], 1); hs = [SF.HS.index(q) for q in (8, 12, 24)]; day = np.array([(24 / q) ** .5 for q in (8, 12, 24)]) / 3; own = [w for w in sys.argv[3].split(",") if w[0] == "c"]; assert not own or len(own) == len(sys.argv[3].split(",")), "closes for all ways or none"; Y[:, hs] = np.stack([H.closes(q) for q in (8, 12, 24)], 1) if own else Y[:, hs]; late = H.ti >= SF.row(f"{yr}-07-01"); start = int(np.searchsorted(u, H.first)); LATE = 52
        def loss(P, x, m, y, w): e = (f(P, x, m) - y) * w; return (e * e).sum() / jnp.maximum(w.sum(), 1.)
        G = jax.grad(loss); K = A12.KEYS
        def go(S_, T, A, lr, adam, LATE):
            X, M, Y, W, j0 = A
            def one(S_, t):      # t: hour of the piece at hand; a step every fourth hour on the outcomes of 52 hours before, then the forecast
                P, m1, m2, k = S_; i = t - j0; b = i - LATE
                def learn(S_):
                    P, m1, m2, k = S_; d = G(P, X[b].astype(jnp.float32), M[b], Y[b], W[b]); k = k + 1; m1 = jax.tree.map(lambda a, b: .9 * a + .1 * b, m1, d); m2 = jax.tree.map(lambda a, b: .999 * a + .001 * b * b, m2, d); P = jax.tree.map(lambda p, a, b, q: p - lr * jnp.where(adam, jnp.minimum(k / 100, 1.) * (a / (1 - .9 ** k)) / (jnp.sqrt(b / (1 - .999 ** k)) + 1e-8), q), P, m1, m2, d); return P, m1, m2, k
                S_ = jax.lax.cond((U0 + t + 1) % 4 == 0, learn, lambda s: s, S_); return S_, f(S_[0], X[i].astype(jnp.float32), M[i])
            return jax.lax.scan(one, S_, T)
        U0 = int(u[0]); go = jax.jit(go, static_argnums=5)
        ways = sys.argv[3].split(","); z = lambda P: jax.tree.map(jnp.zeros_like, P); big = H.size(yr) if "@" in sys.argv[3] else None; St = {(w, n): (lambda P: (P, z(P), z(P), 0.))({k: jnp.asarray(q[k]) for k in K}) for w in ways for n, q in enumerate(nets)}; out = {w: np.full(H.n, np.nan) for w in ways}; print(yr, "rows", H.n, "hours", len(u), "coins at most", C, round(time.time() - t), "s", flush=True); step = 744
        for a in range(start, len(u), step):
            b = min(a + step, len(u)); j0 = a - LATE; i = np.arange(at[j0], at[b]); X = np.zeros((step + LATE, C, 211), np.float16); g_, c_ = g[i] - j0, c[i]; X[g_, c_] = A12.shaped(H.readings(i), at[j0:b + 1] - at[j0], nets[0]); M = np.zeros(X.shape[:2], np.float32); M[g_, c_] = 1; y = np.zeros(X.shape[:2] + (10,), np.float32); y[g_, c_] = np.nan_to_num(Y[i] / sd); W = np.zeros_like(y); W[g_, c_] = np.isfinite(Y[i]); A = tuple(jnp.asarray(x) for x in (X, M, y, W)) + (j0,); r = np.arange(at[a], at[b]); T = jnp.arange(a, b)
            for w in ways:
                w0, _, who = w.partition("@"); lr, ad, us = float(w0.lstrip("cau")), "a" in w0, "u" in w0; Q = 0.; B_ = (A[0], A[1], A[2], A[3] * np.isin(np.arange(10), hs), A[4]) if us else A
                if who: m_ = np.zeros(X.shape[:2], np.float32); m_[g_, c_] = big[i] == (who == "big"); B_ = (*B_[:3], B_[3] * m_[:, :, None], B_[4])
                for n in range(len(nets)): St[w, n], o = go(St[w, n], T, B_, lr, ad, 28 if us else 52); Q = Q + (np.asarray(o)[g[r] - a, c[r]] * sd)[:, hs] @ day / len(nets)
                out[w][r] = Q
        L = {q: H.rows(label("", q)) for q in (4, 12, 24)}; k = H.ti >= H.first
        for w in ways: H.save(f"nets_{on}_{w}", out[w]); os.environ.get("QUIET") or print(f"   {w:12s} worth over 4, 12, 24 hours " + " ".join("/".join(f"{Z10.worth(H.ti, out[w], L[q], v & k):.4f}" for v in (~late, late)) for q in L), round(time.time() - t), "s", flush=True)
    print(round(time.time() - t), "s")
