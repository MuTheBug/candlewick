# Downloads Binance USDT-M 5m monthly klines for the symbols listed in <meta>/symbols.txt and stores
# each symbol as one array file: t (seconds, int64) and v = o, h, l, c, quote volume (float32).
#
#   python3 -I dl5m.py <meta dir with symbols.txt> <out dir>
import concurrent.futures as cf, io, os, re, sys, time, urllib.parse, urllib.request, zipfile
import numpy as np

meta, out = sys.argv[1], sys.argv[2]
syms = open(os.path.join(meta, "symbols.txt")).read().split()
S3 = "https://s3-ap-northeast-1.amazonaws.com/data.binance.vision?delimiter=/&prefix=data/futures/um/monthly/klines/{s}/5m/"
DL = "https://data.binance.vision/data/futures/um/monthly/klines/{s}/5m/{f}"


def get(url, tries=5):
    for k in range(tries):
        try:
            return urllib.request.urlopen(url, timeout=90).read()
        except Exception:
            if k == tries - 1:
                raise
            time.sleep(2 * (k + 1))


def months(s):
    x = get(S3.format(s=urllib.parse.quote(s))).decode()
    return sorted(set(re.findall(r"<Key>data/futures/um/monthly/klines/[^/]+/5m/([^<]+\.zip)</Key>", x)))


def parse(blob):
    z = zipfile.ZipFile(io.BytesIO(blob))
    rows = []
    for name in z.namelist():
        for line in z.read(name).decode(errors="replace").splitlines():
            p = line.split(",")
            if len(p) < 8 or not p[0][:1].isdigit():
                continue
            t = int(p[0])
            while t > 10 ** 11:
                t //= 1000  # ms or us to seconds
            rows.append((t, float(p[1]), float(p[2]), float(p[3]), float(p[4]), float(p[7])))
    return rows


def one(s):
    dst = os.path.join(out, s + ".npz")
    if os.path.exists(dst):
        return s, -1
    try:
        rows = []
        for f in months(s):
            if f[-11:-4] < "2020-01":
                continue
            rows += parse(get(DL.format(s=urllib.parse.quote(s), f=urllib.parse.quote(f))))
        if not rows:
            return s, 0
        rows = sorted(set(rows))
        t = np.array([r[0] for r in rows], dtype=np.int64)
        v = np.array([r[1:] for r in rows], dtype=np.float32)
        np.savez_compressed(dst, t=t, v=v)
        return s, len(t)
    except Exception as e:
        return s, "ERR " + str(e)[:80]


done = 0
with cf.ThreadPoolExecutor(12) as ex:
    for s, n in ex.map(one, syms):
        done += 1
        print(done, s, n, flush=True)
print("finished", flush=True)
