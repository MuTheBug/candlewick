# how much of the gain rests on a few days, and on the loss that suggested the idea
import numpy as np, pandas as pd, loop as K
R=K.stored(); b=K.held(R["current"])
for t in ("cut 2.0, trend x1.0","cut 2.0, trend x0.75","cut 2.0, trend x0.5","cut 2.5, trend x0.75","no cut, trend x0.5"):
    x=K.held(R[t]); d=(x-b)[K.A:"2026-11-30"]; print(f"\n{t}: extra per year of days {d.mean()*365:+.1%}; best days:",", ".join(f"{i.date()} {v:+.1%}" for i,v in d.nlargest(6).items()),"| worst:",", ".join(f"{i.date()} {v:+.1%}" for i,v in d.nsmallest(3).items()))
    for n in (0,1,3,5,10,20):
        k=d.drop(d.nlargest(n).index).index; print(f"   without its {n:2d} best days: SR {K.sr(x[k]):.2f} vs {K.sr(b[k]):.2f}",end=" |")
        k2=k[k>="2025-01-01"]; print(f" 25-26: {K.sr(x[k2]):.2f} vs {K.sr(b[k2]):.2f}")
    m=~((b.index>="2026-11-01")&(b.index<="2026-11-30")); q=b.index[m&(b.index>=K.B)&(b.index<K.C)]; print(f"   2025-01..2026-10 (without the month that suggested the cut): SR {K.sr(x[q]):.2f} vs {K.sr(b[q]):.2f}, fall-matched month {K.at(x,K.B,'2026-11-01'):+.1%} vs {K.at(b,K.B,'2026-11-01'):+.1%}")
