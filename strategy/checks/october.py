# October 2025 day by day, 0.30.0 with $200, charged as Bybit charges (zone_fees_030.py)
import pandas as pd
_,R=pd.read_pickle("/dev/shm/fr_30.pkl"); c=lambda x:(1+x).prod()-1
for l in ("Max","Normal","Extreme"):
    for k in ("all +1.1","as Bybit charges"):
        o=R[l,200.,k]["2025-10"]; print(f"{l}, {k}: October {c(o):+.0%}, days won {(o>0).sum()} of 31, without 9-12 October {c(o[(o.index.day<9)|(o.index.day>12)]):+.0%}, without its best day {c(o[o<o.max()]):+.0%}, without its best three {c(o[o<o.nlargest(3).min()]):+.0%}\n   "+" ".join(f"{t.day}:{v*100:+.0f}" for t,v in o.items()))
