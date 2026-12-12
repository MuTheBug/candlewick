package com.candlewick.app.ui.auto

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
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
import com.candlewick.app.core.TIMEFRAMES
import com.candlewick.app.core.TradeEnv
import com.candlewick.app.core.fixed
import com.candlewick.app.core.guessDecimals
import com.candlewick.app.core.objects
import com.candlewick.app.core.price
import com.candlewick.app.core.pct
import com.candlewick.app.core.rememberSaved
import com.candlewick.app.core.rememberSavedListState
import com.candlewick.app.core.strings
import com.candlewick.app.core.time
import com.candlewick.app.ui.components.BigButton
import com.candlewick.app.ui.components.Chip
import com.candlewick.app.ui.components.ConfirmDialog
import com.candlewick.app.ui.components.Field
import com.candlewick.app.ui.components.GhostButton
import com.candlewick.app.ui.components.CAP_STEPS
import com.candlewick.app.ui.components.EnvBadge
import com.candlewick.app.ui.components.Panel
import com.candlewick.app.ui.components.PctStepper
import com.candlewick.app.ui.components.RISK_STEPS
import com.candlewick.app.ui.components.RiskWarning
import com.candlewick.app.ui.components.SwitchRow
import com.candlewick.app.ui.components.pctStep
import com.candlewick.app.ui.components.Pill
import com.candlewick.app.ui.components.SectionTitle
import com.candlewick.app.ui.components.Segmented
import com.candlewick.app.ui.components.Stat
import com.candlewick.app.ui.components.Stepper
import com.candlewick.app.ui.theme.Palette
import kotlinx.coroutines.delay
import org.json.JSONObject
import kotlin.math.abs
import kotlin.math.floor
import kotlin.math.min

/** Timeframes the Odds trader reads: 15m to 4h. */
private val WATCH_TFS = 3..7

/**
 * The Odds tab: the Odds trader, a trader of its own beside the Auto Trader. It reads the
 * Odds chart of many USDT perpetuals at every bar close and trades their calls with the
 * calls' own target and stop, at most a set number at once. Its own start and stop, risk,
 * caps and log; below them the markets it watches and the last Odds scan.
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun OddsScreen(state: AppState, beforeTrading: (() -> Unit) -> Unit = { it() }) {
    var odds by remember { mutableStateOf<JSONObject?>(null) }
    val settings by Repo.settings.collectAsState()
    val remoteStatus by com.candlewick.app.core.RemoteLink.status.collectAsState()
    val serverVersion = remoteStatus.version
    val oldServer = Repo.remote && ServerVersion.older(serverVersion, ServerVersion.ODDS)
    LaunchedEffect(oldServer) {
        while (!oldServer) {
            val r = Repo.call("oddsStatus")
            if (!r.has("error")) odds = r
            delay(1500)
        }
    }
    val a = settings?.optJSONObject("auto") ?: JSONObject()
    val listState = rememberSavedListState("odds.scroll")
    LazyColumn(Modifier.fillMaxSize().background(Palette.Bg), state = listState, contentPadding = PaddingValues(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)) {
        item(key = "oddsHeader") {
            Text("Odds trader", style = MaterialTheme.typography.titleLarge)
            Text("Trades the Odds chart's calls on many markets, on its own: separate from the Auto Trader, with its own risk, " +
                "caps and log.", color = Palette.Dim, style = MaterialTheme.typography.bodyMedium)
        }
        if (oldServer) {
            item(key = "oddsOld") { Panel { com.candlewick.app.ui.settings.UpdateServer(serverVersion) } }
            return@LazyColumn
        }
        item(key = "oddsWatch") { OddsStatusPanel(odds, a, state, beforeTrading) }
        item(key = "oddsSetup") { OddsSettingsPanel(odds, a, settings) }
        // Open trades first, then open calls (the most likely first), then the rest; markets leaving last.
        fun callChance(m: JSONObject) = m.optJSONObject("odds")?.optJSONObject("call")?.takeIf { it.optBoolean("open") }?.optDouble("chance") ?: -1.0
        val markets = odds?.optJSONArray("markets").objects()
            .sortedWith(compareByDescending<JSONObject> { it.optBoolean("open") }.thenBy { it.optBoolean("retiring") }
                .thenByDescending { callChance(it) }.thenBy { it.optString("symbol") })
        if (markets.isNotEmpty()) {
            val tf = odds?.optJSONObject("settings")?.optInt("tfIndex", 5) ?: 5
            item(key = "oddsWatchTitle") { SectionTitle("Watched markets · ${TIMEFRAMES.getOrElse(tf) { "1h" }}") }
            item(key = "oddsWatchMarkets") {
                Panel(padding = 12.dp) {
                    for ((n, m) in markets.withIndex()) {
                        if (n > 0) Spacer(Modifier.height(2.dp))
                        WatchedMarket(m)
                    }
                }
            }
        }
        val log = odds?.optJSONObject("status")?.optJSONArray("log").strings()
        if (log.isNotEmpty()) {
            item(key = "oddsLogTitle") { SectionTitle("Log") }
            item(key = "oddsLog") {
                Panel(padding = 12.dp) {
                    for (line in log.take(40)) Text(line, color = Palette.Dim, style = MaterialTheme.typography.bodySmall,
                        modifier = Modifier.padding(vertical = 2.dp))
                }
            }
        }
        val scan = odds?.optJSONObject("oddsScan")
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
}

/** What a scan or a start reads: the list, or the most traded markets, and the rest of its settings. */
private fun watchChoice(a: JSONObject, listMode: Boolean, listText: String): Array<Pair<String, Any?>> = arrayOf(
    "watchCount" to a.optInt("watchCount", 10), "watchList" to (if (listMode) listText.trim() else ""),
    "watchTf" to a.optInt("watchTf", 5), "watchMaxTrades" to a.optInt("watchMaxTrades", 3), "watchRiskPct" to a.optDouble("watchRiskPct", 0.5))

