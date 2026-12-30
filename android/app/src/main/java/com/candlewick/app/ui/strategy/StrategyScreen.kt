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
import com.candlewick.app.core.ApiKey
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

/**
 * What the backtest made from January 2025 to November 2026, percent: a loss is below zero in [worstMonth], above it in [fall] and [day].
 * [deepest]: the deepest fall hour by hour since July 2021, where it was measured (strategy/rounds/k13.py).
 */
private class Tested(val month: Double, val worstMonth: Double, val fall: Int, val day: Int, val deepest: Int = 0) {
    /** The worst month in words: a decimal only where it is needed to tell a small gain from a small loss. */
    val worst get() = rounded(worstMonth)

    /** How far it was below a high, in words; [stop]: where the emergency stop acts. */
    fun down(stop: Double) = (if (deepest > 0) "at its worst since 2021 was $deepest% below its high" else "once was $fall% below its high") +
        if (stop > 0 && maxOf(deepest, fall) > stop * 100) ": the emergency stop at ${(stop * 100).fixed(0)}% would have closed everything" else ""
}
private fun rounded(percent: Double) = percent.pct(if (abs(percent) < 2) 1 else 0)

/** The daily book alone, without and with its short guard. */
private class Guarded(val plain: Tested, val guard: Tested) {
    fun of(shortGuard: Boolean) = if (shortGuard) guard else plain
}

/** Accounts of $100, $200 and $1,000 with the learned engine at a level: percent a month in the same time; of the smaller two also the worst day, and the
 *  deepest fall hour by hour since July 2021 (strategy/rounds/k13.py). */
private class Small(val month100: Int, val month200: Int, val month1000: Int, val day100: Int, val day200: Int, val deepest100: Int, val deepest200: Int) {
    /** How far those two were below a high, in words; [stop]: where the emergency stop acts. */
    fun down(stop: Double) = "With \$200 it was $deepest200% below its high" + (if (stop > 0 && deepest200 > stop * 100) ", more than the emergency stop allows" else "") +
        ", with \$100 $deepest100%. "
}

/** A backtest month by month, January 2025 to November 2026, percent: one column, or the daily book's two; and what else to know, each a line. */
private class Backtest(val columns: List<Pair<String, List<Double>>>, val also: List<Pair<String, String>>)

/**
 * A risk level: the yearly volatility it sizes to, and its backtest with the learned engine (strategy/rounds/k13.py) and without
 * (strategy/rounds/y5.py; Extreme is the learned engine's alone: without it Max is the most). [before]: as 0.29.0 trades it, which decides
 * at the full hour instead of before it (strategy/rounds/z58.py, from Max on f1.py).
 */
private class Risk(val label: String, val vol: Double, val learned: Tested, val before: Tested, val daily: Guarded, val small: Small? = null,
    val months: Backtest? = null) {
    val high get() = vol > 0.401
    val extreme get() = vol > 0.801
    fun engine(e: JSONObject?) = if (early(e)) learned else before
    fun tested(e: JSONObject?) = if (learned(e)) engine(e) else daily.of(shortGuard(e))

    /** The most it has in positions, as a multiple of its money: "2.5x". It stops at Max. */
    fun most(e: JSONObject?) = (minOf(vol, 0.80) / 0.40).let { if (learned(e)) 5.0 * it else 3.0 * maxOf(1.0, it) }.fixed(2).trimEnd('0').trimEnd('.') + "x"
}

// One set of models for all 23 months, learning as it goes: what the app does (strategy/rounds/k13.py). ON_BYBIT: with what the same orders cost in
// Bybit's own trades (strategy/rounds/k12.py), 1.1 basis points more than in Binance's.
private const val ON_BYBIT = "With Bybit's own order costs"
private val WITH_ENGINE = Backtest(
    listOf("" to listOf(21.7, 21.2, 30.7, 47.5, 83.4, 42.7, 38.0, 36.8, 32.2, 42.5, 8.5, 37.1, 32.4, 25.0, 15.3, 41.4, 34.7, 9.9, 51.3, 8.9, 18.3, -0.8, 12.4)),
    listOf("On a \$100 account" to "24% a month · fall -34%", "On a \$200 account" to "28% a month · fall -22%",
        ON_BYBIT to "27% a month · 2026 20%", "As 0.29.0 traded it" to "24% a month · fall -11%", "Deepest fall since 2021" to "-15%, June 2022",
        "Years it was built on" to "2022 76% a month, 2023-24 49%"))
private val AT_MAX = Backtest(
    listOf("" to listOf(46.5, 48.6, 74.9, 158.8, 271.1, 127.8, 133.9, 125.0, 83.2, 115.3, 16.5, 89.6, 76.8, 56.3, 35.0, 93.0, 78.0, 18.2, 128.1, 18.8, 38.3, -2.3, 25.2)),
    listOf("On a \$100 account" to "68% a month · fall -47%", "On a \$200 account" to "65% a month · fall -27%",
        ON_BYBIT to "67% a month · 2026 44%", "As 0.29.0 traded it" to "59% a month · fall -24%", "Deepest fall since 2021" to "-28%, November 2025",
        "Years it was built on" to "2022 232%, 2023-24 158%"))
