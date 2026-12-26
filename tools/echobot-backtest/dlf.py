# Downloads Binance USDT-M monthly funding-rate files: t(sec), rate per funding, interval hours.
import sys, os, io, re, zipfile, urllib.request, urllib.parse, concurrent.futures as cf, numpy as np, time
syms = [f[:-4] for f in os.listdir(sys.argv[1]) if f.endswith(".npz")]; out = sys.argv[2]
S3 = "https://s3-ap-northeast-1.amazonaws.com/data.binance.vision?delimiter=/&prefix=data/futures/um/monthly/fundingRate/{s}/"
DL = "https://data.binance.vision/data/futures/um/monthly/fundingRate/{s}/{f}"
def get(url, tries=4):
    for k in range(tries):
        try: return urllib.request.urlopen(url, timeout=60).read()
        except Exception:
            if k == tries - 1: raise
            time.sleep(1.5 * (k + 1))
def one(s):
    dst = os.path.join(out, s + ".npz")
    if os.path.exists(dst): return s, -1
    try:
        x = get(S3.format(s=urllib.parse.quote(s))).decode()
        fs = sorted(set(re.findall(r"<Key>data/futures/um/monthly/fundingRate/[^/]+/([^<]+\.zip)</Key>", x)))
        rows = []
        for f in fs:
            z = zipfile.ZipFile(io.BytesIO(get(DL.format(s=urllib.parse.quote(s), f=urllib.parse.quote(f)))))
            for name in z.namelist():
                for line in z.read(name).decode(errors="replace").splitlines():
                    p = line.split(",")
                    if len(p) < 3 or not p[0][:1].isdigit(): continue
                    t = int(p[0])
                    while t > 10**11: t //= 1000
                    rows.append((t, float(p[2]), float(p[1])))
        if not rows: return s, 0
        a = np.array(sorted(set(rows)), dtype=np.float64)
        np.savez_compressed(dst, t=a[:, 0].astype(np.int64), r=a[:, 1], ih=a[:, 2])
        return s, len(a)
    except Exception as e: return s, "ERR " + str(e)[:80]
done = 0
with cf.ThreadPoolExecutor(24) as ex:
    for s, n in ex.map(one, syms):
        done += 1
        if done % 50 == 0 or isinstance(n, str): print(done, s, n, flush=True)
print("finished", flush=True)
