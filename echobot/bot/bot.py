"""
echobot 2.0 autonomous trading bot — orchestrator.

Single-threaded event loop:
  * long-polls Telegram for commands and dispatches them,
  * once per day at REBALANCE_UTC_HOUR:MINUTE, recomputes the target weights
    (strategy.py: 8-coin vol-sized trend book) and reconciles the live book toward them,
  * optional drawdown breaker / throttle (off by default: in testing they cut
    profit far more than they cut drawdowns; see research/STRATEGY.md).

Safe by default: DRY_RUN and TESTNET on until you explicitly turn them off.
"""
from __future__ import annotations
import time
import datetime as dt
import traceback

from config import Config
from exchange import make_exchange, BinanceError
from notifier import Telegram
from state import State
import signals
import trader

VERSION = "2.0.1"
# shown by /report; from research/backtest_bot.py (bot rules, 7 bps, real funding)
BACKTEST_REF = ("backtest ref (bot replay 2022-2026, 80% vol target): median month +9.3%, "
                "35/59 months up, worst month -31%, worst drawdown -54%.")


def _utcnow():
    return dt.datetime.now(dt.timezone.utc)


def pct(x):
    return f"{x*100:+.1f}%"


def _parse_iso(ts):
    try:
        return dt.datetime.strptime(ts, "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=dt.timezone.utc)
    except (ValueError, TypeError):
        return None


# registered with Telegram on startup so they appear in the client's "/" menu
COMMANDS = [
    ("status", "bot + account snapshot"),
    ("balance", "equity, net deposits, trading P&L"),
    ("positions", "open positions + unrealized PnL"),
    ("pnl", "transfer-adjusted PnL summary"),
    ("profit", "detailed profit report: since-when, %, pace, windows"),
    ("report", "live performance vs backtest"),
    ("signal", "recompute target weights (no trade)"),
    ("weights", "last computed targets"),
    ("rebalance", "force a rebalance now"),
    ("flat", "PANIC: close all positions"),
    ("pause", "stop auto-rebalancing"),
    ("resume", "resume + clear circuit breaker"),
    ("leverage", "set leverage multiplier"),
    ("dryrun", "toggle paper mode on/off"),
    ("risk", "risk settings"),
    ("log", "recent log lines"),
    ("id", "show this chat id"),
    ("help", "list commands"),
]


class EchoBot:
    def __init__(self, cfg: Config):
        self.cfg = cfg
        self.ex = make_exchange(cfg)
        self.tg = Telegram(cfg.tg_token, cfg.tg_chat_ids)
        self.state = State(cfg.state_path)
        self.tg.offset = self.state["tg_offset"]
        self.last_targets = {}
        self.last_info = {}
        self.log_lines = []
        self.live_blocked = False        # set if account is in hedge mode (unsafe for this bot)

    # ----------------------------- logging -----------------------------
    def log(self, msg):
        line = f"{_utcnow().strftime('%H:%M:%S')} {msg}"
        print(line, flush=True)
        self.log_lines.append(line)
        self.log_lines = self.log_lines[-200:]

    def alert(self, text):
        self.log("ALERT: " + text.replace("\n", " | ")[:200])
        self.tg.send(text)

    # ----------------------------- account helpers -----------------------------
    def equity(self):
        if not self.cfg.api_key:
            return 0.0
        return self.ex.balance_usdt()

    def _observe_equity(self):
        """Fetch equity plus the net deposits/withdrawals since the last observation
        and update the transfer-adjusted P&L index. Returns (equity, true_dd).
        If the transfer fetch fails, the index is left untouched (the flows are
        picked up by the next successful observation)."""
        eq = self.equity()
        st = self.state
        if not self.cfg.api_key or eq <= 0:
            return eq, st.true_drawdown()
        if st["flow_anchor_ms"] is None:
            # first observation ever: start tracking from here
            now = _utcnow()
            st.data["pnl_baseline_equity"] = eq
            st.data["pnl_since"] = now.strftime("%Y-%m-%d")
            st.data["tracking_since"] = now.strftime("%Y-%m-%dT%H:%M:%SZ")
            st.data["flow_anchor_ms"] = int(time.time() * 1000)
            st.update_equity(eq, 0.0)
            return eq, st.true_drawdown()
        try:
            flow, anchor = self.ex.transfers_since(int(st["flow_anchor_ms"]))
        except Exception as e:
            self.log(f"transfer fetch failed ({e}) — P&L index not updated this round")
            return eq, st.true_drawdown()
        st.data["flow_anchor_ms"] = anchor          # saved together in update_equity
        if abs(flow) > 0.005:
            tlog = st.data.setdefault("transfer_log", [])
            tlog.append([_utcnow().strftime("%Y-%m-%dT%H:%M:%SZ"), round(flow, 4)])
            st.data["transfer_log"] = tlog[-400:]
        dd = st.update_equity(eq, flow)
        if abs(flow) > 0.005:
            self.log(f"net transfers since last check: {flow:+.2f} USDT (excluded from P&L/DD)")
        return eq, dd

    def _pnl_line(self, eq):
        pnl = self.state.total_pnl(eq)
        if pnl is None:
            return ""
        return f"  P&L {pnl:+,.2f}"

    # ----------------------------- rebalance -----------------------------
    def do_rebalance(self, force=False, source="schedule"):
        cfg = self.cfg
        if self.state["stopped_out"] and not force:
            self.log("rebalance skipped — circuit breaker latched (use /resume to clear)")
            return
        if self.state["paused"] and not force:
            self.log("rebalance skipped — paused")
            return
        self.log(f"=== REBALANCE ({source}) {cfg.summary()} ===")
        self.alert(f"⚙️ Rebalancing ({source}) — {cfg.summary()}")
        equity, dd = 0.0, 0.0
        if cfg.api_key:
            self.ex.sync_time()              # align clock before signed calls
            try:
                equity, dd = self._observe_equity()   # dd is transfer-adjusted (true trading DD)
            except BinanceError as e:
                self.alert(f"❌ account fetch error: {e}")
                return
        try:
            targets, info = signals.compute_targets(self.ex, cfg, log=self.log, equity=equity or None)
        except Exception as e:
            self.alert(f"❌ signal error: {e}")
            self.log(traceback.format_exc())
            return
        self.last_targets, self.last_info = targets, info
        self.log(f"targets: {info}")

        if not cfg.api_key:
            self.alert("ℹ️ No API key set — computed targets only (not trading).\n" +
                       self._fmt_targets(targets, info))
            self.state["last_rebalance_date"] = _utcnow().strftime("%Y-%m-%d")
            return

        try:
            positions = self.ex.positions()
            prices = self.ex.prices()
        except BinanceError as e:
            self.alert(f"❌ account/market fetch error: {e}")
            return

        # optional circuit breaker BEFORE trading (keyed to trading P&L, not raw
        # equity, so deposits/withdrawals can neither trip nor mask it). 0 = off.
        if cfg.max_drawdown_stop > 0 and dd <= -cfg.max_drawdown_stop:
            self.alert(f"🛑 CIRCUIT BREAKER: drawdown {pct(dd)} ≤ -{cfg.max_drawdown_stop:.0%}. "
                       f"Flattening and pausing.")
            trader.flatten(self.ex, cfg, log=self.log)
            self.state["stopped_out"] = True
            self.state["paused"] = True
            return

        # optional trailing throttle: scale the book past trail_dd drawdown,
        # restore after half-recovery. Off by default (TRAIL_DD=0).
        if cfg.trail_dd > 0:
            throttled = bool(self.state["throttled"])
            if throttled and dd >= -cfg.trail_dd / 2:
                self.state["throttled"] = False
                self.alert(f"🟢 trailing throttle OFF (drawdown recovered to {pct(dd)})")
            elif not throttled and dd <= -cfg.trail_dd:
                self.state["throttled"] = True
                self.alert(f"🟠 trailing throttle ON: drawdown {pct(dd)} ≤ -{cfg.trail_dd:.0%} — "
                           f"book scaled x{cfg.trail_throttle:g} until DD < {cfg.trail_dd / 2:.0%}")
            if self.state["throttled"]:
                targets = {s: w * cfg.trail_throttle for s, w in targets.items()}

        if self.live_blocked and not cfg.dry_run:
            self.alert("⛔ Account is in HEDGE mode — refusing live orders (this bot needs "
                       "One-way mode). Switch Position Mode to One-way, then /resume.\n" +
                       self._fmt_targets(targets, info))
            return
        orders = trader.reconcile(targets, equity, positions, prices, self.ex, cfg)
        if not orders:
            self.alert(f"✅ Already on target. Equity ${equity:,.2f}{self._pnl_line(equity)} "
                       f"DD {pct(dd)}.\n" + self._fmt_targets(targets, info))
        else:
            res = trader.execute(orders, self.ex, cfg, log=self.log)
            head = "🧪 DRY-RUN orders" if cfg.dry_run else "📈 Orders sent"
            self.alert(f"{head} ({res['n']}) — equity ${equity:,.2f}{self._pnl_line(equity)} "
                       f"DD {pct(dd)}\n" +
                       self._fmt_orders(orders) + "\n" + self._fmt_targets(targets, info) +
                       (f"\n⚠️ {len(res['errors'])} errors" if res["errors"] else ""))
        self.state["last_rebalance_date"] = _utcnow().strftime("%Y-%m-%d")

    # ----------------------------- formatting -----------------------------
    def _fmt_targets(self, targets, info):
        if not targets:
            return "no target positions"
        rows = sorted(targets.items(), key=lambda kv: -abs(kv[1]))
        body = "\n".join(f"  {'L' if w>0 else 'S'} {s:<12} {w*100:+5.1f}%" for s, w in rows)
        skipped = (f", {info['skipped_small']} too coarse for this account"
                   if info.get("skipped_small") else "")
        return (f"<b>targets {info.get('asof','')}</b> gross {info.get('gross')}x "
                f"({info.get('n_long')}L/{info.get('n_short')}S of {info.get('eligible')} elig{skipped})\n{body}")

    def _fmt_orders(self, orders):
        return "\n".join(f"  {o.side:4} {o.symbol:<12} ~${o.notional:,.0f} ({o.reason})"
                         for o in orders[:30])

    # ----------------------------- commands -----------------------------
    def handle_command(self, chat_id, text):
        parts = text.split()
        cmd = parts[0].lstrip("/").split("@")[0].lower()
        args = parts[1:]
        cfg = self.cfg
        try:
            if cmd in ("start", "help"):
                self.tg.send(self._help(), chat_id)
            elif cmd == "id":
                self.tg.send(f"chat_id: <code>{chat_id}</code>", chat_id)
            elif cmd == "status":
                self.tg.send(self._status(), chat_id)
            elif cmd == "risk":
                self.tg.send(self._risk(), chat_id)
            elif cmd == "balance":
                eq, dd = self._observe_equity()
                pnl = self.state.total_pnl(eq)
                msg = f"💰 equity: ${eq:,.2f}"
                if pnl is not None:
                    net = self.state["net_transfers"] or 0.0
                    msg += (f"  net deposited: ${net:,.2f}\n"
                            f"trading P&L (since {self.state['pnl_since']}): ${pnl:+,.2f}\n"
                            f"true DD (transfer-adjusted): {pct(dd)}")
                self.tg.send(msg, chat_id)
            elif cmd == "positions":
                self.tg.send(self._positions(), chat_id)
            elif cmd == "pnl":
                self.tg.send(self._pnl(), chat_id)
            elif cmd in ("profit", "profits"):
                self.tg.send(self._profit(), chat_id)
            elif cmd == "report":
                self.tg.send(self._report(), chat_id)
            elif cmd == "weights":
                self.tg.send(self._fmt_targets(self.last_targets, self.last_info)
                             if self.last_targets else "no targets computed yet — use /signal", chat_id)
            elif cmd == "signal":
                self.tg.send("computing signal…", chat_id)
                eq = self.equity() if cfg.api_key else None
                targets, info = signals.compute_targets(self.ex, cfg, log=self.log, equity=eq or None)
                self.last_targets, self.last_info = targets, info
                self.tg.send(self._fmt_targets(targets, info), chat_id)
            elif cmd == "rebalance":
                self.tg.send("forcing rebalance…", chat_id)
                self.do_rebalance(force=True, source="manual")
            elif cmd == "pause":
                self.state["paused"] = True
                self.tg.send("⏸️ paused — no scheduled rebalances", chat_id)
            elif cmd == "resume":
                self.state["paused"] = False
                self.state["stopped_out"] = False
                self.tg.send("▶️ resumed (circuit breaker cleared)", chat_id)
            elif cmd == "flat":
                self.tg.send("flattening all positions…", chat_id)
                res = trader.flatten(self.ex, cfg, log=self.log)
                self.tg.send(f"closed {res['n']} positions"
                             + (" (dry-run)" if cfg.dry_run else ""), chat_id)
            elif cmd == "leverage":
                if args:
                    cfg.leverage = max(0.0, min(cfg.max_gross, float(args[0])))
                self.tg.send(f"leverage = {cfg.leverage:g}x (cap {cfg.max_gross:g}x)", chat_id)
            elif cmd == "dryrun":
                if args:
                    cfg.dry_run = args[0].lower() in ("on", "1", "true", "yes")
                    self.ex.dry_run = cfg.dry_run
                self.tg.send(f"DRY_RUN = {cfg.dry_run}", chat_id)
            elif cmd == "log":
                self.tg.send("<pre>" + "\n".join(self.log_lines[-15:]) + "</pre>", chat_id)
            else:
                self.tg.send(f"unknown command: /{cmd}\n" + self._help(), chat_id)
        except Exception as e:
            self.tg.send(f"❌ /{cmd} error: {e}", chat_id)
            self.log(traceback.format_exc())

    def _help(self):
        return (f"<b>echobot {VERSION}</b>\n"
                "/status – bot + account snapshot\n"
                "/balance – equity, net deposits, trading P&L\n"
                "/positions – open positions + uPnL\n"
                "/pnl – transfer-adjusted PnL summary\n"
                "/profit – detailed profit report (since-when, %, pace, windows)\n"
                "/report – live performance vs backtest\n"
                "/signal – recompute target weights (no trade)\n"
                "/weights – last computed targets\n"
                "/rebalance – force a rebalance now\n"
                "/flat – close ALL positions (panic)\n"
                "/pause /resume – stop/start auto-trading\n"
                "/leverage &lt;x&gt; – multiplier on the vol target (1 = as tested)\n"
                "/dryrun &lt;on|off&gt; – toggle paper mode\n"
                "/risk – risk settings\n/log – recent log\n/id – chat id")

    def _status(self):
        cfg = self.cfg
        eq, dd = self._observe_equity()
        nxt = self._next_rebalance()
        flags = []
        if cfg.dry_run: flags.append("DRY-RUN")
        flags.append("TESTNET" if cfg.testnet else "MAINNET")
        if self.state["paused"]: flags.append("PAUSED")
        if self.state["stopped_out"]: flags.append("STOPPED-OUT")
        if self.state["throttled"]: flags.append("THROTTLED")
        ddtxt = pct(dd) if eq > 0 else "n/a"
        return (f"<b>echobot {VERSION}</b> [{' '.join(flags)}]\n"
                f"equity: ${eq:,.2f}{self._pnl_line(eq)}  true DD: {ddtxt}\n"
                f"target vol {cfg.target_vol:.0%} · x{cfg.leverage:g} · top {cfg.top_n} · "
                f"max gross {cfg.max_gross:g}x\n"
                f"targets: {self.last_info.get('n_targets','-')} "
                f"(gross {self.last_info.get('gross','-')}x, vol scale {self.last_info.get('vol_scale','-')})\n"
                f"next rebalance: {nxt} UTC")

    def _risk(self):
        cfg = self.cfg
        stop = f"{cfg.max_drawdown_stop:.0%}" if cfg.max_drawdown_stop > 0 else "off"
        trail = f"{cfg.trail_dd:.0%} (x{cfg.trail_throttle:g})" if cfg.trail_dd > 0 else "off"
        return (f"<b>risk</b>\ntarget vol {cfg.target_vol:.0%} · max gross {cfg.max_gross:g}x · "
                f"DD stop {stop} · throttle {trail}\nmin order ${cfg.min_order_usdt:g} · "
                f"top {cfg.top_n} positions\n"
                f"no-churn band {cfg.rebalance_band:.0%} · binance lev {cfg.binance_leverage}x\n"
                f"min $vol ${cfg.min_dollar_vol:,.0f} · min history {cfg.min_history_days}d")

    def _positions(self):
        if not self.cfg.api_key:
            return "no API key set"
        det = self.ex.position_detail()
        if not det:
            return "no open positions"
        det.sort(key=lambda d: -abs(d["amt"] * d["mark"]))
        tot = sum(d["upnl"] for d in det)
        body = "\n".join(f"  {'L' if d['amt']>0 else 'S'} {d['symbol']:<12} "
                         f"${abs(d['amt']*d['mark']):,.0f}  uPnL ${d['upnl']:+,.2f}" for d in det)
        return f"<b>positions</b> ({len(det)})  total uPnL ${tot:+,.2f}\n{body}"

    def _pnl(self):
        eq, dd = self._observe_equity()
        st = self.state
        pnl = st.total_pnl(eq)
        if pnl is None:
            return f"<b>PnL</b>\nequity ${eq:,.2f} — tracking not initialized yet"
        net = st["net_transfers"] or 0.0
        idx = st["ret_index"] or 1.0
        return (f"<b>PnL (transfer-adjusted)</b>\n"
                f"equity ${eq:,.2f}  net deposited ${net:,.2f}\n"
                f"trading P&L since {st['pnl_since']}: ${pnl:+,.2f}\n"
                f"time-weighted return since {(st['tracking_since'] or '')[:10]}: {pct(idx - 1.0)}\n"
                f"true drawdown: {pct(dd)}  samples: {len(st['equity_history'] or [])}")

    def _profit(self):
        """Detailed transfer-adjusted profit report (/pnl is the short version)."""
        st = self.state
        eq, dd = self._observe_equity()
        pnl = st.total_pnl(eq)
        if pnl is None:
            return f"<b>profit</b>\nequity ${eq:,.2f} — tracking not initialized yet"
        now = _utcnow()
        idx = st["ret_index"] or 1.0
        net = st["net_transfers"] or 0.0
        t0 = _parse_iso(st["tracking_since"] or "")
        idx_days = (now - t0).total_seconds() / 86400.0 if t0 else 0.0
        try:
            p0 = dt.datetime.strptime(st["pnl_since"], "%Y-%m-%d").replace(tzinfo=dt.timezone.utc)
            pnl_days = (now - p0).total_seconds() / 86400.0
        except (ValueError, TypeError):
            pnl_days = 0.0

        # index samples (rows recorded before index tracking began have no 3rd column)
        hist = []
        for row in (st["equity_history"] or []):
            if len(row) >= 3:
                t = _parse_iso(row[0])
                if t:
                    hist.append((t, float(row[2])))

        def window(days):
            """Return over the trailing window vs the last sample at/before the cutoff."""
            cutoff = now - dt.timedelta(days=days)
            base = None
            for t, v in hist:
                if t <= cutoff:
                    base = v
                else:
                    break
            return (idx / base - 1.0) if base else None

        def wtxt(days, label):
            r = window(days)
            return f"{label} {pct(r)}" if r is not None else f"{label} n/a"

        # per-UTC-day returns from the last index sample of each day
        by_day = {}
        for t, v in hist:
            by_day[t.strftime("%Y-%m-%d")] = v
        days_sorted = sorted(by_day)
        drets = [(b, by_day[b] / by_day[a] - 1.0)
                 for a, b in zip(days_sorted, days_sorted[1:]) if by_day[a] > 0]
        maxdd = run_peak = 0.0
        for _, v in hist:
            run_peak = max(run_peak, v)
            if run_peak > 0:
                maxdd = min(maxdd, v / run_peak - 1.0)

        L = ["<b>📊 profit report</b> (transfer-adjusted)",
             f"equity ${eq:,.2f} · net deposited ${net:,.2f}",
             "",
             "<b>P&amp;L</b>",
             f"since {st['pnl_since']} ({pnl_days:.0f}d): <b>${pnl:+,.2f}</b>"
             + (f" ({pct(pnl / net)} on net deposits)" if net > 0 else ""),
             f"TWR since {(st['tracking_since'] or '')[:10]} ({idx_days:.1f}d): {pct(idx - 1.0)}"]
        if idx_days >= 14 and idx > 0:
            mo = idx ** (30.44 / idx_days) - 1.0
            yr = idx ** (365.0 / idx_days) - 1.0
            L.append(f"pace: ~{pct(mo)}/mo · {pct(yr)}/yr")
        else:
            L.append(f"pace: n/a (annualized after 14d of index history; {idx_days:.1f}d so far)")
        L += ["",
              "<b>windows</b>",
              " · ".join([wtxt(1, "24h"), wtxt(7, "7d"), wtxt(30, "30d")])
              + f" · all {pct(idx - 1.0)}",
              "",
              "<b>risk</b>",
              f"drawdown now {pct(dd)} · max {pct(maxdd)} (breaker "
              + (f"at -{self.cfg.max_drawdown_stop:.0%})" if self.cfg.max_drawdown_stop > 0 else "off)")]
        if drets:
            wins = sum(1 for _, r in drets if r > 0)
            best = max(drets, key=lambda x: x[1])
            worst = min(drets, key=lambda x: x[1])
            L.append(f"green days {wins}/{len(drets)} · best {pct(best[1])} ({best[0][5:]})"
                     f" · worst {pct(worst[1])} ({worst[0][5:]})")
            if len(drets) >= 5:
                rs = [r for _, r in drets]
                mu = sum(rs) / len(rs)
                var = sum((r - mu) ** 2 for r in rs) / len(rs)
                if var > 0:
                    L.append(f"live Sharpe ≈ {mu / var ** 0.5 * 365 ** 0.5:.2f} ({len(rs)} daily samples)")
        tlog = st["transfer_log"] or []
        if tlog:
            ins = sum(f for _, f in tlog if f > 0)
            outs = sum(-f for _, f in tlog if f < 0)
            L += ["", "<b>flows</b> (never counted as profit or loss)",
                  f"{len(tlog)} transfers logged since {tlog[0][0][:10]}: "
                  f"in ${ins:,.2f} / out ${outs:,.2f}"]
        L += ["", f"<i>{len(hist)} index samples · $ P&amp;L is exact "
                  f"(equity − deposits − baseline); % is time-weighted</i>"]
        return "\n".join(L)

    def _report(self):
        st = self.state
        eq, dd = self._observe_equity()
        pnl = st.total_pnl(eq)
        since = st["tracking_since"]
        if pnl is None or not since:
            return "not enough history yet for a report (need a few days of equity samples)"
        try:
            t0 = dt.datetime.strptime(since, "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=dt.timezone.utc)
            days = max(0.0, (_utcnow() - t0).total_seconds() / 86400.0)
        except ValueError:
            days = 0.0
        idx = st["ret_index"] or 1.0
        tot = idx - 1.0
        # only annualize once there is a meaningful span (>=14d), else show the total
        ann_line = ""
        if days >= 14 and idx > 0:
            ann = idx ** (365.0 / days) - 1.0
            ann_line = f"  ann.pace {pct(ann)}"
        net = st["net_transfers"] or 0.0
        return (f"<b>live report</b> ({days:.0f}d, transfer-adjusted)\n"
                f"equity ${eq:,.2f}  net deposited ${net:,.2f}\n"
                f"trading P&L since {st['pnl_since']}: ${pnl:+,.2f}\n"
                f"TWR since {since[:10]}: {pct(tot)}{ann_line}  true DD {pct(dd)}\n"
                f"<i>{BACKTEST_REF} Live below backtest is normal.</i>")

    def _maybe_summary(self):
        cfg = self.cfg
        now = _utcnow()
        today = now.strftime("%Y-%m-%d")
        if now.hour < cfg.summary_utc_hour or self.state["last_summary_date"] == today:
            return
        self.state["last_summary_date"] = today
        try:
            self.alert("📅 Daily check-in\n" + self._status() + "\n" + self._positions())
        except Exception as e:
            self.log(f"summary error: {e}")

    # ----------------------------- scheduling / loop -----------------------------
    def _days_since_last(self, now):
        last = self.state["last_rebalance_date"]
        if not last:
            return 10 ** 6
        try:
            d = dt.datetime.strptime(last, "%Y-%m-%d").replace(tzinfo=dt.timezone.utc)
        except ValueError:
            return 10 ** 6
        return (now.date() - d.date()).days

    def _next_rebalance(self):
        now = _utcnow()
        run = now.replace(hour=self.cfg.rebalance_utc_hour, minute=self.cfg.rebalance_utc_minute,
                          second=0, microsecond=0)
        every = self.cfg.rebalance_every_days
        # slot today still ahead and cadence satisfied -> today; else next eligible day
        if now < run and self._days_since_last(now) >= every:
            nxt = run
        else:
            wait = max(1, every - self._days_since_last(now)) if now >= run else 1
            nxt = run + dt.timedelta(days=wait)
        return nxt.strftime("%Y-%m-%d %H:%M")

    def _due(self):
        now = _utcnow()
        run = now.replace(hour=self.cfg.rebalance_utc_hour, minute=self.cfg.rebalance_utc_minute,
                          second=0, microsecond=0)
        today = now.strftime("%Y-%m-%d")
        return (now >= run and self.state["last_rebalance_date"] != today
                and self._days_since_last(now) >= self.cfg.rebalance_every_days)

    def tick(self):
        if not self.state["paused"] and not self.state["stopped_out"] and self._due():
            self.do_rebalance(source="schedule")
        self._maybe_summary()

    def run(self):
        cfg = self.cfg
        try:
            self.ex.ping(); self.ex.sync_time()
            conn = f"ok (clock offset {self.ex.time_offset}ms)"
        except Exception as e:
            conn = f"FAILED ({e})"
        self.tg.set_commands(COMMANDS)   # populate the Telegram "/" menu
        warn = ""
        if cfg.api_key:
            try:
                if self.ex.hedge_mode():
                    self.live_blocked = True
                    warn = "\n⛔ Account is in HEDGE mode — live orders blocked. Switch the " \
                           "exchange's Position Mode to One-way to trade."
            except Exception as e:
                warn = f"\n⚠️ could not verify position mode: {e}"
        self.alert(f"🟢 echobot {VERSION} online — {cfg.summary()} | {cfg.exchange} ping: {conn}{warn}\n"
                   f"send /help for commands")
        self.log("entering main loop")
        while True:
            try:
                for chat_id, text in self.tg.poll():
                    if text.startswith("/"):
                        self.handle_command(chat_id, text)
                if self.tg.offset is not None:
                    self.state["tg_offset"] = self.tg.offset
                self.tick()
                if not self.tg.enabled:
                    time.sleep(cfg.poll_seconds)
            except KeyboardInterrupt:
                self.alert(f"🔴 echobot {VERSION} stopping (KeyboardInterrupt)")
                break
            except Exception as e:
                self.log("loop error: " + str(e))
                self.log(traceback.format_exc())
                time.sleep(cfg.poll_seconds)
