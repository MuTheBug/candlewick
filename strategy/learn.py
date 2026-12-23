"""The learned engine's six models for the app: fitted on every outcome known at the end of the data, written as one small file of plain numbers (read by src/auto/learned.cpp).
usage: learn.py fit END NAME      -> data/learn_<END>_<NAME>.txt (one of the six; a minute each, run them side by side)
       learn.py write END OUT     -> OUT (binary), and prints what it holds
       learn.py embed IN OUT      -> the same file as C++ numbers, for src/auto/learned_model.inc"""
import sys, struct, time, zlib, numpy as np, pandas as pd, relearn as RL
D = RL.D; SM = dict(num_leaves=15, min_data_in_leaf=5000); MODELS = {"small12": (12, SM), "small": (24, SM), "small48": (48, SM), "h12": (12, {}), "base": (24, {}), "h48": (48, {})}      # as tested (rounds/v8.py)
def fit(end, name):
    import lightgbm as lgb
    H, par = MODELS[name]; z = np.load(f"{D}/relearn_{end}.npz", allow_pickle=True); y = np.clip(z[f"y{H}_1"] / (z["vol"] * H ** .5), -4, 4); k = np.isfinite(y); t = time.time(); b = lgb.train({**RL.P0, **par, "num_threads": 1}, lgb.Dataset(z["X"][k], y[k], free_raw_data=True), 200); b.save_model(f"{D}/learn_{end}_{name}.txt"); last = pd.Timestamp("2020-01-01") + pd.Timedelta(hours=int(z["ti"][k].max()) + 1); print(name, int(k.sum()), "rows, last decision learned from", last, round(time.time() - t), "s", flush=True)
def down(x):      # the largest float32 not above x: for a float32 input, input <= x is then the same question
    f = np.float32(x); return f if float(f) <= x else np.nextafter(f, np.float32(-np.inf))
def packed(t):      # one tree of LightGBM's dump_model as bytes
    nodes, leaves = {}, {}; o = bytearray()
    def go(n):
        if "leaf_value" in n and "split_index" not in n: leaves[n.get("leaf_index", 0)] = n["leaf_value"]; return
        assert n["decision_type"] == "<="; L, R = n["left_child"], n["right_child"]; ref = lambda c: c["split_index"] if "split_index" in c else ~c.get("leaf_index", 0); nodes[n["split_index"]] = (n["split_feature"], (1 if n["default_left"] else 0) | {"None": 0, "Zero": 2, "NaN": 4}[n["missing_type"]], ref(L), ref(R), down(n["threshold"])); go(L); go(R)
    go(t["tree_structure"]); assert len(leaves) == len(nodes) + 1 <= 127; o += struct.pack("<B", len(leaves))
    for i in range(len(nodes)): o += struct.pack("<BBbbf", *nodes[i])
    for i in range(len(leaves)): o += struct.pack("<f", leaves[i])
    return o
def unpacked(b, at, count):      # that many trees from position `at` on -> trees, the position after them
    T = []
    for _ in range(count): k = b[at]; at += 1; nd = np.frombuffer(b, dtype=[("f", "u1"), ("m", "u1"), ("l", "i1"), ("r", "i1"), ("t", "<f4")], count=k - 1, offset=at); at += 8 * (k - 1); lv = np.frombuffer(b, "<f4", k, at); at += 4 * k; T.append((nd, lv))
    return T, at
def tree_sum(T, X):
    s = np.zeros(len(X))
    for nd, lv in T:
        at = np.zeros(len(X), int); live = np.full(len(X), len(nd) > 0); leaf = np.zeros(len(X), int)
        while live.any():
            j = np.where(live)[0]; n = nd[at[j]]; x = X[j, n["f"]]; nan = np.isnan(x); mt = n["m"] >> 1; x = np.where(nan & (mt != 2), 0., x); special = ((mt == 1) & (np.abs(x) <= 1e-35)) | ((mt == 2) & nan); left = np.where(special, n["m"] & 1, x <= n["t"]).astype(bool); c = np.where(left, n["l"], n["r"]).astype(int); done = c < 0; leaf[j[done]] = ~c[done]; live[j[done]] = False; at[j[~done]] = c[~done]
        s += lv[leaf]
    return s
