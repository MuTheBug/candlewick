# twenty-third search (PROTOCOL23.md, item 1): the forecasts made before the full hour by the app's own kind of models: those of a January that learn as they go (rounds/a13.py, learn3.py). They learn from full hours as before; what they know at each time is kept, and the readings of the earlier hours (rounds/k1.py) are given to them as they were then.
# usage: UNI=all [DATA=data/new END=2026-12-22] k7.py states ON (ON: 2022, 2023, 2024, 2025-2026; -> /dev/shm/k1/s_ON_*.npy) | k7.py check ON MONTH (the full hours' readings of that month: the same forecasts as those of the learning runs in data/a13?) | k7.py make ON MARK FIRST LAST (-> /dev/shm/k1/L<END>_<MARK>_<month>.npz)
import os, sys, time; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, numba as nb, second_fit as SF, learn3 as L3, rounds.a11 as A11, rounds.a12 as A12, rounds.a13 as A13, rounds.a14 as A14, rounds.z21 as Z21, rounds.k1 as K1
OUT = K1.OUT; HS = (8, 12, 24); KEYS = A12.KEYS; TREES = A14.TREES
@nb.njit(cache=True)
def taught(L, ti, y, ok, v0, eta, cap, start, O):      # a15.online with `now` and rows of every fourth hour only: O[k] = the leaves after the k-th lesson; -> the hours the lessons are about
    T, K = v0.shape; v = v0.copy(); G = np.zeros((T, K)); n = len(ti); e = np.zeros(4096); hrs = np.zeros(len(O), np.int64); m = 0; j = start
    while j < n and m < len(O):
        q = j
        while q < n and ti[q] == ti[j]: q += 1
        c = 0; s = 0.
        for i in range(j, q):
            z = 0.
            for t in range(T): z += v[t, L[t, i]]
            e[i - j] = z
            if ok[i]: s += y[i] - z; c += 1
        if c > 9:
            s /= c; ee = 0.
            for i in range(j, q): e[i - j] = y[i] - e[i - j] - s if ok[i] else 0.; ee += e[i - j] ** 2
            G[:] = 0.
            for t in range(T):
                for i in range(j, q): G[t, L[t, i]] += e[i - j]
            r = 0.
            for t in range(T):
                for k in range(K): r += G[t, k] ** 2
            r *= eta / max(ee, 1e-12); g = eta * min(1., cap / max(r, 1e-12))
            for t in range(T):
                for k in range(K): v[t, k] += g * G[t, k]
        O[m] = v; hrs[m] = ti[j]; m += 1; j = q
    return hrs[:m]
@nb.njit(cache=True)
def spoken(L, st, V, o):      # sums of the leaves; st: which state each row is given
    for i in range(L.shape[1]):
        z = 0.; k = st[i]
        for t in range(L.shape[0]): z += V[k, t, L[t, i]]
        o[i] = z
class Fourth(A13.Hours):      # the rows of every fourth hour alone (the readings of the others were not kept)
    def __init__(s, yr, before=8, last=None): s.T = [Z21.table(0)]; t = s.T[0][0]; a, b = SF.row(f"{yr}-01-01") - 24 * before, SF.row(f"{(last or yr) + 1}-01-01"); s.at = np.where((t >= a) & (t < b))[0]; s.at = s.at[np.argsort(t[s.at], kind="stable")]; s.ti = t[s.at]; s.ph = np.zeros(len(s.at), int); s.first = SF.row(f"{yr}-01-01"); s.n = len(s.at)
