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
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.ExpandLess
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.SmartToy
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
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.candlewick.app.core.AppState
import com.candlewick.app.core.Repo
import com.candlewick.app.core.TIMEFRAMES
import com.candlewick.app.core.TradeEnv
import com.candlewick.app.core.compact
import com.candlewick.app.core.fixed
import com.candlewick.app.core.objects
import com.candlewick.app.core.pct
import com.candlewick.app.core.price
import com.candlewick.app.core.signed
import com.candlewick.app.core.strings
import com.candlewick.app.core.time
import com.candlewick.app.ui.components.BigButton
import com.candlewick.app.ui.components.Chip
import com.candlewick.app.ui.components.ConfirmDialog
import com.candlewick.app.ui.components.EmptyState
import com.candlewick.app.ui.components.EnvBadge
import com.candlewick.app.ui.components.GhostButton
import com.candlewick.app.ui.components.CAP_STEPS
import com.candlewick.app.ui.components.Panel
import com.candlewick.app.ui.components.PctStepper
import com.candlewick.app.ui.components.pctStep
import com.candlewick.app.ui.components.RISK_STEPS
import com.candlewick.app.ui.components.RiskWarning
import com.candlewick.app.ui.components.Pill
import com.candlewick.app.ui.components.SectionTitle
import com.candlewick.app.ui.components.Segmented
import com.candlewick.app.ui.components.Stat
import com.candlewick.app.ui.components.Stepper
import com.candlewick.app.ui.components.SwitchRow
import com.candlewick.app.ui.theme.Palette
import kotlinx.coroutines.delay
import org.json.JSONObject

private val MODES = listOf("rules", "ai-check", "ai")
private val MODE_LABEL = mapOf("rules" to "Rules", "ai-check" to "Rules + AI", "ai" to "AI decides")
private val MODE_HELP = mapOf(
    "rules" to "Each pair's backtested rules decide every trade. No AI while trading.",
    "ai-check" to "The rules find the trades; the AI looks at each signal with the chart and the news and may skip or shrink it.",
    "ai" to "The AI decides on every bar close for every pair, guided by its backtested rules and the news.",
)

