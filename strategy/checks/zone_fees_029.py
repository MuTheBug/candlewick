# what Bybit's Innovation Zone (double fees) does to the results. 0.29.0's machine first: it can be made from the disk. The list of Bybit's own documentation of June and August 2026, for the whole time.
import sys; sys.argv=["x","none"]
import json, time, numpy as np, pandas as pd, limits as L, rounds.b1 as B1, rounds.a3 as A3, rounds.d1 as D1, rounds.k10 as K, rounds.z41 as Z41, rounds.z16 as Z16; from multiprocessing import get_context
t0=time.time(); X,p=B1.load(3); G=X["G"]; sy=[str(s) for s in G["syms"]]; T=pd.DatetimeIndex(G["t"])
F=json.load(open("checks/fee_groups.json")); lists=[F["June"],F["August"]]; zone=set().union(*(l["Innovation-Zone"] for l in lists)); every=set().union(*(v for l in lists for v in l.values()))
import re; core=lambda s: re.sub(r"^(1000000|100000|10000|1000|1M)|(1000000|100000|10000|1000)(?=USDT$)","",s); cz={core(s) for s in zone}; ce={core(s) for s in every}
Z=np.array([core(s) in cz for s in sy]); there=np.array([core(s) in ce for s in sy]); print("coins",len(sy),"in the zone",Z.sum(),"known to Bybit in June-August 2026",there.sum(),round(time.time()-t0),"s",flush=True)
RULE=[(0.,1,15,0.)]; HOME0=L.E2.T0
def dear(a):      # the cost of a zone coin's order with the zone's fees; and, to check, with the usual ones
    lo,hi=a; k=(G["t"]>=lo)&(G["t"]<hi); H={**G,"slip":np.maximum(G["cost"]-5.5e-4,0),"syms":np.array([s if z else "-" for s,z in zip(sy,Z)])}; o=[]
    L.E2.T0=HOME0+pd.Timedelta(hours=X['lo'])      # limits.matrix counts its rows from there
    for mk,tk in ((2e-4,5.5e-4),(4e-4,11e-4)):
        L.MAKER,L.TAKER=mk,tk; b,s=L.matrix(H,lo,hi,RULE,hours=(0,1,2,3))[0]; o.append((b[k][:,Z],s[k][:,Z]))
    return o
d=[str(x.date()) for x in pd.date_range("2024-10-01","2027-01-01",freq="3MS")]; J=list(zip(d,d[1:]))
with get_context("fork").Pool(2) as Q: R=Q.map(dear,J,chunksize=1)
cb,cs=X["P"]["limit"]; nb,ns=cb.copy(),cs.copy(); same=[]; gap=[]
for (lo,hi),((b0,s0),(b1,s1)) in zip(J,R):
    k=np.where((G["t"]>=lo)&(G["t"]<hi))[0]
    if len(k): u=(G['U']&np.isfinite(G['pf']))[k][:,Z]; same.append(np.mean((np.abs(b0-cb[k][:,Z])<1e-7)[u])); gap.append((b1-b0)[u]); nb[np.ix_(k,Z)]=b1; ns[np.ix_(k,Z)]=s1
print("my remake of the usual costs is the stored one in",np.round(np.nanmean(same),4),"of the cases; dearer by",round(float(np.concatenate(gap).mean())*1e4,2),"bps on average",round(time.time()-t0),"s",flush=True)
more=1.3e-4; P={"usual fee":(cb+more,cs+more),"zone's fee":(nb+more,ns+more)}; X["P"].update(P); np.savez("/dev/shm/fr_zone.npz",Z=Z,there=there,nb=nb.astype(np.float32),ns=ns.astype(np.float32))
LEVEL={"Normal":dict(target=.4,mg=5,wide=.25,short=.05),**K.LEVEL}; CAP={"Normal":1.,"Max":2.,"Extreme":2.}
def book(j):
    l,w=j; Y=X
    if w=="knows": c=G["cost"].copy(); c[:,Z]+=5.5e-4; Y={**X,"G":{**G,"cost":c}}
    if w=="without": q=p.copy(); q[:,Z]=np.nan; Y={**X,"G":{**G,"U":G["U"]&~Z}}; return j,np.nan_to_num(A3.trade(Y,q,**{**Z41.FROZEN["set"],**LEVEL[l]})).astype(np.float32)
    return j,np.nan_to_num(A3.trade(Y,p,**{**Z41.FROZEN["set"],**LEVEL[l]})).astype(np.float32)
def say(h): d=(1+pd.Series(h).astype(float)).resample("D").prod()-1; d=d["2025":"2026-11-30"]; return f"{D1.month(d):+.1%} a month (2025 {D1.month(d['2025']):+.1%}, 2026 {D1.month(d['2026']):+.1%}, Jun-Nov 2026 {D1.month(d['2026-06':]):+.1%}), Sharpe {D1.sharpe(d):.2f}, fall {D1.fall(d):.0%}"
def one(j):
    l,w,c,m=j; W=_W[l,w]
    if m: h,_,g=D1.small(X,W,CAP[l],m,X["A"],X["B"],costs=c,**(dict(even=.5) if l!="Normal" else {})); return j,say(h),None
    net,_,pos=Z41.held(G,W,*X["P"][c]); w_=(T>=X["A"])&(T<X["B"]); Q=L.run(G,W,*X["P"][c],.2,1)[2]; a=np.abs(Q); each=pos*np.nan_to_num(G["r"]-G["pay"])-np.where(Q>0,Q*X["P"][c][0],-Q*X["P"][c][1]); s={}
    for n,k in (("2025",T.year==2025),("2026",(T.year==2026)&(T<"2026-12-01"))): s[n]=[float(a[k][:,Z].sum()/a[k].sum()),float(np.abs(pos[k][:,Z]).sum()/np.abs(pos[k]).sum()),float(each[k][:,Z].sum()/each[k].sum()),float(a[k][:,~there].sum()/a[k].sum()),float(each[k][:,~there].sum()/each[k].sum())]
    return j,say(pd.Series(net[w_],T[w_])),s
jobs=[(l,w) for l in ("Max","Normal","Extreme") for w in ("as it is","knows","without")]
with get_context("fork").Pool(2) as Q: _W=dict(Q.imap_unordered(book,jobs,chunksize=1))
print("books",round(time.time()-t0),"s",flush=True); pd.to_pickle(_W,"/dev/shm/fr_books29.pkl")
with get_context("fork").Pool(2) as Q:
    for j,s,x in Q.imap(one,[(l,w,c,m) for l in ("Max","Normal","Extreme") for m in (0,200.) for w,c in (("as it is","usual fee"),("as it is","zone's fee"),("knows","zone's fee"),("without","usual fee"))]):
        l,w,c,m=j; print(f"{l:8s}{'$200' if m else 'large':6s}{w:9s}{c:11s}",s,flush=True)
        if x and c=="usual fee" and w=="as it is": print("     zone coins' share of what is traded, held, earned | coins Bybit's lists do not have: traded, earned:",{k:[f"{v:.0%}" for v in y] for k,y in x.items()},flush=True)
print(round(time.time()-t0),"s")