@Composable
private fun OddsStatusPanel(odds: JSONObject?, a: JSONObject, state: AppState, beforeTrading: (() -> Unit) -> Unit) {
    val running = odds?.optBoolean("running") == true
    val taking = odds?.optBoolean("taking") == true
    val st = odds?.optJSONObject("status")
    val markets = odds?.optJSONArray("markets").objects()
    var confirmStart by remember { mutableStateOf(false) }
    var confirmStop by remember { mutableStateOf(false) }
    var confirmStopNow by remember { mutableStateOf(false) }
    var problem by remember { mutableStateOf("") }
    val listMode by rememberSaved("oddsWatch.listMode", a.optString("watchList").isNotEmpty())
    val listText by rememberSaved("oddsWatch.list", a.optString("watchList"))
    val count = a.optInt("watchCount", 10)
    val maxTrades = a.optInt("watchMaxTrades", 3)
    val riskPct = a.optDouble("watchRiskPct", 0.5)
    val tfLabel = TIMEFRAMES.getOrElse(a.optInt("watchTf", 5)) { "1h" }
    val listCount = listText.split(',', ' ', ';', '\n').count { it.isNotBlank() }
    val caps = a.optBoolean("watchCapsOn", true)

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
                Stat("Trades open", "${st.optInt("open")} of ${odds?.optJSONObject("settings")?.optInt("maxTrades", maxTrades) ?: maxTrades}",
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
                BigButton("Take trades again", { beforeTrading { Repo.send("oddsWatchStart", reloadSettings = true) { r -> problem = r.optString("error") } } },
                    Modifier.fillMaxWidth(), color = Palette.Up, icon = Icons.Rounded.PlayArrow)
                GhostButton("Stop now", { confirmStopNow = true }, Modifier.fillMaxWidth().padding(top = 8.dp), color = Palette.Down)
            }
            else -> BigButton("Start the Odds trader", { confirmStart = true }, Modifier.fillMaxWidth(), color = Palette.Up, icon = Icons.Rounded.PlayArrow)
        }
        if (problem.isNotEmpty()) Text(problem, color = Palette.Down, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
        Spacer(Modifier.height(8.dp))
        val scan = odds?.optJSONObject("oddsScan")
        if (scan?.optBoolean("busy") == true) {
            Text(scan.optString("status"), color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
            Spacer(Modifier.height(6.dp))
            LinearProgressIndicator(progress = { scan.optDouble("progress").toFloat() },
                modifier = Modifier.fillMaxWidth().height(6.dp).clip(RoundedCornerShape(3.dp)), color = Palette.Accent, trackColor = Palette.Line)
            Spacer(Modifier.height(8.dp))
            GhostButton("Cancel scan", { Repo.send("oddsScanCancel") }, Modifier.fillMaxWidth())
        } else {
            GhostButton("Scan now (no trading)", { Repo.send("oddsScan", *watchChoice(a, listMode, listText), reloadSettings = true) },
                Modifier.fillMaxWidth())
        }
    }

    if (confirmStart) {
        val live = state.env == TradeEnv.Live
        val what = if (listMode && listCount > 0) "your $listCount markets" else "the $count most traded USDT perpetuals"
        ConfirmDialog("Start the Odds trader?",
            "It reads the Odds chart of $what on $tfLabel at every bar close and trades their calls on your " +
                "${state.env.label} account, at most $maxTrades at once, risking ${pctStep(riskPct)} of equity each" +
                (if (caps) "" else ", with the caps OFF") + ". It runs " +
                (if (Repo.remote) "on your VPS, whatever this phone does," else "in the background, also after the app closes,") +
                " until you stop it." + if (live) " This is REAL money." else "",
            if (live) "Start with real money" else "Start",
            { beforeTrading { Repo.send("oddsWatchStart", *watchChoice(a, listMode, listText), reloadSettings = true) { r -> problem = r.optString("error") } } },
            { confirmStart = false }, color = if (live) Palette.Down else Palette.Up)
    }
    if (confirmStop) {
        ConfirmDialog("Stop taking trades?", "No new trades from the Odds trader. Its open trades keep their target and stop and are " +
            "managed until they close (7 days at most); then it stops by itself.", "Stop taking trades",
            { Repo.send("oddsWatchStop", reloadSettings = true) }, { confirmStop = false }, color = Palette.Down)
    }
    if (confirmStopNow) {
        ConfirmDialog("Stop the Odds trader now?", "It stops at once and does not come back on its own. Open trades keep their target " +
            "and stop on the exchange, but nothing closes them after 7 days while it is off.", "Stop now",
            { Repo.send("oddsStopNow", reloadSettings = true) }, { confirmStopNow = false }, color = Palette.Down)
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun OddsSettingsPanel(odds: JSONObject?, a: JSONObject, settings: JSONObject?) {
    val riskSet = riskSetupOn(settings)
    val count = a.optInt("watchCount", 10)
    val tf = a.optInt("watchTf", 5)
    val maxTrades = a.optInt("watchMaxTrades", 3)
    val riskPct = a.optDouble("watchRiskPct", 0.5)
    val lev = a.optInt("watchMaxLeverage", 10)
    val join = a.optBoolean("watchJoinOpen", true)
    val caps = a.optBoolean("watchCapsOn", true)
    val total = a.optDouble("watchMaxTotalRisk", 3.0)
    val side = a.optDouble("watchMaxSideRisk", 2.0)
    val daily = a.optDouble("watchDailyLoss", 5.0)
    val stop = STOPS.minBy { abs(it - a.optDouble("watchStop", 0.75)) }
    val pause = RESTS.minBy { abs(it - a.optDouble("watchPause", 48.0)) }
    val remoteStatus by com.candlewick.app.core.RemoteLink.status.collectAsState()
    val oldExits = Repo.remote && ServerVersion.older(remoteStatus.version, ServerVersion.ODDS_EXITS)
    val oldTarget = Repo.remote && ServerVersion.older(remoteStatus.version, ServerVersion.ODDS_TARGET)
    val farTarget = tf >= 5 && !oldTarget  // 1h bars and longer aim at the far target (0.13.0)
    val savedList = a.optString("watchList")
    var listMode by rememberSaved("oddsWatch.listMode", savedList.isNotEmpty())
    var listText by rememberSaved("oddsWatch.list", savedList)
    // Its settings fold away under the title; one line says what they are.
    var showSetup by rememberSaved("oddsWatch.setup", false)
    fun set(k: String, v: Any) = Repo.send("setSettings", "auto" to mapOf(k to v), reloadSettings = true)
    val tfLabel = TIMEFRAMES.getOrElse(tf) { "1h" }
    val listCount = listText.split(',', ' ', ';', '\n').count { it.isNotBlank() }
    val running = odds?.optBoolean("running") == true

    Panel {
        Row(Modifier.fillMaxWidth().clickable { showSetup = !showSetup }, verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text("How it trades", style = MaterialTheme.typography.titleMedium)
                Text((if (listMode && listCount > 0) "Your $listCount markets" else "The $count most traded markets") +
                    " · $tfLabel · $maxTrades at once · ${pctStep(riskPct)} risk each · up to ${lev}x · " +
                    (if (caps) "caps ${pctStep(total)}" else "caps OFF") +
                    (if (oldExits) "" else " · stop ${stopLabel(stop).lowercase()}" + (if (pause > 0) ", rests ${pause.toInt()} h" else "")), color = if (caps) Palette.Dim else Palette.Warn,
                    style = MaterialTheme.typography.bodySmall)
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
                    if (!it) set("watchList", "") else if (listText.isNotBlank()) set("watchList", listText.trim())
                }, Modifier.fillMaxWidth())
                if (!listMode) {
                    Stepper("Markets to watch", count, 1..50, { set("watchCount", it) }, subtitle = "The most traded USDT perpetuals")
                } else {
                    Spacer(Modifier.height(8.dp))
                    Field("Symbols", listText, { listText = it.uppercase() }, placeholder = "BTCUSDT, ETHUSDT, SOLUSDT", singleLine = false)
                    if (listText.trim() != savedList && listText.isNotBlank())
                        GhostButton("Use this list", { set("watchList", listText.trim()) }, Modifier.fillMaxWidth().padding(top = 6.dp))
                }
                SectionTitle("Timeframe")
                FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    for (i in WATCH_TFS) Chip(TIMEFRAMES[i], tf == i, { set("watchTf", i) })
                }
                Text("Its calls were measured on 15m and 1h bars; on 4h they barely paid.", color = Palette.Faint,
                    style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
                SectionTitle("Trades")
                if (riskSet) {
                    RiskSetByNote(riskSetupMode(settings), "Trades at once, risk, leverage and caps")
                    LockedRow("Trades at once", maxTrades.toString())
                    LockedRow("Risk per trade", pctStep(riskPct))
                    LockedRow("Max leverage", "${lev}x")
                } else {
                Stepper("Trades at once", maxTrades, 1..20, { set("watchMaxTrades", it) }, subtitle = "When more calls come, the most likely go first")
                PctStepper("Risk per trade", riskPct, RISK_STEPS, { set("watchRiskPct", it) }, subtitle = "Loss at a trade's stop, % of equity")
                if (riskPct > 5) RiskWarning(riskPct)
                Stepper("Max leverage", lev, 1..100, { set("watchMaxLeverage", it) }, format = { "${it}x" },
                    subtitle = "Only as much as a trade needs (the exchange's limit applies too)")
                }
                SwitchRow("Join open calls", join, { set("watchJoinOpen", it) },
                    subtitle = if (join) "Also enters calls made earlier and still open, while 70% of their move is left"
                        else "Only calls made at the latest close")
                SectionTitle("Loss control")
                if (oldExits) {
                    Text("Your VPS runs ${remoteStatus.version}: update it to ${ServerVersion.ODDS_EXITS} to choose the stop and a rest " +
                        "after a loss. Until then it trades with the wide stop (1.5 day moves), where one broken call costs about five " +
                        "kept ones.", color = Palette.Warn, style = MaterialTheme.typography.bodySmall)
                } else {
                    Text("Stop", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                    Spacer(Modifier.height(4.dp))
                    Segmented(STOPS, stop, { stopLabel(it) }, { set("watchStop", it) }, Modifier.fillMaxWidth().testTag("oddsStop"),
                        colorOf = { if (it > 1.0) Palette.Warn else Palette.Accent })
                    Text(stopNote(stop, farTarget), color = if (stop > 1.0) Palette.Warn else Palette.Faint,
                        style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
                    if (oldTarget && tf >= 5) Text("Your VPS runs ${remoteStatus.version}: update it to ${ServerVersion.ODDS_TARGET} " +
                        "for the farther target on 1h bars (0.6 day moves instead of 0.3), which made about four times as much a " +
                        "call on 2024-2026 history.", color = Palette.Warn, style = MaterialTheme.typography.bodySmall,
                        modifier = Modifier.padding(top = 6.dp))
                    Spacer(Modifier.height(10.dp))
                    Text("Rest a market after a loss", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                    Spacer(Modifier.height(4.dp))
                    Segmented(RESTS, pause, { if (it == 0.0) "Off" else "${it.toInt()} h" }, { set("watchPause", it) },
                        Modifier.fillMaxWidth().testTag("oddsRest"))
                    Text(if (pause > 0) "Broken calls come in runs: after a trade loses, that market gets no new trade for " +
                        "${pause.toInt()} hours. The chart rests the same way." else "No rest: a market that keeps breaking calls " +
                        "keeps getting trades. The rest made the worst runs shorter on past data.",
                        color = if (pause > 0) Palette.Faint else Palette.Warn, style = MaterialTheme.typography.bodySmall,
                        modifier = Modifier.padding(top = 6.dp))
                }
                SectionTitle("Caps")
                if (riskSet) {
                    LockedRow("Open risk, all trades / one side", pctStep(total) + " / " + pctStep(side))
                    LockedRow("Daily loss limit", pctStep(daily))
                } else {
                SwitchRow("Caps", caps, { set("watchCapsOn", it) },
                    subtitle = if (caps) "Open risk and daily loss are capped" else "OFF: no cap on open risk, no daily loss limit")
                if (caps) {
                    PctStepper("Open risk, all trades", total, CAP_STEPS, { set("watchMaxTotalRisk", it) })
                    PctStepper("Open risk, one side", side, CAP_STEPS, { set("watchMaxSideRisk", it) }, subtitle = "All longs (or all shorts) together")
                    PctStepper("Daily loss limit", daily, CAP_STEPS, { set("watchDailyLoss", it) },
                        subtitle = "No new trades until 00:00 UTC after losing this much")
                    val cap = min(side, total)
                    if (maxTrades * riskPct > cap + 1e-9) Text("Open risk is capped at ${pctStep(side)} on one side and ${pctStep(total)} in total: " +
                        "about ${floor(cap / riskPct + 1e-9).toInt()} trades of ${pctStep(riskPct)} fit, later calls are traded smaller or not at all " +
                        "(Odds calls are mostly SHORT, so they share one side). Turn the caps off to trade past them.", color = Palette.Warn,
                        style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
                } else {
                    Text("Caps are off: every call is traded at its full risk, however many are open, and losing days do not stop it.",
                        color = Palette.Down, style = MaterialTheme.typography.bodySmall)
                }
                }
                Text("A trade closes at its target, at its stop, or at market after 7 days, like the chart's calls. It manages only " +
                    "the trades it opened: your own positions and the Auto Trader's are left alone.", color = Palette.Faint,
                    style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
            }
        }
    }
}

private val STOPS = listOf(0.75, 1.0, 1.5)
private val RESTS = listOf(0.0, 24.0, 48.0, 72.0)

private fun stopLabel(stop: Double) = when {
    stop < 0.9 -> "Tight"
    stop < 1.25 -> "Medium"
    else -> "Wide"
}

/** What each stop did on 2020-2026 history (8 coins, one call at a time per coin, replayed as it runs). */
private fun stopNote(stop: Double, far: Boolean) = if (far) when {
    stop < 0.9 -> "0.75 day moves (a day move: how far the market typically moves in a day; on 1h bars and longer the target " +
        "is 0.6 of one). About 3 in 5 calls come true and a loss costs about 1.4 kept ones. With the 48 h rest, on 1h: +0.039 R " +
        "a call in 2020-2023 and +0.063 R in 2024-2026 (the near target before 0.13.0: +0.016 R), worst run -45 R; 2025 was " +
        "about flat. An edge, not a promise."
    stop < 1.25 -> "1.0 day moves: 2 in 3 come true and a loss costs about 1.8 kept ones. On 1h: +0.045 R a call in 2020-2023 " +
        "and in 2024-2026, worst run -52 R."
    else -> "1.5 day moves, the old stop: 3 in 4 come true and a loss costs about 2.6 kept ones. On 1h: +0.022 R a call in " +
        "2020-2023 and +0.039 R in 2024-2026, worst run -31 R: less than tight."
} else when {
    stop < 0.9 -> "0.75 day moves (a day move: how far the market typically moves in a day; on bars shorter than 1h the " +
        "target is 0.3 of one). About 3 in 4 calls come true and a loss costs about 3 kept ones. With the 48 h rest, on 15m " +
        "(5 coins): +0.019 R a call in 2024-2026, worst run -30 R. A thin edge, not a promise."
    stop < 1.25 -> "1.0 day moves: a loss costs about 3.5 kept ones. With the near target it was ahead on 2024-2026 history " +
        "too, by less than tight."
    else -> "1.5 day moves, the old stop: most calls come true, but with the near target a loss costs about 5 kept ones. On " +
        "2024-2026 history the losses ate all the wins (-0.01 R a call, worst run -80 R)."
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