def years(on): a = [int(x) for x in on.split("-")]; return a[0], a[-1]
def nets_of(yr): return [dict(np.load(f"{OUT}/n_{yr}_{q}_every_1-100000.npz", allow_pickle=True)) for q in range(4)] if os.environ.get("MODELS") == "all" else [dict(np.load(A13.kept(yr, n) + ".npz", allow_pickle=True)) for n in (("qmplace_net0", "qmplace_net1", "qmplace_net2", "qmplace_net3") if yr < 2024 else ("qmplace_net0", "qmplace_net1", "qm24place_net2", "qm24place_net3"))]
MODELS = os.environ.get("MODELS", ""); PRE = {"": "L", "every": "E", "all": "N", "other": "F"}[MODELS]      # every: trees that learned from the rows of every hour (rounds/k9.py); -> E<END>_<MARK>_<month>.npz; all: trees, networks and jumps that did; -> N<END>_...; other: as every, trees from other seeds; -> F<END>_...
TT, NT = {"other": "other", "": ""}.get(MODELS, "every"), "every" if MODELS == "all" else ""      # whose states
def tree(yr, nm, h): return f"{OUT}/m_{yr}_{nm[:2]}{h}_{dict(qm=2, qn=3)[nm[:2]] + 10 * (MODELS == "other")}_every.txt" if MODELS else A13.kept(yr, f"{nm[:2]}_y{h}") + ".txt"
def leaves(m, X): return np.ascontiguousarray(m.predict(X, pred_leaf=True, num_threads=1).T.astype(np.uint8))
def states(on, what=("trees", "nets")):
    import lightgbm as lgb
    t0 = time.time(); yr, last = years(on); H = Fourth(yr, 8, last); ti = H.ti; X = np.empty((H.n, 211), np.float32)
    for a in range(0, H.n, 50000): i = np.arange(a, min(a + 50000, H.n)); X[i] = Z21.some(H.T[0], H.at[i])
    Y = {h: H.closes(h).astype(np.float64) for h in HS}; hours = len(np.unique(ti)); print(on, H.n, "rows of every fourth hour,", hours, "hours", round(time.time() - t0), "s", flush=True)
    if "trees" in what:
        for nm, h in TREES:
            m = lgb.Booster(model_file=tree(yr, nm, h)); v = A11.values(m); v = v[:, :int(np.nonzero((v != 0).any(0))[0].max()) + 1]; L = leaves(m, X); y = Y[h]; O = np.lib.format.open_memmap(f"{OUT}/s_{on}_{nm}{TT}.npy", "w+", np.float32, (hours + 1, *v.shape)); O[0] = v; hrs = taught(L, ti, np.nan_to_num(y), np.isfinite(y), v, 1e-5, .1, int(np.searchsorted(ti, H.first - (h + 2))), O[1:]); np.save(f"{OUT}/h_{on}_{nm}{TT}.npy", np.r_[-1, hrs + h + 2]); print(nm, len(hrs), "lessons", round(time.time() - t0), "s", flush=True)      # the hours from which on each state is known
    if "nets" in what:
        N = nets_of(yr); sd = N[0]["sd"]; ix = [SF.HS.index(h) for h in HS]; y = np.stack([Y[h] / sd[j] for h, j in zip(HS, ix)], 1); u, at = np.unique(ti, return_index=True); at = np.r_[at, len(ti)]; Q = np.concatenate([A12.shaped(X[at[a]:at[min(a + 500, len(u))]], at[a:min(a + 500, len(u)) + 1] - at[a], N[0]) for a in range(0, len(u), 500)]); del X; go = [q for q, t in enumerate(u) if t >= H.first and t - 28 >= u[0]]; np.save(f"{OUT}/h_{on}_nets{NT}.npy", np.r_[-1, u[go]]); w = {int(t): slice(at[q], at[q + 1]) for q, t in enumerate(u)}
        for r, n in enumerate(N):
            n = {k: np.asarray(n[k][:, ix] if k == "c" else n[k][ix] if k == "cb" else n[k], float) for k in KEYS}; s = dict(k=0, m={k: np.zeros_like(x) for k, x in n.items()}, v={k: np.zeros_like(x) for k, x in n.items()}); O = {k: np.lib.format.open_memmap(f"{OUT}/s_{on}_net{r}_{k}{NT}.npy", "w+", np.float32, (len(go) + 1, *x.shape)) for k, x in n.items()}; [O[k].__setitem__(0, x) for k, x in n.items()]
            for q, g in enumerate(go):
                j = w.get(int(u[g]) - 28); j is not None and np.isfinite(y[j]).sum() >= L3.FEW * 3 and L3.lesson(n, s, Q[j].astype(float), y[j]); [O[k].__setitem__(q + 1, x) for k, x in n.items()]
            print("net", r, len(go), "lessons", round(time.time() - t0), "s", flush=True)
