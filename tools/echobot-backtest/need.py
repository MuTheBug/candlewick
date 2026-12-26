# Which (symbol, day) positioning files the backtest needs: every day from 2 days before a symbol's
# first eligible day to its last one (since the archive starts 2020-09-01).
import sys, numpy as np, pandas as pd
D, out = sys.argv[1], sys.argv[2]
c = pd.read_pickle(f"{D}/c.pkl"); qv = pd.read_pickle(f"{D}/qv.pkl")
has = c.notna(); hist = has.rolling(60, min_periods=60).sum() >= 60
e = has & hist & (qv.rolling(30, min_periods=15).median() >= 5e6)
e = e.loc["2020-08-30":]
lines = []
for s in e.columns:
    d = e.index[e[s].to_numpy()]
    if len(d) == 0: continue
    a = max(d[0] - pd.Timedelta(days=2), pd.Timestamp("2020-09-01", tz="UTC")); b = d[-1]
    lines.append(f"{s} {a.date()} {b.date()}")
open(out, "w").write("\n".join(lines))
tot = sum((pd.Timestamp(l.split()[2]) - pd.Timestamp(l.split()[1])).days + 1 for l in lines)
print(len(lines), "symbols", tot, "files")
