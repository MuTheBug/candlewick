package com.candlewick.app.ui.strategy

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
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
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.RoundRect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.rememberTextMeasurer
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
import com.candlewick.app.ui.theme.Numbers
import com.candlewick.app.ui.theme.Palette
import kotlinx.coroutines.delay
import org.json.JSONObject
import kotlin.math.abs

private val BUDGETS = listOf(200.0, 500.0, 1000.0, 2000.0)

/** What the backtest made from January 2025 to November 2026, percent. */
private class Tested(val month: Double, val worstMonth: Int, val fall: Int, val day: Int)

/** Without and with the short guard. */
private class Guarded(val plain: Tested, val guard: Tested) {
    fun of(shortGuard: Boolean) = if (shortGuard) guard else plain
}

/** A risk level: the yearly volatility it sizes to, and its backtest with the learned engines and without (strategy/rounds/y5.py). */
private class Risk(val label: String, val vol: Double, val gross: String, val learned: Guarded, val daily: Guarded) {
    val high get() = vol > 0.401
    fun tested(e: JSONObject?) = if (learned(e)) learned else daily
}

private val RISKS = listOf(
    Risk("Low", 0.20, "3x", Guarded(Tested(7.4, 4, 11, 5), Tested(7.9, 3, 8, 5)), Guarded(Tested(2.9, 11, 14, 7), Tested(3.3, 4, 8, 3))),
    Risk("Medium", 0.30, "3x", Guarded(Tested(11.2, 7, 16, 7), Tested(11.9, 5, 11, 7)), Guarded(Tested(4.2, 17, 20, 10), Tested(4.9, 5, 12, 5))),
    Risk("Normal", 0.40, "3x", Guarded(Tested(15.0, 9, 21, 10), Tested(16.0, 7, 15, 9)), Guarded(Tested(5.4, 22, 26, 14), Tested(6.4, 8, 16, 7))),
    Risk("High", 0.60, "4.5x", Guarded(Tested(22.4, 13, 30, 15), Tested(24.3, 11, 22, 14)), Guarded(Tested(8.1, 32, 37, 20), Tested(9.5, 10, 22, 10))),
    Risk("Max", 0.80, "6x", Guarded(Tested(30.0, 18, 39, 19), Tested(32.7, 14, 29, 19)), Guarded(Tested(10.2, 42, 48, 27), Tested(12.2, 14, 29, 14))))

/** The backtest at Normal risk month by month, January 2025 to November 2026, percent, and what else is told of it. */
private class Backtest(val plain: List<Double>, val guard: List<Double>, val on200: String, val built: String)

private val WITH_ENGINES = Backtest(
    listOf(36.1, 5.0, 29.4, 11.9, 28.1, 21.1, 31.2, 17.6, 17.8, 22.8, 11.9, 17.3, 14.3, 7.8, 8.2, -8.4, 19.6, -5.6, 15.1, 52.2, 5.5, 13.9, -8.6),
    listOf(27.4, 6.2, 26.5, 14.4, 33.2, 19.4, 33.1, 16.2, 20.4, 21.1, 15.3, 18.8, 18.6, 12.3, 8.2, -1.7, 16.4, -6.9, 17.8, 51.9, 3.8, 11.8, -0.8),
    "13.1% a month · fall -24%", "about 27% a month")
private val DAILY_ONLY = Backtest(
    listOf(19.5, 1.9, -2.5, 1.3, 8.5, 6.5, 23.6, 2.4, -8.0, 14.4, 10.4, 10.5, 0.1, -2.0, 6.4, -1.6, 16.2, -5.1, 4.9, 59.7, 2.3, -2.0, -21.9),
    listOf(14.7, 1.6, -2.4, 2.1, 10.0, 6.7, 19.4, 2.9, 0.7, 10.7, 9.6, 13.0, 1.3, -2.0, 5.5, -0.9, 14.6, -7.6, 3.9, 62.0, 3.9, -2.3, -3.9),
    "5.4% a month · fall -25%", "about 8% a month")
private const val SMALL_WITH = "13% a month in the backtest, \$2,000 about 15%."
private const val SMALL_WITHOUT = "5% a month in the backtest, no less than \$2,000."

/** The average month of these, compounded. */
private fun average(months: List<Double>) = (Math.pow(months.fold(1.0) { a, m -> a * (1 + m / 100) }, 1.0 / months.size) - 1) * 100
private val MONTHS = listOf("Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec")

private fun shortGuard(e: JSONObject?) = e?.optJSONObject("settings")?.optBoolean("shortGuard") == true

/** The learned engines trade with it (a server from before them has no such setting: they do not). */
private fun learned(e: JSONObject?) = e?.optJSONObject("settings")?.optBoolean("learned") == true

private fun riskOf(e: JSONObject?): Risk? {
    val vol = e?.optJSONObject("settings")?.optDouble("targetVol", 0.40) ?: 0.40
    return RISKS.firstOrNull { abs(it.vol - vol) < 1e-6 }
}