private val AT_EXTREME = Backtest(
    listOf("" to listOf(57.7, 62.6, 93.3, 166.6, 354.4, 197.3, 173.2, 200.4, 138.6, 149.8, 16.5, 145.1, 95.4, 97.1, 38.8, 170.7, 123.2, 22.4, 213.5, 26.2, 60.2, -4.0, 36.1)),
    listOf("On a \$100 account" to "92% a month · fall -46%", "On a \$200 account" to "90% a month · fall -39%",
        ON_BYBIT to "93% a month · 2026 65%", "As 0.29.0 traded it" to "82% a month · fall -30%", "Deepest fall since 2021" to "-40%, November 2025",
        "Years it was built on" to "2022 275%, 2023-24 189%"))
private val DAILY_ONLY = Backtest(
    listOf("Without guard" to listOf(19.5, 1.9, -2.5, 1.3, 8.5, 6.5, 23.6, 2.4, -8.0, 14.4, 10.4, 10.5, 0.1, -2.0, 6.4, -1.6, 16.2, -5.1, 4.9, 59.7, 2.3, -2.0, -21.9),
        "With guard" to listOf(14.7, 1.6, -2.4, 2.1, 10.0, 6.7, 19.4, 2.9, 0.7, 10.7, 9.6, 13.0, 1.3, -2.0, 5.5, -0.9, 14.6, -7.6, 3.9, 62.0, 3.9, -2.3, -3.9)),
    listOf("On a \$200 account" to "5.4% a month · fall -25%", "Years it was built on" to "about 8% a month"))

private val DAILY_AT_MAX = Guarded(Tested(10.2, -42.0, 48, 27), Tested(12.2, -14.0, 29, 14))
private val RISKS = listOf(
    Risk("Low", 0.20, Tested(13.8, -0.39, 7, 6, 7), Tested(11.6, -2.46, 6, 5, 8), Guarded(Tested(2.9, -11.0, 14, 7), Tested(3.3, -4.0, 8, 3))),
    Risk("Medium", 0.30, Tested(21.2, -0.63, 10, 8, 11), Tested(17.9, -3.7, 8, 7, 11), Guarded(Tested(4.2, -17.0, 20, 10), Tested(4.9, -5.0, 12, 5))),
    Risk("Normal", 0.40, Tested(28.9, -0.84, 13, 11, 15), Tested(24.1, -5.0, 11, 10, 15), Guarded(Tested(5.4, -22.0, 26, 14), Tested(6.4, -8.0, 16, 7)),
        small = Small(24, 28, 28, 32, 20, 37, 24), months = WITH_ENGINE),
    Risk("High", 0.60, Tested(45.6, -1.33, 20, 17, 22), Tested(37.7, -7.49, 18, 15, 22), Guarded(Tested(8.1, -32.0, 37, 20), Tested(9.5, -10.0, 22, 10))),
    Risk("Max", 0.80, Tested(72.1, -2.3, 25, 21, 28), Tested(58.6, -10.8, 24, 20, 38), DAILY_AT_MAX, small = Small(68, 65, 71, 45, 22, 50, 29), months = AT_MAX),
    Risk("Extreme", 1.20, Tested(99.8, -4.0, 35, 21, 40), Tested(82.3, -17.6, 30, 19, 52), DAILY_AT_MAX, small = Small(92, 90, 100, 45, 24, 51, 43), months = AT_EXTREME))

/** From this age of its models on, the app says so. Those that learn as they go were good for two years in the backtest, longer was not tried;
 *  those of a server before 0.26.0, which do not learn, made a fifth less at 3 to 6 months, two fifths less at 12. */
private const val OLD_MODELS = 120 * 86400.0
private const val OLD_LEARNERS = 730 * 86400.0

/** The average month of these, compounded. */
private fun average(months: List<Double>) = (Math.pow(months.fold(1.0) { a, m -> a * (1 + m / 100) }, 1.0 / months.size) - 1) * 100
private val MONTHS = listOf("Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec")

private fun shortGuard(e: JSONObject?) = e?.optJSONObject("settings")?.optBoolean("shortGuard") == true

/** The learned engine trades with it (a server from before it has no such setting: it does not). */
private fun learned(e: JSONObject?) = e?.optJSONObject("settings")?.optBoolean("learned") == true

/** Where the emergency stop acts, as a share of its high (0: off, or a server without one). */
private fun stopAt(e: JSONObject?) = e?.optJSONObject("settings")?.optDouble("stopAt", 0.0) ?: 0.0

/** Its learned engine decides before the full hour. A server before 0.30.0 does at the hour, and made less in the backtest. */
private fun early(e: JSONObject?) = e == null || e.optJSONObject("settings")?.optBoolean("early") == true

/** Behind a figure of the engine that decides before the full hour, when it is not the one that trades. */
private fun ofNew(e: JSONObject?) = if (early(e)) "" else " with ${ServerVersion.EARLY}"

/** The hour it decided for, or the daily close it decided on. */
private fun decided(asof: String) = if (asof.endsWith("UTC")) "for $asof" else "from the $asof close"

/** The highest volatility it can be set to now (0: a server before 0.29.0, with nothing above Max). */
private fun mostVol(e: JSONObject?) = e?.optJSONObject("settings")?.optDouble("mostVol", 0.0) ?: 0.0

/** The money it trades with, or is to. */
private fun tradingMoney(e: JSONObject?): Double = e?.optJSONObject("status")?.optDouble("trading", 0.0)?.takeIf { it > 0 } ?: e?.optJSONObject("settings")?.optDouble("budget", 1000.0) ?: 1000.0

