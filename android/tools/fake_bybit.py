"""Simulated Bybit public market API for the screenshot test (see build-host-engine.sh),
or for trying Candlewick where api.bybit.com cannot be reached. Prices are a
deterministic random walk with trends, ending near today's levels; volume
follows a daily cycle and rises with volatility. It also answers as a simulated
OpenAI-compatible AI at /v1/chat/completions (Settings > AI base URL
http://<host>:<port>/v1, any key) with canned replies, to test the AI screens.
Live prices stream at ws://<host>:<port>/v5/public/<category> like Bybit's public
WebSocket (kline, tickers, publicTrade, orderbook.50): the price walks every half
second and bars form and close on time (CANDLEWICK_BYBIT_WS=ws://<host>:<port>/v5/public/).
Usage: python3 fake_bybit.py [port]"""
import json, math, random, time, hashlib, struct, base64, threading
from http.server import ThreadingHTTPServer, BaseHTTPRequestHandler
from urllib.parse import urlparse, parse_qs

SYMBOLS = {"BTCUSDT": (97000, 0.01, "0.001"), "ETHUSDT": (3600, 0.01, "0.01"), "SOLUSDT": (210, 0.001, "0.1"),
           "XRPUSDT": (2.4, 0.0001, "1"), "DOGEUSDT": (0.38, 0.00001, "1"), "BNBUSDT": (690, 0.01, "0.01"),
           "ADAUSDT": (1.05, 0.0001, "1"), "AVAXUSDT": (42, 0.001, "0.1"), "LINKUSDT": (24, 0.001, "0.1"),
           "SUIUSDT": (4.2, 0.0001, "1"), "WIFUSDT": (2.1, 0.0001, "1"), "ORDIUSDT": (38, 0.001, "0.1")}
# Two lively coins for the Gainers radar: turnover in USDT an hour (10M a day and more), swings
# that grew over the last three days, and volume back at its normal after a quiet month.
HOT = {"WIFUSDT": 450_000.0, "ORDIUSDT": 350_000.0}
IV = {"1": 60, "3": 180, "5": 300, "15": 900, "30": 1800, "60": 3600, "120": 7200, "240": 14400, "360": 21600,
      "720": 43200, "D": 86400, "W": 604800, "M": 2592000}
NBARS = 12000
cache = {}
ahead = [0.0]  # see /test/clock
def clock(): return time.time() + ahead[0]

def series(sym, iv):
    key = (sym, iv)
    if key in cache: return cache[key]
    p0, tick, _ = SYMBOLS[sym]
    rng = random.Random(int(hashlib.md5(f"{sym}{iv}".encode()).hexdigest()[:8], 16))
    now = int(clock()) // iv * iv
    start = now - (NBARS - 1) * iv
    vol = 0.0055 * math.sqrt(iv / 3600)
    px = p0 * math.exp(-0.15)  # end near p0
    out, drift, regime = [], 0.0, 0
    hot = HOT.get(sym)
    base_turn = hot * (iv / 3600) if hot else p0 * 40 * (iv / 3600) * (1 if sym == "BTCUSDT" else 0.3)
    if iv >= 14400 or (iv == 3600 and not hot):  # every coin trades the strategy's 10M a day
        base_turn = max(base_turn, 50e6 * iv / 86400)
    for k in range(NBARS):
        t = start + k * iv
        if regime <= 0:
            drift = rng.gauss(0, vol * 0.25); regime = rng.randint(80, 400)
        regime -= 1
        hours_left = (now - t) / 3600
        v = vol
        if hot: v = vol * (6.0 if hours_left < 24 else 4.0)
        r = ((0.002 if hours_left < 120 else 0.0) if hot and hours_left < 240 else drift) + rng.gauss(0, v)
        o = px; c = px * math.exp(r)
        sp = v if hot else vol
        h = max(o, c) * (1 + abs(rng.gauss(0, sp * 0.5))); l = min(o, c) * (1 - abs(rng.gauss(0, sp * 0.5)))
        hour = (t % 86400) / 3600
        cycle = 1 + 0.65 * math.sin(2 * math.pi * (hour - 9) / 24)
        turn = base_turn * cycle * math.exp(rng.gauss(0, 0.45)) * (1 + 18 * abs(r))
        if hot: turn *= 0.7 if hours_left < 24 else 1.0
        if k == NBARS - 1:  # the forming bar: still at the last close, having swung a little around it
            c = o; h = o * (1 + sp * 0.2); l = o * (1 - sp * 0.2)
        out.append([t, o, h, l, c, turn / ((o + c) / 2), turn])
        px = c
    f = live_px.get(sym, p0) / out[-1][4]  # the latest price ends at today's level (the live one once it moves)
    out = [[b[0], b[1] * f, b[2] * f, b[3] * f, b[4] * f, b[6] / ((b[1] + b[4]) / 2 * f), b[6]] for b in out]
    cache[key] = out
    return out

