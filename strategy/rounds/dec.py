import numpy as np, overlay as O, dev3 as D
O.init(None,"2026-10-01"); d=O.G["P"]["dates"]; m=(d>="2026-12-01")&(d<"2026-12-20")
for t,k in (("current",dict(cut=False)),("cut 1.5",dict(k=1.5,x=1.)),("cut 2.0",dict(k=2.,x=1.)),("cut 2.5",dict(k=2.5,x=1.))): y=O.run(**k)[0][m]; print(f"1-19 December {t:8s} {np.prod(1+y)-1:+.1%}, worst day {y.min():+.1%}")
