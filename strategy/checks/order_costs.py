# what the bot's own orders would have cost on Bybit's real trades, by kind of coin: the dear zone, thin coins, the rest. Limit order a step better than the last price, last in the queue, moved every minute, after 15 minutes the rest at market; the price that runs away is in it. Fees: the usual ones, then the zone's.
import json, numpy as np, pandas as pd
R=pd.read_pickle("data/k12.pkl"); Z=set(json.load(open("checks/fee_groups.json"))["June"]["Innovation-Zone"]+json.load(open("checks/fee_groups.json"))["August"]["Innovation-Zone"]); o=[]
q=np.load("data/new/h_qv.npy",mmap_mode="r"); ix={s:i for i,s in enumerate(np.load("data/new/panel.npz",allow_pickle=True)["syms"])}
for (s,d),v in R.items():
    if not isinstance(v,dict) or v["bi"] is None: continue
    b=[(a,c) for a,c in zip(v["by"],v["bi"]) if a is not None and c is not None]
    if not b: continue
    m=np.median([np.log10(a[1]/c[1]) for a,c in b])
    if abs(m-round(m))>np.log10(1.03): continue
    k=int((pd.Timestamp(d)-pd.Timestamp("2020-01-01")).total_seconds()//3600); adv=np.nansum(np.asarray(q[max(0,k-720):k,ix[s]]).astype(float))/30
    for a,c in b: o.append((s,d,abs(a[0]),adv,s in Z,a[2],a[6]-a[6-2],a[7],a[8],c[7],a[19],a[18]-0))
# columns of one(): size, ref, tick, then per moment (0,60,..): run, cost last in queue, cost first in queue -> moment 1 (60 s): 6,7,8
D=pd.DataFrame(o,columns="s d w adv zone tick x last first last_bi late_last late_run".split()); D["w"]=D.w.clip(upper=.04)
def say(n,x):
    f=lambda c: np.average(np.clip(x[c]*1e4,-500,500),weights=x.w); g=x.assign(e=(np.clip(x["last"]*1e4,-500,500)-f("last"))*x.w).groupby(["s","d"]).e.sum(); se=np.sqrt((g**2).sum())/x.w.sum(); print(f"{n:38s} {len(x):5d} orders {x.groupby(['s','d']).ngroups:4d} coin-days | limit order on Bybit: {f('last'):5.1f} bps (+- {se:.1f}), first in the queue {f('first'):5.1f} | same on Binance {f('last_bi'):5.1f} | one price step {np.average(x.tick*1e4,weights=x.w):.1f} bps")
say("all",D); say("dear zone",D[D.zone]); say("not in the zone",D[~D.zone])
for a,b in ((0,5e6),(5e6,1e7),(1e7,2e7),(2e7,5e7),(5e7,1e12)): say(f"turnover ${a/1e6:.0f}M to ${b/1e6:.0f}M a day",D[(D.adv>=a)&(D.adv<b)])
say("zone, 2026",D[D.zone&(D.d>="2026")])
