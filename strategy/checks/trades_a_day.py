# is Bybit's market in a thin coin a third of Binance's, as the test assumes for turnover? Number of trades of the same coin-day on both (rounds/k12.py's sample)
import json, numpy as np, pandas as pd
R=pd.read_pickle("data/k12.pkl"); F=json.load(open("checks/fee_groups.json")); Z=set(F["June"]["Innovation-Zone"])|set(F["August"]["Innovation-Zone"]); z=np.load("/dev/shm/fr2_G.npz"); T=pd.DatetimeIndex(z["t"]); ix={str(s):i for i,s in enumerate(z["syms"])}; adv=z["adv"]; o=[]
for (s,d),v in R.items():
    if not isinstance(v,dict) or v["n"][1]==0: continue
    a=adv[int(np.searchsorted(T,pd.Timestamp(d)+pd.Timedelta(hours=12))),ix[s]]; o.append((s,d,v["n"][0],v["n"][1],a,s in Z,len(v["t"])))
D=pd.DataFrame(o,columns="s d by bi adv zone n".split()); D["q"]=D.by/D.bi
def say(n,x): print(f"{n:32s} {len(x):5d} coin-days | trades on Bybit as a share of Binance's: median {x.q.median():.2f}, a quarter under {x.q.quantile(.25):.2f}, a tenth under {x.q.quantile(.1):.2f} | trades a day on Bybit: median {x.by.median():,.0f}, a tenth under {x.by.quantile(.1):,.0f}")
say("all",D); say("2025",D[D.d<"2026"]); say("2026",D[D.d>="2026"]); say("Jun-Dec 2026",D[D.d>="2026-06"]); say("dear zone",D[D.zone]); say("dear zone 2026",D[D.zone&(D.d>="2026")])
for a,b in ((0,3e6),(3e6,1e7),(1e7,3e7),(3e7,1e12)): say(f"reckoned ${a/1e6:.0f}M to {b/1e6:.0f}M a day",D[(D.adv>=a)&(D.adv<b)])
