package com.candlewick.app.ui.auto

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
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
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.candlewick.app.core.AppState
import com.candlewick.app.core.Repo
import com.candlewick.app.core.ServerVersion
import com.candlewick.app.core.TradeEnv
import com.candlewick.app.core.fixed
import com.candlewick.app.core.objects
import com.candlewick.app.core.pct
import com.candlewick.app.core.price
import com.candlewick.app.core.rememberSaved
import com.candlewick.app.core.rememberSavedListState
import com.candlewick.app.core.signed
import com.candlewick.app.core.strings
import com.candlewick.app.core.time
import com.candlewick.app.ui.components.BigButton
import com.candlewick.app.ui.components.Chip
import com.candlewick.app.ui.components.ConfirmDialog
import com.candlewick.app.ui.components.EnvBadge
import com.candlewick.app.ui.components.Field
import com.candlewick.app.ui.components.GhostButton
import com.candlewick.app.ui.components.KeyValue
import com.candlewick.app.ui.components.Panel
import com.candlewick.app.ui.components.Pill
import com.candlewick.app.ui.components.SectionTitle
import com.candlewick.app.ui.components.Stat
import com.candlewick.app.ui.components.SwitchRow
import com.candlewick.app.ui.lab.EquityChart
import com.candlewick.app.ui.theme.Palette
import kotlinx.coroutines.delay
import org.json.JSONObject
import kotlin.math.abs

private val BUDGETS = listOf(100.0, 200.0, 500.0, 1000.0)

/** "$200" for whole dollars, "$212.40" otherwise. */
private fun usd(v: Double): String = (if (v < 0) "-$" else "$") + abs(v).let { if (abs(it - Math.round(it)) < 0.005 && it >= 100) it.price(0) else it.price(2) }

/** "+$3.20" / "-$1.05". */
private fun signedUsd(v: Double): String = (if (v < 0) "-$" else "+$") + abs(v).price(2)

/**
 * The Echo tab: the Echo trader, echobot's daily trend book on its own budget, beside the Auto,
 * Odds and Gainers traders. Once a day (00:05 UTC) it reads the daily closes of every USDT
 * perpetual, holds up to 8 of the strongest trends long or short, sized to 80% yearly volatility
 * with at most 3x its money in positions. With order flow on, it also holds the coins bought most
 * at market and shorts those sold most, in the same account at the same risk. Its money, positions,
 * what the replay showed, a preview of today's picks and its log.
 */