# --- live prices ---------------------------------------------------------------
live_lock = threading.Lock()
live_px = {}
live_started = False

def live_step():
    """Moves every symbol's price and the forming bar of every cached series."""
    rng = random.Random()
    while True:
        time.sleep(0.5)
        now = clock()
        with live_lock:
            for sym in SYMBOLS:
                if sym not in live_px: live_px[sym] = SYMBOLS[sym][0]
                live_px[sym] *= math.exp(rng.gauss(0, 0.0005))
            for (sym, iv), bars in list(cache.items()):
                px = live_px[sym]; t = int(now) // iv * iv
                if t > bars[-1][0]:
                    prev = bars[-1][4]
                    bars.append([t, prev, max(prev, px), min(prev, px), px, 0.0, 0.0])
                b = bars[-1]
                b[2] = max(b[2], px); b[3] = min(b[3], px); b[4] = px
                turn = (HOT[sym] / 7200 * rng.uniform(0.5, 1.5) if sym in HOT else
                        SYMBOLS[sym][0] * rng.uniform(0.5, 4) * (1 if sym == "BTCUSDT" else 0.3))
                b[6] += turn; b[5] += turn / px

def start_live():
    global live_started
    with live_lock:
        if live_started: return
        live_started = True
    threading.Thread(target=live_step, daemon=True).start()

def kline_item(b, iv_name, iv, tick, confirm):
    return {"start": b[0] * 1000, "end": (b[0] + iv) * 1000 - 1, "interval": iv_name, "open": fmt(b[1], tick),
            "close": fmt(b[4], tick), "high": fmt(b[2], tick), "low": fmt(b[3], tick), "volume": f"{b[5]:.4f}",
            "turnover": f"{b[6]:.2f}", "confirm": confirm, "timestamp": int(clock() * 1000)}

def fmt(x, tick):
    d = max(0, -int(math.floor(math.log10(tick))))
    return f"{x:.{d}f}"

