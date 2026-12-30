# from the simple model to the bot, one step at a time, with code that shares nothing with the bot's: its FORECASTS only (made again after the future was deleted: the cut-off test), traded by a plain rule at the price of an HOUR after the decision. If the money is in the forecasts, it must show here too.
import numpy as np, pandas as pd
z=np.load("/dev/shm/fr_simple.npz",allow_pickle=True); T0=pd.Timestamp(str(z["T0"])); a0=int(z["first"]); p1,fc,v,U,simple=(z[k].astype(np.float64) if k!="U" else z[k] for k in ("p1","fc","v","U","s")); S=[str(x) for x in z["syms"]]; n,N=p1.shape
b=np.load("/dev/shm/fr_p29.npz",allow_pickle=True); lo=int(b["lo"])-int((T0-pd.Timestamp("2020-01-01")).total_seconds()//3600)-a0; at={str(s):i for i,s in enumerate(b["syms"])}; B=np.full((n,N),np.nan); r=np.arange(n)-lo; w=(r>=0)&(r<len(b["p"])); c=[i for i,s in enumerate(S) if s in at]; B[np.ix_(w,c)]=b["p"][r[w]][:,[at[S[i]] for i in c]]
simple=np.where(U,simple,np.nan); bot=np.where(U,B,np.nan); first=int((pd.Timestamp("2025-01-01")-T0).total_seconds()//3600)-1-a0
def ic(F,h):      # rank likeness with what follows from an hour after the decision on, h hours long
    y=np.full_like(p1,np.nan); y[:-h]=p1[h:]/p1[:-h]-1; o=[]
    for t in range(first,n-h-1,4):
        k=np.isfinite(F[t])&np.isfinite(y[t])&U[t]
        if k.sum()>20: o.append((t,pd.Series(F[t][k]).corr(pd.Series(y[t][k]),method="spearman")))
    s=pd.Series(dict(o)); d=T0+pd.to_timedelta(s.index+a0+1,"h"); return s.mean(),s[d.year==2025].mean(),s[d.year==2026].mean()
print("rank likeness with the next hours, counted from an HOUR after the decision (all, 2025, 2026)",flush=True)
for h in (4,12,24): print(f"  {h:2d} hours:  simple model {ic(simple,h)[0]:.4f} {ic(simple,h)[1]:.4f} {ic(simple,h)[2]:.4f} | the bot's {ic(bot,h)[0]:.4f} {ic(bot,h)[1]:.4f} {ic(bot,h)[2]:.4f}",flush=True)
def run(F,every,smooth,target,cap,cost,most=None,least=None):      # as much bought as sold, sized by forecast / volatility, the mean of `smooth` books, a volatility target from what the book did before
    K=np.arange(first-24*61,n-6,1); K=K[(K+a0+1)%every==0]; K=K[K>=0]; W=np.where(np.isfinite(F[K]),F[K]/v[K],0.); on=W!=0; W=np.where(on,W-(W.sum(1)/np.maximum(on.sum(1),1))[:,None],0)
    if most: R=np.argsort(np.argsort(-np.abs(W),1),1)<most; W=np.where(R,W,0)
    W/=np.maximum(np.abs(W).sum(1),1e-9)[:,None]; W=pd.DataFrame(W).rolling(smooth,min_periods=1).mean().values; held=np.zeros(N); out=[]; hist=[]; tn=gr=0.; q=24//every
    for i,k in enumerate(K[:-1]):
        a,b_=p1[k],p1[K[i+1]]; x=np.where(np.isfinite(a)&np.isfinite(b_),b_/a-1,0.); pay=fc[min(K[i+1]+2,n)]-fc[k+2]; h=np.array(hist[-30*q:]); sd=h.std()*(365*q)**.5 if len(h)>=10*q else np.nan; size=min(target/sd,cap) if np.isfinite(sd) and sd>0 else 0.; w=W[i]*size; d=w-held; d=np.where((np.abs(d)>.2*np.abs(w))|(w==0),d,0); held=held+d; g=(held*(x-pay)).sum()-np.abs(d).sum()*cost; hist.append((W[i]*(x-pay)).sum()); out.append(g); tn+=np.abs(d).sum(); gr+=np.abs(held).sum(); held=held*(1+x)/max(1+g,.05)
    t=T0+pd.to_timedelta(K[:-1]+a0+2,"h"); d=(1+pd.Series(out,t)).resample("D").prod()-1; d=d["2025-01-01":"2026-11-30"]; mo=d.resample("MS").apply(lambda x:(1+x).prod()-1); m=lambda x: np.exp(np.log1p(x).mean())-1; e=(1+d).cumprod(); return f"{m(mo):+6.1%} a month (2025 {m(mo['2025']):+.1%}, 2026 {m(mo['2026']):+.1%}, Jun-Nov 2026 {m(mo['2026-06':]):+.1%}), Sharpe {d.mean()/d.std()*365.25**.5:5.2f}, fall {(e/e.cummax()-1).min():.0%}, months won {(mo>0).sum()} of {len(mo)}, holds {gr/len(out):.1f}x, trades {tn/len(out)*q:.1f}x a day"
for name,F in (("simple model",simple),("the bot's forecasts",bot)):
    for every,smooth in ((4,6),(4,3),(1,12)): print(f"{name:20s} decides every {every} h, mean of {smooth} books, target 80%, cap 10x, 8 bps a trade: {run(F,every,smooth,.8,10.,8e-4)}",flush=True)
for c_ in (5e-4,12e-4,20e-4): print(f"the bot's forecasts  every 4 h, mean of 3 books, {c_*1e4:.0f} bps a trade: {run(bot,4,3,.8,10.,c_)}",flush=True)
for m_ in (10,20,40): print(f"the bot's forecasts  every 4 h, mean of 3 books, only the {m_} strongest wishes, 8 bps: {run(bot,4,3,.8,10.,8e-4,most=m_)}",flush=True)