/** What the Auto Trader trades: one rule on every big coin, or the pairs a scan picks out of the trend rules or out of everything. */
private val WHAT = listOf("every", "trend", "all")
private val WHAT_LABEL = mapOf("every" to "Every big coin", "trend" to "Trend scan", "all" to "Full scan")
private val WHAT_HELP = mapOf(
    "every" to "One rule on each of the most traded coins, on 4h candles: in when the price closes through its 20-bar high or low average " +
        "(the Gann HiLo) on the far side of the Ichimoku cloud, out when it turns back, stop 2.5 ATR away. Nothing is picked. Replayed on past " +
        "prices with this app's risk rules at 1% a trade, it made about 38% a year in 2020–23 and 26% a year in 2024–26, with a worst fall of " +
        "18%. About 1 trade in 3 wins, and the next years can be worse.",
    "trend" to "A scan keeps each pair's best trend rule (EMA crosses, Supertrend, Donchian and Turtle breakouts on 4h and daily candles) if it " +
        "passes every check. Replayed month by month, the 3 pairs it picked lost a little in 2024–26 (−0.05R a trade): the best of the past " +
        "did not stay the best.",
    "all" to "A scan keeps each pair's best strategy out of every strategy, bar type and chart call below, if it passes every check. In tests " +
        "this did not pay in the months after: the more is searched, the more of what looks best is luck.",
)

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun AutoScreen(state: AppState, onStart: () -> Unit, beforeTrading: (() -> Unit) -> Unit = { it() }) {
    var auto by remember { mutableStateOf<JSONObject?>(null) }
    val settings by Repo.settings.collectAsState()
    val remoteStatus by com.candlewick.app.core.RemoteLink.status.collectAsState()
    val oldServer = Repo.remote && com.candlewick.app.core.ServerVersion.older(remoteStatus.version,
        com.candlewick.app.core.ServerVersion.EVERY_COIN)
    var showSettings by com.candlewick.app.core.rememberSaved("auto.settings", false)
    var confirmStart by remember { mutableStateOf(false) }
    var confirmStop by remember { mutableStateOf(false) }
    var unpin by remember { mutableStateOf<String?>(null) }
    LaunchedEffect(Unit) {
        while (true) {
            auto = Repo.call("autoStatus")
            delay(1500)
        }
    }
    val a = settings?.optJSONObject("auto") ?: JSONObject()
    val limits = settings?.optJSONObject("limits") ?: JSONObject()
    fun setAuto(k: String, v: Any) = Repo.send("setSettings", "auto" to mapOf(k to v), reloadSettings = true)
    fun setLimit(k: String, v: Any) = Repo.send("setSettings", "limits" to mapOf(k to v), reloadSettings = true)
    val running = auto?.optBoolean("running") == true
    val st = auto?.optJSONObject("status")
    val scan = auto?.optJSONObject("scan")
    val aiOn = state.aiEnabled
    // A server before 0.21.0 knows only "Trend rules only", on or off.
    val what = a.optString("scanRules").ifEmpty { if (a.optBoolean("trendOnly", true)) "trend" else "all" }
    val every = what == "every"
    val coins = if (a.optString("symbols").isBlank()) "the ${a.optInt("universe", 20)} most traded coins" else "your list of coins"

    LazyColumn(Modifier.fillMaxSize().background(Palette.Bg), state = com.candlewick.app.core.rememberSavedListState("auto.scroll"),
        contentPadding = PaddingValues(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)) {
        item {
            Text("Auto Trader", style = MaterialTheme.typography.titleLarge)
            Text(if (every) "Trades one rule on every big coin for you." else
                "Scans the most liquid perpetuals, keeps strategies that beat luck, and trades them for you.",
                color = Palette.Dim, style = MaterialTheme.typography.bodyMedium)
        }
        item {
            Panel {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Pill(if (running) "RUNNING" else "STOPPED", if (running) Palette.Up else Palette.Dim, filled = running)
                    Spacer(Modifier.width(8.dp))
                    EnvBadge(state.env)
                    Spacer(Modifier.weight(1f))
                    Text(if (aiOn) MODE_LABEL[a.optString("mode", "rules")] ?: "" else "Rules (AI off)", color = Palette.Dim,
                        style = MaterialTheme.typography.labelLarge)
                }
                if (running) {
                    Text((if (auto?.optBoolean("scanning") != true) "Trades your strategies (no scanning)"
                        else if (every) "Trades $coins and your strategies" else "Finds pairs by scanning and trades your strategies"),
                        style = MaterialTheme.typography.bodyMedium, modifier = Modifier.padding(top = 8.dp))
                    Text((if (Repo.remote) "Keeps running on your VPS, whatever this phone does, until you press Stop."
                        else "Keeps running in the background, after the app closes or the phone restarts, until you press Stop.") +
                        (if (state.resumed) (if (Repo.remote) " Resumed after the server restarted." else " Resumed after the app restarted.") else ""),
                        color = Palette.Faint,
                        style = MaterialTheme.typography.bodySmall)
                }
                if (st != null) {
                    Text(st.optString("phase"), color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp),
                        maxLines = 2, overflow = TextOverflow.Ellipsis)
                    Spacer(Modifier.height(12.dp))
                    Row {
                        Stat("Equity", st.optDouble("equity").price(2), Modifier.weight(1.3f))
                        Stat("Today", "${st.optInt("tradesToday")} trades", Modifier.weight(1f))
                        Stat("Drawdown", st.optDouble("drawdownPct").pct(1, false), Modifier.weight(1f),
                            color = if (st.optDouble("drawdownPct") > 5) Palette.Warn else Palette.Text)
                    }
                    if (st.optBoolean("drawdownStop") || st.optBoolean("haltedToday")) {
                        Spacer(Modifier.height(8.dp))
                        Text(if (st.optBoolean("drawdownStop")) "Drawdown stop reached: no new trades until you reset the high-water mark."
                            else "Daily loss limit reached: no new trades until 00:00 UTC.", color = Palette.Warn, style = MaterialTheme.typography.bodySmall)
                        if (st.optBoolean("drawdownStop")) GhostButton("Reset high-water mark", { Repo.send("autoResetHwm") }, Modifier.padding(top = 6.dp))
                    }
                }
                Spacer(Modifier.height(14.dp))
                if (running) {
                    BigButton("Stop trading", { confirmStop = true }, Modifier.fillMaxWidth(), color = Palette.Down, icon = Icons.Rounded.Stop)
                    if (auto?.optBoolean("scanning") == true) {
                        Spacer(Modifier.height(8.dp))
                        GhostButton(if (every) "Look the coins up now" else "Rescan now", { Repo.send("autoRescan") }, Modifier.fillMaxWidth())
                    }
                } else {
                    BigButton("Start trading", { confirmStart = true }, Modifier.fillMaxWidth(), color = Palette.Up, icon = Icons.Rounded.PlayArrow)
                    Spacer(Modifier.height(8.dp))
                    if (auto?.optBoolean("scanBusy") == true) {
                        Text(auto?.optString("scanStatus") ?: "", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                        Spacer(Modifier.height(6.dp))
                        LinearProgressIndicator(progress = { (auto?.optDouble("scanProgress") ?: 0.0).toFloat() },
                            modifier = Modifier.fillMaxWidth().height(6.dp).clip(RoundedCornerShape(3.dp)), color = Palette.Accent, trackColor = Palette.Line)
                        Spacer(Modifier.height(8.dp))
                        GhostButton(if (every) "Cancel" else "Cancel scan", { Repo.send("autoScanCancel") }, Modifier.fillMaxWidth())
                    } else {
                        GhostButton(if (every) "Show the coins (no trading)" else "Scan now (no trading)", { Repo.send("autoScan") }, Modifier.fillMaxWidth())
                    }
                }
            }
        }

        // ---- risk setup: every risk setting from one mode and the balance
        item(key = "riskSetup") { RiskSetupPanel(state) }

        // ---- settings
        item {
            Panel {
                Row(Modifier.fillMaxWidth().clickable { showSettings = !showSettings }, verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text("How it trades", style = MaterialTheme.typography.titleMedium)
                        val bars = listOfNotNull("candles", "Heikin-Ashi".takeIf { a.optBoolean("heikinAshi", true) },
                            "Renko".takeIf { a.optBoolean("renko", true) }, "volume candles".takeIf { a.optBoolean("volume", true) },
                            "pulse candles".takeIf { a.optBoolean("pulse", true) }, "Odds".takeIf { a.optBoolean("odds", true) },
                            "Compass".takeIf { a.optBoolean("compass", true) },
                            "Tide".takeIf { a.optBoolean("tide", true) }, "Proof".takeIf { a.optBoolean("proof", true) })
                        val tfs = if (a.optBoolean("allTimeframes", true)) (if (what == "trend") "4h + 1D" else "30m–12h")
                            else TIMEFRAMES.getOrElse(a.optInt("tf", 5)) { "1h" }
                        Text(if (!a.optBoolean("scanPairs", true)) "Your strategies only (no scanning)"
                            else if (every) "Gann HiLo with the cloud on $coins · 4h"
                            else "${a.optInt("pairs", 3)} pairs · $tfs · " + (if (what == "trend") "trend rules on candles" else bars.joinToString(", ")),
                            color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                    }
                    Icon(if (showSettings) Icons.Rounded.ExpandLess else Icons.Rounded.ExpandMore, null, tint = Palette.Dim)
                }
                AnimatedVisibility(showSettings) {
                    Column {
                        if (running) Text("Risk changes apply at once; the rest the next time you start it.", color = Palette.Warn,
                            style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
                        SwitchRow(if (every) "Trade the big coins" else "Find pairs by scanning", a.optBoolean("scanPairs", true), { setAuto("scanPairs", it) },
                            subtitle = "Off: trade only the strategies you started from the AI or the Lab")
                        if (aiOn) {
                            SectionTitle("Mode")
                            val mode = a.optString("mode", "rules")
                            Segmented(MODES, mode, { MODE_LABEL[it] ?: it }, { setAuto("mode", it) }, Modifier.fillMaxWidth(),
                                colorOf = { if (it == "rules") Palette.Accent else Palette.Violet })
                            Text(MODE_HELP[mode] ?: "", color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
                        }
                        SectionTitle("What it trades")
                        Segmented(WHAT, what, { WHAT_LABEL[it] ?: it }, {
                            Repo.send("setSettings", "auto" to mapOf("scanRules" to it, "trendOnly" to (it != "all")), reloadSettings = true)
                        }, Modifier.fillMaxWidth())
                        Text(WHAT_HELP[what] ?: "", color = if (every) Palette.Dim else Palette.Warn, style = MaterialTheme.typography.bodySmall,
                            modifier = Modifier.padding(top = 6.dp).testTag("whatNote"))
                        if (oldServer) {
                            Text("Your VPS runs ${remoteStatus.version}: it can only trade pairs a scan picks" +
                                (if (com.candlewick.app.core.ServerVersion.older(remoteStatus.version, com.candlewick.app.core.ServerVersion.TREND_RULES))
                                    ", out of every strategy," else "") + " until you update it to ${com.candlewick.app.core.ServerVersion.EVERY_COIN}.",
                                color = Palette.Warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
                            com.candlewick.app.ui.settings.UpdateServer(remoteStatus.version)
                        }
                        if (what == "all") {
                        SectionTitle("Bars to search")
                        Text("Each pair is tested on every kind of bar below; it trades on the one where its best strategy is.",
                            color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                        Spacer(Modifier.height(8.dp))
                        FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                            Chip("Candles", true, {})
                            Chip("Heikin-Ashi", a.optBoolean("heikinAshi", true), { setAuto("heikinAshi", !a.optBoolean("heikinAshi", true)) })
                            Chip("Renko", a.optBoolean("renko", true), { setAuto("renko", !a.optBoolean("renko", true)) })
                            Chip("Volume candles", a.optBoolean("volume", true), { setAuto("volume", !a.optBoolean("volume", true)) })
                            Chip("Pulse candles", a.optBoolean("pulse", true), { setAuto("pulse", !a.optBoolean("pulse", true)) })
                        }
                        Text("Volume candles: each closes once an average candle's volume (USDT) has traded. Pulse candles: each closes " +
                            "once the price has moved as much as 4 average candles. Quiet hours merge and busy hours stand alone. " +
                            "Orders always fill at real prices.", color = Palette.Faint,
                            style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
                        SectionTitle("Charts that make their own calls")
                        Text("Their calls are tried as strategies on every pair, timeframe and bar type too.",
                            color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                        Spacer(Modifier.height(8.dp))
                        FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                            Chip("Odds calls", a.optBoolean("odds", true), { setAuto("odds", !a.optBoolean("odds", true)) })
                            Chip("Compass calls", a.optBoolean("compass", true), { setAuto("compass", !a.optBoolean("compass", true)) })
                            Chip("Tide turns", a.optBoolean("tide", true), { setAuto("tide", !a.optBoolean("tide", true)) })
                            Chip("Proof signals", a.optBoolean("proof", true), { setAuto("proof", !a.optBoolean("proof", true)) })
                        }
                        Text("Odds: its calls, a target before a farther stop, SHORT only until LONG calls pay on that " +
                            "market (from 15m bars up). Compass: LONG while the trend over 4 to 30 days is clearly up, SHORT while it is clearly down where its " +
                            "short calls have paid on that market, out when the trend fades. Tide: its turns, " +
                            "followed, faded and the strong ones. Proof: its strong signals. Line, area and the other candle styles " +
                            "draw the same candles, so they are covered by Candles. To trade one chart on one pair, open it and " +
                            "tap Auto-trade above the chart.", color = Palette.Faint,
                            style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
                        }
                        if (every) {
                            SectionTitle("Coins")
                            Stepper("Coins to trade", a.optInt("universe", 20), 5..50, { setAuto("universe", it) },
                                subtitle = "The most traded of the last 30 days. 10 to 25 did about as well as 20 in the tests, 30 and more worse.")
                            Stepper("Look them up every", a.optDouble("rescanHours", 24.0).toInt(), 2..168, { setAuto("rescanHours", it.toDouble()) },
                                format = { "${it}h" })
                        } else {
                            SectionTitle("Timeframes")
                            SwitchRow(if (what == "trend") "Search 4h and 1D" else "Search 30m, 1h, 2h, 4h, 6h and 12h", a.optBoolean("allTimeframes", true),
                                { setAuto("allTimeframes", it) }, subtitle = "Each pair trades on its best timeframe")
                            if (!a.optBoolean("allTimeframes", true)) FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp),
                                verticalArrangement = Arrangement.spacedBy(6.dp)) {
                                for (i in 3..10) Chip(TIMEFRAMES[i], a.optInt("tf", 5) == i, { setAuto("tf", i) })
                            }
                            SectionTitle("Pairs")
                            if (riskSetupOn(settings)) LockedRow("Pairs to trade", a.optInt("pairs", 3).toString())
                            else Stepper("Pairs to trade", a.optInt("pairs", 3), 1..12, { setAuto("pairs", it) })
                            Stepper("Pairs to scan", a.optInt("universe", 20), 5..60, { setAuto("universe", it) }, subtitle = "The most traded USDT perpetuals")
                            Stepper("Rescan every", a.optDouble("rescanHours", 24.0).toInt(), 2..168, { setAuto("rescanHours", it.toDouble()) },
                                format = { "${it}h" })
                        }
                        SectionTitle("Risk")
                        if (riskSetupOn(settings)) {
                            RiskSetByNote(riskSetupMode(settings))
                            if (!every) {
                                LockedRow("Sizing", when (a.optInt("sizing", 0)) { 0 -> "1/4 Kelly"; 1 -> "1/2 Kelly"; else -> "full Kelly" })
                                LockedRow("Pairs at once", a.optInt("pairs", 3).toString())
                            }
                            LockedRow(if (every) "Risk per trade" else "Max risk per trade", pctStep(limits.optDouble("maxRiskPerTradePct", 1.0)))
                            LockedRow("Max leverage", "${limits.optInt("maxLeverage", 3)}x")
                            LockedRow("Open risk, all pairs / one side", pctStep(a.optDouble("maxTotalRiskPct", 3.0)) + " / " +
                                pctStep(a.optDouble("maxSameSideRiskPct", 2.0)))
                            LockedRow("Daily loss limit", pctStep(limits.optDouble("maxDailyLossPct", 3.0)))
                            LockedRow("Stop at drawdown", pctStep(a.optDouble("ddStop", 20.0)))
                        } else {
                        if (!every) {
                            Segmented(listOf(0, 1, 2), a.optInt("sizing", 0), { when (it) { 0 -> "Careful"; 1 -> "Balanced"; else -> "Bold" } },
                                { setAuto("sizing", it) }, Modifier.fillMaxWidth())
                            Text("Risk per trade = 1/4, 1/2 or full Kelly of the backtest, always capped below.", color = Palette.Dim,
                                style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
                        }
                        val maxRisk = limits.optDouble("maxRiskPerTradePct", 1.0)
                        PctStepper(if (every) "Risk per trade" else "Max risk per trade", maxRisk, RISK_STEPS, { setLimit("maxRiskPerTradePct", it) },
                            subtitle = "Loss at a trade's stop, % of equity")
                        if (maxRisk > 5) RiskWarning(maxRisk)
                        Stepper("Max leverage", limits.optInt("maxLeverage", 3), 1..100, { setLimit("maxLeverage", it) }, format = { "${it}x" })
                        val caps = a.optBoolean("capsOn", true)
                        SwitchRow("Caps", caps, { setAuto("capsOn", it) },
                            subtitle = if (caps) "Open risk and daily loss are capped" else "OFF: no cap on open risk, no daily loss limit")
                        if (caps) {
                            PctStepper("Open risk, all pairs", a.optDouble("maxTotalRiskPct", 3.0), CAP_STEPS, { setAuto("maxTotalRiskPct", it) })
                            PctStepper("Open risk, one side", a.optDouble("maxSameSideRiskPct", 2.0), CAP_STEPS, { setAuto("maxSameSideRiskPct", it) },
                                subtitle = "All longs (or all shorts) together")
                            PctStepper("Daily loss limit", limits.optDouble("maxDailyLossPct", 3.0), CAP_STEPS, { setLimit("maxDailyLossPct", it) },
                                subtitle = "No new trades until 00:00 UTC after losing this much")
                        } else {
                            Text("Caps are off: every signal is traded at its full risk, however many are open, and losing days do not stop it.",
                                color = Palette.Down, style = MaterialTheme.typography.bodySmall)
                        }
                        Stepper("Stop at drawdown", a.optDouble("ddStop", 20.0).toInt(), 5..60, { setAuto("ddStop", it.toDouble()) }, format = { "$it%" })
                        }
                        // Every coin was tested without dropping any after a bad run: the account's limits guard it, and there is no scan to review.
                        if (!every) SwitchRow("Watchdog", a.optBoolean("watchdog", true), { setAuto("watchdog", it) },
                            subtitle = "Pause a pair that does clearly worse than its backtest")
                        if (aiOn && !every) {
                            SectionTitle("AI (${state.aiName})")
                            SwitchRow("AI reviews the scan with the news", a.optBoolean("aiInScan", true), { setAuto("aiInScan", it) })
                            if (what == "all")  // with the trend rules, the AI reviews but designs nothing
                                Stepper("AI designs strategies for", a.optInt("tailorPairs", 6), 0..12, { setAuto("tailorPairs", it) },
                                    format = { if (it == 0) "off" else "$it pairs" })
                            SwitchRow("Use news headlines", a.optBoolean("useNews", true), { setAuto("useNews", it) })
                            if (!state.aiHasKey) Text("Add your AI key in Settings to use these; without it the scan runs on rules only.",
                                color = Palette.Warn, style = MaterialTheme.typography.bodySmall)
                        } else if (!aiOn) {
                            Text("AI is off (Settings): the rules decide every trade and scans run without the AI.", color = Palette.Dim,
                                style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 10.dp))
                        }
                    }
                }
            }
        }

        // ---- traded pairs
        val slots = st?.optJSONArray("slots").objects()
        val mine = slots.filter { it.optBoolean("pinned") && !it.optBoolean("watch") }
        val scanned = slots.filter { !it.optBoolean("pinned") && !it.optBoolean("watch") }
        if (mine.isNotEmpty()) {
            item { SectionTitle("Your strategies") }
            items(mine, key = { "m" + it.optString("symbol") }) { s -> SlotCard(s, onStop = { unpin = s.optString("symbol") }) }
        }
        val scanning = if (running) auto?.optBoolean("scanning") == true else a.optBoolean("scanPairs", true)
        if (mine.isEmpty() || scanned.isNotEmpty() || scanning)
            item { SectionTitle(if (every) "Coins" else if (mine.isEmpty()) "Pairs" else "Pairs from the scan") }
        if (scanned.isEmpty() && (mine.isEmpty() || scanning)) item {
            if (every) EmptyState(Icons.Rounded.SmartToy, "No coins yet",
                "Start it to trade $coins, or show them first. You can also auto-trade a strategy of your own from Ask AI or the Strategy Lab.")
            else EmptyState(Icons.Rounded.SmartToy, if (mine.isEmpty()) "No pairs yet" else "No scanned pairs",
                "Start it (or scan) to find the pairs worth trading, or auto-trade a strategy from Ask AI or the Strategy Lab. " +
                    "A scan takes a few minutes; with the AI, about ten.")
        }
        // Every coin: a card for each open trade, one line for each coin that waits for its next signal.
        val (cards, lines) = scanned.partition { !it.optBoolean("every") || it.optBoolean("open") || it.optBoolean("paused") }
        items(cards, key = { "s" + it.optString("symbol") }) { s -> SlotCard(s) }
        items(lines, key = { "s" + it.optString("symbol") }) { s -> SlotLine(s) }

        item(key = "oddsHint") {
            Text("The Odds trader, which trades the Odds chart's calls on many markets, runs on its own in the Odds tab.",
                color = Palette.Faint, style = MaterialTheme.typography.bodySmall)
        }

        // ---- last scan
        if (scan != null) {
            val pairs = scan.optJSONArray("pairs").objects()
            item {
                SectionTitle((if (scan.optBoolean("everyCoin")) "The most traded coins · " else "Last scan · ") + scan.optDouble("finishedAt").time("dd MMM HH:mm"))
                if (scan.optString("error").isNotEmpty()) Text(scan.optString("error"), color = Palette.Down)
                for (w in scan.optJSONArray("warnings").strings().take(4)) Text("• $w", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
            }
            if (scan.optBoolean("everyCoin")) items(pairs, key = { "scan" + it.optString("symbol") }) { p -> CoinLine(p) }
            else items(pairs.take(30), key = { "scan" + it.optString("symbol") }) { p ->
                Row(Modifier.fillMaxWidth().padding(vertical = 5.dp), verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text(p.optString("symbol"), style = MaterialTheme.typography.bodyLarge, fontWeight = FontWeight.SemiBold)
                            Spacer(Modifier.width(6.dp))
                            Text(p.optString("tf"), color = Palette.Dim, style = MaterialTheme.typography.labelMedium)
                            if (p.optString("bars").isNotEmpty()) { Spacer(Modifier.width(6.dp)); Pill(p.optString("bars"), Palette.Accent) }
                        }
                        Text(p.optString("skip").ifEmpty { p.optString("strategy") }, color = Palette.Dim,
                            style = MaterialTheme.typography.bodySmall, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    }
                    when {
                        p.optBoolean("picked") -> Pill("picked", Palette.Up, filled = true)
                        p.optBoolean("validated") -> Pill("validated", Palette.Up)
                        else -> Pill("no edge", Palette.Faint)
                    }
                }
            }
        }

        // ---- log
        val log = st?.optJSONArray("log").strings()
        if (log.isNotEmpty()) {
            item { SectionTitle("Log") }
            item {
                Panel(padding = 12.dp) {
                    for (line in log.take(30)) Text(line, color = Palette.Dim, style = MaterialTheme.typography.bodySmall,
                        modifier = Modifier.padding(vertical = 2.dp))
                }
            }
        }
    }

    if (confirmStop) {
        ConfirmDialog("Stop trading?", "The Auto Trader stops opening trades and stops running in the background (it will not come " +
            "back on its own). Open positions keep their stop-loss and take-profit on the exchange.", "Stop",
            { Repo.send("autoStop") }, { confirmStop = false }, color = Palette.Down)
    }
    unpin?.let { sym ->
        ConfirmDialog("Stop your strategy on $sym?", "No new trades with it. If it has a position open, the Auto Trader keeps managing " +
            "it until it closes.", "Stop it", { Repo.send("unpin", "symbol" to sym) }, { unpin = null }, color = Palette.Down)
    }
    if (confirmStart) {
        val live = state.env == TradeEnv.Live
        ConfirmDialog(
            "Start the Auto Trader?",
            (if (!a.optBoolean("scanPairs", true)) "It trades your strategies"
                else if (every) "It trades the Gann HiLo rule on $coins, risking ${pctStep(limits.optDouble("maxRiskPerTradePct", 1.0))} of the balance a trade,"
                else "It finds and trades up to ${a.optInt("pairs", 3)} pairs") +
                " on your ${state.env.label} account " + (if (Repo.remote) "on your VPS, whatever this phone does," else
                    "in the background, also after the app closes or the phone restarts,") + " until you press Stop." +
                if (live) " This is REAL money." else "",
            if (live) "Start with real money" else "Start", onStart, { confirmStart = false }, color = if (live) Palette.Down else Palette.Up,
        )
    }
}

/** One of every big coin, waiting for its next signal. */
@Composable
private fun SlotLine(s: JSONObject) {
    Row(Modifier.fillMaxWidth().padding(vertical = 2.dp), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text(s.optString("symbol"), style = MaterialTheme.typography.bodyLarge, fontWeight = FontWeight.SemiBold)
            Text(s.optString("state"), color = Palette.Dim, style = MaterialTheme.typography.bodySmall, maxLines = 1, overflow = TextOverflow.Ellipsis)
        }
        if (s.optBoolean("retiring")) Pill("leaving", Palette.Dim)
        val n = s.optInt("trades")
        if (n > 0) Text("$n trade${if (n == 1) "" else "s"}  ${s.optDouble("liveR").signed(1)}R", color = Palette.change(s.optDouble("liveR")),
            style = MaterialTheme.typography.labelLarge, modifier = Modifier.padding(start = 8.dp))
    }
}

/** One of the most traded coins in the list: what trades on it a day and what the rule made on it lately. */
@Composable
private fun CoinLine(p: JSONObject) {
    val all = p.optJSONObject("all") ?: JSONObject()
    Row(Modifier.fillMaxWidth().padding(vertical = 5.dp), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text(p.optString("symbol"), style = MaterialTheme.typography.bodyLarge, fontWeight = FontWeight.SemiBold)
            Text(if (p.optBoolean("picked")) "${p.optDouble("dayTurnover").compact()} USDT a day" else "Left out: ${p.optString("skip")}",
                color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
        }
        val n = all.optInt("trades")
        Column(horizontalAlignment = Alignment.End) {
            Text(if (n > 0) "${all.optDouble("avgR").signed(2)}R a trade" else "no trades yet",
                color = if (n > 0) Palette.change(all.optDouble("avgR")) else Palette.Faint, style = MaterialTheme.typography.labelLarge)
            if (n > 0) Text("$n in 250 days", color = Palette.Faint, style = MaterialTheme.typography.bodySmall)
        }
    }
}

@Composable
private fun SlotCard(s: JSONObject, onStop: (() -> Unit)? = null) {
    val paused = s.optBoolean("paused")
    Panel(padding = 14.dp) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(s.optString("symbol"), style = MaterialTheme.typography.titleMedium)
            Spacer(Modifier.width(6.dp))
            Text(s.optString("tf"), color = Palette.Dim, style = MaterialTheme.typography.labelLarge)
            if (s.optString("bars").isNotEmpty()) { Spacer(Modifier.width(6.dp)); Pill(s.optString("bars"), Palette.Accent) }
            if (s.optBoolean("pinned")) { Spacer(Modifier.width(6.dp)); Pill("YOURS", Palette.Violet) }
            Spacer(Modifier.weight(1f))
            when {
                paused -> Pill("PAUSED", Palette.Warn)
                s.optBoolean("open") -> Pill(if (s.optBoolean("long")) "LONG" else "SHORT", if (s.optBoolean("long")) Palette.Up else Palette.Down, filled = true)
                s.optBoolean("retiring") -> Pill("leaving", Palette.Dim)
            }
        }
        Text(s.optString("strategy"), style = MaterialTheme.typography.bodyMedium, modifier = Modifier.padding(top = 4.dp),
            maxLines = 1, overflow = TextOverflow.Ellipsis)
        Text(if (paused) s.optString("pauseReason") else s.optString("state"), color = if (paused) Palette.Warn else Palette.Dim,
            style = MaterialTheme.typography.bodySmall)
        Spacer(Modifier.height(8.dp))
        Row {
            Stat("Risk / trade", s.optDouble("riskPct").pct(2, false), Modifier.weight(1f))
            Stat("Live trades", s.optInt("trades").toString(), Modifier.weight(1f))
            Stat("Live result", "${s.optDouble("liveR").fixed(1)}R", Modifier.weight(1f), color = Palette.change(s.optDouble("liveR")))
        }
        if (paused) {
            Spacer(Modifier.height(8.dp))
            GhostButton("Resume this pair", { Repo.send("autoResume", "symbol" to s.optString("symbol")) }, Modifier.fillMaxWidth())
        }
        if (onStop != null) {
            Spacer(Modifier.height(8.dp))
            GhostButton("Stop this strategy", onStop, Modifier.fillMaxWidth(), color = Palette.Down)
        }
    }
}
