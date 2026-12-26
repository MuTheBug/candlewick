# How often the Echo trader's money went down, by day, week and month, compounding vs locking all profit.
# usage: python3 -I lock_days.py REPO DATA
import sys, numpy as np, pandas as pd, warnings
warnings.filterwarnings("ignore")
exec(open(sys.argv[0].replace("lock_days.py", "lock_windows.py")).read().split("t22 = int")[0])
for start in ("2022-01-01", "2024-01-01"):
    d0 = int(np.searchsorted(idx, pd.Timestamp(start, tz="UTC"))); days = len(idx) - d0
    for keep, lab in ((1.0, "compound"), (0.0, "lock all")):
        tot, bk, nb = run(d0, days, 7.0, keep)
        ch = np.diff(tot)
        print(f"{start} {lab:<9} days down {np.mean(ch < 0)*100:.0f}% · up {np.mean(ch > 0)*100:.0f}% · flat {np.mean(ch == 0)*100:.0f}% · "
              f"avg ${ch.mean():.2f}/day · median day ${np.median(ch):.2f} · weeks down {np.mean((tot[7::7]-tot[:-7:7])<0)*100:.0f}% · months down {np.mean((tot[30::30]-tot[:-30:30])<0)*100:.0f}%")
