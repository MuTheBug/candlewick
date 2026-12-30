# his "replay on Bybit's data": a book's profit is the sum of its buys and sells, so what trading at Bybit instead of Binance changes is the price difference at each order (buys dearer, sells cheaper?), on Bybit's own trades at the same second
import json, numpy as np, pandas as pd
R=pd.read_pickle("data/k12.pkl"); o=[]
Z=json.load(open("checks/fee_groups.json"))["June"]["Innovation-Zone"]+json.load(open("checks/fee_groups.json"))["August"]["Innovation-Zone"]
for (s,d),v in R.items():
    if not isinstance(v,dict) or v["bi"] is None: continue
    b=[(t,a,c) for t,a,c in zip(v["t"],v["by"],v["bi"]) if a is not None and c is not None]
    if not b: continue
    m=np.median([np.log10(a[1]/c[1]) for _,a,c in b]); k=10.**round(m)
    if abs(m-round(m))>np.log10(1.03): continue
    for t,a,c in b: o.append((s,d,t,abs(a[0]),np.sign(a[0]),a[1]/c[1]/k-1,a[2],s in Z,v["n"][0],v["n"][1],a[9],c[9],a[4],c[4],a[8]-a[7]))
D=pd.DataFrame(o,columns="s d t w sd gap tick zone nby nbi lby lbi l0by l0bi q".split()); D["cost"]=D.sd*D.gap*1e4; D["cost"]=D.cost.clip(-300,300); D["w1"]=D.w.clip(upper=.04)
def say(n,x):
    m=np.average(x.cost,weights=x.w1); g=x.assign(e=(x.cost-m)*x.w1).groupby(["s","d"]).e.sum(); se=np.sqrt((g**2).sum())/x.w1.sum(); a=(x.gap.abs()*1e4); print(f"{n:34s} {len(x):5d} orders, {x.groupby(['s','d']).ngroups:4d} coin-days: a Bybit price is worse for the trade by {m:+.2f} bps (+- {se:.2f}); usual distance of the two prices {a.median():.1f} bps, nine in ten under {a.quantile(.9):.1f}")
say("all",D); say("buys",D[D.sd>0]); say("sells",D[D.sd<0]); say("2025",D[D.d<"2026"]); say("2026",D[D.d>="2026"]); say("dear zone",D[D.zone]); say("others",D[~D.zone])
print("share of the orders' value in the dear zone: 2025",round(D[(D.d<"2026")&D.zone].w1.sum()/D[D.d<"2026"].w1.sum(),3),"2026",round(D[(D.d>="2026")&D.zone].w1.sum()/D[D.d>="2026"].w1.sum(),3))
