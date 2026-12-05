package com.candlewick.app.ui.auto

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.ExpandLess
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.Stop
import androidx.compose.material3.Icon
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.candlewick.app.core.AppState
import com.candlewick.app.core.Repo
import com.candlewick.app.core.ServerVersion
import com.candlewick.app.core.TIMEFRAMES
import com.candlewick.app.core.TradeEnv
import com.candlewick.app.core.fixed
import com.candlewick.app.core.guessDecimals
import com.candlewick.app.core.objects
import com.candlewick.app.core.price
import com.candlewick.app.core.rememberSaved
import com.candlewick.app.core.time
import com.candlewick.app.ui.components.BigButton
import com.candlewick.app.ui.components.Chip
import com.candlewick.app.ui.components.ConfirmDialog
import com.candlewick.app.ui.components.Field
import com.candlewick.app.ui.components.GhostButton
import com.candlewick.app.ui.components.Panel
import com.candlewick.app.ui.components.Pill
import com.candlewick.app.ui.components.SectionTitle
import com.candlewick.app.ui.components.Segmented
import com.candlewick.app.ui.components.Stat
import com.candlewick.app.ui.components.Stepper
import com.candlewick.app.ui.theme.Palette
import org.json.JSONObject
import kotlin.math.floor
import kotlin.math.min
import kotlin.math.roundToInt

/** Timeframes the watch reads: 15m to 4h. */
private val WATCH_TFS = 3..7

/**
 * The Odds watch in the Auto tab: the Odds chart on many USDT perpetuals, each new call
 * traded with its own target and stop, at most a set number at once. Below it, the markets
 * it watches and the last Odds scan.
 */
