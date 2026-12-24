"""The models the app uses from 0.25.0 on (fifteenth search, PROTOCOL15.md), fitted once more on every outcome known at the end of the data: four of boosted trees, one more for what lies beyond four usual moves, four small networks. Written as one small file of plain numbers, read by src/auto/learned_models.cpp.
From 0.26.0 on (sixteenth search, PROTOCOL16.md) they learn as they go: learning() is what the app does with every outcome it comes to know.
NOOI=1: the same without open interest and accounts, to fall back on when Bybit's do not look like the ones learned from. AS=2026-01-01: the models of that month instead (those with open interest were fitted for the search, the others by fit), to check the app's learning on days that have passed.
usage: UNI=all DATA=data/new END=2026-12-22 [NOOI=1] learn3.py fit qm_y8|qn_y8|qm_y12|qn_y12|jump|net0|net1|net2|net3      -> data/models/final[_plain]_<END>_<name>.txt|.npz (a minute or two each)
       ... learn3.py write OUT | learn3.py embed IN OUT NAME"""
import os, sys, struct, time, zlib; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, second_fit as SF, learn as L, rounds.z10 as Z10, rounds.z21 as Z21
END, D, PLAIN = Z10.END, SF.D, bool(os.environ.get("NOOI")); TREES = [("qm_y8", 8, 2), ("qn_y8", 8, 3), ("qm_y12", 12, 2), ("qn_y12", 12, 3)]; NETS = range(4); OUT = (8, 12, 24); AS = os.environ.get("AS"); ITS = {"jump": "qj_x24", "net0": "qmplace_net0", "net1": "qmplace_net1", "net2": "qm24place_net2", "net3": "qm24place_net3"}; name = lambda x: f"{D}/models/plain_{END}_{x}_{AS}" if AS and PLAIN else f"{D}/models/z10a_{END}_{ITS.get(x, x)}_{AS}" if AS else f"{D}/models/final{'_plain' if PLAIN else ''}_{END}_{x}"
ETA, CAP, STEP, LATE, BEHIND, EVERY, FEW = 1e-5, .1, 1e-4, 2, 28, 4, 10      # learning as it goes: how far a leaf moves for an error of 1; no lesson moves its own coins' forecasts by more than this share of their errors; how far a weight of a network moves at a time; a tree model's outcome over h hours teaches it h + LATE hours later, the networks' three together after BEHIND hours; from the coins of every so many-th hour, when what became of that many is known
def fit(n):      # as z21.py, z40.py and z10.py fit them every month, on everything known at END
    t = time.time(); Z, X = SF.table(END); ti, s = Z["ti"], SF.row(AS or END)
    if n.startswith("net"):
        P, N = Z10.inputs(Z21.GR, Z); SF.TI[0] = ti; Y = np.stack([SF.label(Z, "y", h) for h in SF.HS] + [SF.label(Z, "e", h) for h in SF.HS], 1).astype(np.float32); X, R, same = Z10.seen(Z, P, N, "place"); tr = np.where(ti < s - 50)[0]; K = SF.knots(X[tr[:: max(1, len(tr) // 60000)]]); sd = np.nanstd(Y[tr], 0); t1, p1, x1, m1 = SF.rows_of(X, R, tr, K); Q = SF.fit_net_rows(x1, t1, p1, m1, Y[tr] / sd, int(n[3:]), **{**SF.NET, "epochs": 3}); np.savez(name(n) + ".npz", knots=K, sd=sd, same=same, names=np.array(N), **{k: np.asarray(v) for k, v in Q.items()})
    else:
        import lightgbm as lgb, rounds.z40 as Z40
        h, sd = (24, 2) if n == "jump" else {a: (b, c) for a, b, c in TREES}[n]; y = Z40.label(Z, "x") if n == "jump" else SF.label(Z, "y", h); PAR = {**Z21.PAR, "seed": sd, "bagging_seed": sd + 100, "feature_fraction_seed": sd + 200, **(dict(learning_rate=.03, num_leaves=15) if n == "jump" else {})}; full = lgb.Dataset(Z21.F(int((AS or END)[:4])), params=PAR).construct(); tr = np.where((ti < s - h - 2) & np.isfinite(y))[0]; sub = full.subset(tr).construct(); sub.set_label(y[tr]); lgb.train(PAR, sub, 200).save_model(name(n) + ".txt")
    print(n, "without open interest" if PLAIN else "", len(tr), "rows", round(time.time() - t), "s", flush=True)
def crowd(names): return [i for i, n in enumerate(names) if "open" in n or "accounts" in n]      # the readings of open interest and accounts
def spread(b, ti):      # of each hour: the middle and the 10-90% width among its coins, of readings in their usual shape; hours with fewer than 5 coins left out
    g = pd.DataFrame(b).groupby(ti); n = g.count().values >= 5; m, w = g.median().values, (g.quantile(.9) - g.quantile(.1)).values; return np.where(n, m, np.nan), np.where(n, w, np.nan), np.sort(np.unique(ti))
def shape(q, x): return np.where(np.isfinite(x), np.interp(x, *q) if len(q[0]) > 1 else 0., np.nan)      # one reading in its usual shape; missing stays missing
def write(out):
    import lightgbm as lgb
    from scipy.special import ndtri
    Z, _ = SF.table(END); P, names = Z10.inputs(Z21.GR, Z); names = [str(n) for n in names]; ti = Z["ti"]; to = int(pd.Timestamp(AS or END).timestamp()); o = bytearray(b"CWLEARN4") + struct.pack("<qI", to, len(names))
    for n in names: o += struct.pack("<B", len(n)) + n.encode()
    o += struct.pack("<I", len(TREES) + 1)
    for n, h, w in [(n, h, .5 * (24 / h) ** .5 / len(TREES)) for n, h, _ in TREES] + [("jump", 24, 1.)]:      # half of the forecast from the trees, half from the networks, and what the jump model adds
        T = lgb.Booster(model_file=name(n) + ".txt").dump_model()["tree_info"]; o += struct.pack("<dBI", w, h if n != "jump" else 0, len(T))      # 0: it stays as it is, the others learn
        for t in T: o += L.packed(t)
    N = [np.load(name(f"net{s}") + ".npz") for s in NETS]; same = N[0]["same"]; own = np.where(~same)[0]; h1, h2 = N[0]["a"].shape[1], N[0]["b"].shape[1]; o += struct.pack("<IIIII", len(N), int(same.sum()), len(own), h1, h2); assert all((n["same"] == same).all() and n["a"].shape == (len(names), h1) and (n["sd"] == N[0]["sd"]).all() for n in N); H = [SF.HS.index(h) for h in OUT]; o += struct.pack("<I", len(OUT))
    for h, j in zip(OUT, H): o += struct.pack("<Bfd", h, N[0]["sd"][j], (24 / h) ** .5 / len(OUT) * .5 / len(N))      # of the networks' outputs those that count: hours, the unit they are fitted in, the weight in the forecast
    def knots(K, j): kj, ix = np.unique(K, return_index=True); g = ndtri(np.linspace(.002, .998, len(K))).astype(np.float32); return struct.pack("<BI", j, len(kj)) + kj.astype("<f4").tobytes() + g[ix].astype("<f4").tobytes()
    assert all((n["knots"] == N[0]["knots"]).all() for n in N)
    for q, j in enumerate(np.where(same)[0]): o += knots(N[0]["knots"][:, q], j)
    o += bytes(own.astype(np.uint8))
    for n in N:
        for x in (n["a"], n["ab"], n["b"], n["bb"], n["c"][:, H], n["cb"][H]): o += np.asarray(x).astype("<f4").tobytes()
    C = crowd(names); o += struct.pack("<I", len(C))
    if C:      # what is usual of open interest and accounts, by quarter since 2022: the lowest and the highest middle, the narrowest and the widest spread of the coins (means over the hours of a quarter)
        k = np.where((ti >= SF.row("2022-01-01")) & ((ti + 1) % 24 == 0))[0]; X = Z10.take(P, k)[:, C]; tr = np.random.default_rng(0).choice(np.where(ti < SF.row(END))[0], 60000, replace=False); K = SF.knots(Z10.take(P, np.sort(tr))[:, C]); b = []
        for q, j in enumerate(C): e = knots(K[:, q], j); o += e; n = (len(e) - 5) // 8; v = np.frombuffer(e, "<f4", 2 * n, 5); b.append(shape((v[:n], v[n:]), X[:, q]))
        m, w, u = spread(np.stack(b, 1), ti[k]); t = SF.T0 + pd.to_timedelta(u + 1, unit="h"); y = np.asarray(t.year * 4 + (t.month - 1) // 3); m, w = (pd.DataFrame(x).groupby(y).mean().values for x in (m, w)); o += np.stack([m.min(0), m.max(0), w.min(0), w.max(0)]).astype("<f4").tobytes()
    o += struct.pack("<I", zlib.crc32(bytes(o))); open(out, "wb").write(o); print(out, len(o), "bytes, learned to", pd.Timestamp(to, unit="s"), len(names), "readings", len(C), "of them on open interest and accounts"); return read(out)
def read(path):
    b = open(path, "rb").read(); assert b[:8] == b"CWLEARN4" and struct.unpack("<I", b[-4:])[0] == zlib.crc32(b[:-4]); at = 8; to, ni = struct.unpack_from("<qI", b, at); at += 12; names, M, N = [], [], []
    def take(*s): nonlocal at; k = int(np.prod(s)); x = np.frombuffer(b, "<f4", k, at).reshape(s); at += 4 * k; return x
    def knots(n):
        nonlocal at; o = []
        for _ in range(n): j, k = struct.unpack_from("<BI", b, at); at += 5; o.append((j, take(k), take(k)))
        return o
    for _ in range(ni): k = b[at]; names.append(b[at + 1:at + 1 + k].decode()); at += 1 + k
    nm, = struct.unpack_from("<I", b, at); at += 4
    for _ in range(nm): f, h, nt = struct.unpack_from("<dBI", b, at); at += 13; T, at = L.unpacked(b, at, nt); M.append((f, h, T))
    nn, ns, no, h1, h2, k = struct.unpack_from("<IIIIII", b, at); at += 24; outs = [struct.unpack_from("<Bfd", b, at + 13 * q) for q in range(k)]; at += 13 * k; same = knots(ns); own = np.frombuffer(b, "u1", no, at).astype(int); at += no
    for _ in range(nn): N.append(dict(a=take(ni, h1), ab=take(h1), b=take(2 * h1, h2), bb=take(h2), c=take(h2, k), cb=take(k)))
    nc, = struct.unpack_from("<I", b, at); at += 4; look = knots(nc); usual = take(4, nc) if nc else np.zeros((4, 0)); assert at == len(b) - 4; return dict(to=to, names=names, models=M, same=same, own=own, nets=N, outs=outs, look=look, usual=usual)
def seen(F, X, hi): B = np.stack([np.nan_to_num(shape(q, X[:, j])) for j, *q in F["same"]], 1).astype(np.float32); return np.hstack([B, SF.place(hi, X[:, F["own"]])])      # what the networks see
def wake(x): return x / (1 + np.exp(-x))
def net(n, Q): a = Q @ n["a"] + n["ab"]; h = wake(a); u = np.hstack([h, np.repeat(h.mean(0, keepdims=True), len(h), 0)]); b = u @ n["b"] + n["bb"]; return wake(b) @ n["c"] + n["cb"], (a, h, u, b)      # Q: all coins of one hour; every coin sees the mean of the field
def predict(F, X, hi, parts=False):      # X: [row, F's readings], rows of whole hours (every coin looked at then) in the order of the hours hi -> a day's move beyond the market, in daily volatilities of the coin
    T = sum(f * L.tree_sum(M, X) for f, _, M in F["models"]); Q = seen(F, X, hi); w = np.array([s * f for _, s, f in F["outs"]]); P = np.zeros(len(X)); at = np.r_[np.unique(hi, return_index=True)[1], len(hi)]
    for a, b in zip(at[:-1], at[1:]): P[a:b] = sum(net(n, Q[a:b])[0] @ w for n in F["nets"])
    return (T, P) if parts else T + P
def lesson(n, s, Q, y):      # one step of the network n on the coins of one hour. y: [coin, output] what became of them, in the outputs' units, NaN: not known; s: what the steps need of those before
    o, (a, h, u, b) = net(n, Q); k = np.isfinite(y); e = np.where(k, 2 * (o - np.nan_to_num(y)), 0.) / k.sum(); slope = lambda x: (lambda g: g * (1 + x * (1 - g)))(1 / (1 + np.exp(-x))); G = dict(c=wake(b).T @ e, cb=e.sum(0)); d = e @ n["c"].T * slope(b); G.update(b=u.T @ d, bb=d.sum(0)); d = d @ n["b"].T; H = h.shape[1]; d = (d[:, :H] + d[:, H:].sum(0) / len(Q)) * slope(a); G.update(a=Q.T @ d, ab=d.sum(0)); s["k"] += 1; k = s["k"]
    for q, g in G.items(): s["m"][q] = .9 * s["m"][q] + .1 * g; s["v"][q] = .999 * s["v"][q] + .001 * g * g; n[q] = n[q] - STEP * min(k / 100, 1.) * (s["m"][q] / (1 - .9 ** k)) / (np.sqrt(s["v"][q] / (1 - .999 ** k)) + 1e-8)
def leaves(M, X):      # [tree, row]: which leaf speaks
    o = np.empty((len(M), len(X)), np.uint8)
    for t, (nd, lv) in enumerate(M): one = [(nd, np.arange(len(lv), dtype=float))]; o[t] = L.tree_sum(one, X)
    return o
def learning(F, X, hi, Y, at):      # as predict, but from the decision after hour `at` on, where the fit ended, the models learn from every outcome when it is known. hi: hours, the first (0) one from 00:00 UTC on, none left out; Y: {hours: outcomes in usual sizes, NaN where not known}
    import rounds.a15 as A15
    P = np.zeros(len(X)); Q = seen(F, X, hi).astype(float); w = np.array([s * f for _, s, f in F["outs"]]); y = np.stack([Y[h] / s for h, s, _ in F["outs"]], 1); first = lambda h: int(np.searchsorted(hi, at - h - LATE))
    for f, h, M in F["models"]:
        S = leaves(M, X); v = np.zeros((len(M), max(len(lv) for _, lv in M))); o = np.zeros(len(X))
        for t, (_, lv) in enumerate(M): v[t, :len(lv)] = lv; o += v[t][S[t]]
        if h: s = first(h); o[s:] = A15.online(S, hi.astype(np.int64), np.nan_to_num(Y[h]), np.isfinite(Y[h]), v, ETA, CAP, 0., 0., h, s, EVERY, np.zeros(99999), True)[0][s:]
        P += f * o
    u, a = np.unique(hi, return_index=True); a = np.r_[a, len(hi)]; where = {t: slice(a[q], a[q + 1]) for q, t in enumerate(u)}
    for n in F["nets"]:
        n = {k: np.asarray(x, float) for k, x in n.items()}; z = lambda: {k: np.zeros_like(x) for k, x in n.items()}; s = dict(k=0, m=z(), v=z())
        for t in u:
            if t >= at and (t + 1) % EVERY == 0 and t - BEHIND in where: r = where[t - BEHIND]; np.isfinite(y[r]).sum() >= FEW * y.shape[1] and lesson(n, s, Q[r], y[r])
            P[where[t]] += net(n, Q[where[t]])[0] @ w
    return P
SLACK, WIDTH, KNOWN, ALIKE, ODD = .5, 1.5, .8, .7, 3      # what still counts as looking like the numbers it learned from
def looks(F, X, hi, p, q):      # do these numbers on open interest and accounts look like the ones F learned from? X: F's readings at the hours hi (as in predict), p: forecasts with them, q: without
    b = np.stack([shape(k, X[:, j]) for j, *k in F["look"]], 1); m, w, _ = spread(b, hi); m, w = np.nanmean(m, 0), np.nanmean(w, 0); lo, hi_, wl, wh = F["usual"]; n = [F["names"][j] for j, *_ in F["look"]]; a = [n.index("open interest 1h"), n.index("accounts long")]; known = np.isfinite(b[:, a]).all(1).mean(); odd = ~((m >= lo - SLACK) & (m <= hi_ + SLACK) & (w >= wl / WIDTH) & (w <= wh * WIDTH)); like = np.corrcoef(p, q)[0, 1]; return dict(used=bool(known >= KNOWN and odd.sum() <= ODD and like >= ALIKE), known=known, odd=[n[i] for i in np.where(odd)[0]], like=like, middle=m, width=w)
def embed(path, out, what):      # what: Full (with open interest) or Plain
    b = open(path, "rb").read(); F = read(path); p = b + b"\0" * (-len(b) % 8); w = [f"0x{x:x}" for x in struct.unpack(f"<{len(p) // 8}Q", p)]; to = pd.Timestamp(F["to"], unit="s")
    open(out, "w").write(f"// The learned engine's models ({len(F['names'])} readings), fitted on data to {to:%Y-%m-%d %H:%M} UTC. Generated by strategy/learn3.py. Do not edit.\nconstexpr size_t k{what}Bytes = {len(b)};\nconst uint64_t k{what}Words[] = {{\n" + "".join(",".join(w[i:i + 8]) + ",\n" for i in range(0, len(w), 8)) + "};\n"); print(out, len(b), "bytes, learned to", to)
def check(F):      # against LightGBM and the networks as they were fitted, on the last ten days
    import lightgbm as lgb, jax.numpy as jnp, rounds.z43 as Z43
    Z, _ = SF.table(END); P, _ = Z10.inputs(Z21.GR, Z); ti = Z["ti"]; k = np.where(ti >= ti.max() - 240)[0]; X = Z10.take(P, k); t = ti[k]; T, Q = predict(F, X, t, True); want = .5 * np.mean([SF.daily(lgb.Booster(model_file=name(n) + ".txt").predict(X), h) for n, h, _ in TREES], 0) + lgb.Booster(model_file=name("jump") + ".txt").predict(X); print("trees: largest difference", np.abs(want - T).max(), "of", want.std()); w = 0.
    for s in NETS:
        n = np.load(name(f"net{s}") + ".npz"); _, at = np.unique(t, return_index=True); g, p, (H, C) = SF.seat(t); x = np.zeros((H, C, X.shape[1]), np.float32); m = np.zeros((H, C), np.float32); x[g, p] = np.hstack([SF.bell(X[:, n["same"]], n["knots"]), Z43.places(X[:, ~n["same"]].astype(np.float32), np.r_[at, len(t)])]); m[g, p] = 1; o = np.asarray(SF.net({q: jnp.asarray(n[q]) for q in ("a", "ab", "b", "bb", "c", "cb")}, jnp.asarray(x), jnp.asarray(m)))[g, p] * n["sd"]; w = w + .5 * np.mean([SF.daily(o[:, SF.HS.index(h)], h) for h in OUT], 0) / len(NETS)
    print("networks: largest difference", np.abs(w - Q).max(), "of", w.std(), "| share of the networks in the whole", round(float(np.corrcoef(w, T + Q)[0, 1]), 3))
if __name__ == "__main__":
    if sys.argv[1] == "fit": fit(sys.argv[2])
    elif sys.argv[1] == "embed": embed(*sys.argv[2:5])
    else: check(write(sys.argv[2]))
