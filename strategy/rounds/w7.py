# eleventh search, steps 3 and 5: models on chosen groups of inputs. usage: w7.py NAME H GROUPS(base,minutes,peers,..) [key=value ...]
import sys, time, numpy as np
from engine2 import TAG
from rounds.w2 import D, B, table, walk, daily, ic
def inputs(groups, end=B):
    o = []; names = []
    for g in groups.split(","): f = f"{D}/w2_{end}{TAG}_X.npy" if g == "base" else f"{D}/w4_{end}_{g}{TAG}.npy"; o.append(np.load(f, mmap_mode="r")); names += list(table_names(end)) if g == "base" else open(f"{D}/w4_{end}_{g}{TAG}.names").read().split("\n")
    return (o[0] if len(o) == 1 else np.hstack(o)), names
def table_names(end): return [str(x) for x in np.load(f"{D}/w2_{end}{TAG}.npz", allow_pickle=True)["names"]]
if __name__ == "__main__":
    t = time.time(); nm, H, gr = sys.argv[1], int(sys.argv[2]), sys.argv[3]; lab = "e" if "label=e" in sys.argv else "y"; sys.argv = [a for a in sys.argv if a != "label=e"]; par = {a.split("=")[0]: float(a.split("=")[1]) if "." in a else int(a.split("=")[1]) for a in sys.argv[4:]}; trees, every = par.pop("trees", 200), par.pop("every", 3); Z = table(); k = (Z["ti"] + 1) % 4 == 0; Z = {q: (v[k] if len(v) == len(k) else v) for q, v in Z.items()}; X, names = inputs(gr); X = np.asarray(X[k]); par = {**(dict(num_leaves=15, min_data_in_leaf=5000) if par.pop("small", 1) else {}), **par}
    y = None if lab == "y" else np.clip(np.load(f"{D}/w10_{B}{TAG}.npz")[f"e{H}"][k], -4, 4)
    p = walk(Z, X, H, trees=trees, every=every, par=par, y=y); o = np.full(len(k), np.nan, np.float32); o[k] = daily(p, H); np.save(f"{D}/w2_{nm}{TAG}.npy", o); print(f"{nm:14s} {H} h, {X.shape[1]} inputs, IC over 4, 12, 24, 48 h: " + " ".join(f"{ic(Z, p, h):.4f}" for h in (4, 12, 24, 48)), round(time.time() - t), "s", flush=True)