private fun riskOf(e: JSONObject?): Risk? {
    val vol = e?.optJSONObject("settings")?.optDouble("targetVol", 0.40) ?: 0.40
    return RISKS.firstOrNull { abs(it.vol - vol) < 1e-6 }
}

/** The level it is at if [has] says so of it; otherwise Normal. */
private fun riskWith(e: JSONObject?, has: (Risk) -> Any?): Risk = riskOf(e)?.takeIf { has(it) != null } ?: RISKS[2]

/** "$200" for whole dollars, "$212.40" otherwise. */
private fun usd(v: Double): String = (if (v < 0) "-$" else "$") + abs(v).let { if (abs(it - Math.round(it)) < 0.005 && it >= 100) it.price(0) else it.price(2) }

/** A month's percent: one decimal, two when it is tiny. */
private fun monthPct(v: Double) = v.pct(if (abs(v) < 0.1) 2 else 1)

/** "+$3.20" / "-$1.05". */
private fun signedUsd(v: Double): String = (if (v < 0) "-$" else "+$") + abs(v).price(2)

/**
 * The Strategy tab: the app's one strategy on a budget of its own. A learned engine forecasts a few hundred of Bybit's
 * USDT perpetuals every hour and holds the strong ones long and the weak ones short; a daily book of momentum and trend
 * has a fifth of the say, or trades alone. Its money, results by month, risk level, switches, positions, a preview of
 * today's picks, what the backtest showed and its log.
 */
