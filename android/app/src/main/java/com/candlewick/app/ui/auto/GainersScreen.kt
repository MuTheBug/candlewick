package com.candlewick.app.ui.auto

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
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
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.candlewick.app.core.AppState
import com.candlewick.app.core.Repo
import com.candlewick.app.core.ServerVersion
import com.candlewick.app.core.TradeEnv
import com.candlewick.app.core.fixed
import com.candlewick.app.core.objects
import com.candlewick.app.core.pct
import com.candlewick.app.core.rememberSaved
import com.candlewick.app.core.rememberSavedListState
import com.candlewick.app.core.strings
import com.candlewick.app.core.time
import com.candlewick.app.ui.components.BigButton
import com.candlewick.app.ui.components.CAP_STEPS
import com.candlewick.app.ui.components.ConfirmDialog
import com.candlewick.app.ui.components.EnvBadge
import com.candlewick.app.ui.components.Field
import com.candlewick.app.ui.components.GhostButton
import com.candlewick.app.ui.components.Panel
import com.candlewick.app.ui.components.PctStepper
import com.candlewick.app.ui.components.Pill
import com.candlewick.app.ui.components.RISK_STEPS
import com.candlewick.app.ui.components.RiskWarning
import com.candlewick.app.ui.components.SectionTitle
import com.candlewick.app.ui.components.Segmented
import com.candlewick.app.ui.components.Stat
import com.candlewick.app.ui.components.Stepper
import com.candlewick.app.ui.components.SwitchRow
import com.candlewick.app.ui.components.pctStep
import com.candlewick.app.ui.theme.Palette
import kotlinx.coroutines.delay
import org.json.JSONArray
import org.json.JSONObject
import kotlin.math.abs
import kotlin.math.floor
import kotlin.math.min

/** The settings the study tested; other values are not covered by the measured results. */
private const val TESTED_CHANCE = 0.15
private const val TESTED_STOP = 0.75
private const val TESTED_TRAIL = 1.0
private const val TESTED_HOLD = 24

private val CHANCES = listOf(0.10, 0.15, 0.20, 0.25, 0.30)
private val G_STOPS = listOf(0.5, 0.75, 1.0, 1.5)
private val TRAILS = listOf(0.0, 0.75, 1.0, 1.5, 2.0)
private val HOLDS = listOf(12, 24, 48, 72)
private val WAITS = listOf(24.0, 48.0, 72.0)

/** "18%" for a chance of 0.18, "<1%" below 1%, "-" while unread. */
fun chancePct(p: Double): String = when {
    p < 0 || p.isNaN() -> "-"
    p < 0.01 -> "<1%"
    else -> "${(p * 100).toInt()}%"
}

/**
 * The Gainers tab: the Gainers trader, a trader of its own beside the Auto Trader and the Odds
 * trader. Every hour it reads the Gainers radar (the chance of +10% within 24 hours, from what came
 * before past gainers) on many USDT perpetuals and buys the coins at its line, with a stop, a
 * trailing stop and a time limit. Its own start and stop, risk, caps and log; what the history
 * showed; the markets it watches and the last Gainers scan.
 */