@Composable
fun EchoScreen(state: AppState, beforeTrading: (() -> Unit) -> Unit = { it() }, onOpenChart: (String) -> Unit = {}) {
    var e by remember { mutableStateOf<JSONObject?>(null) }
    val remoteStatus by com.candlewick.app.core.RemoteLink.status.collectAsState()
    val serverVersion = remoteStatus.version
    val oldServer = Repo.remote && ServerVersion.older(serverVersion, ServerVersion.ECHO)
    LaunchedEffect(oldServer) {
        while (!oldServer) {
            val r = Repo.call("echoStatus")
            if (!r.has("error")) e = r
            delay(1500)
        }
    }
    val listState = rememberSavedListState("echo.scroll")
    LazyColumn(Modifier.fillMaxSize().background(Palette.Bg).testTag("echoScreen"), state = listState,
        contentPadding = PaddingValues(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
        item(key = "eHeader") {
            Text("Echo trader", style = MaterialTheme.typography.titleLarge)
            Text("echobot's trend book on a budget of its own, with an order-flow book beside it if you want: coins long or short, " +
                "sized to 80% yearly volatility and rebalanced once a day at 00:05 UTC. Separate from the Auto, Odds and Gainers traders.",
                color = Palette.Dim, style = MaterialTheme.typography.bodyMedium)
        }
        if (oldServer) {
            item(key = "eOld") {
                Panel {
                    Text("Your VPS runs $serverVersion; the Echo trader came with ${ServerVersion.ECHO}.",
                        color = Palette.Warn, style = MaterialTheme.typography.bodySmall)
                    com.candlewick.app.ui.settings.UpdateServer(serverVersion)
                }
            }
            return@LazyColumn
        }
        item(key = "eStatus") { EchoStatusPanel(e, state, beforeTrading) }
        e?.let { cur -> item(key = "eFlow") { EchoFlowPanel(cur, serverVersion) } }
        e?.let { cur -> item(key = "eLock") { EchoLockPanel(cur, state, serverVersion) } }
        item(key = "eMeasured") { if (e.flowOn()) EchoFlowMeasuredPanel(e?.optJSONObject("measuredFlow")) else EchoMeasuredPanel(e?.optJSONObject("measured")) }
        val st = e?.optJSONObject("status")
        val holdings = e?.optJSONArray("holdings").objects().sortedByDescending { abs(it.optDouble("usdt")) }
        if (holdings.isNotEmpty()) {
            item(key = "eHoldTitle") {
                SectionTitle("Its positions" + (st?.optString("asof")?.takeIf { it.isNotEmpty() }?.let { " · targets from the $it close" } ?: ""))
            }
            item(key = "eHoldings") {
                Panel(padding = 12.dp) {
                    for ((n, h) in holdings.withIndex()) {
                        if (n > 0) Spacer(Modifier.height(2.dp))
                        EchoHoldingRow(h) { onOpenChart(h.optString("symbol")) }
                    }
                    Text("Tap a position for its daily chart.", color = Palette.Faint, style = MaterialTheme.typography.labelSmall,
                        modifier = Modifier.padding(top = 6.dp))
                }
            }
        }
        val history = st?.optJSONArray("history")
        val values = (0 until (history?.length() ?: 0)).mapNotNull { history?.optJSONArray(it)?.optDouble(1)?.takeIf { v -> !v.isNaN() } }
        if (st != null && values.size >= 2) {
            item(key = "eHistory") {
                SectionTitle("Its money since it started")
                Panel(padding = 12.dp) {
                    EquityChart(values, emptyList(), -1f, Modifier.fillMaxWidth().height(140.dp))
                    Row(Modifier.padding(top = 6.dp)) {
                        Text("${st.optDouble("startedAt").time("dd MMM yyyy")}: ${usd(st.optDouble("budget"))}", color = Palette.Faint,
                            style = MaterialTheme.typography.labelSmall, modifier = Modifier.weight(1f))
                        Text("high ${usd(st.optDouble("highValue"))}", color = Palette.Faint, style = MaterialTheme.typography.labelSmall)
                    }
                }
            }
        }
        val preview = e?.optJSONObject("preview")
        val rows = preview?.optJSONArray("rows").objects()
        if (preview != null && preview.has("finishedAt")) {
            item(key = "ePreviewTitle") {
                SectionTitle("Today's picks · daily closes to ${preview.optString("asof").ifEmpty { "-" }}")
                if (preview.optString("error").isNotEmpty())
                    Text(preview.optString("error"), color = Palette.Down, style = MaterialTheme.typography.bodySmall)
                else Text("${preview.optInt("eligible")} of ${preview.optInt("universe")} coins qualified · positions worth " +
                    "${preview.optDouble("gross").fixed(2)}x of ${usd(preview.optDouble("money"))}" +
                    (preview.optJSONArray("skipped")?.length()?.takeIf { it > 0 }?.let { " · $it skipped (smallest order too big for this money)" } ?: ""),
                    color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                FlowLine(preview, "Without order flow")
            }
            if (rows.isNotEmpty()) item(key = "ePreviewRows") {
                Panel(padding = 12.dp) {
                    for ((n, r) in rows.withIndex()) {
                        if (n > 0) Spacer(Modifier.height(2.dp))
                        EchoPickRow(r)
                    }
                    Text("What it would hold now; nothing was traded.", color = Palette.Faint, style = MaterialTheme.typography.labelSmall,
                        modifier = Modifier.padding(top = 6.dp))
                }
            }
        }
        val log = st?.optJSONArray("log").strings()
        if (log.isNotEmpty()) {
            item(key = "eLogTitle") { SectionTitle("Log") }
            item(key = "eLog") {
                Panel(padding = 12.dp) {
                    for (line in log.take(40)) Text(line, color = Palette.Dim, style = MaterialTheme.typography.bodySmall,
                        modifier = Modifier.padding(vertical = 2.dp))
                }
            }
        }
    }
}

@Composable
private fun EchoStatusPanel(e: JSONObject?, state: AppState, beforeTrading: (() -> Unit) -> Unit) {
    val running = e?.optBoolean("running") == true
    val st = e?.optJSONObject("status")
    val closing = running && st?.optBoolean("closing") == true
    val holdings = e?.optJSONArray("holdings").objects()
    val held = holdings.count { abs(it.optDouble("qty")) > 0 }
    val inPositions = holdings.sumOf { abs(it.optDouble("usdt", 0.0)) }
    val savedBudget = e?.optJSONObject("settings")?.optDouble("budget", 200.0) ?: 200.0
    var budgetText by remember(savedBudget) { mutableStateOf(if (savedBudget % 1.0 == 0.0) savedBudget.fixed(0) else savedBudget.fixed(2)) }
    val budget = budgetText.replace(",", "").replace("$", "").trim().toDoubleOrNull()
    val budgetOk = budget != null && budget >= 10
    var confirmStart by remember { mutableStateOf(false) }
    var confirmStop by remember { mutableStateOf(false) }
    var confirmPause by remember { mutableStateOf(false) }
    var confirmClose by remember { mutableStateOf(false) }
    var problem by remember { mutableStateOf("") }

    Panel {
        Row(verticalAlignment = Alignment.CenterVertically) {
            when {
                closing -> Pill("CLOSING", Palette.Warn)
                running -> Pill("RUNNING", Palette.Up, filled = true)
                held > 0 -> Pill("PAUSED · $held OPEN", Palette.Warn)
                else -> Pill("STOPPED", Palette.Dim)
            }
            Spacer(Modifier.width(8.dp))
            EnvBadge(state.env)
        }
        if (running) Text(if (Repo.remote) "Keeps running on your VPS, whatever this phone does, until you stop it."
            else "Keeps running in the background, after the app closes or the phone restarts, until you stop it.",
            color = Palette.Faint, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
        if (st != null) {
            Text(st.optString("phase"), color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp),
                maxLines = 3, overflow = TextOverflow.Ellipsis)
            Spacer(Modifier.height(10.dp))
            val pnl = st.optDouble("pnl")
            Row {
                Stat("Its money", usd(st.optDouble("value")), Modifier.weight(1.2f), big = true)
                Stat("Profit", signedUsd(pnl), Modifier.weight(1f), color = Palette.change(pnl))
                Stat("", st.optDouble("pnlPct").pct(1), Modifier.weight(0.8f), color = Palette.change(pnl))
            }
            Spacer(Modifier.height(8.dp))
            Row {
                Stat("Positions", "$held", Modifier.weight(1f))
                val value = st.optDouble("value")
                Stat("In positions", usd(inPositions) + if (value > 0 && inPositions > 0) " · ${(inPositions / value).fixed(1)}x" else "",
                    Modifier.weight(1.2f))
                Stat("From its high", (-st.optDouble("drawdownPct")).pct(1), Modifier.weight(1.1f),
                    color = if (st.optDouble("drawdownPct") > 0.05) Palette.Down else Palette.Text)
            }
            Spacer(Modifier.height(8.dp))
            Row {
                Stat("Fees paid", usd(st.optDouble("feesPaid")), Modifier.weight(1f))
                Stat("Funding paid", signedUsd(st.optDouble("fundingPaid")).removePrefix("+"), Modifier.weight(1.2f))
                val next = st.optDouble("nextRebalance")
                Stat("Next rebalance", if (next > 0) next.time("dd MMM HH:mm") else "-", Modifier.weight(1.1f))
            }
            FlowLine(st, "The last rebalance was without order flow")
            if (st.optInt("failed") > 0) Text("${st.optInt("failed")} orders failed at the last rebalance; see the log.", color = Palette.Warn,
                style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
            if (st.optString("accountError").isNotEmpty()) Text(st.optString("accountError"), color = Palette.Warn,
                style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
            val equity = st.optDouble("equity")
            if (equity > 0 && equity < st.optDouble("budget") - 0.01) Text("Your account holds ${usd(equity)}, less than the budget: it sizes " +
                "on ${usd(equity)}.", color = Palette.Warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
        }

        if (!closing) {
            Spacer(Modifier.height(14.dp))
            Field("Budget", budgetText, { budgetText = it; problem = "" }, Modifier.testTag("echoBudget"), number = true, suffix = "USDT")
            Row(Modifier.padding(top = 8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                for (b in BUDGETS) Chip(usd(b), budget != null && abs(budget - b) < 0.005, { budgetText = b.fixed(0); problem = "" })
            }
            if (!budgetOk) Text("A budget of at least 10 USDT.", color = Palette.Warn, style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.padding(top = 6.dp))
            if (running && budgetOk && abs(budget!! - savedBudget) > 0.005) {
                GhostButton("Use ${usd(budget)} from now on", { Repo.send("echoSettings", "echoBudget" to budget) },
                    Modifier.fillMaxWidth().padding(top = 8.dp))
                Text("Its money moves by the difference at once; its positions follow at the next rebalance.", color = Palette.Faint,
                    style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
            }
        }
        Spacer(Modifier.height(14.dp))
        when {
            closing -> Text("Closing its positions with market orders; then it stops.", color = Palette.Warn,
                style = MaterialTheme.typography.bodySmall)
            running -> {
                BigButton("Stop and close its positions", { confirmStop = true }, Modifier.fillMaxWidth(), color = Palette.Down, icon = Icons.Rounded.Stop)
                Row(Modifier.padding(top = 8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    GhostButton("Rebalance now", { Repo.send("echoRebalance") { r -> problem = r.optString("error") } }, Modifier.weight(1f))
                    GhostButton("Pause", { confirmPause = true }, Modifier.weight(1f), color = Palette.Down)
                }
            }
            else -> {
                BigButton(if (held > 0) "Start again" else "Start the Echo trader", { confirmStart = true },
                    Modifier.fillMaxWidth().testTag("echoStart"), color = Palette.Up, icon = Icons.Rounded.PlayArrow, enabled = budgetOk)
                if (held > 0) GhostButton("Close its $held positions", { confirmClose = true }, Modifier.fillMaxWidth().padding(top = 8.dp),
                    color = Palette.Down)
            }
        }
        if (problem.isNotEmpty()) Text(problem, color = Palette.Down, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
        Spacer(Modifier.height(8.dp))
        val preview = e?.optJSONObject("preview")
        if (preview?.optBoolean("busy") == true) {
            Text(preview.optString("status"), color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
            Spacer(Modifier.height(6.dp))
            LinearProgressIndicator(progress = { preview.optDouble("progress").toFloat() },
                modifier = Modifier.fillMaxWidth().height(6.dp).clip(RoundedCornerShape(3.dp)), color = Palette.Accent, trackColor = Palette.Line)
            Spacer(Modifier.height(8.dp))
            GhostButton("Cancel", { Repo.send("echoPreviewCancel") }, Modifier.fillMaxWidth())
        } else {
            GhostButton("Today's picks (no trading)", {
                if (budgetOk) Repo.send("echoPreview", "echoBudget" to budget) else Repo.send("echoPreview")
            }, Modifier.fillMaxWidth().testTag("echoPreview"))
        }
    }

    if (confirmStart && budgetOk) {
        val live = state.env == TradeEnv.Live
        val flow = e.flowOn()
        ConfirmDialog("Start the Echo trader?",
            "It reads the daily closes of every USDT perpetual, holds " + (if (flow) "the 8 strongest trends and the coins bought or sold " +
                "most at market (40 to 50 coins in all)" else "up to 8 of the strongest trends") + " long or short, sized to 80% " +
                "yearly volatility with at most 3x its money in positions, and trades ${usd(budget!!)} of your ${state.env.label} " +
                "account with market orders. It rebalances now, then every day at 00:05 UTC. There are no stops: in the replay " +
                (if (flow) "it fell 45% from a high and its trend book lost 63% on one day in March 2020." else
                    "its worst day lost 63% and it fell 54% from a high after April 2020.") + " It runs " +
                (if (Repo.remote) "on your VPS, whatever this phone does," else "in the background, also after the app closes,") +
                " until you stop it." + if (live) " This is REAL money." else "",
            if (live) "Start with real money" else "Start",
            { beforeTrading { Repo.send("echoStart", "echoBudget" to budget) { r -> problem = r.optString("error") } } },
            { confirmStart = false }, color = if (live) Palette.Down else Palette.Up)
    }
    if (confirmStop) {
        ConfirmDialog("Stop and close its positions?", "The Echo trader closes all of its positions with market orders, then stops. " +
            "Positions of your own and of the other traders are left alone.", "Stop and close",
            { Repo.send("echoStop") }, { confirmStop = false }, color = Palette.Down)
    }
    if (confirmPause) {
        ConfirmDialog("Pause the Echo trader?", "It stops at once and its positions stay open, with no stops and no daily rebalance, " +
            "until you start it again or close them here.", "Pause", { Repo.send("echoPause") }, { confirmPause = false }, color = Palette.Down)
    }
    if (confirmClose) {
        ConfirmDialog("Close its positions?", "The Echo trader closes the $held positions it holds with market orders and stays off.",
            "Close them", { Repo.send("echoStop") }, { confirmClose = false }, color = Palette.Down)
    }
}

/** The order-flow book is on in the Echo trader's settings. */
private fun JSONObject?.flowOn() = this?.optJSONObject("settings")?.optBoolean("flow") == true

/** The coins the order-flow book ranked and how fresh its volumes were, or why it sat out ([o]: a status or a preview). */
@Composable
private fun FlowLine(o: JSONObject, without: String) {
    val note = o.optString("flowNote")
    if (o.optBoolean("flowUsed")) Text("Order flow: ${o.optInt("flowCoins")} coins ranked on Binance's volumes to ${o.optString("flowAsof")}.",
        color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
    else if (note.isNotEmpty()) Text("$without: $note.", color = Palette.Warn, style = MaterialTheme.typography.bodySmall,
        modifier = Modifier.padding(top = 6.dp))
}

/** The order-flow book beside the trend book: on or off, what it does and what it added in the replay. */
@Composable
private fun EchoFlowPanel(e: JSONObject, serverVersion: String) {
    val m = e.optJSONObject("measuredFlow")
    fun d(k: String, def: Double) = m?.optDouble(k, def) ?: def
    Panel(Modifier.testTag("echoFlow")) {
        Text("Order flow", style = MaterialTheme.typography.titleMedium)
        if (Repo.remote && ServerVersion.older(serverVersion, ServerVersion.ECHO_FLOW)) {
            Text("Your VPS runs $serverVersion; the order-flow book came with ${ServerVersion.ECHO_FLOW}.", color = Palette.Warn,
                style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
            com.candlewick.app.ui.settings.UpdateServer(serverVersion)
            return@Panel
        }
        SwitchRow("Also trade order flow", e.flowOn(), { Repo.send("echoSettings", "echoFlow" to it) },
            "Holds the fifth of the coins whose volume was bought most at market over the last 10 to 30 days, and shorts the fifth sold " +
                "most, in the same account at the same risk. It takes effect at the next rebalance.", Modifier.testTag("echoFlowSwitch"))
        Text("On \$200 in 2024-2026, which its choice never saw: ${d("heldOutYearlyPct", 253.0).fixed(0)}% a year with a worst fall of " +
            "${abs(d("heldOutDrawdownPct", -38.0)).fixed(0)}%, against ${d("aloneHeldOutYearlyPct", 149.0).fixed(0)}% and " +
            "${abs(d("aloneHeldOutDrawdownPct", -57.0)).fixed(0)}% for the trend book alone.",
            color = Palette.Text, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
        Text("It then holds 40 to 50 coins in smaller sizes. The volumes come from Binance (Bybit does not say who bought at market); on a day " +
            "they can't be had, it trades its trend book alone.", color = Palette.Faint, style = MaterialTheme.typography.labelSmall,
            modifier = Modifier.padding(top = 6.dp))
    }
}

/**
 * Profit lock: at each daily rebalance new profit can be set aside, never to be traded again, so a
 * later fall cannot take it back (and on a real Bybit account moved to the Funding wallet).
 */
@Composable
private fun EchoLockPanel(e: JSONObject, state: AppState, serverVersion: String) {
    val set = e.optJSONObject("settings")
    val st = e.optJSONObject("status")
    val share = set?.optDouble("lockShare", 0.0) ?: 0.0
    val toFunding = set?.optBoolean("lockToFunding") == true
    val budget = set?.optDouble("budget", 200.0) ?: 200.0
    val oldServer = Repo.remote && ServerVersion.older(serverVersion, ServerVersion.ECHO_LOCK)
    val flow = e.flowOn()
    val mf = e.optJSONObject("measuredFlow")
    fun f(k: String, def: Double) = usd(Math.round(mf?.optDouble(k, def) ?: def).toDouble())
    fun fall(k: String, def: Double) = "${abs(mf?.optDouble(k, def) ?: def).fixed(0)}%"
    Panel(Modifier.testTag("echoLock")) {
        Text("Lock profit", style = MaterialTheme.typography.titleMedium)
        Text("At each daily rebalance it can set new profit aside and never trade it again, so a later fall cannot take it back. " +
            "It does not make every day a winner: in the replay " + (if (flow) "nearly half of all days and 1 month in 3" else
                "half of all days and 4 months in 10") + " lost money.",
            color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
        if (oldServer) {
            Text("Your VPS runs $serverVersion; the profit lock came with ${ServerVersion.ECHO_LOCK}.", color = Palette.Warn,
                style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
            com.candlewick.app.ui.settings.UpdateServer(serverVersion)
            return@Panel
        }
        Row(Modifier.padding(top = 10.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            for ((label, v) in listOf("Off" to 0.0, "Half" to 0.5, "All" to 1.0))
                Chip(label, abs(share - v) < 1e-9, { Repo.send("echoSettings", "echoLockShare" to v) }, Modifier.testTag("echoLock$label"))
        }
        Text(when {
            share >= 1.0 -> "All profit above its budget is set aside: it keeps trading ${usd(budget)} and what it makes above that is kept."
            share > 0 -> "Half of each new profit is set aside; the other half keeps trading and growing."
            else -> "Off: everything it makes keeps trading (the most growth, and the deepest falls)."
        }, color = Palette.Text, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
        if (share > 0 && (state.env == TradeEnv.Live || state.env == TradeEnv.Testnet))
            SwitchRow("Move it to the Funding wallet", toFunding, { Repo.send("echoSettings", "echoLockToFunding" to it) },
                "Out of reach of any order. The API key needs the Account Transfer permission.", Modifier.testTag("echoLockFunding"))
        val locked = st?.optDouble("locked", 0.0) ?: 0.0
        if (st != null && (locked > 0 || share > 0)) {
            Spacer(Modifier.height(10.dp))
            Row {
                Stat("Set aside", usd(locked), Modifier.weight(1f), color = if (locked > 0) Palette.Up else Palette.Text)
                Stat("It trades", usd(st.optDouble("trading", st.optDouble("value"))), Modifier.weight(1f))
                val at = st.optDouble("lastLockAt", 0.0)
                Stat("Last", if (at > 0) "+${usd(st.optDouble("lastLocked"))} · ${at.time("dd MMM")}" else "-", Modifier.weight(1.2f))
            }
            val out = st.optDouble("lockedOut", 0.0)
            if (out > 0) Text("${usd(out)} of it is in your Funding wallet.", color = Palette.Dim, style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.padding(top = 6.dp))
            if (share > 0) Text("New profit counts above ${usd(st.optDouble("lockMark", budget))}.", color = Palette.Faint,
                style = MaterialTheme.typography.labelSmall, modifier = Modifier.padding(top = 4.dp))
        }
        Text(if (flow) "In the replay with order flow on ${usd(200.0)} from 2022 to November 2026: Off ended at ${f("usd200End", 35090.0)} after a 39% " +
            "fall on the way; Half at ${f("usd200HalfLocked", 5108.0)} with ${f("usd200HalfAside", 2491.0)} set aside (worst fall " +
            "${fall("usd200HalfDrawdownPct", -23.0)}); All at ${f("usd200AllLocked", 1181.0)} with ${f("usd200AllAside", 986.0)} set aside (worst " +
            "fall ${fall("usd200AllDrawdownPct", -15.0)}). Profit was set aside on about 1 day in 10."
            else "In the replay on ${usd(200.0)} from 2022 to November 2026: Off ended at \$10,711 after a 54% fall on the way; Half at " +
            "\$2,863 with \$1,344 set aside (worst fall 37%); All at \$1,047 with \$850 set aside (worst fall 25%). Profit was set " +
            "aside on about 1 day in 20.", color = Palette.Faint, style = MaterialTheme.typography.labelSmall, modifier = Modifier.padding(top = 8.dp))
    }
}

/** What echobot's replay measured, on real daily history with costs and funding. */
@Composable
private fun EchoMeasuredPanel(m: JSONObject?) {
    var open by rememberSaved("echo.measured", false)
    fun d(k: String, def: Double) = m?.optDouble(k, def) ?: def
    fun i(k: String, def: Int) = m?.optInt(k, def) ?: def
    Panel {
        Row(Modifier.fillMaxWidth().clickable { open = !open }, verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text("What the replay showed", style = MaterialTheme.typography.titleMedium)
                Text("Apr 2020 - Nov 2026, 7 bps costs and real funding · ${d("yearlyPct", 181.0).fixed(0)}% a year · held out " +
                    "2025-2026: ${d("heldOutYearlyPct", 124.0).fixed(0)}% a year · worst drop ${d("maxDrawdownPct", -54.0).fixed(0)}%",
                    color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
            }
            Icon(if (open) Icons.Rounded.ExpandLess else Icons.Rounded.ExpandMore, null, tint = Palette.Dim)
        }
        AnimatedVisibility(open) {
            Column(Modifier.padding(top = 8.dp)) {
                KeyValue("A year, Apr 2020 - Nov 2026", "${d("yearlyPct", 181.0).fixed(0)}% · Sharpe ${d("sharpe", 1.60).fixed(2)}")
                KeyValue("Held out while building (2025-2026)", "${d("heldOutYearlyPct", 124.0).fixed(0)}% · Sharpe ${d("heldOutSharpe", 1.35).fixed(2)}")
                KeyValue("Worst drop from a high", "${d("maxDrawdownPct", -54.0).fixed(0)}%", valueColor = Palette.Down)
                KeyValue("Worst day (13 Mar 2020)", "${d("worstDayPct", -63.0).fixed(0)}%", valueColor = Palette.Down)
                SectionTitle("On \$200 since 2022")
                KeyValue("A day on average", "\$" + d("usd200PerDay", 0.63).fixed(2))
                KeyValue("Days that made \$2 or more", "${i("usd200DaysOver2Pct", 38)}%")
                KeyValue("Made \$2+ within a month", "${i("usd200MonthsOver2Pct", 54)}% of starts")
                KeyValue("Worst day / worst month", "-\$${abs(d("usd200WorstDay", -49.0)).fixed(0)} / -\$${abs(d("usd200WorstMonth", -75.0)).fixed(0)}",
                    valueColor = Palette.Down)
                KeyValue("After a year (median)", "\$" + d("usd200AfterYear", 337.0).fixed(0))
                Text("A day loses \$2 or more about as often as it makes it. Making \$2 every day is not something this or any tested " +
                    "strategy did: at its pace that takes about \$650-700 in the account. One sample of a young market; trend " +
                    "following has long losing stretches (2025 made 36% with a 54% fall). Intraday swings and exchange risk limits " +
                    "were not modelled.", color = Palette.Faint, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
            }
        }
    }
}

/** The replay with the order-flow book beside the trend book, next to the trend book alone. */
@Composable
private fun EchoFlowMeasuredPanel(m: JSONObject?) {
    var open by rememberSaved("echo.measured", false)
    fun d(k: String, def: Double) = m?.optDouble(k, def) ?: def
    fun p(k: String, def: Double) = d(k, def).fixed(0) + "%"
    Panel {
        Row(Modifier.fillMaxWidth().clickable { open = !open }, verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text("What the replay showed", style = MaterialTheme.typography.titleMedium)
                Text("With order flow on \$200, Apr 2020 - Nov 2026, 7 bps costs and real funding · ${p("yearlyPct", 225.0)} a year · held out " +
                    "2024-2026: ${p("heldOutYearlyPct", 253.0)} a year · worst drop ${p("maxDrawdownPct", -45.0)}",
                    color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
            }
            Icon(if (open) Icons.Rounded.ExpandLess else Icons.Rounded.ExpandMore, null, tint = Palette.Dim)
        }
        AnimatedVisibility(open) {
            Column(Modifier.padding(top = 8.dp)) {
                KeyValue("A year, Apr 2020 - Nov 2026", "${p("yearlyPct", 225.0)} · Sharpe ${d("sharpe", 2.11).fixed(2)}")
                KeyValue("  the trend book alone", "${p("aloneYearlyPct", 150.0)} · Sharpe ${d("aloneSharpe", 1.47).fixed(2)}")
                KeyValue("Held out (2024-2026)", "${p("heldOutYearlyPct", 253.0)} · Sharpe ${d("heldOutSharpe", 2.29).fixed(2)}")
                KeyValue("  the trend book alone", "${p("aloneHeldOutYearlyPct", 149.0)} · Sharpe ${d("aloneHeldOutSharpe", 1.46).fixed(2)}")
                KeyValue("Worst drop from a high", p("maxDrawdownPct", -45.0), valueColor = Palette.Down)
                KeyValue("  the trend book alone", p("aloneDrawdownPct", -57.0), valueColor = Palette.Down)
                KeyValue("Worst day", p("worstDayPct", -30.0), valueColor = Palette.Down)
                SectionTitle("On \$200 since 2022")
                KeyValue("A day on average, first month", "\$" + d("usd200PerDay", 0.66).fixed(2))
                KeyValue("Days that made \$2 or more", p("usd200DaysOver2Pct", 35.0))
                KeyValue("Made \$2+ within a month", "${p("usd200MonthsOver2Pct", 65.0)} of starts")
                KeyValue("Worst day / worst month", "-\$${abs(d("usd200WorstDay", -26.0)).fixed(0)} / -\$${abs(d("usd200WorstMonth", -45.0)).fixed(0)}",
                    valueColor = Palette.Down)
                KeyValue("After a year (median)", "\$" + d("usd200AfterYear", 552.0).fixed(0))
                Text("The order-flow book was chosen on 2020-2023 and read once on 2024-2026, where it did better than when it was chosen; do " +
                    "not count on that again. About 3 days in 10 lost \$2 or more. Intraday swings and exchange risk limits were not " +
                    "modelled, and Bybit has fewer coins above the volume line than Binance, where this was measured.",
                    color = Palette.Faint, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
            }
        }
    }
}

@Composable
private fun SidePill(weight: Double) {
    if (weight > 0) Pill("LONG", Palette.Up) else if (weight < 0) Pill("SHORT", Palette.Down) else Pill("OUT", Palette.Dim)
}

/** Which book holds a coin, and how its volume was bought or sold (with order flow on). */
@Composable
private fun WhyLine(o: JSONObject) {
    val why = o.optString("why")
    if (why.isNotEmpty()) Text("for $why", color = Palette.Faint, style = MaterialTheme.typography.labelSmall, maxLines = 2,
        overflow = TextOverflow.Ellipsis)
}

@Composable
private fun EchoHoldingRow(h: JSONObject, onClick: () -> Unit) {
    val qty = h.optDouble("qty")
    val usdt = h.optDouble("usdt")
    val target = h.optDouble("targetUsdt")
    val upnl = h.optDouble("upnl")
    Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(8.dp)).clickable(onClick = onClick).padding(vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically) {
        SidePill(if (qty != 0.0) qty else h.optDouble("target"))
        Spacer(Modifier.width(8.dp))
        Column(Modifier.weight(1f)) {
            Text(h.optString("symbol"), style = MaterialTheme.typography.bodyLarge, fontWeight = FontWeight.SemiBold)
            Text(if (qty == 0.0) "not bought yet · target ${usd(abs(target))}"
                else "${usd(abs(usdt))} now · target ${usd(abs(target))} · at ${h.optDouble("mark").price(if (h.optDouble("mark") < 1) 5 else 2)}",
                color = Palette.Dim, style = MaterialTheme.typography.bodySmall, maxLines = 1, overflow = TextOverflow.Ellipsis)
            WhyLine(h)
        }
        Spacer(Modifier.width(8.dp))
        if (qty != 0.0) Text(signedUsd(upnl), color = Palette.change(upnl), style = MaterialTheme.typography.titleSmall)
    }
}

@Composable
private fun EchoPickRow(r: JSONObject) {
    val w = r.optDouble("weight")
    Row(Modifier.fillMaxWidth().padding(vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
        SidePill(w)
        Spacer(Modifier.width(8.dp))
        Column(Modifier.weight(1f)) {
            Text(r.optString("symbol"), style = MaterialTheme.typography.bodyLarge, fontWeight = FontWeight.SemiBold)
            val px = r.optDouble("price")
            if (px > 0) Text("at ${px.price(if (px < 1) 5 else 2)}", color = Palette.Faint, style = MaterialTheme.typography.labelSmall)
            WhyLine(r)
        }
        Column(horizontalAlignment = Alignment.End) {
            Text(usd(abs(r.optDouble("usdt"))), style = MaterialTheme.typography.titleSmall)
            Text("${(abs(w) * 100).fixed(0)}% of its money", color = Palette.Faint, style = MaterialTheme.typography.labelSmall)
        }
    }
}