fun LazyListScope.oddsWatchItems(auto: JSONObject?, a: JSONObject, limits: JSONObject, state: AppState, serverVersion: String,
                                 beforeTrading: (() -> Unit) -> Unit) {
    item(key = "oddsWatch") { OddsWatchPanel(auto, a, limits, state, serverVersion, beforeTrading) }
    if (Repo.remote && ServerVersion.older(serverVersion, ServerVersion.WATCH)) return
    val w = auto?.optJSONObject("watch")
    // Open trades first, then open calls (the most likely first), then the rest; markets leaving last.
    fun callChance(m: JSONObject) = m.optJSONObject("odds")?.optJSONObject("call")?.takeIf { it.optBoolean("open") }?.optDouble("chance") ?: -1.0
    val markets = w?.optJSONArray("markets").objects()
        .sortedWith(compareByDescending<JSONObject> { it.optBoolean("open") }.thenBy { it.optBoolean("retiring") }
            .thenByDescending { callChance(it) }.thenBy { it.optString("symbol") })
    if (markets.isNotEmpty()) {
        item(key = "oddsWatchTitle") { SectionTitle("Watched markets · ${TIMEFRAMES.getOrElse(w?.optInt("tfIndex", 5) ?: 5) { "1h" }}") }
        item(key = "oddsWatchMarkets") {
            Panel(padding = 12.dp) {
                for ((n, m) in markets.withIndex()) {
                    if (n > 0) Spacer(Modifier.height(2.dp))
                    WatchedMarket(m)
                }
            }
        }
    }
    val scan = auto?.optJSONObject("oddsScan")
    val rows = scan?.optJSONArray("rows").objects()
    if (scan != null && scan.has("finishedAt")) {
        item(key = "oddsScanTitle") {
            SectionTitle("Odds scan · ${scan.optString("tf")} · ${scan.optDouble("finishedAt").time("dd MMM HH:mm")}")
            if (scan.optString("error").isNotEmpty()) Text(scan.optString("error"), color = Palette.Down, style = MaterialTheme.typography.bodySmall)
            if (scan.optString("note").isNotEmpty()) Text(scan.optString("note"), color = Palette.Warn, style = MaterialTheme.typography.bodySmall)
            if (rows.isNotEmpty()) Text("${rows.count { it.optJSONObject("call")?.optBoolean("open") == true }} of ${rows.size} markets have " +
                "a call open now.", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
        }
        if (rows.isNotEmpty()) item(key = "oddsScanRows") {
            Panel(padding = 12.dp) {
                for ((n, r) in rows.take(60).withIndex()) {
                    if (n > 0) Spacer(Modifier.height(2.dp))
                    ScanRow(r)
                }
            }
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun OddsWatchPanel(auto: JSONObject?, a: JSONObject, limits: JSONObject, state: AppState, serverVersion: String,
                           beforeTrading: (() -> Unit) -> Unit) {
    val running = auto?.optBoolean("running") == true
    val w = auto?.optJSONObject("watch")
    val on = w?.optBoolean("on") ?: a.optBoolean("watchOn")
    var confirmStart by remember { mutableStateOf(false) }
    var confirmStop by remember { mutableStateOf(false) }
    var problem by remember { mutableStateOf("") }
    val count = a.optInt("watchCount", 10)
    val tf = a.optInt("watchTf", 5)
    val maxTrades = a.optInt("watchMaxTrades", 3)
    val riskPct = a.optDouble("watchRiskPct", 0.5)
    val savedList = a.optString("watchList")
    var listMode by rememberSaved("oddsWatch.listMode", savedList.isNotEmpty())
    var listText by rememberSaved("oddsWatch.list", savedList)
    // Its settings fold away under the title; one line says what they are.
    var showSetup by rememberSaved("oddsWatch.setup", false)
    fun set(k: String, v: Any) = Repo.send("setSettings", "auto" to mapOf(k to v), reloadSettings = true)
    // What a scan or a start reads: the list, or the most traded markets.
    fun choice(): Array<Pair<String, Any?>> = arrayOf("watchCount" to count, "watchList" to (if (listMode) listText.trim() else ""),
        "watchTf" to tf, "watchMaxTrades" to maxTrades, "watchRiskPct" to riskPct)
    val tfLabel = TIMEFRAMES.getOrElse(tf) { "1h" }
    val listCount = listText.split(',', ' ', ';', '\n').count { it.isNotBlank() }

    Panel {
        Row(Modifier.fillMaxWidth().clickable { showSetup = !showSetup }, verticalAlignment = Alignment.CenterVertically) {
            Text("Odds watch", style = MaterialTheme.typography.titleMedium)
            Spacer(Modifier.weight(1f))
            when {
                on && running -> Pill("WATCHING", Palette.Up, filled = true)
                on -> Pill("ON · TRADER STOPPED", Palette.Warn)
                else -> Pill("OFF", Palette.Dim)
            }
            Icon(if (showSetup) Icons.Rounded.ExpandLess else Icons.Rounded.ExpandMore, null, tint = Palette.Dim,
                modifier = Modifier.padding(start = 6.dp))
        }
        Text("Reads the Odds chart of many markets at every bar close and trades each new call with its own target and stop.",
            color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
        if (Repo.remote && ServerVersion.older(serverVersion, ServerVersion.WATCH)) {
            com.candlewick.app.ui.settings.UpdateServer(serverVersion)
            return@Panel
        }
        if (on) {
            Spacer(Modifier.height(10.dp))
            Row {
                Stat("Markets", (w?.optJSONArray("markets").objects().count { !it.optBoolean("retiring") }).toString(), Modifier.weight(1f))
                Stat("Timeframe", TIMEFRAMES.getOrElse(w?.optInt("tfIndex", tf) ?: tf) { "1h" }, Modifier.weight(1f))
                Stat("Trades open", "${w?.optInt("open") ?: 0} of ${w?.optInt("maxTrades", maxTrades) ?: maxTrades}", Modifier.weight(1f))
            }
            if (!running) Text("It runs inside the Auto Trader, which is stopped: start watching (or start trading above) to run it again.",
                color = Palette.Warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
        }
        val note = w?.optString("note").orEmpty()
        if (note.isNotEmpty()) Text(note, color = Palette.Warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))

        if (!showSetup) Text((if (listMode && listCount > 0) "Your $listCount markets" else "The $count most traded markets") +
            " · $tfLabel · $maxTrades trades at once · ${riskPct.fixed(1)}% risk each", color = Palette.Dim,
            style = MaterialTheme.typography.bodySmall, modifier = Modifier.fillMaxWidth().clickable { showSetup = true }.padding(top = 8.dp))
        AnimatedVisibility(showSetup) {
            Column {
                SectionTitle("Markets")
                Segmented(listOf(false, true), listMode, { if (it) "My list" else "Most traded" }, {
                    listMode = it
                    if (!it) set("watchList", "") else if (listText.isNotBlank()) set("watchList", listText.trim())
                }, Modifier.fillMaxWidth())
                if (!listMode) {
                    Stepper("Markets to watch", count, 1..40, { set("watchCount", it) }, subtitle = "The most traded USDT perpetuals")
                } else {
                    Spacer(Modifier.height(8.dp))
                    Field("Symbols", listText, { listText = it.uppercase() }, placeholder = "BTCUSDT, ETHUSDT, SOLUSDT", singleLine = false)
                    if (listText.trim() != savedList && listText.isNotBlank())
                        GhostButton(if (on) "Watch these markets" else "Use this list", { set("watchList", listText.trim()) },
                            Modifier.fillMaxWidth().padding(top = 6.dp))
                }
                SectionTitle("Timeframe")
                FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    for (i in WATCH_TFS) Chip(TIMEFRAMES[i], tf == i, { set("watchTf", i) })
                }
                Text("Its calls were measured on 15m and 1h bars; on 4h they barely paid.", color = Palette.Faint,
                    style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
                SectionTitle("Trades")
                Stepper("Trades at once", maxTrades, 1..10, { set("watchMaxTrades", it) }, subtitle = "When more calls come, the most likely go first")
                Stepper("Risk per trade", (riskPct * 10).roundToInt().coerceIn(1, 20), 1..20, { set("watchRiskPct", it / 10.0) },
                    subtitle = "Loss at a trade's stop, % of equity", format = { "${(it / 10.0).fixed(1)}%" })
                Text("A trade closes at its target, at its stop, or at market after 7 days, like the chart's calls. Calls are traded only " +
                    "at the close that makes them.", color = Palette.Faint, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
            }
        }
        // The Auto Trader's own caps still hold: say what they leave room for.
        val perTrade = limits.optDouble("maxRiskPerTradePct", 1.0)
        val risk = min(riskPct, perTrade)
        val sideCap = a.optDouble("maxSameSideRiskPct", 2.0)
        val totalCap = a.optDouble("maxTotalRiskPct", 3.0)
        val cap = min(sideCap, totalCap)
        if (riskPct > perTrade + 1e-9) Text("Each trade risks at most ${perTrade.fixed(2)}% (max risk per trade, in How it trades).",
            color = Palette.Warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
        if (maxTrades * risk > cap + 1e-9) Text("Open risk is capped at ${sideCap.fixed(1)}% on one side and ${totalCap.fixed(1)}% in total: " +
            "about ${floor(cap / risk + 1e-9).toInt()} trades of ${risk.fixed(1)}% fit, later calls are traded smaller or not at all " +
            "(Odds calls are mostly SHORT, so they share one side).", color = Palette.Warn, style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(top = 6.dp))

        Spacer(Modifier.height(14.dp))
        if (on && running) {
            BigButton("Stop watching", { confirmStop = true }, Modifier.fillMaxWidth(), color = Palette.Down, icon = Icons.Rounded.Stop)
        } else {
            BigButton("Start watching", { confirmStart = true }, Modifier.fillMaxWidth(), color = Palette.Up, icon = Icons.Rounded.PlayArrow)
            if (on) GhostButton("Turn the watch off", { confirmStop = true }, Modifier.fillMaxWidth().padding(top = 8.dp), color = Palette.Down)
        }
        if (problem.isNotEmpty()) Text(problem, color = Palette.Down, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
        Spacer(Modifier.height(8.dp))
        val scan = auto?.optJSONObject("oddsScan")
        if (scan?.optBoolean("busy") == true) {
            Text(scan.optString("status"), color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
            Spacer(Modifier.height(6.dp))
            LinearProgressIndicator(progress = { scan.optDouble("progress").toFloat() },
                modifier = Modifier.fillMaxWidth().height(6.dp).clip(RoundedCornerShape(3.dp)), color = Palette.Accent, trackColor = Palette.Line)
            Spacer(Modifier.height(8.dp))
            GhostButton("Cancel scan", { Repo.send("oddsScanCancel") }, Modifier.fillMaxWidth())
        } else {
            GhostButton("Scan now (no trading)", { Repo.send("oddsScan", *choice(), reloadSettings = true) }, Modifier.fillMaxWidth())
        }
    }

    if (confirmStart) {
        val live = state.env == TradeEnv.Live
        val what = if (listMode) "your $listCount markets"
            else "the $count most traded USDT perpetuals"
        ConfirmDialog("Start the Odds watch?",
            "It reads the Odds chart of $what on $tfLabel at every bar close and opens each new call as a trade on your " +
                "${state.env.label} account, at most $maxTrades at once, risking ${riskPct.fixed(1)}% of equity each. It runs " +
                (if (Repo.remote) "on your VPS, whatever this phone does," else "in the background, also after the app closes,") +
                " until you stop it." + if (live) " This is REAL money." else "",
            if (live) "Start with real money" else "Start watching",
            { beforeTrading { Repo.send("oddsWatchStart", *choice(), reloadSettings = true) { r -> problem = r.optString("error") } } },
            { confirmStart = false }, color = if (live) Palette.Down else Palette.Up)
    }
    if (confirmStop) {
        ConfirmDialog("Stop the Odds watch?", "No new trades from it. Its open trades keep their target and stop" +
            (if (running) " and are managed until they close (7 days at most)." else "."), "Stop watching",
            { Repo.send("oddsWatchStop", reloadSettings = true) }, { confirmStop = false }, color = Palette.Down)
    }
}

private fun callColor(side: Int) = if (side > 0) Palette.Up else if (side < 0) Palette.Down else Palette.Dim

/** "SHORT 87%" for an open call, else "NEUTRAL". */
@Composable
private fun CallPill(odds: JSONObject?) {
    val call = odds?.optJSONObject("call")
    val open = call?.optBoolean("open") == true
    val verdict = odds?.optString("verdict").orEmpty()
    when {
        odds == null -> Pill("reading", Palette.Faint)
        odds.optString("error").isNotEmpty() -> Pill("no data", Palette.Faint)
        open -> Pill(verdict.ifEmpty { "CALL" }, callColor(call?.optInt("side") ?: 0), filled = true)
        else -> Pill("NEUTRAL", Palette.Dim)
    }
}

/** "L 61% · S 79%": the chances at the last close. */
private fun chances(odds: JSONObject?): String {
    if (odds == null) return ""
    val l = odds.optDouble("chanceLong", -1.0)
    val s = odds.optDouble("chanceShort", -1.0)
    if (l < 0 || s < 0) return ""
    return "L ${(l * 100).toInt()}% · S ${(s * 100).toInt()}%"
}

@Composable
private fun WatchedMarket(m: JSONObject) {
    val odds = m.optJSONObject("odds")
    Row(Modifier.fillMaxWidth().padding(vertical = 5.dp), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(m.optString("symbol"), style = MaterialTheme.typography.bodyLarge, fontWeight = FontWeight.SemiBold)
                if (m.optBoolean("open")) {
                    Spacer(Modifier.width(6.dp))
                    Pill(if (m.optBoolean("long")) "IN LONG" else "IN SHORT", if (m.optBoolean("long")) Palette.Up else Palette.Down)
                }
                if (m.optBoolean("paused")) { Spacer(Modifier.width(6.dp)); Pill("PAUSED", Palette.Warn) }
                else if (m.optBoolean("retiring")) { Spacer(Modifier.width(6.dp)); Pill("leaving", Palette.Dim) }
            }
            Text(if (m.optBoolean("paused")) m.optString("pauseReason") else m.optString("state"),
                color = if (m.optBoolean("paused")) Palette.Warn else Palette.Dim, style = MaterialTheme.typography.bodySmall,
                maxLines = 2, overflow = TextOverflow.Ellipsis)
        }
        Spacer(Modifier.width(8.dp))
        Column(horizontalAlignment = Alignment.End) {
            CallPill(odds)
            val c = chances(odds)
            if (c.isNotEmpty()) Text(c, color = Palette.Faint, style = MaterialTheme.typography.labelSmall, textAlign = TextAlign.End)
            if (m.optInt("trades") > 0) Text("${m.optInt("wins")} of ${m.optInt("trades")} won · ${m.optDouble("liveR").fixed(1)}R",
                color = Palette.change(m.optDouble("liveR")), style = MaterialTheme.typography.labelSmall)
        }
    }
}

@Composable
private fun ScanRow(r: JSONObject) {
    val call = r.optJSONObject("call")
    val open = call?.optBoolean("open") == true
    val d = guessDecimals(r.optDouble("price"))
    val line = when {
        r.optString("error").isNotEmpty() -> r.optString("error")
        open -> "target ${call!!.optDouble("target").price(d)} · stop ${call.optDouble("stop").price(d)} · made " +
            call.optDouble("madeAt").time("dd MMM HH:mm")
        call != null -> "last call " + (if (call.optInt("side") > 0) "LONG" else "SHORT") + " " +
            when (call.optInt("result")) { 1 -> "came true"; -1 -> "broke"; else -> "ran out of time" } + " · " +
            call.optDouble("endedAt").time("dd MMM")
        else -> "no call yet"
    }
    val rec = r.optJSONObject("record")
    Row(Modifier.fillMaxWidth().padding(vertical = 5.dp), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text(r.optString("symbol"), style = MaterialTheme.typography.bodyLarge, fontWeight = FontWeight.SemiBold)
            Text(line, color = if (r.optString("error").isNotEmpty()) Palette.Warn else Palette.Dim, style = MaterialTheme.typography.bodySmall,
                maxLines = 2, overflow = TextOverflow.Ellipsis)
        }
        Spacer(Modifier.width(8.dp))
        Column(horizontalAlignment = Alignment.End) {
            CallPill(r)
            val calls = rec?.optInt("calls") ?: 0
            Text(if (calls > 0) "${rec!!.optInt("kept")} of $calls came true" else chances(r),
                color = Palette.Faint, style = MaterialTheme.typography.labelSmall)
        }
    }
}
