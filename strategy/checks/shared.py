# the third stretch of the backtest (data/z33_3.pkl) in single precision in /dev/shm, so that small scripts need not read all of it: -> /dev/shm/fr2_G.npz
import sys; sys.argv=["x","none"]
import pickle, numpy as np, pandas as pd, time
t0=time.time(); X=pickle.load(open("data/z33_3.pkl","rb")); G=X["G"]; print({k:(getattr(v,"shape",None),getattr(v,"dtype",type(v))) for k,v in G.items()}); print({k:(type(v).__name__) for k,v in X.items()},X["A"],X["B"],X["lo"],round(time.time()-t0),"s")
np.savez("/dev/shm/fr2_G.npz",**{k:np.asarray(G[k]).astype(np.float32) if np.asarray(G[k]).dtype==np.float64 else np.asarray(G[k]) for k in ("r","pay","fund","pf","cost","U","adv","live","c")},t=np.asarray(G["t"]),syms=np.array([str(s) for s in G["syms"]]),btc=G["btc"],eth=G["eth"],lo=X["lo"]); print(round(time.time()-t0),"s")
