# The friend's "strip it down": one simple model, 18 readings from hourly candles and funding, written from scratch from the raw files (no line of the bot's code). Settings fixed before the first run, one run, nothing tuned.
# Clock: a decision at T uses candles that have CLOSED by T; the trade is made at the price of T + 1 hour. Fitted once on 2021-2024 (outcomes that ended before 2025), used unchanged on 2025-01..2026-11.
import sys, glob, os, time, warnings; warnings.filterwarnings('ignore')
import numpy as np, pandas as pd, lightgbm as lgb
R="data/new/"; T0=pd.Timestamp("2020-10-01"); END=pd.Timestamp("2026-12-01"); N=int((END-T0).total_seconds()//3600); t0=time.time(); say=lambda *a: print(*a,round(time.time()-t0),"s",flush=True)
NOT={"USDCUSDT","BTCDOMUSDT","DEFIUSDT","PAXGUSDT","XAUUSDT","XAGUSDT","FDUSDUSDT","USDEUSDT","TUSDUSDT","BUSDUSDT","EURUSDT"}
f=[x for x in sorted(glob.glob(R+"raw/*USDT.parquet")) if os.path.basename(x)[:-8] not in NOT]; S=[os.path.basename(x)[:-8] for x in f]; C,H,L,Q,B,F=(np.full((N,len(S)),np.nan,np.float32) for _ in range(6)); F[:]=0
for i,x in enumerate(f):
    d=pd.read_parquet(x,columns=["t","h","l","c","qv","tbqv"]); k=(pd.to_datetime(d.t.values,unit="ms")-T0)//pd.Timedelta(hours=1); k=np.asarray(k); w=(k>=0)&(k<N); k=k[w]      # the candle that opens at T0 + k hours closes at T0 + (k+1) hours: row k is known from then on
    for A,n in ((C,"c"),(H,"h"),(L,"l"),(Q,"qv"),(B,"tbqv")): A[k,i]=d[n].values[w]
    g=f"{R}fund/{S[i]}.parquet"
    if os.path.exists(g): d=pd.read_parquet(g); k=np.asarray((pd.to_datetime(d.t.values,unit="ms").round("h")-T0)//pd.Timedelta(hours=1))-1; w=(k>=0)&(k<N); F[k[w],i]=d.rate.values[w]      # paid at the close of row k
say("read",len(S),"coins",N,"hours")
big=[i for i in range(len(S)) if np.nanmax(pd.Series(np.nan_to_num(Q[:,i])).rolling(24).sum().iloc[23::24].rolling(30,min_periods=20).median().fillna(0))>=3e6]; C,H,L,Q,B,F=(A[:,big] for A in (C,H,L,Q,B,F)); S=[S[i] for i in big]; say("ever over $3M a day:",len(S))
P=pd.DataFrame(C).ffill(limit=6).astype(np.float32); r=P.pct_change(fill_method=None).clip(-.5,.5); r2=r.clip(-.2,.2); vol=(r2**2).rolling(720,min_periods=240).mean()**.5; day=pd.DataFrame(np.nan_to_num(Q)).rolling(24,min_periods=24).sum(); turn=day.iloc[23::24].rolling(30,min_periods=20).median().reindex(range(N)).ffill().shift(1); age=pd.DataFrame(np.isfinite(C)).cumsum()
U=(turn>=3e6)&(age>=24*30)&P.notna()&(vol>2e-3); U=U.values; m=np.nan_to_num(np.nanmean(np.where(U,r2.values,np.nan),1)); mk=np.cumsum(m); lp=np.log(P.values); v=vol.values; at=np.arange(23,N,4)      # decisions at 00:00, 04:00, ...
def back(x,k): o=np.full_like(x,np.nan); o[k:]=x[k:]-x[:-k]; return o
ti,ci=np.nonzero(U[at]); ti=at[ti]
class Kept(dict):
    def __setitem__(self,n,x): super().__setitem__(n,np.asarray(x)[ti,ci].astype(np.float32))
X=Kept()
for k in (1,4,12,24,72,168,720): X[f"move {k}h"]=back(lp,k)/(v*k**.5)
for k in (24,168): X[f"beyond the market {k}h"]=(back(lp,k)-back(mk,k)[:,None])/(v*k**.5)
q=pd.DataFrame(np.nan_to_num(Q)); X["volatility"]=np.log(v); X["volatility day/month"]=.5*np.log((r2**2).rolling(24).mean().values/v**2+1e-6); X["turnover day/month"]=np.log((q.rolling(24).mean()/(q.rolling(720,min_periods=240).mean()+1)+1e-6).values); X["turnover"]=np.log(turn.values+1)
b=pd.DataFrame(np.nan_to_num(B)); X["share bought by takers, day"]=(b.rolling(24).sum()/(q.rolling(24).sum()+1)).values
fu=pd.DataFrame(np.nan_to_num(F)); X["funding day"]=fu.rolling(24).sum().values; X["funding week"]=fu.rolling(168).sum().values
hi,lo=pd.DataFrame(H).rolling(168,min_periods=100).max().values,pd.DataFrame(L).rolling(168,min_periods=100).min().values; X["place in the week's range"]=(P.values-lo)/(hi-lo); X["age"]=np.log(age.values+1.)
names=list(X); Z=np.stack([X[n] for n in names],1); del X,q,b,fu,hi,lo,mk
g=pd.DataFrame(Z).groupby(ti); Z=((g.rank()-.5)/g.transform("count")).values.astype(np.float32); say("readings",Z.shape,names)      # places among the coins of the hour
p1=np.vstack([P.values[1:],P.values[-1:]]); y=np.full(P.shape,np.nan,np.float32); y[:-25]=P.values[25:]/P.values[1:-24]-1; fc=np.vstack([np.zeros((1,F.shape[1])),np.cumsum(np.nan_to_num(F),0)]); y[:-25]-=(fc[26:]-fc[2:-24])[:len(y)-25]; yy=y[ti,ci]; mean=pd.Series(yy).groupby(ti).transform("mean").values; lab=np.clip((yy-mean)/(v[ti,ci]*24**.5),-4,4)
row=lambda d: int((pd.Timestamp(d)-T0).total_seconds()//3600)-1; tr=(ti>=row("2021-01-01"))&(ti+26<row("2025-01-01"))&np.isfinite(lab); te=ti>=row("2024-11-01")
M=lgb.train(dict(objective="regression",learning_rate=.05,num_leaves=31,min_data_in_leaf=2000,feature_fraction=.5,bagging_fraction=.5,bagging_freq=1,verbose=-1,seed=1,num_threads=3),lgb.Dataset(Z[tr],lab[tr]),200); s=M.predict(Z[te],num_threads=3); say("fitted on",int(tr.sum()),"rows before 2025, asked about",int(te.sum()))
ok=np.isfinite(lab[te]); ic=pd.DataFrame({"t":ti[te][ok],"a":s[ok],"b":lab[te][ok]}).groupby("t").apply(lambda d: d.a.corr(d.b,method="spearman")); print("rank likeness of forecast and outcome",round(ic.mean(),4),"hours above zero",round((ic>0).mean(),2))
J=np.zeros((N-row("2024-11-01"),len(S)),np.float32); J[ti[te]-row("2024-11-01"),ci[te]]=s; a0=row("2024-11-01"); np.savez("/dev/shm/fr_simple.npz",first=a0,T0=str(T0),syms=np.array(S),p1=p1[a0:].astype(np.float32),fc=fc[a0:a0+N-a0+1].astype(np.float32),v=v[a0:].astype(np.float32),U=U[a0:],s=J,lab=lab[te].astype(np.float32),t=ti[te],c=ci[te]); del J
K=np.arange(row("2024-11-01")+(23-row("2024-11-01"))%4,N-6,4); W=np.zeros((len(K),len(S))); kx={t:i for i,t in enumerate(K)}; tt,cc=ti[te],ci[te]; sel=np.array([t in kx for t in tt]); W[[kx[t] for t in tt[sel]],cc[sel]]=(s/v[tt,cc])[sel]; on=W!=0; W=np.where(on,W-(W.sum(1)/np.maximum(on.sum(1),1))[:,None],0); W/=np.maximum(np.abs(W).sum(1),1e-9)[:,None]; W=pd.DataFrame(W).rolling(6,min_periods=1).mean().values      # as much bought as sold, the mean of a day's six books
pr=p1; px=np.where(np.isfinite(pr),pr,np.nan)      # price an hour after the decision
def run(target,cap,cost):
    held=np.zeros(len(S)); out=[]; hist=[]; tn=0.; gr=0.
    for i,k in enumerate(K[:-1]):
        a,b=px[k],px[K[i+1]]; z=np.where(np.isfinite(a)&np.isfinite(b),b/a-1,0.); pay=fc[K[i+1]+2]-fc[k+2]; h=np.array(hist[-180:]); sd=h.std()*(365*6)**.5 if len(h)>=60 else np.nan; size=min(target/sd,cap) if np.isfinite(sd) else 0.; w=W[i]*size; d=w-held; go=(np.abs(d)>.2*np.abs(w))|(w==0); d=np.where(go,d,0); held=held+d; c=np.abs(d).sum()*cost; x=(held*(z-pay)).sum()-c; hist.append((W[i]*(z-pay)).sum()); out.append(x); tn+=np.abs(d).sum(); gr+=np.abs(held).sum(); held=held*(1+z)/max(1+x,.05)
    t=T0+pd.to_timedelta(K[:-1]+2,"h"); d=(1+pd.Series(out,t)).resample("D").prod()-1; d=d["2025-01-01":"2026-11-30"]; mo=d.resample("MS").apply(lambda x:(1+x).prod()-1); gm=lambda x: np.exp(np.log1p(x).mean())-1; e=(1+d).cumprod()
    return f"{gm(mo):+.1%} a month (2025 {gm(mo['2025']):+.1%}, 2026 {gm(mo['2026']):+.1%}, Jun-Nov 2026 {gm(mo['2026-06':]):+.1%}), Sharpe {d.mean()/d.std()*365.25**.5:.2f}, fall {(e/e.cummax()-1).min():.0%}, months won {(mo>0).sum()} of {len(mo)}, holds {gr/len(out):.1f}x, trades {tn/len(out)*6:.1f}x a day | "+" ".join(f"{x*100:+.0f}" for x in mo)
for n,t,c in (("Normal risk",.4,5.),("Max risk",.8,10.)):
    for k in (7e-4,10e-4,15e-4): print(n,f"{k*1e4:.0f} bps a trade:",run(t,c,k),flush=True)
say("done")
