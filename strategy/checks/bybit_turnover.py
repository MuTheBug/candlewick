# is as much traded on Bybit as the test takes for granted (35% of Binance's turnover)? Single trades of Bybit's public archive for coin-days drawn by lot from what 0.30.0 held at Max, by size of the coin; asked for slowly, each file once
import sys; sys.argv=["x","none"]
import gzip, io, json, os, re, time, requests, numpy as np, pandas as pd
if __name__=="__main__":
    t0=time.time(); z=np.load("/dev/shm/fr2_G.npz"); T=pd.DatetimeIndex(z["t"]); sy=[str(s) for s in z["syms"]]; adv=z["adv"]; W=np.abs(pd.read_pickle("/dev/shm/fr2_W.pkl")["Max"]); P=np.load("data/new/panel.npz",allow_pickle=True)["syms"]; at={str(s):i for i,s in enumerate(P)}; q=np.load("data/new/h_qv.npy",mmap_mode="r"); D=pd.date_range("2025-01-01","2026-12-18"); N=json.load(open("checks/bybit_days.json")); r=np.random.default_rng(12); J=[]
    noon=np.searchsorted(T,D+pd.Timedelta(hours=12)); w=W[noon]*np.isfinite(adv[noon]); a=adv[noon]; f="/dev/shm/fr2_turnover.json"; R=json.load(open(f)) if os.path.exists(f) else {}
    for lo,hi,n in ((1.5e6,3e6,22),(3e6,1e7,22),(1e7,3e7,12),(3e7,1e12,4)):
        m=w*((a>=lo)&(a<hi)); m[:,[not isinstance(N.get(s),dict) for s in sy]]=0; p=(m/m.sum()).ravel(); J+=[(lo,sy[k%len(sy)],str(D[k//len(sy)].date())) for k in r.choice(len(p),n,replace=False,p=p)]
    for lo,s,d in J:
        k=f"{s} {d}"
        if k in R: continue
        time.sleep(3); x=requests.get(f"https://public.bybit.com/trading/{N[s]['name']}/{N[s]['name']}{d}.csv.gz",timeout=60)
        if x.status_code!=200: R[k]=[lo,x.status_code,None,None]; json.dump(R,open(f,"w")); continue
        y=pd.read_csv(io.BytesIO(gzip.decompress(x.content)),usecols=["size","price"]); h=int((pd.Timestamp(d)-pd.Timestamp("2020-01-01")).total_seconds()//3600); R[k]=[lo,200,float((y["size"]*y["price"]).sum()),float(np.nansum(q[h:h+24,at[s]]))]; json.dump(R,open(f,"w"))
        if time.time()-t0>560: break
    x=pd.DataFrame([[*k.split(" "),*v] for k,v in R.items()],columns="coin day lo code bybit binance".split()); print("asked",len(x),"answers",x.code.value_counts().to_dict()); x=x[x.code==200]; x["q"]=x.bybit/x.binance
    for lo,g in x.groupby("lo"): print(f"reckoned from ${lo/1e6:g}M a day: {len(g)} coin-days, Bybit's turnover against Binance's: middle {g.q.median():.2f}, a quarter under {g.q.quantile(.25):.2f}, least {g.q.min():.2f} (test: .35); traded a day on Bybit: middle ${g.bybit.median()/1e6:.1f}M, a tenth under ${g.bybit.quantile(.1)/1e6:.2f}M, under $300,000: {(g.bybit<3e5).sum()}")
    y=x[x.day>="2026-06"]; print(f"since June 2026: {len(y)} coin-days, middle {y.q.median():.2f}; all {len(x)}: middle {x.q.median():.2f}, under .35: {(x.q<.35).mean():.0%}, under .1: {(x.q<.1).mean():.0%}",round(time.time()-t0),"s")
