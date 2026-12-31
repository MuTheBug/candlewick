# the positions of 0.30.0's test of 2026 with $200, small enough to stand beside checks/on_the_server.py -> checks/orders_2026.xz. Prices of full hours, funding on what is really held at the full hour, costs as measured on Bybit with the zone's fees
import os, sys; sys.argv=["x","none"]; os.environ["FUND"]="new"      # the costs as they were for 0.30.0: the funding is put right here, not in rounds/k2.py
import json, time, numpy as np, pandas as pd, rounds.k13 as K13, rounds.d1 as D1, checks.fund_time as F, checks.on_the_server as S; from multiprocessing import get_context
A,B="2026-01-01","2026-12-21"; LEVELS=("Normal","Max")
def one(l):      # -> the full hour, the coin, the position after the order (share of the money), what the order costs, filled before the hour's funding?
    seen=[]; h,n,g=D1.small(X,W[l],K13.CAPS[l],200.,A,B,look=seen,**(dict(even=.5) if l!="Normal" else {})); T=np.where((G["t"]>=pd.Timestamp(A))&(G["t"]<pd.Timestamp(B)))[0]; q=np.stack(seen)/200.; h=np.asarray(h,float); d=q-np.vstack([np.zeros(q.shape[1]),q[:-1]*(1+G["r"][T[:-1]])/(1+h[:-1,None])]); d[np.abs(d)<1e-6]=0; cb,cs=C; cost=np.where(d>0,d*cb[T],-d*cs[T]); k=(M[0][T]==1)|(M[0][T]==2); m=(M[1][T]==1)|(M[1][T]==2); return l,q,d,cost,np.where(d>0,k,m)
if __name__=="__main__":
    t0=time.time(); X,p=K13.load(3); G=X["G"]; W=pd.read_pickle("/dev/shm/fr2_W.pkl"); Z=F.zone(G["syms"]); C=F.dear(X,Z); X["P"]={"limit":C}; M=np.load("/dev/shm/fr2_late.npz")["M"]; z=np.load("/dev/shm/fr2_G.npz"); c=z["c"].astype(float); fund=z["fund"].astype(float); T0=pd.DatetimeIndex(z["t"]); sy=[str(s) for s in z["syms"]]; L_=json.load(open("checks/bybit_days.json"))
    H0=pd.Timestamp(A); a=int(np.searchsorted(T0,H0)); n=int((pd.Timestamp(B)-H0).total_seconds()//3600); days=n//24; assert T0[a]==H0 and pd.DatetimeIndex(G["t"])[a-1]==H0
    close=np.where(z["live"][a:a+n+1],c[a:a+n+1],np.nan); close=pd.DataFrame(close).ffill(limit=6).values; paid=fund[a:a+n+1]; body=b""; head=dict(start=int(H0.timestamp()),days=days,june=int((pd.Timestamp("2026-06-01")-H0).days),levels=list(LEVELS),leverage={"Normal":10,"Max":20},orders={},names={},turnover={},now=[])
    with get_context("fork").Pool(2) as Q: R=dict((r[0],r[1:]) for r in Q.imap(one,LEVELS))
    used=set(); tot={}
    for l in LEVELS:
        q,d,cost,early=R[l]; head["orders"][l]={}; tot[l]=np.zeros(days)
        for j in np.where((d!=0).any(0))[0]:
            t=np.where(d[:,j]!=0)[0]; o=[t.astype("<u2"),np.clip(np.round(q[t,j]*2e4),-32767,32767).astype("<i2"),np.clip(np.round(cost[t,j]*1e6),-32767,32767).astype("<i2"),early[t,j].astype("i1")]; x,_=S.earn([v.tolist() for v in o],[None if v!=v else float(v) for v in close[:,j]],paid[:,j].tolist(),n); day=np.array([sum(v or 0. for v in x[k*24:k*24+24]) for k in range(days)]); tot[l]+=day; head["orders"][l][sy[j]]=len(t); body+=b"".join(v.tobytes() for v in o)+np.round(day*1e6).astype("<i4").tobytes(); used.add(j)
        if l=="Max": head["now"]=[sy[j] for j in np.where((np.abs(q[-24*30:])>0).any(0))[0]]
    adv=z["adv"][a:a+n]
    for j in sorted(used): v=L_.get(sy[j]); head["names"][sy[j]]=v["name"] if v else None; head["turnover"][sy[j]]=[int(round(float(np.nan_to_num(adv[min(m*720+360,n-1),j]))/1e4)) for m in range(days//30)]
    S.write("checks/orders_2026.xz",head,body); import os; print({l:(len(head["orders"][l]),sum(head["orders"][l].values())) for l in LEVELS},"coins, orders;",os.path.getsize("checks/orders_2026.xz")//1024,"KB",round(time.time()-t0),"s")
    for l in LEVELS: d=pd.Series(tot[l],pd.date_range(H0,periods=days)); print(l,"with full-hour prices",f"{D1.month(d):+.1%} a month, since June {D1.month(d['2026-06':]):+.1%}")
