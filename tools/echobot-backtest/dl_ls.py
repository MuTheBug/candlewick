# Downloads Binance USDT-M daily "metrics" files and keeps, per symbol and day, the top-trader
# long/short POSITION ratio at the day's first (00:00) and last (23:55) 5-minute stamp.
# Resumable: one npz per finished symbol. Stops cleanly after `budget` seconds.
import sys, os, io, time, zipfile, urllib.request, urllib.error, concurrent.futures as cf, numpy as np, datetime as dt
need, out, budget = sys.argv[1], sys.argv[2], float(sys.argv[3])
URL = "https://data.binance.vision/data/futures/um/daily/metrics/{s}USDT/{s}USDT-metrics-{d}.zip"
t_start = time.time()
def fetch(s, d):
    for k in range(4):
        try:
            b = urllib.request.urlopen(URL.format(s=s, d=d), timeout=30).read()
            z = zipfile.ZipFile(io.BytesIO(b))
            rows = z.read(z.namelist()[0]).decode(errors="replace").splitlines()
            vals = []
            for line in rows[1:]:
                p = line.split(",")
                if len(p) >= 6 and p[5]:
                    try: vals.append(float(p[5]))
                    except ValueError: pass
            if not vals: return d, np.nan, np.nan
            return d, vals[0], vals[-1]
        except urllib.error.HTTPError as e:
            if e.code == 404: return d, np.nan, np.nan
            time.sleep(1 + k)
        except Exception:
            time.sleep(1 + k)
    return d, None, None
jobs = [l.split() for l in open(need).read().split("\n") if l.strip()]
with cf.ThreadPoolExecutor(64) as ex:
    for s, a, b in jobs:
        dst = os.path.join(out, s + ".npz")
        if os.path.exists(dst): continue
        if time.time() - t_start > budget: print("budget reached", flush=True); break
        d0, d1 = dt.date.fromisoformat(a), dt.date.fromisoformat(b)
        days = [(d0 + dt.timedelta(days=i)).isoformat() for i in range((d1 - d0).days + 1)]
        res = list(ex.map(lambda d: fetch(s, d), days))
        if any(r[1] is None for r in res):
            print(s, "had failures; retry later", flush=True); continue
        np.savez_compressed(dst, d=np.array([r[0] for r in res]), first=np.array([r[1] for r in res]),
                            last=np.array([r[2] for r in res]))
        ok = sum(np.isfinite(r[1]) for r in res)
        print(f"{s} {ok}/{len(res)} {time.time()-t_start:.0f}s", flush=True)
print("done" if all(os.path.exists(os.path.join(out, j[0] + ".npz")) for j in jobs) else "partial", flush=True)
