# usage: python3 -I lock_paths.py REPO DATA
# One path each from 2022-01-01 and from 2024-01-01 to 2026-11-30 on $200: compound vs lock.
import sys, numpy as np, pandas as pd, warnings
warnings.filterwarnings("ignore")
sys.argv = [sys.argv[0], sys.argv[1], sys.argv[2]]
exec(open(sys.argv[0].replace("lock_paths.py", "lock_windows.py")).read().split("t22 = int")[0])
for start in ("2022-01-01", "2024-01-01"):
    d0 = int(np.searchsorted(idx, pd.Timestamp(start, tz="UTC"))); days = len(idx) - d0
    for keep, lab in ((1.0, "compound (as now)"), (0.5, "lock half of each new profit"), (0.0, "lock all profit above $200")):
        tot, bk, nb = run(d0, days, 7.0, keep)
        dd = (tot / np.maximum.accumulate(tot) - 1).min()
        yrs = pd.Series(tot, index=idx[d0:]).resample("YE").last()
        print(f"from {start} {lab:<30} end total ${tot[-1]:8.0f} (locked ${bk[-1]:6.0f}, trading ${tot[-1]-bk[-1]:7.0f}) · "
              f"locked on {nb} of {days} days · worst drop of the total {dd*100:.0f}% · year ends " +
              " ".join(f"{t.year}:${v:.0f}" for t, v in yrs.items()), flush=True)
