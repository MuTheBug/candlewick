# fourteenth search: between two monthly refits, the leaves of the last model are set anew from the newest rows (LightGBM's refit), every week or every day. usage: UNI=all z22.py NAME l H days:share[:months] ...      e.g. qm y 12 7:.9:3   = every 7 days, leaf = .9 of the old + .1 of what the last 3 months' rows say
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, lightgbm as lgb, second_fit as SF, rounds.z10 as Z10
if __name__ == "__main__":
    t0 = time.time(); nm, l, h = sys.argv[1], sys.argv[2], int(sys.argv[3]); Z, X = SF.table(Z10.END); P, N = Z10.inputs(["base", "more", "more2-8760h"], Z); ti, y = Z["ti"], SF.label(Z, l, h); base = np.load(f"{SF.D}/z10a_{Z10.END}_{nm}_{l}{h}.npy"); d = pd.date_range(os.environ.get("FIRST", "2022-07-01"), "2024-01-01", freq="MS"); a0 = SF.row(d[0]); Z10.say("monthly", Z, np.where(ti >= a0, base, np.nan))
    for way in sys.argv[4:]:
        every, keep, back = (way.split(":") + ["3"])[:3]; every, keep, back = int(every), float(keep), float(back); out = np.full(len(ti), np.nan, np.float32)
        for a, b in zip(d, d[1:]):
            m = lgb.Booster(model_file=f"{Z10.KEEP(f'{nm}_{l}{h}')}_{a.date()}.txt")
            for s in pd.date_range(a, b, freq=f"{every}D"):
                if s >= b: break
                u, e = SF.row(s), min(SF.row(s + pd.Timedelta(days=every)), SF.row(b)); te = np.where((ti >= u) & (ti < e))[0]; q = m
                if s > a: tr = np.where((ti < u - h - 2) & (ti >= u - back * 730) & np.isfinite(y))[0]; q = m.refit(Z10.take(P, tr), y[tr], decay_rate=keep, num_threads=1)
                out[te] = q.predict(Z10.take(P, te), num_threads=1)
        Z10.say(f"leaves every {every} days, {keep} old, {back} months", Z, SF.daily(out, h)); print("  ", round(time.time() - t0), "s", flush=True)
