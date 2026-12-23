# eleventh search: the forecasts of the app's engine for the test: the tenth search's own up to November 2026, for December models fitted in the same way on everything before October. usage (DATA=data/new): w22.py matrix | fit NAME | join
import os, sys, time
os.environ.setdefault("DATA", "data/new"); os.environ["END"], os.environ["FIRST"] = "2026-12-22", "2026-10-01"
import numpy as np, pandas as pd, relearn as RL
from rounds.v8 import CFG, daily
END = "2026-12-22"; HOME = os.path.join(os.path.dirname(os.path.abspath(RL.__file__)), "data"); t = time.time()
if sys.argv[1] == "matrix": print(RL.matrix(END), round(time.time() - t), "s")
elif sys.argv[1] == "fit": n = sys.argv[2]; H, par = CFG[n]; z = np.load(f"{RL.D}/relearn_{END}.npz", allow_pickle=True); Z = {k: z[k] for k in z.files}; p = RL.walk(Z, H, "2026-10-01", END, None, 3, 200, 1, {"num_threads": 1, **par}); np.save(f"{HOME}/w22_{n}.npy", daily(p, H).astype(np.float32)); print(n, round(time.time() - t), "s", flush=True)
else:
    z = np.load(f"{RL.D}/relearn_{END}.npz", allow_pickle=True); o = np.load(f"{HOME}/relearn_2026-12-02.npz", allow_pickle=True); po = np.mean([np.load(f"{HOME}/v8_{n}.npy") for n in CFG], 0); pn = np.mean([np.load(f"{HOME}/w22_{n}.npy") for n in CFG], 0); so, sn = o["syms"][o["ci"]], z["syms"][z["ci"]]; a = pd.Series(po, pd.MultiIndex.from_arrays([o["ti"], so])); b = pd.Series(pn, pd.MultiIndex.from_arrays([z["ti"], sn])); cut = int((pd.Timestamp("2026-12-01") - pd.Timestamp("2020-01-01")).total_seconds() // 3600) - 1; q = pd.concat([a, b], axis=1, keys=["a", "b"]).dropna(); print("October and November, both ways:", len(q), "forecasts, likeness", round(q.a.corr(q.b), 5), "largest gap", float((q.a - q.b).abs().max()))
    k = o["ti"] < cut; m = z["ti"] >= cut; syms = z["syms"]; ix = {s: i for i, s in enumerate(syms)}; np.savez(f"{HOME}/v11_old.npz", ti=np.r_[o["ti"][k], z["ti"][m]], ci=np.r_[[ix[s] for s in so[k]], z["ci"][m]].astype(np.int32), syms=syms, p=np.r_[po[k], pn[m]]); print("rows", k.sum(), "+", m.sum(), "in December")
