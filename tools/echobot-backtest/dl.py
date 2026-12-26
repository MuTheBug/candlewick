# Downloads Binance USDT-M 1h monthly klines for every symbol and stores each symbol as one
# float64 array file: columns t(sec), o, h, l, c, quote_vol, trades, taker_buy_quote.
import sys, os, io, re, zipfile, urllib.request, urllib.parse, concurrent.futures as cf, numpy as np, time
meta, out = sys.argv[1], sys.argv[2]
syms = open(os.path.join(meta, "symbols.txt")).read().split()
S3 = "https://s3-ap-northeast-1.amazonaws.com/data.binance.vision?delimiter=/&prefix=data/futures/um/monthly/klines/{s}/1h/"
DL = "https://data.binance.vision/data/futures/um/monthly/klines/{s}/1h/{f}"

def get(url, tries=4):
    for k in range(tries):
        try:
            return urllib.request.urlopen(url, timeout=60).read()
        except Exception as e:
            if k == tries - 1: raise
            time.sleep(1.5 * (k + 1))

def months(s):
    x = get(S3.format(s=urllib.parse.quote(s))).decode()
    return sorted(set(re.findall(r"<Key>data/futures/um/monthly/klines/[^/]+/1h/([^<]+\.zip)</Key>", x)))

def parse(blob):
    z = zipfile.ZipFile(io.BytesIO(blob))
    rows = []
    for name in z.namelist():
        for line in z.read(name).decode(errors="replace").splitlines():
            p = line.split(",")
            if len(p) < 11 or not p[0][:1].isdigit(): continue
            t = int(p[0])
            while t > 10**11: t //= 1000   # ms or us to seconds
            rows.append((t, float(p[1]), float(p[2]), float(p[3]), float(p[4]), float(p[7]), float(p[8]), float(p[10])))
    return rows

def one(s):
    dst = os.path.join(out, s + ".npz")
    if os.path.exists(dst): return s, -1
    try:
        fs = months(s)
        rows = []
        for f in fs:
            rows += parse(get(DL.format(s=urllib.parse.quote(s), f=urllib.parse.quote(f))))
        if not rows: return s, 0
        a = np.array(sorted(set(rows)), dtype=np.float64)
        np.savez_compressed(dst, t=a[:, 0].astype(np.int32), v=a[:, 1:].astype(np.float32))
        return s, len(a)
    except Exception as e:
        return s, "ERR " + str(e)[:80]

done = 0
with cf.ThreadPoolExecutor(24) as ex:
    for s, n in ex.map(one, syms):
        done += 1
        if done % 25 == 0 or isinstance(n, str): print(done, s, n, flush=True)
print("finished", flush=True)