failing = {}  # symbol -> the candles that fail and with what, see /test/fail
no_crowd = set()  # see /test/nocrowd
class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def send(self, result, code=0, msg="OK"):
        body = json.dumps({"retCode": code, "retMsg": msg, "result": result, "time": int(clock() * 1000)}).encode()
        self.send_response(200); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(body)))
        self.end_headers(); self.wfile.write(body)
    def do_POST(self):
        u = urlparse(self.path)
        n = int(self.headers.get("Content-Length", "0"))
        body = json.loads(self.rfile.read(n) or b"{}")
        if u.path.endswith("/chat/completions"):
            out = json.dumps({"choices": [{"message": {"role": "assistant", "content": fake_ai_reply(body)}}],
                              "usage": {"prompt_tokens": 1000, "completion_tokens": 300}}).encode()
            self.send_response(200); self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)
            return
        self.send({}, 10001, "unknown path")
    def ws_send(self, lock, text):
        data = text.encode(); n = len(data)
        head = bytes([0x81]) + (bytes([n]) if n < 126 else bytes([126]) + struct.pack(">H", n) if n < 65536
                                else bytes([127]) + struct.pack(">Q", n))
        with lock:
            self.wfile.write(head + data); self.wfile.flush()

    def ws_recv(self):
        h = self.rfile.read(2)
        if len(h) < 2: return None
        op = h[0] & 15; n = h[1] & 127
        if n == 126: n = struct.unpack(">H", self.rfile.read(2))[0]
        elif n == 127: n = struct.unpack(">Q", self.rfile.read(8))[0]
        mask = self.rfile.read(4) if h[1] & 128 else b"\0\0\0\0"
        data = bytes(c ^ mask[i % 4] for i, c in enumerate(self.rfile.read(n)))
        return op, data

    def websocket(self):
        key = self.headers.get("Sec-WebSocket-Key", "")
        accept = base64.b64encode(hashlib.sha1((key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode()).digest()).decode()
        self.send_response(101, "Switching Protocols"); self.send_header("Upgrade", "websocket")
        self.send_header("Connection", "Upgrade"); self.send_header("Sec-WebSocket-Accept", accept); self.end_headers()
        self.wfile.flush(); self.close_connection = True
        start_live()
        lock = threading.Lock(); topics = set(); alive = [True]

        def pump():
            sent_bar = {}; tick_n = 0
            while alive[0]:
                time.sleep(0.5); tick_n += 1
                try:
                    for topic in list(topics):
                        parts = topic.split(".")
                        sym = parts[-1]
                        if sym not in SYMBOLS: continue
                        tick = SYMBOLS[sym][1]
                        with live_lock: px = live_px.get(sym, SYMBOLS[sym][0])
                        ts = int(clock() * 1000)
                        if parts[0] == "kline":
                            iv = IV.get(parts[1], 60); bars = series(sym, iv)
                            with live_lock:
                                cur = list(bars[-1]); prev = list(bars[-2]) if len(bars) > 1 else None
                            items = []
                            if topic in sent_bar and sent_bar[topic] != cur[0] and prev:
                                items.append(kline_item(prev, parts[1], iv, tick, True))  # the bar that just closed
                            sent_bar[topic] = cur[0]
                            items.append(kline_item(cur, parts[1], iv, tick, False))
                            self.ws_send(lock, json.dumps({"topic": topic, "data": items, "ts": ts, "type": "snapshot"}))
                        elif parts[0] == "tickers":
                            self.ws_send(lock, json.dumps({"topic": topic, "type": "snapshot", "ts": ts, "data": {
                                "symbol": sym, "lastPrice": fmt(px, tick), "markPrice": fmt(px, tick), "indexPrice": fmt(px, tick),
                                "bid1Price": fmt(px - tick, tick), "ask1Price": fmt(px + tick, tick), "fundingRate": "0.0001"}}))
                        elif parts[0] == "publicTrade":
                            side = random.choice(["Buy", "Sell"])
                            self.ws_send(lock, json.dumps({"topic": topic, "type": "snapshot", "ts": ts, "data": [
                                {"T": ts, "s": sym, "S": side, "v": SYMBOLS[sym][2], "p": fmt(px, tick), "BT": False}]}))
                        elif parts[0] == "orderbook" and tick_n % 2 == 0:
                            step = max(tick, px * 0.00005)
                            bids = [[fmt(px - step * (k + 1), tick), f"{random.uniform(0.1, 5):.3f}"] for k in range(50)]
                            asks = [[fmt(px + step * (k + 1), tick), f"{random.uniform(0.1, 5):.3f}"] for k in range(50)]
                            self.ws_send(lock, json.dumps({"topic": topic, "type": "snapshot", "ts": ts,
                                                           "data": {"s": sym, "b": bids, "a": asks, "u": tick_n, "seq": tick_n}}))
                except (OSError, ValueError):
                    alive[0] = False

        threading.Thread(target=pump, daemon=True).start()
        try:
            while alive[0]:
                fr = self.ws_recv()
                if fr is None: break
                op, data = fr
                if op == 8:
                    with lock: self.wfile.write(b"\x88\x02\x03\xe8"); self.wfile.flush()
                    break
                if op == 9:
                    with lock: self.wfile.write(bytes([0x8A, len(data)]) + data); self.wfile.flush()
                    continue
                if op != 1: continue
                msg = json.loads(data or b"{}")
                if msg.get("op") == "ping":
                    self.ws_send(lock, json.dumps({"success": True, "ret_msg": "pong", "conn_id": "fake", "op": "ping"}))
                elif msg.get("op") in ("subscribe", "unsubscribe"):
                    for t in msg.get("args", []):
                        (topics.add if msg["op"] == "subscribe" else topics.discard)(t)
                    self.ws_send(lock, json.dumps({"success": True, "ret_msg": "", "conn_id": "fake", "op": msg["op"]}))
        except (OSError, ValueError):
            pass
        alive[0] = False

    def do_GET(self):
        u = urlparse(self.path); q = {k: v[0] for k, v in parse_qs(u.query).items()}
        cat = q.get("category", "linear")
        if self.headers.get("Upgrade", "").lower() == "websocket" and u.path.startswith("/v5/public/"):
            return self.websocket()
        if u.path == "/v5/market/time":
            return self.send({"timeSecond": str(int(clock())), "timeNano": str(int(clock() * 1e9))})
        if u.path == "/v5/market/kline":
            sym = q.get("symbol", "BTCUSDT")
            if sym not in SYMBOLS: return self.send({"list": []})
            if sym in failing and q.get("interval") == failing[sym][0]: return self.send_error(failing[sym][1])
            iv = IV.get(q.get("interval", "60"), 3600); lim = min(1000, int(q.get("limit", 200)))
            s = series(sym, iv); end = int(q.get("end", "0")) // 1000
            rows = [b for b in s if not end or b[0] <= end][-lim:]
            tick = SYMBOLS[sym][1]
            return self.send({"symbol": sym, "category": cat, "list": [[str(b[0] * 1000), fmt(b[1], tick), fmt(b[2], tick), fmt(b[3], tick),
                fmt(b[4], tick), f"{b[5]:.4f}", f"{b[6]:.2f}"] for b in reversed(rows)]})
        if u.path == "/v5/market/premium-index-price-kline":
            iv = IV.get(q.get("interval", "240"), 14400); end = int(q.get("end", str(int(clock() * 1000)))) // 1000 // iv * iv; sym = q.get("symbol", "B")
            x = lambda t: 0.0003 * math.sin(t / iv / 11 + len(sym) + ord(sym[0]))
            return self.send({"symbol": sym, "category": cat, "list": [[str(t * 1000)] + [f"{x(t) + d:.8f}" for d in (0, 1e-4, -1e-4, 1e-5)]
                              for t in range(end, end - iv * min(1000, int(q.get("limit", 200))), -iv)]})
        if u.path == "/v5/market/instruments-info":
            lst = []
            for s, (p, tick, step) in SYMBOLS.items():
                lst.append({"symbol": s, "status": "Trading", "baseCoin": s[:-4], "quoteCoin": "USDT", "symbolType": "",
                            "launchTime": str(1584230400000 + 86400000 * (sum(map(ord, s)) % 700)), "priceFilter": {"tickSize": f"{tick:.10f}".rstrip("0").rstrip(".")}, "lotSizeFilter": {"qtyStep": step, "minOrderQty": step,
                            "maxOrderQty": "1000000", "minNotionalValue": "5"}, "leverageFilter": {"maxLeverage": "50"}})
            return self.send({"category": cat, "list": lst, "nextPageCursor": ""})
        if u.path == "/v5/market/tickers":
            lst = []
            for s, (p, tick, step) in SYMBOLS.items():
                d = series(s, 3600); last = d[-1][4]; prev = d[-25][4]
                lst.append({"symbol": s, "lastPrice": fmt(last, tick), "markPrice": fmt(last, tick), "indexPrice": fmt(last, tick),
                            "price24hPcnt": f"{last / prev - 1:.4f}", "highPrice24h": fmt(max(b[2] for b in d[-24:]), tick),
                            "lowPrice24h": fmt(min(b[3] for b in d[-24:]), tick), "volume24h": f"{sum(b[5] for b in d[-24:]):.2f}",
                            "turnover24h": f"{sum(b[6] for b in d[-24:]):.2f}", "fundingRate": "0.0001", "openInterest": "1000",
                            "bid1Price": fmt(last - tick, tick), "ask1Price": fmt(last + tick, tick), "nextFundingTime": str((int(clock()) // 28800 + 1) * 28800000)})
            return self.send({"category": cat, "list": lst})
        if u.path == "/v5/market/funding/history":
            end = int(q.get("endTime", str(int(clock() * 1000)))); lst = []
            t = end // 28800000 * 28800000
            for k in range(200):
                ts = t - k * 28800000; rate = 0.0002 * math.sin(ts / 28800000 / 9 + len(q.get("symbol", "")) + ord(q.get("symbol", "B")[0]))
                lst.append({"symbol": q.get("symbol"), "fundingRate": f"{rate:.8f}", "fundingRateTimestamp": str(ts)})
            return self.send({"category": "linear", "list": lst})
        if u.path in ("/v5/market/open-interest", "/v5/market/account-ratio"):  # by the hour, newest first
            oi = u.path.endswith("open-interest"); sym = q.get("symbol", "B"); k = len(sym) + ord(sym[0])
            now = int(clock()) // 3600; a = max(now - 9600, -(-int(q.get("startTime", "0")) // 3600000)); b = min(now, int(q.get("endTime", str(now * 3600000))) // 3600000)
            hours = range(b, a - 1, -1)[:min(200 if oi else 500, int(q.get("limit", "50")))]
            if sym in no_crowd: return self.send({}, 10016, "Internal error")
            if sym == "LINKUSDT": hours = [h for h in hours if not now - 2000 <= h <= now - 1200]  # a gap longer than a page
            if oi: lst = [{"openInterest": f"{1e6 * k * math.exp(0.2 * math.sin(h / 40 + k) + 0.05 * math.sin(h / 3)):.4f}", "timestamp": str(h * 3600000)} for h in hours]
            else: lst = [{"symbol": sym, "buyRatio": f"{r:.4f}", "sellRatio": f"{1 - r:.4f}", "timestamp": str(h * 3600000)} for h in hours for r in [0.6 + 0.1 * math.sin(h / 30 + k)]]
            return self.send({"symbol": sym, "category": cat, "list": lst, "nextPageCursor": ""})
        if u.path == "/test/nocrowd":  # not Bybit's: these coins have no answer about open interest and accounts (?symbols=XRPUSDT)
            no_crowd.clear(); no_crowd.update(q.get("symbols", "").split(","))
            return self.send({})
        if u.path == "/test/fail":  # not Bybit's: these candles fail, for tests (?symbols=XRPUSDT,SUIUSDT&interval=60&status=500)
            failing.clear(); failing.update({s: (q.get("interval", "60"), int(q.get("status", "500"))) for s in q.get("symbols", "").split(",")})
            return self.send({})
        if u.path == "/test/clock":  # not Bybit's: its clock runs so many seconds ahead, for tests (?ahead=3600); not to be turned back
            start_live()
            with live_lock: ahead[0] = float(q.get("ahead", "0"))
            time.sleep(1)  # the bars that began meanwhile
            return self.send({})
        if u.path == "/test/move":  # not Bybit's: the price of a coin, or of several, jumps, for tests (?symbol=XRPUSDT,SUIUSDT&by=1.6)
            start_live()
            time.sleep(1)
            with live_lock:
                for s in q["symbol"].split(","): live_px[s] = live_px.get(s, SYMBOLS[s][0]) * float(q["by"])
            time.sleep(1)
            return self.send({})
        if u.path.startswith("/v5/announcements"):
            return self.send({"list": [], "total": 0})
        self.send({}, 10001, "unknown path")

def _operand(ind_id, period):
    return {"type": "indicator", "field": "close", "id": ind_id, "params": [period], "line": 0, "shift": 0, "value": 0}

FAKE_RULES = {
    "notes": "The 'only trade with the trend' judgement is approximated by the EMA 20 / EMA 50 cross itself.",
    "strategies": [{
        "name": "EMA 20/50 trend follower", "direction": "both",
        "entry_long": {"mode": "all", "conditions": [{"left": _operand("ema", 20), "op": "crosses_above", "right": _operand("ema", 50)}]},
        "entry_short": {"mode": "all", "conditions": [{"left": _operand("ema", 20), "op": "crosses_below", "right": _operand("ema", 50)}]},
        "exit_long": {"mode": "all", "conditions": []}, "exit_short": {"mode": "all", "conditions": []},
        "stop": {"type": "atr", "value": 2, "period": 14}, "target": {"type": "r", "value": 2, "period": 14},
        "trail": {"type": "none", "value": 0, "period": 14}, "max_bars": 0, "risk_pct": 1}],
}

FAKE_STRATEGY = {
    "name": "EMA 20/50 trend follower",
    "summary": "Follow the trend when the fast EMA crosses the slow one, with a stop two ATRs away and a target at twice the risk.",
    "market_read": "Simulated market: trending phases alternate with quiet ranges.",
    "rules": ["Go long when EMA 20 crosses above EMA 50.", "Go short when EMA 20 crosses below EMA 50.",
              "Stop-loss 2 x ATR(14) from the entry.", "Take profit at 2 times the stop distance."],
    "examples": [], "levels": [],
    "current_setup": {"bias": "none", "trigger": "wait for the next EMA cross", "entry": 0, "stop_loss": 0, "take_profit": 0},
    "indicators": [{"id": "ema", "params": [20]}, {"id": "ema", "params": [50]}],
    "risks": ["Whipsaws in sideways markets.", "This is a simulated answer for testing."],
}

def fake_ai_reply(body):
    msgs = body.get("messages", [])
    system = msgs[0].get("content", "") if msgs else ""
    if "translate trading strategies" in system:
        return json.dumps(FAKE_RULES)
    if "strategy designer" in system:
        return json.dumps(FAKE_STRATEGY)
    if body.get("response_format") or "JSON" in (msgs[-1].get("content", "") if msgs else ""):
        return json.dumps({"ok": True})
    return "## Trend\nSimulated analysis: price is above both EMAs.\n\n- **Support** near the EMA 50\n- **Resistance** at the recent high"

if __name__ == "__main__":
    import sys
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8099
    ThreadingHTTPServer(("0.0.0.0", port), H).serve_forever()