def write(end, out):
    import lightgbm as lgb
    z = np.load(f"{D}/relearn_{end}.npz", allow_pickle=True); names = [str(n) for n in z["names"]]; o = bytearray(b"CWTREES1"); to = int((pd.Timestamp("2020-01-01") + pd.Timedelta(hours=int(z["ti"].max()) + 1)).timestamp()); o += struct.pack("<qII", to, len(names), len(MODELS))
    for n in names: o += struct.pack("<B", len(n)) + n.encode()
    for name, (H, _) in MODELS.items():
        b = lgb.Booster(model_file=f"{D}/learn_{end}_{name}.txt"); T = b.dump_model()["tree_info"]; o += struct.pack("<IdI", H, (H / 24) ** .5 / (H / 24), len(T))
        for t in T: o += packed(t)
    o += struct.pack("<I", zlib.crc32(bytes(o))); open(out, "wb").write(o); print(out, len(o), "bytes, learned to", pd.Timestamp(to, unit="s"), len(names), "inputs", len(MODELS), "models"); return read(out)
def read(path):      # the file back as a function of an input table; the same steps as the app's
    b = open(path, "rb").read(); assert b[:8] == b"CWTREES1" and struct.unpack("<I", b[-4:])[0] == zlib.crc32(b[:-4]); at = 8; to, ni, nm = struct.unpack_from("<qII", b, at); at += 16; names = []
    for _ in range(ni): k = b[at]; names.append(b[at + 1:at + 1 + k].decode()); at += 1 + k
    M = []
    for _ in range(nm): H, f, nt = struct.unpack_from("<IdI", b, at); at += 16; T, at = unpacked(b, at, nt); M.append((H, f, T))
    assert at == len(b) - 4; return dict(to=to, names=names, models=M)
def predict(F, X, each=False): o = np.array([tree_sum(T, X) * f for _, f, T in F["models"]]); return o if each else o.mean(0)
def embed(path, out):
    b = open(path, "rb").read(); F = read(path); p = b + b"\0" * (-len(b) % 8); w = [f"0x{x:x}" for x in struct.unpack(f"<{len(p) // 8}Q", p)]; to = pd.Timestamp(F["to"], unit="s")
    open(out, "w").write(f"// The learned engine's models, fitted on data to {to:%Y-%m-%d %H:%M} UTC. Generated by strategy/learn.py. Do not edit.\nconstexpr size_t kModelBytes = {len(b)};\nconst uint64_t kModelWords[] = {{\n" + "".join(",".join(w[i:i + 8]) + ",\n" for i in range(0, len(w), 8)) + "};\n"); print(out, len(b), "bytes, learned to", to)
if __name__ == "__main__":
    if sys.argv[1] == "fit": fit(sys.argv[2], sys.argv[3])
    elif sys.argv[1] == "embed": embed(sys.argv[2], sys.argv[3])
    else:
        import lightgbm as lgb
        F = write(sys.argv[2], sys.argv[3]); z = np.load(f"{D}/relearn_{sys.argv[2]}.npz", allow_pickle=True); X = z["X"][np.random.default_rng(0).choice(len(z["X"]), 5000, replace=False)]; a = predict(F, X, True); b = np.array([lgb.Booster(model_file=f"{D}/learn_{sys.argv[2]}_{n}.txt").predict(X) * (H / 24) ** .5 / (H / 24) for n, (H, _) in MODELS.items()]); print("largest difference from LightGBM on 5,000 rows:", np.abs(a - b).max(), "| spread of a forecast", b.mean(0).std())