@Composable
fun GainersScreen(state: AppState, beforeTrading: (() -> Unit) -> Unit = { it() }) {
    var g by remember { mutableStateOf<JSONObject?>(null) }
    val settings by Repo.settings.collectAsState()
    val remoteStatus by com.candlewick.app.core.RemoteLink.status.collectAsState()
    val serverVersion = remoteStatus.version
    val oldServer = Repo.remote && ServerVersion.older(serverVersion, ServerVersion.GAINERS)
    LaunchedEffect(oldServer) {
        while (!oldServer) {
            val r = Repo.call("gainersStatus")
            if (!r.has("error")) g = r
            delay(1500)
        }
    }
    val a = settings?.optJSONObject("auto") ?: JSONObject()
    val listState = rememberSavedListState("gainers.scroll")
    LazyColumn(Modifier.fillMaxSize().background(Palette.Bg).testTag("gainersScreen"), state = listState,
        contentPadding = PaddingValues(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
        item(key = "gHeader") {
            Text("Gainers trader", style = MaterialTheme.typography.titleLarge)
            Text("Buys coins whose Gainers radar shows a likely +10% day, on its own: separate from the Auto Trader and the Odds " +
                "trader, with its own risk, caps and log.", color = Palette.Dim, style = MaterialTheme.typography.bodyMedium)
        }
        if (oldServer) {
            item(key = "gOld") {
                Panel {
                    Text("Your VPS runs $serverVersion; the Gainers radar and trader came with ${ServerVersion.GAINERS}.",
                        color = Palette.Warn, style = MaterialTheme.typography.bodySmall)
                    com.candlewick.app.ui.settings.UpdateServer(serverVersion)
                }
            }
            return@LazyColumn
        }
        item(key = "gStatus") { GainersStatusPanel(g, a, state, beforeTrading) }
        item(key = "gMeasured") { MeasuredPanel(g?.optJSONObject("measured"), g?.optJSONObject("settings")) }
        item(key = "gSetup") { GainersSettingsPanel(g, a) }
        // Open trades first, then the likeliest gainers; markets leaving last.
        fun up(m: JSONObject) = m.optJSONObject("reading")?.takeIf { it.optString("error").isEmpty() }?.optDouble("up", -1.0) ?: -1.0
        val markets = g?.optJSONArray("markets").objects()
            .sortedWith(compareByDescending<JSONObject> { it.optBoolean("open") }.thenBy { it.optBoolean("retiring") }
                .thenByDescending { up(it) }.thenBy { it.optString("symbol") })
        val minChance = g?.optJSONObject("settings")?.optDouble("minChance", TESTED_CHANCE) ?: TESTED_CHANCE
        if (markets.isNotEmpty()) {
            item(key = "gWatchTitle") { SectionTitle("Watched markets · 1h") }
            item(key = "gWatchMarkets") {
                Panel(padding = 12.dp) {
                    for ((n, m) in markets.withIndex()) {
                        if (n > 0) Spacer(Modifier.height(2.dp))
                        GainersMarket(m, minChance)
                    }
                }
            }
        }
        val log = g?.optJSONObject("status")?.optJSONArray("log").strings()
        if (log.isNotEmpty()) {
            item(key = "gLogTitle") { SectionTitle("Log") }
            item(key = "gLog") {
                Panel(padding = 12.dp) {
                    for (line in log.take(40)) Text(line, color = Palette.Dim, style = MaterialTheme.typography.bodySmall,
                        modifier = Modifier.padding(vertical = 2.dp))
                }
            }
        }
        val scan = g?.optJSONObject("scan")
        val rows = scan?.optJSONArray("rows").objects()
        if (scan != null && scan.has("finishedAt")) {
            item(key = "gScanTitle") {
                SectionTitle("Gainers scan · 1h · ${scan.optDouble("finishedAt").time("dd MMM HH:mm")}")
                if (scan.optString("error").isNotEmpty()) Text(scan.optString("error"), color = Palette.Down, style = MaterialTheme.typography.bodySmall)
                if (scan.optString("note").isNotEmpty()) Text(scan.optString("note"), color = Palette.Warn, style = MaterialTheme.typography.bodySmall)
                if (rows.isNotEmpty()) Text("${rows.count { it.optString("error").isEmpty() && it.optDouble("up", -1.0) >= minChance - 1e-9 }} " +
                    "of ${rows.size} markets are at the ${chancePct(minChance)} line now (any coin: 4.6%).", color = Palette.Dim,
                    style = MaterialTheme.typography.bodySmall)
            }
            if (rows.isNotEmpty()) item(key = "gScanRows") {
                Panel(padding = 12.dp) {
                    for ((n, r) in rows.take(100).withIndex()) {
                        if (n > 0) Spacer(Modifier.height(2.dp))
                        GainersScanRow(r, minChance)
                    }
                }
            }
        }
    }
}

/** What a scan or a start reads: the list, or the most traded markets. */
private fun gainersChoice(a: JSONObject, listMode: Boolean, listText: String): Array<Pair<String, Any?>> = arrayOf(
    "gainersCount" to a.optInt("gainersCount", 30), "gainersList" to (if (listMode) listText.trim() else ""))

@Composable
private fun GainersStatusPanel(g: JSONObject?, a: JSONObject, state: AppState, beforeTrading: (() -> Unit) -> Unit) {
    val running = g?.optBoolean("running") == true
    val taking = g?.optBoolean("taking") == true
    val st = g?.optJSONObject("status")
    val markets = g?.optJSONArray("markets").objects()
    var confirmStart by remember { mutableStateOf(false) }
    var confirmStop by remember { mutableStateOf(false) }
    var confirmStopNow by remember { mutableStateOf(false) }
    var problem by remember { mutableStateOf("") }
    val listMode by rememberSaved("gainers.listMode", a.optString("gainersList").isNotEmpty())
    val listText by rememberSaved("gainers.list", a.optString("gainersList"))
    val count = a.optInt("gainersCount", 30)
    val maxTrades = a.optInt("gainersMaxTrades", 3)
    val riskPct = a.optDouble("gainersRiskPct", 0.5)
    val minChance = a.optDouble("gainersMinChance", TESTED_CHANCE)
    val hold = a.optInt("gainersHold", TESTED_HOLD)
    val listCount = listText.split(',', ' ', ';', '\n').count { it.isNotBlank() }
    val caps = a.optBoolean("gainersCapsOn", true)

    Panel {
        Row(verticalAlignment = Alignment.CenterVertically) {
            when {
                running && taking -> Pill("RUNNING", Palette.Up, filled = true)
                running -> Pill("NO NEW TRADES", Palette.Warn)
                else -> Pill("STOPPED", Palette.Dim)
            }
            Spacer(Modifier.width(8.dp))
            EnvBadge(state.env)
            Spacer(Modifier.weight(1f))
            if (!caps) Pill("CAPS OFF", Palette.Down)
        }
        if (running) Text(if (Repo.remote) "Keeps running on your VPS, whatever this phone does, until you stop it."
            else "Keeps running in the background, after the app closes or the phone restarts, until you stop it.",
            color = Palette.Faint, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
        if (st != null) {
            Text(st.optString("phase"), color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp),
                maxLines = 3, overflow = TextOverflow.Ellipsis)
            Spacer(Modifier.height(10.dp))
            Row {
                Stat("Markets", markets.count { !it.optBoolean("retiring") }.toString(), Modifier.weight(1f))
                Stat("Trades open", "${st.optInt("open")} of ${g.optJSONObject("settings")?.optInt("maxTrades", maxTrades) ?: maxTrades}",
                    Modifier.weight(1.2f))
                Stat("Open risk", st.optDouble("openRiskPct").pct(1, false), Modifier.weight(1f))
                Stat("Today", "${st.optInt("tradesToday")}", Modifier.weight(0.8f))
            }
            if (st.optBoolean("haltedToday")) Text("Daily loss limit reached: no new trades until 00:00 UTC.", color = Palette.Warn,
                style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
            if (st.optString("accountError").isNotEmpty()) Text(st.optString("accountError"), color = Palette.Warn,
                style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
            val note = st.optString("note")
            if (note.isNotEmpty()) Text(note, color = Palette.Warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
        }
        Spacer(Modifier.height(14.dp))
        when {
            running && taking -> {
                BigButton("Stop taking trades", { confirmStop = true }, Modifier.fillMaxWidth(), color = Palette.Down, icon = Icons.Rounded.Stop)
                GhostButton("Stop now", { confirmStopNow = true }, Modifier.fillMaxWidth().padding(top = 8.dp), color = Palette.Down)
            }
            running -> {
                BigButton("Take trades again", { beforeTrading { Repo.send("gainersStart", reloadSettings = true) { r -> problem = r.optString("error") } } },
                    Modifier.fillMaxWidth(), color = Palette.Up, icon = Icons.Rounded.PlayArrow)
                GhostButton("Stop now", { confirmStopNow = true }, Modifier.fillMaxWidth().padding(top = 8.dp), color = Palette.Down)
            }
            else -> BigButton("Start the Gainers trader", { confirmStart = true }, Modifier.fillMaxWidth().testTag("gainersStart"),
                color = Palette.Up, icon = Icons.Rounded.PlayArrow)
        }
        if (problem.isNotEmpty()) Text(problem, color = Palette.Down, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
        Spacer(Modifier.height(8.dp))
        val scan = g?.optJSONObject("scan")
        if (scan?.optBoolean("busy") == true) {
            Text(scan.optString("status"), color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
            Spacer(Modifier.height(6.dp))
            LinearProgressIndicator(progress = { scan.optDouble("progress").toFloat() },
                modifier = Modifier.fillMaxWidth().height(6.dp).clip(RoundedCornerShape(3.dp)), color = Palette.Accent, trackColor = Palette.Line)
            Spacer(Modifier.height(8.dp))
            GhostButton("Cancel scan", { Repo.send("gainersScanCancel") }, Modifier.fillMaxWidth())
        } else {
            GhostButton("Scan now (no trading)", { Repo.send("gainersScan", *gainersChoice(a, listMode, listText), reloadSettings = true) },
                Modifier.fillMaxWidth().testTag("gainersScan"))
        }
    }

    if (confirmStart) {
        val live = state.env == TradeEnv.Live
        val what = if (listMode && listCount > 0) "your $listCount markets" else "the $count most traded USDT perpetuals"
        ConfirmDialog("Start the Gainers trader?",
            "Every hour it reads the Gainers radar of $what and buys each coin whose chance of +10% within 24 hours reaches " +
                "${chancePct(minChance)}, on your ${state.env.label} account, at most $maxTrades at once, risking ${pctStep(riskPct)} " +
                "of equity each" + (if (caps) "" else ", with the caps OFF") + ". Each trade has a stop, a trailing stop and closes " +
                "after $hold h. Most trades lose a little; a few big gainers paid for them in the history, and some years lost. It runs " +
                (if (Repo.remote) "on your VPS, whatever this phone does," else "in the background, also after the app closes,") +
                " until you stop it." + if (live) " This is REAL money." else "",
            if (live) "Start with real money" else "Start",
            { beforeTrading { Repo.send("gainersStart", *gainersChoice(a, listMode, listText), reloadSettings = true) { r -> problem = r.optString("error") } } },
            { confirmStart = false }, color = if (live) Palette.Down else Palette.Up)
    }
    if (confirmStop) {
        ConfirmDialog("Stop taking trades?", "No new trades from the Gainers trader. Its open trades keep their stop and are managed " +
            "until they close ($hold h at most); then it stops by itself.", "Stop taking trades",
            { Repo.send("gainersStop", reloadSettings = true) }, { confirmStop = false }, color = Palette.Down)
    }
    if (confirmStopNow) {
        ConfirmDialog("Stop the Gainers trader now?", "It stops at once and does not come back on its own. Open trades keep their " +
            "stop on the exchange, but the trailing stop no longer follows the price and nothing closes them after $hold h while it is off.",
            "Stop now", { Repo.send("gainersStopNow", reloadSettings = true) }, { confirmStopNow = false }, color = Palette.Down)
    }
}

/** What the study measured: how often the radar's chances came true, and what buying them made, year by year. */
@Composable
private fun MeasuredPanel(m: JSONObject?, s: JSONObject?) {
    var open by rememberSaved("gainers.measured", false)
    val tested = s == null || (abs(s.optDouble("minChance", TESTED_CHANCE) - TESTED_CHANCE) < 1e-6 &&
        abs(s.optDouble("stopMoves", TESTED_STOP) - TESTED_STOP) < 1e-6 && abs(s.optDouble("trailMoves", TESTED_TRAIL) - TESTED_TRAIL) < 1e-6 &&
        s.optInt("holdHours", TESTED_HOLD) == TESTED_HOLD)
    Panel {
        Row(Modifier.fillMaxWidth().clickable { open = !open }, verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text("What the history showed", style = MaterialTheme.typography.titleMedium)
                Text("678 coins 2020-2026, delisted ones included, 0.2% costs · ${(m?.optDouble("testPct", 0.18) ?: 0.18).pct(2)} a trade " +
                    "on 2024-2026 · ${m?.optInt("winPct", 39) ?: 39}% won", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
            }
            Icon(if (open) Icons.Rounded.ExpandLess else Icons.Rounded.ExpandMore, null, tint = Palette.Dim)
        }
        if (!tested) Text("Your settings differ from the tested ones (buy at 15%, stop 0.75, trailing stop 1.0, out after 24 h): " +
            "these results do not apply to them.", color = Palette.Warn, style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(top = 6.dp))
        AnimatedVisibility(open) {
            Column {
                Text("Before a coin rose 10% in a day, its hourly swings were bigger and growing, its volume was back near its 30-day " +
                    "normal, and it was younger and busier than most. The same signs came before -10% days about as often: the radar " +
                    "finds big moves, not their direction.", color = Palette.Dim, style = MaterialTheme.typography.bodySmall,
                    modifier = Modifier.padding(top = 8.dp))
                SectionTitle("How often +10% came (2024-2026)")
                val base = (m?.optDouble("baseChance", 0.046) ?: 0.046)
                CalibrationBar("Any coin", base * 100, 30.0)
                val cal = m?.optJSONArray("calibration") ?: JSONArray()
                for (i in 0 until cal.length()) {
                    val row = cal.optJSONArray(i) ?: continue
                    CalibrationBar("Radar said ${row.optString(0)}", row.optDouble(1), 30.0)
                }
                SectionTitle("Buying at 15%, a trade's average, by year")
                val years = m?.optJSONObject("years")
                if (years != null) {
                    Row(Modifier.fillMaxWidth().height(70.dp), verticalAlignment = Alignment.Bottom) {
                        val keys = years.keys().asSequence().toList().sorted()
                        val top = keys.maxOfOrNull { abs(years.optDouble(it)) }?.coerceAtLeast(0.1) ?: 1.0
                        for (k in keys) {
                            val v = years.optDouble(k)
                            Column(Modifier.weight(1f), horizontalAlignment = Alignment.CenterHorizontally) {
                                Text((if (v >= 0) "+" else "") + v.fixed(2), color = Palette.change(v), style = MaterialTheme.typography.labelSmall)
                                Box(Modifier.width(18.dp).height((40 * abs(v) / top).dp.coerceAtLeast(2.dp))
                                    .clip(RoundedCornerShape(3.dp)).background(Palette.change(v)))
                                Text(k, color = Palette.Faint, style = MaterialTheme.typography.labelSmall)
                            }
                        }
                    }
                }
                Text("2020-2023 (used to build it): +${(m?.optDouble("devPct", 0.33) ?: 0.33).fixed(2)}% a trade. 2024-2026 (never seen " +
                    "while building it): +${(m?.optDouble("testPct", 0.18) ?: 0.18).fixed(2)}%. The median trade lost " +
                    "${abs(m?.optDouble("medianPct", -2.6) ?: -2.6).fixed(1)}%: a few big gainers paid for many small losses, and " +
                    "without the best 1% of trades it lost. A thin, lumpy edge, not a promise.", color = Palette.Faint,
                    style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
            }
        }
    }
}

@Composable
private fun CalibrationBar(label: String, pct: Double, max: Double) {
    Row(Modifier.fillMaxWidth().padding(vertical = 3.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(label, color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.width(132.dp))
        Box(Modifier.weight(1f).height(10.dp).clip(RoundedCornerShape(5.dp)).background(Palette.Line)) {
            Box(Modifier.fillMaxWidth((pct / max).coerceIn(0.0, 1.0).toFloat()).fillMaxHeight().background(Palette.Up))
        }
        Text("${pct.fixed(1)}%", style = MaterialTheme.typography.bodySmall, textAlign = TextAlign.End, modifier = Modifier.width(52.dp))
    }
}

@Composable
private fun GainersSettingsPanel(g: JSONObject?, a: JSONObject) {
    val count = a.optInt("gainersCount", 30)
    val maxTrades = a.optInt("gainersMaxTrades", 3)
    val riskPct = a.optDouble("gainersRiskPct", 0.5)
    val lev = a.optInt("gainersMaxLeverage", 10)
    val caps = a.optBoolean("gainersCapsOn", true)
    val total = a.optDouble("gainersMaxTotalRisk", 3.0)
    val side = a.optDouble("gainersMaxSideRisk", 2.0)
    val daily = a.optDouble("gainersDailyLoss", 5.0)
    val chance = CHANCES.minBy { abs(it - a.optDouble("gainersMinChance", TESTED_CHANCE)) }
    val stop = G_STOPS.minBy { abs(it - a.optDouble("gainersStop", TESTED_STOP)) }
    val trail = TRAILS.minBy { abs(it - a.optDouble("gainersTrail", TESTED_TRAIL)) }
    val hold = HOLDS.minBy { abs(it - a.optInt("gainersHold", TESTED_HOLD)) }
    val wait = WAITS.minBy { abs(it - a.optDouble("gainersPause", 48.0)) }
    val savedList = a.optString("gainersList")
    var listMode by rememberSaved("gainers.listMode", savedList.isNotEmpty())
    var listText by rememberSaved("gainers.list", savedList)
    var showSetup by rememberSaved("gainers.setup", false)
    fun set(k: String, v: Any) = Repo.send("setSettings", "auto" to mapOf(k to v), reloadSettings = true)
    val listCount = listText.split(',', ' ', ';', '\n').count { it.isNotBlank() }
    val running = g?.optBoolean("running") == true

    Panel {
        Row(Modifier.fillMaxWidth().clickable { showSetup = !showSetup }, verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text("How it trades", style = MaterialTheme.typography.titleMedium)
                Text((if (listMode && listCount > 0) "Your $listCount markets" else "The $count most traded markets") +
                    " · 1h · buys at ${chancePct(chance)} · stop ${stop.fixed(2)}, trailing " + (if (trail > 0) trail.fixed(2) else "off") +
                    ", out after $hold h · $maxTrades at once · ${pctStep(riskPct)} risk each · " + (if (caps) "caps ${pctStep(total)}" else "caps OFF"),
                    color = if (caps) Palette.Dim else Palette.Warn, style = MaterialTheme.typography.bodySmall)
            }
            Icon(if (showSetup) Icons.Rounded.ExpandLess else Icons.Rounded.ExpandMore, null, tint = Palette.Dim)
        }
        AnimatedVisibility(showSetup) {
            Column {
                if (running) Text("Changes apply to the running trader at once.", color = Palette.Faint,
                    style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
                SectionTitle("Markets")
                Segmented(listOf(false, true), listMode, { if (it) "My list" else "Most traded" }, {
                    listMode = it
                    if (!it) set("gainersList", "") else if (listText.isNotBlank()) set("gainersList", listText.trim())
                }, Modifier.fillMaxWidth())
                if (!listMode) {
                    Stepper("Markets to watch", count, 1..100, { set("gainersCount", it) },
                        subtitle = "The most traded USDT perpetuals; gainers are often outside the top 20")
                } else {
                    Spacer(Modifier.height(8.dp))
                    Field("Symbols", listText, { listText = it.uppercase() }, placeholder = "SOLUSDT, DOGEUSDT, WIFUSDT", singleLine = false)
                    if (listText.trim() != savedList && listText.isNotBlank())
                        GhostButton("Use this list", { set("gainersList", listText.trim()) }, Modifier.fillMaxWidth().padding(top = 6.dp))
                }
                Text("Reads 30 days of 1h bars. Coins trading under 2M USDT a day are skipped.", color = Palette.Faint,
                    style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
                SectionTitle("Buy at a +10% chance of")
                Segmented(CHANCES, chance, { chancePct(it) }, { set("gainersMinChance", it) }, Modifier.fillMaxWidth().testTag("gainersChance"),
                    colorOf = { if (abs(it - TESTED_CHANCE) < 1e-6) Palette.Accent else Palette.Warn })
                Text("Any coin's chance was 4.6%. 15% is the line that was tested; higher lines give fewer trades, not clearly better ones.",
                    color = Palette.Faint, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
                SectionTitle("Exits (day moves: a coin's typical move in a day)")
                Text("Stop below the buy", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                Spacer(Modifier.height(4.dp))
                Segmented(G_STOPS, stop, { it.fixed(2) }, { set("gainersStop", it) }, Modifier.fillMaxWidth().testTag("gainersStop"),
                    colorOf = { if (abs(it - TESTED_STOP) < 1e-6) Palette.Accent else Palette.Warn })
                Spacer(Modifier.height(10.dp))
                Text("Trailing stop below the best price", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                Spacer(Modifier.height(4.dp))
                Segmented(TRAILS, trail, { if (it == 0.0) "Off" else it.fixed(2) }, { set("gainersTrail", it) }, Modifier.fillMaxWidth(),
                    colorOf = { if (abs(it - TESTED_TRAIL) < 1e-6) Palette.Accent else Palette.Warn })
                Spacer(Modifier.height(10.dp))
                Text("Out at market after", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                Spacer(Modifier.height(4.dp))
                Segmented(HOLDS, hold, { "$it h" }, { set("gainersHold", it) }, Modifier.fillMaxWidth(),
                    colorOf = { if (it == TESTED_HOLD) Palette.Accent else Palette.Warn })
                Spacer(Modifier.height(10.dp))
                Text("A coin waits before its next trade", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                Spacer(Modifier.height(4.dp))
                Segmented(WAITS, wait, { "${it.toInt()} h" }, { set("gainersPause", it) }, Modifier.fillMaxWidth())
                Text("Tested: stop 0.75, trailing stop 1.0, out after 24 h, 48 h between a coin's trades. A wider stop or a longer hold " +
                    "did not help; without the trailing stop the few big gainers gave more back.", color = Palette.Faint,
                    style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
                SectionTitle("Trades")
                Stepper("Trades at once", maxTrades, 1..20, { set("gainersMaxTrades", it) }, subtitle = "When more come, the likeliest go first")
                PctStepper("Risk per trade", riskPct, RISK_STEPS, { set("gainersRiskPct", it) }, subtitle = "Loss at a trade's stop, % of equity")
                if (riskPct > 5) RiskWarning(riskPct)
                Stepper("Max leverage", lev, 1..100, { set("gainersMaxLeverage", it) }, format = { "${it}x" },
                    subtitle = "Only as much as a trade needs (the exchange's limit applies too)")
                SectionTitle("Caps")
                SwitchRow("Caps", caps, { set("gainersCapsOn", it) },
                    subtitle = if (caps) "Open risk and daily loss are capped" else "OFF: no cap on open risk, no daily loss limit")
                if (caps) {
                    PctStepper("Open risk, all trades", total, CAP_STEPS, { set("gainersMaxTotalRisk", it) })
                    PctStepper("Open risk, one side", side, CAP_STEPS, { set("gainersMaxSideRisk", it) }, subtitle = "All its trades are longs")
                    PctStepper("Daily loss limit", daily, CAP_STEPS, { set("gainersDailyLoss", it) },
                        subtitle = "No new trades until 00:00 UTC after losing this much")
                    val cap = min(side, total)
                    if (maxTrades * riskPct > cap + 1e-9) Text("Open risk is capped at ${pctStep(side)} on one side and ${pctStep(total)} in total: " +
                        "about ${floor(cap / riskPct + 1e-9).toInt()} trades of ${pctStep(riskPct)} fit (all its trades are longs).",
                        color = Palette.Warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
                } else {
                    Text("Caps are off: every setup is traded at its full risk, however many are open, and losing days do not stop it.",
                        color = Palette.Down, style = MaterialTheme.typography.bodySmall)
                }
                Text("It manages only the trades it opened: your own positions and the other traders' are left alone, and a coin " +
                    "another trader holds is skipped.", color = Palette.Faint, style = MaterialTheme.typography.bodySmall,
                    modifier = Modifier.padding(top = 8.dp))
            }
        }
    }
}

/** "+10% 18%" filled green at the line, else dim; with "-10% 12%" below. */
@Composable
private fun ChanceColumn(r: JSONObject?, minChance: Double) {
    val up = r?.optDouble("up", -1.0) ?: -1.0
    val down = r?.optDouble("down", -1.0) ?: -1.0
    Column(horizontalAlignment = Alignment.End) {
        when {
            r == null -> Pill("reading", Palette.Faint)
            r.optString("error").isNotEmpty() -> Pill("skipped", Palette.Faint)
            up >= minChance - 1e-9 -> Pill("+10% ${chancePct(up)}", Palette.Up, filled = true)
            else -> Pill("+10% ${chancePct(up)}", Palette.Dim)
        }
        if (r != null && r.optString("error").isEmpty() && down >= 0)
            Text("-10% ${chancePct(down)}", color = if (down >= minChance) Palette.Down else Palette.Faint,
                style = MaterialTheme.typography.labelSmall, textAlign = TextAlign.End)
    }
}

@Composable
private fun GainersMarket(m: JSONObject, minChance: Double) {
    val r = m.optJSONObject("reading")
    Row(Modifier.fillMaxWidth().padding(vertical = 5.dp), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(m.optString("symbol"), style = MaterialTheme.typography.bodyLarge, fontWeight = FontWeight.SemiBold)
                if (m.optBoolean("open")) { Spacer(Modifier.width(6.dp)); Pill("IN LONG", Palette.Up) }
                else if (m.optBoolean("retiring")) { Spacer(Modifier.width(6.dp)); Pill("leaving", Palette.Dim) }
            }
            Text(m.optString("state"), color = Palette.Dim, style = MaterialTheme.typography.bodySmall, maxLines = 2, overflow = TextOverflow.Ellipsis)
            if (m.optInt("trades") > 0) Text("${m.optInt("wins")} of ${m.optInt("trades")} won · ${m.optDouble("liveR").fixed(1)}R",
                color = Palette.change(m.optDouble("liveR")), style = MaterialTheme.typography.labelSmall)
        }
        Spacer(Modifier.width(8.dp))
        ChanceColumn(r, minChance)
    }
}

@Composable
private fun GainersScanRow(r: JSONObject, minChance: Double) {
    val err = r.optString("error")
    val pattern = r.optString("pattern")
    val line = when {
        err.isNotEmpty() -> err
        pattern.isNotEmpty() -> pattern
        else -> "nothing unusual"
    }
    Row(Modifier.fillMaxWidth().padding(vertical = 5.dp), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(r.optString("symbol"), style = MaterialTheme.typography.bodyLarge, fontWeight = FontWeight.SemiBold)
                if (err.isEmpty() && r.optDouble("move", 0.0) > 0) {
                    Spacer(Modifier.width(6.dp))
                    Text("day move ${r.optDouble("move").fixed(1)}%", color = Palette.Faint, style = MaterialTheme.typography.labelSmall)
                }
            }
            Text(line, color = if (err.isNotEmpty()) Palette.Faint else Palette.Dim, style = MaterialTheme.typography.bodySmall,
                maxLines = 3, overflow = TextOverflow.Ellipsis)
        }
        Spacer(Modifier.width(8.dp))
        ChanceColumn(r, minChance)
    }
}