/** "$200" for whole dollars, "$212.40" otherwise. */
private fun usd(v: Double): String = (if (v < 0) "-$" else "$") + abs(v).let { if (abs(it - Math.round(it)) < 0.005 && it >= 100) it.price(0) else it.price(2) }

/** A month's percent: one decimal, two when it is tiny. */
private fun monthPct(v: Double) = v.pct(if (abs(v) < 0.1) 2 else 1)

/** "+$3.20" / "-$1.05". */
private fun signedUsd(v: Double): String = (if (v < 0) "-$" else "+$") + abs(v).price(2)

/**
 * The Strategy tab: the app's one strategy on a budget of its own. A daily book ranks Bybit's USDT perpetuals once a
 * day, holds the strong ones long and the weak ones short, and adds a trend part; two learned engines look every
 * 4 hours. Its money, results by month, risk level, switches, paper comparison, positions, a preview
 * of today's picks, what the backtest showed and its log.
 */
@Composable
fun StrategyScreen(state: AppState, beforeTrading: (() -> Unit) -> Unit = { it() }, onOpenChart: (String) -> Unit = {}) {
    var e by remember { mutableStateOf<JSONObject?>(null) }
    val remoteStatus by com.candlewick.app.core.RemoteLink.status.collectAsState()
    val serverVersion = remoteStatus.version
    val oldServer = Repo.remote && ServerVersion.older(serverVersion, ServerVersion.STRATEGY)
    LaunchedEffect(oldServer) {
        while (!oldServer) {
            val r = Repo.call("strategyStatus")
            if (!r.has("error")) e = r
            delay(1500)
        }
    }
    val listState = rememberSavedListState("strategy.scroll")
    LazyColumn(Modifier.fillMaxSize().background(Palette.Bg).testTag("strategyScreen"), state = listState,
        contentPadding = PaddingValues(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
        item(key = "header") {
            Text("Strategy", style = MaterialTheme.typography.titleLarge)
            Text("Long the strongest coins, short the weakest, across Bybit's USDT perpetuals. Rebalanced " +
                (if (e == null || learned(e)) "every 4 hours." else "once a day at 01:00 UTC."),
                color = Palette.Dim, style = MaterialTheme.typography.bodyMedium)
        }
        if (oldServer) {
            item(key = "oldServer") { OldServerPanel(state, serverVersion) }
            return@LazyColumn
        }
        if (state.oldPositions.isNotEmpty()) item(key = "oldPositions") { OldPositionsPanel(state) }
        item(key = "status") { StatusPanel(e, state, beforeTrading) }
        e?.let { cur ->
            val months = cur.optJSONObject("status")?.optJSONArray("months").objects()
            if (months.isNotEmpty()) item(key = "months") { MonthsPanel(cur.getJSONObject("status"), months) }
            item(key = "risk") { RiskPanel(cur) }
            item(key = "learned") {
                if (Repo.remote && ServerVersion.older(serverVersion, ServerVersion.ENGINES)) Panel {
                    Text("Your VPS still trades the version before this one: the second engine, limit orders and small accounts need " +
                        "${ServerVersion.ENGINES} there. The figures here are the new version's.", color = Palette.Warn, style = MaterialTheme.typography.bodySmall)
                    com.candlewick.app.ui.settings.UpdateServer(serverVersion)
                } else LearnedPanel(cur)
            }
            if (Repo.remote && ServerVersion.older(serverVersion, ServerVersion.GUARD)) item(key = "guardServer") {
                Panel {
                    Text("The short guard, the paper comparison and results by month need ${ServerVersion.GUARD} on your VPS.",
                        color = Palette.Warn, style = MaterialTheme.typography.bodySmall)
                    com.candlewick.app.ui.settings.UpdateServer(serverVersion)
                }
            } else {
                item(key = "guard") { GuardPanel(cur) }
                item(key = "compare") { ComparePanel(cur.optJSONObject("compare")) }
            }
            item(key = "lock") { LockPanel(cur, state) }
        }
        item(key = "measured") { MeasuredPanel(e) }
        val st = e?.optJSONObject("status")
        val holdings = e?.optJSONArray("holdings").objects().sortedByDescending { abs(it.optDouble("usdt")) }
        if (holdings.isNotEmpty()) {
            item(key = "holdTitle") {
                SectionTitle("Its positions" + (st?.optString("asof")?.takeIf { it.isNotEmpty() }?.let { " · targets from the $it close" } ?: ""))
            }
            item(key = "holdings") {
                Panel(padding = 12.dp) {
                    for ((n, h) in holdings.withIndex()) {
                        if (n > 0) Spacer(Modifier.height(2.dp))
                        HoldingRow(h) { onOpenChart(h.optString("symbol")) }
                    }
                    Text("Tap a position for its daily chart.", color = Palette.Faint, style = MaterialTheme.typography.labelSmall,
                        modifier = Modifier.padding(top = 6.dp))
                }
            }
        }
        val history = st?.optJSONArray("history")
        val values = (0 until (history?.length() ?: 0)).mapNotNull { history?.optJSONArray(it)?.optDouble(1)?.takeIf { v -> !v.isNaN() } }
        if (st != null && values.size >= 2) {
            item(key = "history") {
                SectionTitle("Its money since it started")
                Panel(padding = 12.dp) {
                    EquityChart(values, Modifier.fillMaxWidth().height(140.dp))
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
            item(key = "previewTitle") {
                SectionTitle("Today's picks · closes to ${preview.optString("asof").ifEmpty { "-" }}")
                if (preview.optString("error").isNotEmpty())
                    Text(preview.optString("error"), color = Palette.Down, style = MaterialTheme.typography.bodySmall)
                else Text("From ${preview.optInt("eligible")} of ${preview.optInt("universe")} coins · positions worth " +
                    "${preview.optDouble("gross").fixed(2)}x of ${usd(preview.optDouble("money"))}" +
                    (preview.optJSONArray("skipped")?.length()?.takeIf { it > 0 }?.let { " · $it skipped (smallest order too big for this money)" } ?: ""),
                    color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
            }
            if (rows.isNotEmpty()) item(key = "previewRows") {
                Panel(padding = 12.dp) {
                    for ((n, r) in rows.withIndex()) {
                        if (n > 0) Spacer(Modifier.height(2.dp))
                        PickRow(r)
                    }
                    Text("What it would hold now; nothing was traded.", color = Palette.Faint, style = MaterialTheme.typography.labelSmall,
                        modifier = Modifier.padding(top = 6.dp))
                }
            }
        }
        val log = st?.optJSONArray("log").strings()
        if (log.isNotEmpty()) {
            item(key = "logTitle") { SectionTitle("Log") }
            item(key = "log") {
                Panel(padding = 12.dp) {
                    for (line in log.take(60)) Text(line, color = Palette.Dim, style = MaterialTheme.typography.bodySmall,
                        modifier = Modifier.padding(vertical = 2.dp))
                }
            }
        }
    }
}

/** The VPS still runs the strategies that were removed: stop them from here, then update it. */
@Composable
private fun OldServerPanel(state: AppState, version: String) {
    var confirm by remember { mutableStateOf(false) }
    Panel {
        Text("Your VPS runs $version, which still has the old strategies and not this one.",
            color = Palette.Warn, style = MaterialTheme.typography.bodySmall)
        if (state.oldTrading) {
            Text("They are trading on ${state.env.label} now.", color = Palette.Down, style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.padding(top = 6.dp))
            BigButton("Stop the old strategies", { confirm = true }, Modifier.fillMaxWidth().padding(top = 10.dp), color = Palette.Down,
                icon = Icons.Rounded.Stop)
        }
        com.candlewick.app.ui.settings.UpdateServer(version)
    }
    if (confirm) ConfirmDialog("Stop the old strategies?", "They stop on your VPS. Positions they hold stay open; close them on the Trade tab.",
        "Stop them", { Repo.launch { Repo.pauseTrading() } }, { confirm = false }, color = Palette.Down)
}

/** What the removed strategies left open: nobody manages these positions any more. */
@Composable
private fun OldPositionsPanel(state: AppState) {
    var confirm by remember { mutableStateOf(false) }
    var problem by remember { mutableStateOf("") }
    val old = state.oldPositions
    Panel(Modifier.testTag("oldPositions")) {
        Text("Left by the old strategies", style = MaterialTheme.typography.titleMedium, color = Palette.Warn)
        Text("Nothing manages these any more. Close them, or keep them as your own.", color = Palette.Dim,
            style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp, bottom = 6.dp))
        for (p in old) Row(Modifier.fillMaxWidth().padding(vertical = 5.dp), verticalAlignment = Alignment.CenterVertically) {
            SidePill(p.usdt)
            Spacer(Modifier.width(8.dp))
            Column(Modifier.weight(1f)) {
                Text(p.symbol, style = MaterialTheme.typography.bodyLarge, fontWeight = FontWeight.SemiBold)
                Text(usd(abs(p.usdt)) + if (p.stop) " · has a stop" else " · no stop", color = if (p.stop) Palette.Dim else Palette.Warn,
                    style = MaterialTheme.typography.bodySmall)
            }
            Text(signedUsd(p.upnl), color = Palette.change(p.upnl), style = MaterialTheme.typography.titleSmall)
        }
        GhostButton(if (old.size == 1) "Close it" else "Close all ${old.size}", { confirm = true },
            Modifier.fillMaxWidth().padding(top = 8.dp).testTag("closeOld"), color = Palette.Down)
        if (problem.isNotEmpty()) Text(problem, color = Palette.Down, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
    }
    if (confirm) ConfirmDialog("Close ${if (old.size == 1) old[0].symbol else "these ${old.size} positions"}?",
        "Closed at market on your ${state.env.label} account" + (if (old.size > 1) ": " + old.joinToString { it.symbol } else "") +
            ". The whole position closes, also any part you added yourself.",
        "Close", { Repo.send("closeOldPositions") { r -> problem = r.optString("error") } }, { confirm = false }, color = Palette.Down)
}

@Composable
private fun StatusPanel(e: JSONObject?, state: AppState, beforeTrading: (() -> Unit) -> Unit) {
    val running = e?.optBoolean("running") == true
    val st = e?.optJSONObject("status")
    val closing = running && st?.optBoolean("closing") == true
    val holdings = e?.optJSONArray("holdings").objects()
    val held = holdings.count { abs(it.optDouble("qty")) > 0 }
    val inPositions = holdings.sumOf { abs(it.optDouble("usdt", 0.0)) }
    val savedBudget = e?.optJSONObject("settings")?.optDouble("budget", 1000.0) ?: 1000.0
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
                val month = st.optJSONArray("months").objects().lastOrNull()
                if (month != null) {
                    val made = month.optDouble("profit")
                    Stat("This month", signedUsd(made), Modifier.weight(1f), color = Palette.change(made))
                    Stat("", monthPct(month.optDouble("pct")), Modifier.weight(0.8f), color = Palette.change(made))
                } else {
                    Stat("Profit", signedUsd(pnl), Modifier.weight(1f), color = Palette.change(pnl))
                    Stat("", st.optDouble("pnlPct").pct(1), Modifier.weight(0.8f), color = Palette.change(pnl))
                }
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
            Field("Budget", budgetText, { budgetText = it; problem = "" }, Modifier.testTag("strategyBudget"), number = true, suffix = "USDT")
            Row(Modifier.padding(top = 8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                for (b in BUDGETS) Chip(usd(b), budget != null && abs(budget - b) < 0.005, { budgetText = b.fixed(0); problem = "" })
            }
            if (budgetOk && budget!! < 500) Text((if (budget < 55) "Under ${usd(55.0)} it cannot sell any coin short: use more. " else "") +
                "Small budgets follow the strategy less closely: many coins' smallest order is too big. At Normal risk ${usd(200.0)} made about " +
                (if (learned(e)) SMALL_WITH else SMALL_WITHOUT), color = if (budget < 55) Palette.Warn else Palette.Dim, style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.padding(top = 6.dp))
            if (!budgetOk) Text("A budget of at least 10 USDT.", color = Palette.Warn, style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.padding(top = 6.dp))
            if (running && budgetOk && abs(budget!! - savedBudget) > 0.005) {
                GhostButton("Use ${usd(budget)} from now on", { Repo.send("strategySettings", "budget" to budget) },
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
                    GhostButton("Rebalance now", { Repo.send("strategyRebalance") { r -> problem = r.optString("error") } }, Modifier.weight(1f))
                    GhostButton("Pause", { confirmPause = true }, Modifier.weight(1f), color = Palette.Down)
                }
            }
            else -> {
                BigButton(if (held > 0) "Start again" else "Start the strategy", { confirmStart = true },
                    Modifier.fillMaxWidth().testTag("strategyStart"), color = Palette.Up, icon = Icons.Rounded.PlayArrow, enabled = budgetOk)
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
            GhostButton("Cancel", { Repo.send("strategyPreviewCancel") }, Modifier.fillMaxWidth())
        } else {
            GhostButton("Today's picks (no trading)", {
                if (budgetOk) Repo.send("strategyPreview", "budget" to budget) else Repo.send("strategyPreview")
            }, Modifier.fillMaxWidth().testTag("strategyPreview"))
        }
    }

    if (confirmStart && budgetOk) {
        val live = state.env == TradeEnv.Live
        val risk = riskOf(e) ?: RISKS[2]
        val guard = shortGuard(e)
        val tested = risk.tested(e).of(guard)
        ConfirmDialog("Start the strategy?",
            "It trades ${usd(budget!!)} of your ${state.env.label} account: now, then every " +
                (if (learned(e)) "4 hours" else "day at 01:00 UTC") + ", long and short, with limit orders; what they have not " +
                "filled after 15 minutes goes at market. At most ${risk.gross} its money is in positions. There are no stops" +
                (if (guard) "; the short guard looks once an hour. " else ". ") + "At ${risk.label} risk its worst month in the backtest lost " +
                "${tested.worstMonth}% and its worst day ${tested.day}%; it can lose more than that. It runs " +
                (if (Repo.remote) "on your VPS, whatever this phone does," else "in the background, also after the app closes,") +
                " until you stop it." + if (live) " This is REAL money." else "",
            if (live) "Start with real money" else "Start",
            { beforeTrading { Repo.send("strategyStart", "budget" to budget) { r -> problem = r.optString("error") } } },
            { confirmStart = false }, color = if (live) Palette.Down else Palette.Up)
    }
    if (confirmStop) {
        ConfirmDialog("Stop and close its positions?", "It closes all of its positions with market orders, then stops. " +
            "Your own positions are left alone.", "Stop and close",
            { Repo.send("strategyStop") }, { confirmStop = false }, color = Palette.Down)
    }
    if (confirmPause) {
        ConfirmDialog("Pause the strategy?", "It stops at once and its positions stay open, with no stops and no rebalance, " +
            "until you start it again or close them here.", "Pause", { Repo.send("strategyPause") }, { confirmPause = false }, color = Palette.Down)
    }
    if (confirmClose) {
        ConfirmDialog("Close its positions?", "The $held positions it holds are closed with market orders and it stays off.",
            "Close them", { Repo.send("strategyStop") }, { confirmClose = false }, color = Palette.Down)
    }
}

/** How much it risks: the yearly volatility its positions are sized to. */
@Composable
private fun RiskPanel(e: JSONObject) {
    val now = riskOf(e)
    var ask by remember { mutableStateOf<Risk?>(null) }
    fun use(r: Risk) = Repo.send("strategySettings", "targetVol" to r.vol)
    Panel(Modifier.testTag("strategyRisk")) {
        Text("Risk", style = MaterialTheme.typography.titleMedium)
        FlowRow(Modifier.padding(top = 10.dp), horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            for (r in RISKS) Chip(r.label, r === now, { if (r.high && r !== now) ask = r else use(r) }, Modifier.testTag("risk${r.label}"),
                color = if (r.high) Palette.Warn else Palette.Accent)
        }
        val tested = now?.tested(e)?.of(shortGuard(e))
        if (now != null && tested != null) Text("Backtest 2025-2026: ${tested.month.fixed(1)}% a month on average, worst month -${tested.worstMonth}%, " +
            "worst day -${tested.day}%. Follows at the next rebalance.", color = if (now.high) Palette.Warn else Palette.Dim, style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(top = 8.dp))
        else Text("Sized to ${((e.optJSONObject("settings")?.optDouble("targetVol") ?: 0.0) * 100).fixed(0)}% yearly volatility.",
            color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
    }
    ask?.let { r ->
        val t = r.tested(e).of(shortGuard(e))
        ConfirmDialog("Use ${r.label} risk?", "The same coins in bigger positions, up to ${r.gross} its money. In the backtest it made " +
            "${t.month.fixed(1)}% a month on average, but lost ${t.worstMonth}% in its worst month, ${t.day}% in one day, and once " +
            "${t.fall}% from a high. Live can be worse.",
            "Use ${r.label}", { use(r) }, { ask = null }, color = Palette.Warn)
    }
}

/** The learned engines beside the daily book, or the daily book alone. */
@Composable
private fun LearnedPanel(e: JSONObject) {
    val on = learned(e)
    val risk = riskOf(e) ?: RISKS[2]
    val guard = shortGuard(e)
    val to = e.optDouble("learnedTo", 0.0)
    val old = to > 0 && System.currentTimeMillis() / 1000.0 - to > 400 * 86400.0
    Panel(Modifier.testTag("strategyLearned")) {
        SwitchRow("Learned engines", on, { Repo.send("strategySettings", "learned" to it) },
            "Two models that learned from the past of every coin forecast the 100 most traded ones every 4 hours. They steer most of the risk.",
            Modifier.testTag("learnedSwitch"))
        Text("Backtest at ${risk.label} risk: ${risk.learned.of(guard).month.fixed(1)}% a month on average with them, ${risk.daily.of(guard).month.fixed(1)}% " +
            "without. Off, it rebalances once a day at 01:00 UTC." + (if (to > 0) " They learned from prices up to ${to.time("d MMM yyyy")}." else ""),
            color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
        if (old) Text("That is over a year ago, and they slowly lose their touch: look for a newer version of the app.", color = Palette.Warn,
            style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
        val note = e.optJSONObject("status")?.optString("note").orEmpty()
        if (on && note.isNotEmpty()) Text(if (note.startsWith("open interest used")) "Bybit's open interest looks like what they learned from: used."
            else "Bybit's open interest does not look like what they learned from: they do without it.", color = Palette.Dim,
            style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp).testTag("openInterest"))
    }
}

/** What it made in each calendar month, newest first. */
@Composable
private fun MonthsPanel(st: JSONObject, months: List<JSONObject>) {
    var all by rememberSaved("strategy.months", false)
    val total = st.optDouble("pnl")
    Panel(Modifier.testTag("strategyMonths")) {
        Text("Month by month", style = MaterialTheme.typography.titleMedium)
        Spacer(Modifier.height(6.dp))
        for ((n, m) in months.asReversed().withIndex()) {
            if (n >= 6 && !all) break
            val made = m.optDouble("profit")
            MonthRow(m.optString("month") + if (n == 0) " so far" else "", signedUsd(made) to made, monthPct(m.optDouble("pct")) to made)
        }
        if (months.size > 6) Text(if (all) "Show fewer" else "Show all ${months.size}", color = Palette.Accent,
            style = MaterialTheme.typography.bodySmall, modifier = Modifier.clickable { all = !all }.padding(vertical = 6.dp))
        if (months.size > 1) MonthRow("Since ${st.optDouble("startedAt").time("dd MMM yyyy")}", signedUsd(total) to total, st.optDouble("pnlPct").pct(1) to total)
    }
}

/** A label and two figures, each coloured by whether it is a gain. */
@Composable
private fun MonthRow(label: String, a: Pair<String, Double>, b: Pair<String, Double>) {
    Row(Modifier.fillMaxWidth().padding(vertical = 3.dp)) {
        Text(label, color = Palette.Dim, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1.2f))
        for ((text, v) in listOf(a, b)) Text(text, color = Palette.change(v), style = MaterialTheme.typography.bodyMedium.merge(Numbers),
            textAlign = TextAlign.End, modifier = Modifier.weight(1f))
    }
}

@Composable
private fun MonthHeader(first: String, second: String, label: String = "Month") {
    Row(Modifier.fillMaxWidth().padding(vertical = 3.dp)) {
        Text(label, color = Palette.Faint, style = MaterialTheme.typography.labelMedium, modifier = Modifier.weight(1.2f))
        for (t in listOf(first, second)) Text(t, color = Palette.Faint, style = MaterialTheme.typography.labelMedium, textAlign = TextAlign.End,
            modifier = Modifier.weight(1f))
    }
}

/** The short guard: a short that jumps is closed at the next full hour and stays out until the daily rebalance. */
@Composable
private fun GuardPanel(e: JSONObject) {
    val on = shortGuard(e)
    val risk = riskOf(e) ?: RISKS[2]
    val t = risk.tested(e)
    Panel(Modifier.testTag("strategyGuard")) {
        SwitchRow("Short guard", on, { Repo.send("strategySettings", "shortGuard" to it) },
            "Every hour, closes a short that rose more than twice its normal daily move. It stays out until the next daily rebalance.",
            Modifier.testTag("guardSwitch"))
        Text("Backtest at ${risk.label} risk: worst month -${t.guard.worstMonth}% instead of -${t.plain.worstMonth}%, average " +
            "${t.guard.month.fixed(1)}% a month instead of ${t.plain.month.fixed(1)}%. The smaller losses are the point: the extra profit came " +
            "from a few days and may be luck.", color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
        val cut = e.optJSONObject("status")?.optJSONObject("cut")
        if (on && cut != null && cut.length() > 0) Text("Closed since the last daily rebalance: " + cut.keys().asSequence().joinToString(),
            color = Palette.Warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
    }
}

/** The strategy with and without the short guard, side by side on paper accounts of their own, month by month. */
@Composable
private fun ComparePanel(c: JSONObject?) {
    val on = c?.optBoolean("running") == true
    val plain = c?.optJSONObject("plain")
    val guard = c?.optJSONObject("guard")
    val money = usd(c?.optDouble("money", 2000.0) ?: 2000.0)
    var confirmReset by remember { mutableStateOf(false) }
    Panel(Modifier.testTag("strategyCompare")) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text("Compare on paper", style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
            if (on) Pill("RUNNING", Palette.Accent)
        }
        Text("The strategy with and without the short guard, each with $money of paper money at Normal risk. It never touches your account.",
            color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
        if (plain != null && guard != null) {
            val a = plain.optJSONArray("months").objects()
            val b = guard.optJSONArray("months").objects().associateBy { it.optString("month") }
            if (a.isEmpty()) Text(plain.optString("phase"), color = Palette.Dim, style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.padding(top = 8.dp))
            else {
                Spacer(Modifier.height(8.dp))
                MonthHeader("Without", "With guard")
                for ((n, m) in a.asReversed().withIndex()) {
                    val x = m.optDouble("pct")
                    val y = b[m.optString("month")]?.optDouble("pct")
                    MonthRow(m.optString("month") + if (n == 0 && on) " so far" else "", monthPct(x) to x, (y?.let(::monthPct) ?: "-") to (y ?: 0.0))
                }
                Row(Modifier.padding(top = 8.dp)) {
                    Stat("Without", usd(plain.optDouble("value")), Modifier.weight(1f))
                    Stat("With guard", usd(guard.optDouble("value")), Modifier.weight(1f))
                }
                Text("Worst fall ${plain.optDouble("maxDrawdownPct").fixed(1)}% without, ${guard.optDouble("maxDrawdownPct").fixed(1)}% with it · " +
                    "it closed ${guard.optInt("cuts")} short${if (guard.optInt("cuts") == 1) "" else "s"}.", color = Palette.Dim,
                    style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
            }
        }
        Text("Give it 2 or 3 months: one month is mostly luck.", color = Palette.Faint, style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(top = 6.dp))
        Row(Modifier.padding(top = 10.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            if (on) GhostButton("Stop comparing", { Repo.send("compareStop") }, Modifier.weight(1f), color = Palette.Down)
            else GhostButton(if (plain != null) "Carry on" else "Start comparing", { Repo.send("compareStart") },
                Modifier.weight(1f).testTag("compareStart"), color = Palette.Accent)
            if (plain != null) GhostButton("Start over", { confirmReset = true }, Modifier.weight(1f))
        }
    }
    if (confirmReset) ConfirmDialog("Start the comparison over?", "Its paper results so far are deleted, and both begin again with $money.",
        "Start over", { Repo.send("compareReset") }, { confirmReset = false }, color = Palette.Warn)
}

/**
 * Profit lock: at each daily rebalance new profit can be set aside, never to be traded again, so a
 * later fall cannot take it back (and on a real Bybit account moved to the Funding wallet).
 */
@Composable
private fun LockPanel(e: JSONObject, state: AppState) {
    val set = e.optJSONObject("settings")
    val st = e.optJSONObject("status")
    val share = set?.optDouble("lockShare", 0.0) ?: 0.0
    val toFunding = set?.optBoolean("lockToFunding") == true
    val budget = set?.optDouble("budget", 1000.0) ?: 1000.0
    Panel(Modifier.testTag("strategyLock")) {
        Text("Lock profit", style = MaterialTheme.typography.titleMedium)
        Row(Modifier.padding(top = 10.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            for ((label, v) in listOf("Off" to 0.0, "Half" to 0.5, "All" to 1.0))
                Chip(label, abs(share - v) < 1e-9, { Repo.send("strategySettings", "lockShare" to v) }, Modifier.testTag("lock$label"))
        }
        Text(when {
            share >= 1.0 -> "Each day, profit above its budget is set aside and never traded again: it keeps trading ${usd(budget)}."
            share > 0 -> "Each day, half of new profit is set aside and never traded again; the other half keeps growing."
            else -> "Off: everything it makes keeps trading."
        }, color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
        if (share > 0 && (state.env == TradeEnv.Live || state.env == TradeEnv.Testnet))
            SwitchRow("Move it to the Funding wallet", toFunding, { Repo.send("strategySettings", "lockToFunding" to it) },
                "Out of reach of any order. The API key needs the Account Transfer permission.", Modifier.testTag("lockFunding"))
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
        }
    }
}

/** What the backtest measured, and how far to trust it. */
@Composable
private fun MeasuredPanel(e: JSONObject?) {
    var open by rememberSaved("strategy.measured", false)
    val engine = e == null || learned(e)
    val guard = shortGuard(e)
    val b = if (engine) WITH_ENGINES else DAILY_ONLY
    val t = RISKS[2].let { if (engine) it.learned else it.daily }
    val shown = if (guard) b.guard else b.plain
    Panel(Modifier.testTag("strategyMeasured")) {
        Row(Modifier.fillMaxWidth().clickable { open = !open }, verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text("What the backtest showed", style = MaterialTheme.typography.titleMedium)
                Text("Normal risk${if (guard) " with the short guard" else ""}, Jan 2025 - Nov 2026, after costs · " +
                    "${t.of(guard).month.fixed(1)}% a month on average · worst month ${shown.min().fixed(0)}%",
                    color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
            }
            Icon(if (open) Icons.Rounded.ExpandLess else Icons.Rounded.ExpandMore, null, tint = Palette.Dim)
        }
        AnimatedVisibility(open) {
            Column(Modifier.padding(top = 8.dp)) {
                MonthBars(shown, Modifier.fillMaxWidth().height(130.dp))
                Row(Modifier.padding(top = 4.dp, bottom = 8.dp)) {
                    Text("Jan 2025", color = Palette.Faint, style = MaterialTheme.typography.labelSmall, modifier = Modifier.weight(1f))
                    Text(if (guard) "each month, with the short guard" else "each month, without the guard", color = Palette.Faint, style = MaterialTheme.typography.labelSmall)
                    Text("Nov 2026", color = Palette.Faint, style = MaterialTheme.typography.labelSmall, textAlign = TextAlign.End,
                        modifier = Modifier.weight(1f))
                }
                MonthHeader("Without guard", "With guard", "")
                @Composable
                fun row(label: String, digits: Int = 1, of: (List<Double>, Tested) -> Double) {
                    val x = of(b.plain, t.plain)
                    val y = of(b.guard, t.guard)
                    MonthRow(label, x.pct(digits) to x, y.pct(digits) to y)
                }
                row("Average month") { _, x -> x.month }
                row("In 2026") { m, _ -> average(m.drop(12)) }
                row("Best month") { m, _ -> m.max() }
                row("Worst month") { m, _ -> m.min() }
                row("Worst day", 0) { _, x -> -x.day.toDouble() }
                row("Fall from a high", 0) { _, x -> -x.fall.toDouble() }
                fun won(m: List<Double>) = "${m.count { it > 0 }} of ${m.size}" to 0.0
                MonthRow("Months won", won(b.plain), won(b.guard))
                Spacer(Modifier.height(8.dp))
                KeyValue("On a \$200 account", b.on200)
                KeyValue("On the years it was built on", b.built)
                Spacer(Modifier.height(8.dp))
                MonthHeader("Without guard", "With guard")
                for (i in b.plain.indices.reversed()) MonthRow("${MONTHS[i % 12]} ${2025 + i / 12}", b.plain[i].pct(1) to b.plain[i],
                    b.guard[i].pct(1) to b.guard[i])
                Text("Not a promise. The prices are Binance's history standing in for Bybit's, with Bybit's fees, slippage and funding. A limit order " +
                    "counts as filled only when the price went past it. " +
                    (if (engine) "Every forecast used only what was known before it, but this was the thirteenth idea tried, so part of its lead may be luck: expect less. "
                    else "2025-2026 was not used to tune it, but earlier versions had been looked at on it, so expect less. ") +
                    "August 2026 made most of 2026's profit, and some months lose. Start on Paper or Bybit Demo.", color = Palette.Faint,
                    style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
            }
        }
    }
}

/** One bar a month, up from the zero line for a gain and down for a loss. */
@Composable
private fun MonthBars(values: List<Double>, modifier: Modifier) {
    val measurer = rememberTextMeasurer()
    val label = MaterialTheme.typography.labelSmall.copy(color = Palette.Dim)
    Canvas(modifier.clip(RoundedCornerShape(12.dp)).background(Palette.ChartBg).padding(horizontal = 8.dp, vertical = 10.dp)) {
        val best = measurer.measure(values.max().pct(0), label)
        val worst = measurer.measure(values.min().pct(0), label)
        val gap = 2.dp.toPx()
        val top = maxOf(values.max(), 1.0)
        val span = top - minOf(values.min(), -1.0)
        val height = size.height - worst.size.height - gap  // room under the lowest bar for its label
        val zero = (height * top / span).toFloat()
        val slot = size.width / values.size
        val round = CornerRadius(3.dp.toPx())
        values.forEachIndexed { i, v ->
            val h = (height * abs(v) / span).toFloat().coerceAtLeast(1f)
            val at = Rect(Offset(i * slot + gap / 2, if (v >= 0) zero - h else zero), Size(slot - gap, h))
            val end = if (v >= 0) RoundRect(at, topLeft = round, topRight = round) else RoundRect(at, bottomLeft = round, bottomRight = round)
            drawPath(Path().apply { addRoundRect(end) }, if (v >= 0) Palette.Up else Palette.Down)
        }
        drawLine(Palette.Faint, Offset(0f, zero), Offset(size.width, zero), 1.dp.toPx())
        // The best month is named beside its bar, the worst under it.
        val high = values.indexOf(values.max())
        val x = high * slot - best.size.width - gap * 2
        drawText(best, topLeft = Offset(if (x < 0) (high + 1) * slot + gap * 2 else x, 0f))
        val low = (values.indexOf(values.min()) + 0.5f) * slot - worst.size.width / 2f
        drawText(worst, topLeft = Offset(low.coerceIn(0f, size.width - worst.size.width), height + gap))
    }
}

@Composable
private fun EquityChart(values: List<Double>, modifier: Modifier) {
    Canvas(modifier.clip(RoundedCornerShape(12.dp)).background(Palette.ChartBg)) {
        val lo = values.min()
        val span = (values.max() - lo).takeIf { it > 0 } ?: 1.0
        val path = Path()
        values.forEachIndexed { i, v ->
            val x = i.toFloat() / (values.size - 1) * size.width
            val y = (size.height * (1 - (v - lo) / span * 0.9 - 0.05)).toFloat()
            if (i == 0) path.moveTo(x, y) else path.lineTo(x, y)
        }
        drawPath(path, Palette.Accent, style = Stroke(3f))
    }
}

@Composable
private fun SidePill(weight: Double) {
    if (weight > 0) Pill("LONG", Palette.Up) else if (weight < 0) Pill("SHORT", Palette.Down) else Pill("OUT", Palette.Dim)
}

@Composable
private fun HoldingRow(h: JSONObject, onClick: () -> Unit) {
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
        }
        Spacer(Modifier.width(8.dp))
        if (qty != 0.0) Text(signedUsd(upnl), color = Palette.change(upnl), style = MaterialTheme.typography.titleSmall)
    }
}

@Composable
private fun PickRow(r: JSONObject) {
    val w = r.optDouble("weight")
    Row(Modifier.fillMaxWidth().padding(vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
        SidePill(w)
        Spacer(Modifier.width(8.dp))
        Column(Modifier.weight(1f)) {
            Text(r.optString("symbol"), style = MaterialTheme.typography.bodyLarge, fontWeight = FontWeight.SemiBold)
            val px = r.optDouble("price")
            if (px > 0) Text("at ${px.price(if (px < 1) 5 else 2)}", color = Palette.Faint, style = MaterialTheme.typography.labelSmall)
        }
        Column(horizontalAlignment = Alignment.End) {
            Text(usd(abs(r.optDouble("usdt"))), style = MaterialTheme.typography.titleSmall)
            Text("${(abs(w) * 100).fixed(0)}% of its money", color = Palette.Faint, style = MaterialTheme.typography.labelSmall)
        }
    }
}