def forecast(on, X, hi, now):      # X: 211 readings of whole hours in their order, hi: hours; now: the hour up to which the models have learned
    import lightgbm as lgb
    yr, _ = years(on); T = np.zeros(len(X)); o = np.zeros(len(X))
    for nm, h in TREES: H = np.load(f"{OUT}/h_{on}_{nm}{TT}.npy"); st = np.searchsorted(H, now, side="right") - 1; a, b = st.min(), st.max() + 1; V = np.array(np.load(f"{OUT}/s_{on}_{nm}{TT}.npy", mmap_mode="r")[a:b]); spoken(leaves(lgb.Booster(model_file=tree(yr, nm, h)), X), st - a, V, o); T += .5 * (24 / h) ** .5 / 4 * o
    T += lgb.Booster(model_file=f"{OUT}/m_{yr}_qj24_2_every.txt" if MODELS == "all" else A13.kept(yr, "qj_x24") + ".txt").predict(X, num_threads=1); N0 = nets_of(yr)[0]; ix = [SF.HS.index(h) for h in HS]; w = np.array([N0["sd"][j] * (24 / h) ** .5 / 3 * .5 / 4 for h, j in zip(HS, ix)]); _, at = np.unique(hi, return_index=True); at = np.r_[at, len(hi)]; Q = A12.shaped(X, at, N0); H = np.load(f"{OUT}/h_{on}_nets{NT}.npy"); st = np.searchsorted(H, now[at[:-1]], side="right") - 1; a, b = st.min(), st.max() + 1
    for r in range(4):
        S = {k: np.array(np.load(f"{OUT}/s_{on}_net{r}_{k}{NT}.npy", mmap_mode="r")[a:b]) for k in KEYS}
        for q in range(len(at) - 1): j = st[q] - a; T[at[q]:at[q + 1]] += L3.net({k: x[j] for k, x in S.items()}, Q[at[q]:at[q + 1]])[0] @ w
    return T
if __name__ == "__main__":
    t0 = time.time(); what, on = ARGS[:2]
    if what == "states": states(on, ARGS[2].split(",") if len(ARGS) > 2 else ("trees", "nets"))
    elif what == "check":
        yr, last = years(on); H = Fourth(yr, 0, last); a = SF.row(f"{ARGS[2]}-01"); b = a + 24 * 28; k = np.where((H.ti >= a) & (H.ti < b))[0]; X = Z21.some(H.T[0], H.at[k]); p = forecast(on, X, H.ti[k], H.ti[k]); want = np.zeros(len(k))
        for n, w, s in [(n, "cn1e-5:4", .5 * (24 / h) ** .5 / 4) for n, h in TREES] + [("nets", "cau1e-4", .5), ("qj24", "0:4", 1.)]:
            x = np.full(H.n, np.nan)
            for q in (0,): m = H.ph == q; at, v = A14.piece(0, q, n, on, w); e = np.full(max(at.max(), H.at[m].max()) + 1, np.nan); e[at] = v; x[m] = e[H.at[m]]
            want += s * x[k]
        ok = np.isfinite(want); print(on, ARGS[2], ok.sum(), "forecasts; likeness", round(np.corrcoef(p[ok], want[ok])[0, 1], 6), "slope", round((p[ok] * want[ok]).sum() / (want[ok] ** 2).sum(), 4), "largest difference", np.abs(p[ok] - want[ok]).max(), "of", want[ok].std())
    else:
        import tails as TL, relearn as RL, appengine3 as A3, rounds.w4 as W4, rounds.a5 as A5
        ph, first, last = int(ARGS[2]), ARGS[3], ARGS[4]; END = A13.END; G = TL.load(END, *TL.UNIS["all"]); pr = RL.premium(G); crowd = W4.crowd_data(G); print("read", round(time.time() - t0), "s", flush=True); K1.workers()
        for a, b in zip(d := list(pd.date_range(first, last, freq="MS")), d[1:]):
            f = f"{OUT}/{PRE}{END}_{ph:02d}_{a:%Y-%m}.npz"
            if not K1.mine(f): continue
            i = min(SF.row(b), len(G["c"]) - 2); W = A3.window(G, pr, crowd, i, days=A3.DAYS + (b - a).days); W = K1.shifted(W, ph) if ph else W; s = np.arange(SF.row(a), i) - W["first"]; X, names, hi, ci = A3.readings(W, s); K1.older(X, names, hi, ci) if ph else None; h = hi + W["first"]; p = forecast(on, X.astype(np.float32), h, h - (1 if ph else 0)); o = np.full((len(s), len(W["syms"])), np.nan, np.float32); o[hi - s[0], ci] = p; np.savez(f, p=o, syms=W["syms"], first=W["first"] + s[0]); g = f"{OUT}/{END}_{ph:02d}_{a:%Y-%m}.npz"
            if a.year < 2025 and not os.path.exists(g): o = np.full(o.shape, np.nan, np.float32); o[hi - s[0], ci] = A5.predict(A5.models(a), X, hi); np.savez(g, p=o, syms=W["syms"], first=W["first"] + s[0])      # and by the models fitted anew every month, as rounds/k1.py does it
            os.remove(f + ".now"); print(f"{a:%Y-%m}", o.shape, "hours with minutes", round(W.get("share", 1.), 3), round(time.time() - t0), "s", flush=True)
    print(round(time.time() - t0), "s", flush=True); K1.done()
