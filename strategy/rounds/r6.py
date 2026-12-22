import numpy as np, loop as K, clocks as C, overlay as O, sys, time
t0=time.time(); C.init(); print("loaded",round(time.time()-t0),"s"); R=K.stored()
for t,k,w in (("current",0.,0),("cut 2.0",2.,0),("cut 2.0, trend x0.5",2.,1)):
    y,n=C.run(k=k,w=w); d=y-R[t]; print(f"check against the daily engine, {t}: corr {np.corrcoef(y[182:],R[t][182:])[0,1]:.5f}, mean diff {d[182:].mean()*365:+.2%}/yr, largest day {np.abs(d).max():.2%}, cuts {n}",flush=True)
b,_=C.run(); K.line("current (hourly engine)",b); X={}
for o in ((8,),(16,),(0,8,16)):
    for k in (0.,2.):
        for w in (0,1): t=f"clocks {'+'.join(map(str,o))}{', cut 2.0' if k else ''}{', trend x0.5' if w else ''}"; x,_=C.run(o,w,k); K.save(t,x); K.line(t,x,b)
print("-- 2x costs"); b2,_=C.run(mult=2.); K.line("current",b2)
for w in (0,1): x,_=C.run((0,8,16),w,2.,mult=2.); K.line(f"clocks 0+8+16, cut 2.0{', trend x0.5' if w else ''}",x,b2)
K.check(b); K.spa(b)
