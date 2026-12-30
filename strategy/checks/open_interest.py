import sys; sys.argv=["x","none"]
import numpy as np, pandas as pd, glob, rounds.w4 as W4, rounds.z21 as Z21, appengine3 as A3
names,_=pd.read_pickle("/dev/shm/fr_cut_7_0.pkl"); T=Z21.table(0); z=np.load("data/s2a_2026-12-22_rows.npz",allow_pickle=True); al=[str(x) for x in z["syms"]]; hs=[str(s) for s in np.load("data/new/panel.npz",allow_pickle=True)["syms"]]; hc=np.load("data/new/h_c.npy",mmap_mode="r"); h=58495; n=h+24*30; co=["TUTUSDT","MUBARAKUSDT","BBUSDT","BTCUSDT","ETHUSDT","SOLUSDT","DOGEUSDT"]; O={s:np.full((n,2),np.nan) for s in co}
for f in sorted(glob.glob(f"{W4.D}/oi/*.npz")):
    q=np.load(f,allow_pickle=True); d=((pd.to_datetime(q["day"])-pd.Timestamp("2020-01-01"))//pd.Timedelta(days=1)).values
    if d.max()*24<h-24*420: continue
    V=q["v"]; sy=np.array([str(x) for x in q["sym"]])
    for s in co:
        for i in np.where(sy==s)[0]:
            a=d[i]*24
            if a+24<=n: O[s][a:a+24]=V[i,:,:2]
js={k:names.index(k) for k in ("open interest against usual","open interest 24h","open interest 168h","open interest 720h","open interest 4h","accounts long","accounts long 24h","open interest in days of turnover")}
for s in co:
    r=np.where((z["ci"]==al.index(s))&(T[0]>h-24*12)&(T[0]<=h+24*3))[0]; Y=np.asarray(Z21.some(T,r)); t=T[0][r]; oi=np.log(pd.Series(np.r_[np.nan,np.where(O[s][:-1,0]>0,O[s][:-1,0],np.nan)]).ffill(limit=3).values); lc=np.log(np.asarray(hc[:n,hs.index(s)],float)); v=oi+lc; us=v-pd.Series(v).ewm(halflife=360,min_periods=100).mean().values; back=lambda k: oi-np.r_[np.full(k,np.nan),oi[:-k]]
    k=np.where(t==h)[0]; print(s,"at the hour: stored / by hand | against usual",*(f"{Y[i,js['open interest against usual']]:+.4f}/{us[h]:+.4f}" for i in k),*(f"| {q}h {Y[i,js[f'open interest {q}h']]:+.4f}/{back(q)[h]:+.4f}" for q in (4,24,168,720) for i in k))
    e=np.abs(Y[:,js["open interest against usual"]]-us[t]); print("      over 15 days: equal within .01 in",round(float(np.mean(e<.01)),2),"of the hours; first and last hour that differ:",*( [str(pd.Timestamp('2020-01-01')+pd.Timedelta(hours=int(x)+1)) for x in (t[e>.01].min(),t[e>.01].max())] if (e>.01).any() else ["none"]),"| largest",round(float(np.nanmax(e)),3))
