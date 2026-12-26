# Bybit's public market calls answered from the study's price panel as they stood at a past moment, so
# that the app's own scan can be run "on" a past date (scan_app.cpp). Volumes and prices are Binance's.
#   python3 -I scan_server.py <panel dir> <funding dir> <port>
# The market address to give the app is http://127.0.0.1:<port>/asof/<unix time>: only what had
# closed by that time is served.
import json, os, sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse
import numpy as np

P, FUND, PORT = sys.argv[1], sys.argv[2], int(sys.argv[3])
T0 = 1577836800; HOURS = {'60': 1, '240': 4, 'D': 24}
sym = [s.strip() for s in open(os.path.join(P, 'symbols.txt'), encoding='utf-8')]; col = {s: j for j, s in enumerate(sym)}
O, H, L, C, Q = (np.load(os.path.join(P, k + '.npy'), mmap_mode='r') for k in ('o', 'h', 'l', 'c', 'qv'))
bars, funds = {}, {}


def rows(s, iv):
    """Every closed bar of a coin: start times and the rows as Bybit writes them."""
    key = (s, iv)
    if key not in bars:
        j, k = col[s], HOURS[iv]; n = len(O) // k * k
        o, h, l, c, q = (np.asarray(a[:n, j], float).reshape(-1, k) for a in (O, H, L, C, Q))
        ok = ~np.isnan(c); has = ok.any(1); i = np.nonzero(has)[0]; o, h, l, c, q, ok = (a[i] for a in (o, h, l, c, q, ok))
        first, last = ok.argmax(1), k - 1 - ok[:, ::-1].argmax(1); z = np.arange(len(i)); t = T0 + i * k * 3600
        op, cl = o[z, first], c[z, last]; hi, lo, tv = np.nanmax(h, 1), np.nanmin(l, 1), np.nansum(q, 1)
        vol = np.nansum(q / np.where(ok, c, 1), 1)
        bars[key] = (t, ['["%d","%.9g","%.9g","%.9g","%.9g","%.9g","%.9g"]' % (t[a] * 1000, op[a], hi[a], lo[a], cl[a], vol[a], tv[a]) for a in z])
    return bars[key]


def funding(s):
    if s not in funds:
        f = os.path.join(FUND, s + '.npz')
        if os.path.exists(f):
            z = np.load(f); funds[s] = (z['t'], ['{"symbol":"%s","fundingRate":"%.8f","fundingRateTimestamp":"%d"}' % (s, r, t * 1000) for t, r in zip(z['t'], z['r'])])
        else: funds[s] = (np.zeros(0, int), [])
    return funds[s]


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *a): pass

    def do_GET(self):
        u = urlparse(self.path); part = u.path.split('/'); q = {k: v[0] for k, v in parse_qs(u.query).items()}
        now = int(part[2]); path = '/' + '/'.join(part[3:]); i = (now - T0) // 3600; out = []
        if path == '/v5/market/kline':
            t, r = rows(q['symbol'], q['interval']); k = HOURS[q['interval']] * 3600
            b = np.searchsorted(t, min(now - k, int(q['end']) // 1000 if 'end' in q else now), 'right'); out = r[max(0, b - int(q['limit'])):b][::-1]
        elif path == '/v5/market/funding/history':
            t, r = funding(q['symbol']); b = np.searchsorted(t, min(now, int(q['endTime']) // 1000), 'right'); out = r[max(0, b - int(q['limit'])):b][::-1]
        elif path == '/v5/market/tickers':
            c = np.asarray(C[i - 1], float); day = np.nansum(np.asarray(Q[max(0, i - 24):i], float), 0); old = np.asarray(C[max(0, i - 25)], float)
            out = [json.dumps({'symbol': s, 'lastPrice': f'{c[j]:.9g}', 'turnover24h': f'{day[j]:.2f}', 'price24hPcnt': f'{c[j] / old[j] - 1:.6f}' if old[j] > 0 else '0'})
                   for j, s in enumerate(sym) if c[j] > 0]
        elif path == '/v5/market/instruments-info':
            out = [json.dumps({'symbol': s, 'baseCoin': s[:-4], 'quoteCoin': 'USDT', 'status': 'Trading', 'contractType': 'LinearPerpetual', 'priceFilter': {'tickSize': '0.0000001'},
                               'lotSizeFilter': {'qtyStep': '0.001', 'minOrderQty': '0.001'}, 'leverageFilter': {'maxLeverage': '50'}}) for s in sym]
        body = ('{"retCode":0,"retMsg":"OK","result":{"list":[' + ','.join(out) + '],"nextPageCursor":""}}').encode()
        self.send_response(200); self.send_header('Content-Type', 'application/json'); self.send_header('Content-Length', str(len(body))); self.end_headers(); self.wfile.write(body)


class Server(ThreadingHTTPServer):
    request_queue_size = 128


Server(('127.0.0.1', PORT), Handler).serve_forever()
