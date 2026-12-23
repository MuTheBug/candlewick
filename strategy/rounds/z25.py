# fourteenth search: helps z21.py: fits the last months of the test years' remaining trees first, one model after the other from the end backwards, and stops where the main run has got to. Keeps the models only.
import os, sys, time
import numpy as np, pandas as pd, lightgbm as lgb, second_fit as SF, rounds.z10 as Z10, rounds.z21 as Z21
if __name__ == "__main__":
    t0 = time.time(); Z, X = SF.table(Z21.END); ti = Z["ti"]; J = [("qn", "y", 8, 3), ("qm", "e", 24, 2), ("qn", "y", 12, 3)]; Y = {(l, h): SF.label(Z, l, h) for _, l, h, _ in J}; year = None
    for a in pd.date_range("2026-01-01", "2026-12-01", freq="MS")[::-1]:
        for n, l, h, sd in J:
            f = f"{Z10.KEEP(f'{n}_{l}{h}')}_{a.date()}.txt"; before = f"{Z10.KEEP(f'{n}_{l}{h}')}_{(a - pd.DateOffset(months=2)).date()}.txt"
            if os.path.exists(f) or os.path.exists(before): continue      # made, or the main run is about to
            par = {**Z21.PAR, "seed": sd, "bagging_seed": sd + 100, "feature_fraction_seed": sd + 200}
            if a.year != year: full = lgb.Dataset(Z21.F(a.year), params=par).construct(); year = a.year
            s = SF.row(a); y = Y[l, h]; tr = np.where((ti < s - h - 2) & np.isfinite(y))[0]; sub = full.subset(tr).construct(); sub.set_label(y[tr]); m = lgb.train(par, sub, 200); m.save_model(f + ".tmp"); os.replace(f + ".tmp", f); del sub; print(n, l, h, a.date(), round(time.time() - t0), "s", flush=True)