@Composable
fun StrategyScreen(state: AppState, beforeTrading: (() -> Unit) -> Unit = { it() }, status: suspend () -> JSONObject = { Repo.call("strategyStatus") },
    onOpenChart: (String) -> Unit = {}) {
    var e by remember { mutableStateOf<JSONObject?>(null) }
    val remoteStatus by com.candlewick.app.core.RemoteLink.status.collectAsState()
    val serverVersion = remoteStatus.version
    val oldServer = Repo.remote && ServerVersion.older(serverVersion, ServerVersion.STRATEGY)
    LaunchedEffect(oldServer) {
        while (!oldServer) {
            val r = status()
            if (!r.has("error")) e = r
            delay(1500)
        }
    }
    val listState = rememberSavedListState("strategy.scroll")
    var allHeld by rememberSaved("strategy.allHeld", false)
    var allPicks by rememberSaved("strategy.allPicks", false)
    LazyColumn(Modifier.fillMaxSize().background(Palette.Bg).testTag("strategyScreen"), state = listState,
        contentPadding = PaddingValues(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
        item(key = "header") {
            Text("Strategy", style = MaterialTheme.typography.titleLarge)
            Text("Long the strongest coins, short the weakest, across Bybit's USDT perpetuals. Rebalanced " +
                (if (e == null || learned(e)) "every hour." else "once a day at 01:00 UTC."),
                color = Palette.Dim, style = MaterialTheme.typography.bodyMedium)
        }
        if (oldServer) {
            item(key = "oldServer") { OldServerPanel(state, serverVersion) }
            return@LazyColumn
        }
        if (state.oldPositions.isNotEmpty()) item(key = "oldPositions") { OldPositionsPanel(state) }
        if (trouble(e).isNotEmpty()) item(key = "trouble") { TroublePanel(trouble(e), e?.optJSONObject("status")?.optDouble("troubleSince", 0.0) ?: 0.0) }
        item(key = "status") { StatusPanel(e, state, beforeTrading) }
        e?.let { cur ->
            val months = cur.optJSONObject("status")?.optJSONArray("months").objects()
            if (months.isNotEmpty()) item(key = "months") { MonthsPanel(cur.getJSONObject("status"), months) }
            cur.optJSONObject("status")?.optJSONObject("costs")?.takeIf { it.optDouble("value", 0.0) > 0 }?.let { item(key = "costs") { CostsPanel(it) } }
            item(key = "risk") { RiskPanel(cur, serverVersion) }
            // A server from before the hourly engine is asked to update by the next panel already.
            if (!Repo.remote || !ServerVersion.older(serverVersion, ServerVersion.HOURLY)) item(key = "safety") {
                if (cur.optJSONObject("settings")?.has("stopAt") == true) SafetyPanel(cur)
                else Panel(Modifier.testTag("strategySafety")) {
                    Text("Safety", style = MaterialTheme.typography.titleMedium)
                    Text("The hedge guard and the emergency stop need ${ServerVersion.SAFEGUARDS} on your VPS. Until then it trades without them.",
                        color = Palette.Warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
                    com.candlewick.app.ui.settings.UpdateServer(serverVersion)
                }
            }
            item(key = "learned") {
                if (Repo.remote && ServerVersion.older(serverVersion, ServerVersion.HOURLY)) Panel {
                    Text("Your VPS still trades the version before this one: the engine that trades every hour needs ${ServerVersion.HOURLY} there. " +
                        "The figures here are the new version's.", color = Palette.Warn, style = MaterialTheme.typography.bodySmall)
                    com.candlewick.app.ui.settings.UpdateServer(serverVersion)
                } else LearnedPanel(cur)
            }
            if (!learned(cur)) item(key = "guard") { GuardPanel(cur) }
            if (!Repo.remote || !ServerVersion.older(serverVersion, ServerVersion.HOURLY)) item(key = "stake") { StakePanel(cur, state, serverVersion) }
            item(key = "lock") { LockPanel(cur, state) }
            val advice = keyAdvice(state.account.key, Repo.vps?.host, System.currentTimeMillis() / 1000.0)
            if (state.env == TradeEnv.Live && advice != null) item(key = "key") { KeyPanel(advice) }
        }
        item(key = "measured") { MeasuredPanel(e) }
        val st = e?.optJSONObject("status")
        val holdings = e?.optJSONArray("holdings").objects().sortedByDescending { abs(it.optDouble("usdt")) }
        if (holdings.isNotEmpty()) {
            item(key = "holdTitle") {
                SectionTitle("Its positions" + (st?.optString("asof")?.takeIf { it.isNotEmpty() }?.let { " · targets ${decided(it)}" } ?: ""))
            }
            val all = allHeld || holdings.size <= FEW + 3
            for ((n, part) in (if (all) holdings else holdings.take(FEW)).chunked(PART).withIndex()) item(key = if (n == 0) "holdings" else "holdings$n") {
                Panel(padding = 12.dp) {
                    for ((k, h) in part.withIndex()) {
                        if (k > 0) Spacer(Modifier.height(2.dp))
                        HoldingRow(h) { onOpenChart(h.optString("symbol")) }
                    }
                }
            }
            item(key = "holdMore") {
                if (holdings.size > FEW + 3) ShowAll(allHeld, holdings.size, Modifier.testTag("allHeld")) { allHeld = !allHeld }
                Text("Tap a position for its daily chart.", color = Palette.Faint, style = MaterialTheme.typography.labelSmall)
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
                SectionTitle("Today's picks" + (preview.optString("asof").takeIf { it.isNotEmpty() }?.let { " · ${decided(it)}" } ?: ""))
                if (preview.optString("error").isNotEmpty())
                    Text(preview.optString("error"), color = Palette.Down, style = MaterialTheme.typography.bodySmall)
                else Text("From ${preview.optInt("eligible")} of ${preview.optInt("universe")} coins · positions worth " +
                    "${preview.optDouble("gross").fixed(2)}x of ${usd(preview.optDouble("money"))}" +
                    (preview.optJSONArray("skipped")?.length()?.takeIf { it > 0 }?.let { " · $it skipped (smallest order too big for this money)" } ?: ""),
                    color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
            }
            if (rows.isNotEmpty()) {
                val all = allPicks || rows.size <= FEW + 3
                for ((n, part) in (if (all) rows else rows.take(FEW)).chunked(PART).withIndex()) item(key = if (n == 0) "previewRows" else "previewRows$n") {
                    Panel(padding = 12.dp) {
                        for ((k, r) in part.withIndex()) {
                            if (k > 0) Spacer(Modifier.height(2.dp))
                            PickRow(r)
                        }
                    }
                }
                item(key = "previewMore") {
                    if (rows.size > FEW + 3) ShowAll(allPicks, rows.size, Modifier.testTag("allPicks")) { allPicks = !allPicks }
                    Text("What it would hold now; nothing was traded.", color = Palette.Faint, style = MaterialTheme.typography.labelSmall)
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

/** Of a long list the biggest are shown until all are asked for, then so many in each panel. */
private const val FEW = 12
private const val PART = 25

@Composable
private fun ShowAll(open: Boolean, all: Int, modifier: Modifier = Modifier, onClick: () -> Unit) =
    Text(if (open) "Show the biggest $FEW" else "Show all $all", color = Palette.Accent, style = MaterialTheme.typography.bodySmall,
        modifier = modifier.fillMaxWidth().clickable(onClick = onClick).padding(vertical = 8.dp))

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

/** What keeps it from trading or from looking after its positions ("": nothing). */
private fun trouble(e: JSONObject?) = if (e?.optBoolean("running") == true) e.optJSONObject("status")?.optString("trouble").orEmpty() else ""

/** The phone has rung for it. */
@Composable
private fun TroublePanel(text: String, since: Double) {
    Panel(Modifier.testTag("strategyTrouble")) {
        Text("It needs you", style = MaterialTheme.typography.titleMedium, color = Palette.Down)
        Text(text.replaceFirstChar { it.uppercase() } + "." + (if (since > 0) " Since ${since.time("d MMM, HH:mm")}." else ""),
            style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
    }
}

/** What to do about the API key; null: nothing. */
internal class KeyAdvice(val text: String, val soon: Boolean)

internal fun keyAdvice(key: ApiKey, vps: String?, now: Double): KeyAdvice? {
    if (!key.known) return null
    val days = (key.expires - now) / 86400
    val ends = key.expires > 0 && days < 14
    val address = vps?.takeIf { Regex("[0-9.]+").matches(it) }?.let { ", $it" } ?: ""
    val tie = "tie it to your VPS's IP address$address: then nobody else can use it, and it does not end."
    return when {
        ends -> KeyAdvice((if (days < 0) "It has ended" else "It ends on ${key.expires.time("d MMM yyyy")}") + ": without it the strategy can neither trade nor close " +
            "anything. Renew it on Bybit, under API" + (if (vps != null && !key.tied) ", and $tie" else "."), true)
        vps != null && !key.tied -> KeyAdvice("It works from anywhere" + (if (key.expires > 0) " and ends on ${key.expires.time("d MMM yyyy")}" else "") +
            ". On Bybit, under API, $tie", false)
        else -> null
    }
}

@Composable
private fun KeyPanel(advice: KeyAdvice) {
    Panel(Modifier.testTag("strategyKey")) {
        Text("Your Bybit API key", style = MaterialTheme.typography.titleMedium)
        Text(advice.text, color = if (advice.soon) Palette.Warn else Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
    }
}

/** What its orders cost, fees and worse prices together, next to what the backtest counted with. */
@Composable
private fun CostsPanel(c: JSONObject) {
    val value = c.optDouble("value")
    val cost = c.optDouble("cost", 0.0)
    val tested = c.optDouble("tested", 0.0)
    val more = cost - tested * value
    fun cents(share: Double) = (share * 1e4).fixed(1) + "¢"
    Panel(Modifier.testTag("strategyCosts")) {
        Text("What its orders cost", style = MaterialTheme.typography.titleMedium)
        Row(Modifier.padding(top = 10.dp)) {
            Stat("Per $100 traded", cents(cost / value), Modifier.weight(1.1f), color = if (cost > 1.5 * tested * value) Palette.Warn else Palette.Text)
            Stat("In the backtest", cents(tested), Modifier.weight(1f))
            Stat("Limit orders", "${(c.optDouble("waited", 0.0) / value * 100).fixed(0)}%", Modifier.weight(0.9f))
        }
        Text("The last ${c.optInt("days", 30)} days: ${usd(cost)} on ${usd(value)} traded, fees and worse prices together. That is ${usd(abs(more))} " +
            (if (more > 0) "more" else "less") + " than the backtest counted. In Bybit's own trades of 2025 and 2026 such orders cost some 1.2¢ more than that.", color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
    }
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
    val stopped = st?.optJSONObject("stopped")?.takeIf { it.optDouble("at", 0.0) > 0 }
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
                trouble(e).isNotEmpty() -> Pill("NEEDS YOU", Palette.Down, filled = true)
                running -> Pill("RUNNING", Palette.Up, filled = true)
                held > 0 -> Pill("PAUSED · $held OPEN", Palette.Warn)
                stopped != null -> Pill("EMERGENCY STOP", Palette.Down, filled = true)
                else -> Pill("STOPPED", Palette.Dim)
            }
            Spacer(Modifier.width(8.dp))
            EnvBadge(state.env)
        }
        if (stopped != null) {
            val was = stopped.optDouble("value")
            val high = stopped.optDouble("high")
            Text("Emergency stop on ${stopped.optDouble("at").time("d MMM, HH:mm")}: its money was ${usd(was)}, " +
                "${((1 - was / high) * 100).fixed(0)}% below its high of ${usd(high)}. " +
                (if (closing) "It closes everything now." else "It stays off until you start it, and then measures from what it has."),
                color = Palette.Down, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp).testTag("emergencyStopped"))
        } else if (running) Text(if (Repo.remote) "Keeps running on your VPS, whatever this phone does, until you stop it."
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
            if (budgetOk && budget!! < 500) Text((if (budget >= 55) "" else "Under ${usd(55.0)} it cannot sell any coin short" +
                    (if (learned(e)) ", so it holds next to nothing: use more. " else ": use more. ")) +
                "Small budgets follow the strategy less closely: many coins' smallest order is too big. " +
                (if (learned(e)) riskWith(e) { it.small }.let { r -> "At ${r.label} risk \$100 made about ${r.small!!.month100}% a month in the backtest${ofNew(e)} and lost " +
                    "${r.small.day100}% in one day, \$200 made ${r.small.month200}%, \$1,000 ${r.small.month1000}%." }
                else "At Normal risk \$200 made about 5% a month in the backtest, no less than \$2,000."),
                color = if (budget < 55) Palette.Warn else Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp).testTag("smallBudget"))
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
        val tested = risk.tested(e)
        ConfirmDialog("Start the strategy?",
            "It trades ${usd(budget!!)} of your ${state.env.label} account: now, then every " +
                (if (learned(e)) "hour" else "day at 01:00 UTC") + ", long and short, with limit orders; what they have not " +
                "filled after 15 minutes goes at market. At most ${risk.most(e)} its money is in positions, which have no stops" +
                (if (!learned(e) && shortGuard(e)) "; the short guard looks once an hour" else "") +
                (if (stopAt(e) > 0) ". If its money stays ${(stopAt(e) * 100).fixed(0)}% below its high, everything is closed. " else ". ") + "At ${risk.label} risk it lost " +
                "${tested.day}% on its worst day in the backtest, and ${tested.down(0.0)}; it can lose more than that. " +
                (if (learned(e) && budget < 300) riskWith(e) { it.small }.let { "Small accounts swing more: at ${it.label} risk one of \$100 lost ${it.small!!.day100}% in a day, " +
                    "one of \$200 ${it.small.day200}%. " } else "") + "It runs " +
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
        ConfirmDialog("Pause the strategy?", "It stops at once and its positions stay open, with no stops, no safeguards and no rebalance, " +
            "until you start it again or close them here.", "Pause", { Repo.send("strategyPause") }, { confirmPause = false }, color = Palette.Down)
    }
    if (confirmClose) {
        ConfirmDialog("Close its positions?", "The $held positions it holds are closed with market orders and it stays off.",
            "Close them", { Repo.send("strategyStop") }, { confirmClose = false }, color = Palette.Down)
    }
}

/** How much it risks: the yearly volatility its positions are sized to. */
@Composable
private fun RiskPanel(e: JSONObject, serverVersion: String) {
    val now = riskOf(e)
    var ask by remember { mutableStateOf<Risk?>(null) }
    fun use(r: Risk) = Repo.send("strategySettings", "targetVol" to r.vol)
    Panel(Modifier.testTag("strategyRisk")) {
        Text("Risk", style = MaterialTheme.typography.titleMedium)
        FlowRow(Modifier.padding(top = 10.dp), horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            for (r in RISKS) if (!r.extreme || r.vol < mostVol(e) + 1e-6) Chip(r.label, r === now, { if (r.high && r !== now) ask = r else use(r) },
                Modifier.testTag("risk${r.label}"), color = if (r.extreme) Palette.Down else if (r.high) Palette.Warn else Palette.Accent)
        }
        val tested = now?.tested(e)
        if (now != null && tested != null) Text("Backtest 2025-2026: ${tested.month.fixed(1)}% a month on average, worst month ${tested.worst}, " +
            "worst day -${tested.day}%. Follows at the next rebalance.", color = if (now.high) Palette.Warn else Palette.Dim, style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(top = 8.dp))
        else Text("Sized to ${((e.optJSONObject("settings")?.optDouble("targetVol") ?: 0.0) * 100).fixed(0)}% yearly volatility.",
            color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
        if (learned(e) && !early(e) && !ServerVersion.older(serverVersion, ServerVersion.HOURLY)) {
            Text("Update your VPS to ${ServerVersion.EARLY}: it then trades just before each full hour, not after it." +
                (if (now != null) " At ${now.label} that made ${now.learned.month.fixed(1)}% a month on average." else "") +
                (if (mostVol(e) <= 0) " It also brings Extreme, above Max." else ""), color = Palette.Warn,
                style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp).testTag("riskOldServer"))
            // On an even older one the panels below ask for the update already.
            if (e.optJSONObject("settings")?.has("stakeOut") == true) com.candlewick.app.ui.settings.UpdateServer(serverVersion)
        }
    }
    ask?.let { r ->
        val t = r.tested(e)
        ConfirmDialog("Use ${r.label} risk?", (if (r.extreme) "Half again the risk of Max, still at most ${r.most(e)} its money. "
            else "The same coins in bigger positions, up to ${r.most(e)} its money. ") + "In the backtest it made ${t.month.fixed(1)}% a month on average, but lost " +
            "${t.day}% in one day, and ${t.down(stopAt(e))}. " + (if (early(e) && learned(e) && tradingMoney(e) < 300) r.small?.down(stopAt(e)).orEmpty() else "") +
            "Live can be worse.",
            "Use ${r.label}", { use(r) }, { ask = null }, color = if (r.extreme) Palette.Down else Palette.Warn)
    }
}

private val STOPS = listOf("Off" to 0.0, "30%" to 0.3, "40%" to 0.4, "50%" to 0.5)

/** The hedge guard and the emergency stop (strategy/SAFEGUARDS.md), and when they acted. */
@Composable
private fun SafetyPanel(e: JSONObject) {
    val set = e.optJSONObject("settings")
    val st = e.optJSONObject("status")
    val guard = set?.optBoolean("hedgeGuard") == true
    val at = stopAt(e)
    Panel(Modifier.testTag("strategySafety")) {
        Text("Safety", style = MaterialTheme.typography.titleMedium)
        SwitchRow("Hedge guard", guard, { Repo.send("strategySettings", "hedgeGuard" to it) },
            "In a crash Bybit may close winning shorts by force. The same share of the longs then goes too, within seconds, so that they do not fall alone.",
            Modifier.testTag("hedgeSwitch"))
        val h = st?.optJSONObject("hedge")
        if (h != null && h.optInt("times") > 0) {
            val (forced, other) = if (h.optBoolean("shorts", true)) "shorts" to "longs" else "longs" to "shorts"
            Text("It acted on ${h.optDouble("at").time("d MMM, HH:mm")}: Bybit closed ${(h.optDouble("share") * 100).fixed(0)}% of its $forced, " +
                "it closed ${usd(h.optDouble("cut"))} of its $other.", color = Palette.Warn, style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.padding(bottom = 4.dp).testTag("hedgeActed"))
        }
        Spacer(Modifier.height(8.dp))
        Text("Emergency stop", style = MaterialTheme.typography.bodyLarge)
        Text("Closes everything and stops when its money stays this far below its high for five minutes.", color = Palette.Dim,
            style = MaterialTheme.typography.bodySmall)
        Row(Modifier.padding(top = 8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            for ((label, v) in STOPS) Chip(label, abs(at - v) < 1e-9, { Repo.send("strategySettings", "stopAt" to v) },
                Modifier.testTag("stop${label.removeSuffix("%")}"))
        }
        val line = st?.optDouble("stopLine", 0.0) ?: 0.0
        Text(when {
            at <= 0 -> "Off: it trades on, whatever it loses."
            line > 0 -> "Acts at ${usd(line)}."
            else -> "On, ${(at * 100).fixed(0)}% below its high."
        }, color = if (at > 0) Palette.Text else Palette.Warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp).testTag("stopLine"))
        Text("They make a total loss less likely, not impossible: a crash can be faster than any order.", color = Palette.Faint,
            style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
    }
}

/** The learned engine with the daily book, or the daily book alone. */
@Composable
private fun LearnedPanel(e: JSONObject) {
    val on = learned(e)
    val risk = riskOf(e) ?: RISKS[2]
    val to = e.optDouble("learnedTo", 0.0)
    val learns = e.optBoolean("learns", false)
    val old = to > 0 && System.currentTimeMillis() / 1000.0 - to > if (learns) OLD_LEARNERS else OLD_MODELS
    Panel(Modifier.testTag("strategyLearned")) {
        SwitchRow("Learned engine", on, { Repo.send("strategySettings", "learned" to it) },
            "Models that learned from the past of every coin forecast the next hours of a few hundred coins, every hour.",
            Modifier.testTag("learnedSwitch"))
        Text("Backtest at ${risk.label} risk: ${risk.engine(e).month.fixed(1)}% a month on average with it, ${risk.daily.of(shortGuard(e)).month.fixed(1)}% " +
            "without. Off, it rebalances once a day at 01:00 UTC." + (if (to > 0) " It learned from prices up to ${to.time("d MMM yyyy")}" + (if (learns) " and learns on from what every coin does since." else ".") else ""),
            color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
        if (old) Text(if (learns) "That is over two years ago. How well it does after so long was not tested: look for a newer version of the app."
            else "That is over four months ago, and your VPS does not learn from what came since: in the backtest that cost a fifth of the profit after " +
                "3 to 6 months, two fifths after 12. Update the server.", color = Palette.Warn,
            style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
        val note = e.optJSONObject("status")?.optString("note").orEmpty()
        if (on && note.isNotEmpty()) Text(if (note.startsWith("open interest used")) "Bybit's open interest looks like what it learned from: used."
            else "Bybit's open interest does not look like what it learned from: it does without.", color = Palette.Dim,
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

/** A label and its figures, each coloured by whether it is a gain. */
@Composable
private fun MonthRow(label: String, vararg figures: Pair<String, Double>) {
    Row(Modifier.fillMaxWidth().padding(vertical = 3.dp)) {
        Text(label, color = Palette.Dim, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1.2f))
        for ((text, v) in figures) Text(text, color = Palette.change(v), style = MaterialTheme.typography.bodyMedium.merge(Numbers),
            textAlign = TextAlign.End, modifier = Modifier.weight(1f))
    }
}

@Composable
private fun MonthHeader(label: String, columns: List<String>) {
    Row(Modifier.fillMaxWidth().padding(vertical = 3.dp)) {
        Text(label, color = Palette.Faint, style = MaterialTheme.typography.labelMedium, modifier = Modifier.weight(1.2f))
        for (t in columns) Text(t, color = Palette.Faint, style = MaterialTheme.typography.labelMedium, textAlign = TextAlign.End,
            modifier = Modifier.weight(1f))
    }
}

/** The daily book's short guard: a short that jumps is closed at the next full hour and stays out until the daily rebalance. */
@Composable
private fun GuardPanel(e: JSONObject) {
    val on = shortGuard(e)
    val risk = riskOf(e) ?: RISKS[2]
    val t = risk.daily
    Panel(Modifier.testTag("strategyGuard")) {
        SwitchRow("Short guard", on, { Repo.send("strategySettings", "shortGuard" to it) },
            "Every hour, closes a short that rose more than twice its normal daily move. It stays out until the next daily rebalance.",
            Modifier.testTag("guardSwitch"))
        Text("Backtest at ${risk.label} risk: worst month ${t.guard.worst} instead of ${t.plain.worst}, average " +
            "${t.guard.month.fixed(1)}% a month instead of ${t.plain.month.fixed(1)}%. The smaller losses are the point: the extra profit came " +
            "from a few days and may be luck.", color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
        val cut = e.optJSONObject("status")?.optJSONObject("cut")
        if (on && cut != null && cut.length() > 0) Text("Closed since the last daily rebalance: " + cut.keys().asSequence().joinToString(),
            color = Palette.Warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
    }
}

/** What you put in goes out once its trading money has doubled; it goes on with what it made. */
@Composable
private fun StakePanel(e: JSONObject, state: AppState, serverVersion: String) {
    val set = e.optJSONObject("settings")
    val st = e.optJSONObject("status")
    val funding = state.env == TradeEnv.Live || state.env == TradeEnv.Testnet
    Panel(Modifier.testTag("strategyStake")) {
        if (set?.has("stakeOut") != true) {
            Text("Take my stake out", style = MaterialTheme.typography.titleMedium)
            Text("Needs ${ServerVersion.STAKE} on your VPS.", color = Palette.Warn, style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.padding(top = 4.dp))
            com.candlewick.app.ui.settings.UpdateServer(serverVersion)
            return@Panel
        }
        val on = set.optBoolean("stakeOut")
        SwitchRow("Take my stake out", on, { Repo.send("strategySettings", "stakeOut" to it) },
            "Once its trading money has doubled, what you put in " + (if (funding) "moves to your Funding wallet" else "is set aside") +
                " and is never traded again. It goes on with what it made.", Modifier.testTag("stakeSwitch"))
        val budget = set.optDouble("budget", 1000.0)
        val locked = st?.optDouble("locked", 0.0) ?: 0.0
        val stake = st?.optDouble("stake", 0.0) ?: 0.0
        val here = funding && (st?.optDouble("lockedOut", 0.0) ?: 0.0) < minOf(stake, locked) - 0.01
        val from = st?.optDouble("stakeFrom", 0.0)?.takeIf { it > 0 } ?: budget
        val text = when {
            stake > 0 && budget - locked < 1 -> "Your ${usd(stake)} went out on ${st!!.optDouble("stakeAt").time("d MMM yyyy")}: from here on only profit is at risk."
            budget - locked < 1 -> "As much as you put in is set aside already."
            on -> "Goes out at ${usd(2 * from)}" + (if (st != null) "; it trades with ${usd(st.optDouble("trading", st.optDouble("value")))} now." else ".")
            else -> "Off: what you put in stays at risk."
        }
        Text(text, color = if (on || stake > 0) Palette.Text else Palette.Warn, style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(top = 4.dp).testTag("stakeState"))
        val key = state.account.key
        if (here || (on && funding && key.known && !key.transfers)) Text((if (here) "It is still in the trading account: move ${usd(minOf(stake, locked))} " +
            "to Funding in the Bybit app (Assets, Transfer), or allow" else "Allow") + " your API key to do it: on Bybit, under API, Account Transfer.",
            color = Palette.Warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp).testTag("stakeHint"))
    }
}

/**
 * Profit lock: once a day new profit can be set aside, never to be traded again, so a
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
    val guard = !engine && shortGuard(e)
    // Normal, or the level it is at when its months are known.
    val risk = if (engine) riskWith(e) { it.months } else RISKS[2]
    val b = if (engine) risk.months!! else DAILY_ONLY
    val t = if (engine) listOf(risk.learned) else listOf(risk.daily.plain, risk.daily.guard)
    val at = if (guard) 1 else 0
    val shown = b.columns[at].second
    Panel(Modifier.testTag("strategyMeasured")) {
        Row(Modifier.fillMaxWidth().clickable { open = !open }, verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text("What the backtest showed", style = MaterialTheme.typography.titleMedium)
                Text("${risk.label} risk${if (guard) " with the short guard" else ""}${if (engine) ofNew(e) else ""}, Jan 2025 - Nov 2026, after costs · " +
                    "${t[at].month.fixed(1)}% a month on average" + (if (engine) ", ${average(shown.takeLast(6)).fixed(0)}% in the last six" else "") +
                    " · worst month ${t[at].worst}", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
            }
            Icon(if (open) Icons.Rounded.ExpandLess else Icons.Rounded.ExpandMore, null, tint = Palette.Dim)
        }
        AnimatedVisibility(open) {
            Column(Modifier.padding(top = 8.dp)) {
                MonthBars(shown, Modifier.fillMaxWidth().height(130.dp))
                Row(Modifier.padding(top = 4.dp, bottom = 8.dp)) {
                    Text("Jan 2025", color = Palette.Faint, style = MaterialTheme.typography.labelSmall, modifier = Modifier.weight(1f))
                    Text("each month" + if (engine) "" else if (guard) ", with the short guard" else ", without the guard", color = Palette.Faint,
                        style = MaterialTheme.typography.labelSmall)
                    Text("Nov 2026", color = Palette.Faint, style = MaterialTheme.typography.labelSmall, textAlign = TextAlign.End,
                        modifier = Modifier.weight(1f))
                }
                if (!engine) MonthHeader("", b.columns.map { it.first })
                @Composable
                fun row(label: String, digits: Int = 1, of: (List<Double>, Tested) -> Double) =
                    MonthRow(label, *b.columns.indices.map { i -> of(b.columns[i].second, t[i]).let { it.pct(digits) to it } }.toTypedArray())
                row("Average month") { _, x -> x.month }
                row("In 2025") { m, _ -> average(m.take(12)) }
                row("In 2026") { m, _ -> average(m.drop(12)) }
                row("Jun - Nov 2026") { m, _ -> average(m.takeLast(6)) }
                row("Best month") { m, _ -> m.max() }
                row("Worst month") { m, _ -> m.min() }
                row("Worst day", 0) { _, x -> -x.day.toDouble() }
                row("Fall from a high", 0) { _, x -> -x.fall.toDouble() }
                MonthRow("Months won", *b.columns.map { (_, m) -> "${m.count { it > 0 }} of ${m.size}" to 0.0 }.toTypedArray())
                Spacer(Modifier.height(8.dp))
                for ((label, value) in b.also) KeyValue(label, value)
                Spacer(Modifier.height(8.dp))
                MonthHeader("Month", b.columns.map { it.first })
                for (i in shown.indices.reversed()) MonthRow("${MONTHS[i % 12]} ${2025 + i / 12}", *b.columns.map { (_, m) -> m[i].pct(1) to m[i] }.toTypedArray())
                Text("Not a promise. The prices are Binance's history standing in for Bybit's, with Bybit's fees, slippage and funding. A limit order " +
                    "counts as filled only when the price went past it. " +
                    (if (engine) "It learned as it went, only from what was known before, but it is the best of some twenty ideas tried, so part of its lead may be luck. " +
                        "It also made less every year: expect less. "
                    else "2025-2026 was not used to tune it, but earlier versions had been looked at on it, so expect less. August 2026 made most of " +
                        "2026's profit, and some months lose. ") + "Start on Paper or Bybit Demo.", color = Palette.Faint,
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
        val worst = measurer.measure(rounded(values.min()), label)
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
