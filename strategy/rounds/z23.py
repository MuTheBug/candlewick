# fourteenth search: weights of the monthly models in the mix. usage: UNI=all z23.py [kap=1.4,1.0] MIX MIX ...   a mix: 2*qm_y12+qm_y8+n:y8,y12 (n: mean of the two monthly networks' outputs named, a day's rate)
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, second_fit as SF, second_trade as ST, rounds.z1 as Z1, rounds.z16 as Z16, engine2 as E2
B, D = Z16.B, SF.D; NAMES = [f"{l}{h}" for l in "ye" for h in SF.HS]; NETS = os.environ.get("NETS", "qmplace_net0,qmplace_net1").split(",")
def forecast(G, mix):
    o = np.full(G["U"].shape, np.nan); T = [x.split("*") if "*" in x else ["1", x] for x in mix.split("+")]
    for h in range(4):
        H = f"h{h}" if h else ""; z = np.load(f"{D}/s2a{H}_{B}_rows.npz", allow_pickle=True); share = None; s = 0.; w_ = 0.
        for w, n in T:
            if n.startswith("n:"):
                if share is None: share = np.asarray(np.load(f"{D}/s2a{H}_{B}_X.npy", mmap_mode="r")[:, SF.SHARE])
                q = [np.load(f"{D}/z10a{H}_{B}_{k}_outs.npy", mmap_mode="r") for k in NETS]; x = np.mean([SF.daily(np.asarray(k[:, NAMES.index(a)]), int(a[1:])) * (share if a[0] == "e" else 1) for k in q for a in n[2:].split(",")], 0)
            else: x = np.load(f"{D}/z10a{H}_{B}_{n}.npy")
            s = s + float(w) * x; w_ += float(w)
        p = E2.onto(G, {k: z[k] for k in ("ti", "ci", "syms")}, s / w_); o = np.where(np.isfinite(p), p, o)
    return o
if __name__ == "__main__":
    t = time.time(); G = ST.grid(B); P = Z16.costs(G); bk = ST.book(G); U = Z1.universe(G, 400, 3e6); M = Z16.hourly(G, 5.); K = [1.4]; J = []
    for a in sys.argv[1:]:
        if a.startswith("kap="): K = [float(x) for x in a[4:].split(",")]; continue
        for k in K: J.append((f"{k:g} {a}"[:75], lambda a=a, k=k: Z16.trade(G, bk, forecast(G, a), U, *M, .7, step=1, kap=k)))
    Z1.go(G, P, J, step=1); print(round(time.time() - t), "s")
