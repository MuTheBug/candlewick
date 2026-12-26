package com.candlewick.app.ui.lab

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.Cancel
import androidx.compose.material.icons.rounded.Science
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Text
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.candlewick.app.core.AppState
import com.candlewick.app.core.Repo
import com.candlewick.app.core.TradeEnv
import com.candlewick.app.core.doubles
import com.candlewick.app.core.fixed
import com.candlewick.app.core.objects
import com.candlewick.app.core.pct
import com.candlewick.app.core.strings
import com.candlewick.app.core.time
import com.candlewick.app.ui.components.BigButton
import com.candlewick.app.ui.components.Chip
import com.candlewick.app.ui.components.ConfirmDialog
import com.candlewick.app.ui.components.EmptyState
import com.candlewick.app.ui.components.Field
import com.candlewick.app.ui.components.GhostButton
import com.candlewick.app.ui.components.Panel
import com.candlewick.app.ui.components.Pill
import com.candlewick.app.ui.components.SectionTitle
import com.candlewick.app.ui.components.Segmented
import com.candlewick.app.ui.theme.Numbers
import com.candlewick.app.ui.theme.Palette
import kotlinx.coroutines.delay
import org.json.JSONObject

private val HISTORY = listOf(1000, 2000, 3000, 5000, 10000)

@Composable
fun LabScreen(state: AppState, onShowChart: () -> Unit, beforeTrading: (() -> Unit) -> Unit = { it() }, onOpenAuto: () -> Unit = {}) {
    var lab by remember { mutableStateOf<JSONObject?>(null) }
    var bars by com.candlewick.app.core.rememberSaved("lab.bars", 3000)
    var rounds by com.candlewick.app.core.rememberSaved("lab.rounds", 0)
    var idea by com.candlewick.app.core.rememberSaved("lab.idea", "")
    var detail by com.candlewick.app.core.rememberSavedIndex("lab.detail")
    var error by remember { mutableStateOf("") }
    LaunchedEffect(Unit) {
        while (true) {
            lab = Repo.call("lab")
            delay(if (lab?.optBoolean("busy") == true) 500 else 1500)
        }
    }
    val l = lab
    val busy = l?.optBoolean("busy") == true
    val result = l?.optJSONObject("result")
    val runner = l?.optJSONObject("runner")

    LazyColumn(Modifier.fillMaxSize().background(Palette.Bg), state = com.candlewick.app.core.rememberSavedListState("lab.scroll"),
        contentPadding = PaddingValues(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)) {
        item {
            Text("Strategy Lab", style = MaterialTheme.typography.titleLarge)
            Text("Backtests about 100 strategies on this chart, with real costs, and keeps only what beats luck.",
                color = Palette.Dim, style = MaterialTheme.typography.bodyMedium)
        }
        item {
            Panel {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text("${l?.optString("symbol") ?: state.symbol}  ·  ${l?.optString("tf") ?: ""}", style = MaterialTheme.typography.titleMedium)
                        Text("Signals on ${l?.optString("bars") ?: state.labBars}", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                    }
                    GhostButton("Chart", onShowChart)
                }
                Text("Change the chart's symbol, timeframe or type (Pulse, Renko, Heikin Ashi, equal-volume candles) to test other bars.",
                    color = Palette.Faint, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
                SectionTitle("History")
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    for (b in HISTORY) Chip(if (b >= 1000) "${b / 1000}k" else "$b", b == bars, { bars = b }, Modifier.weight(1f))
                }
                if (state.aiEnabled) {
                    SectionTitle("AI ideas (${state.aiName})")
                    Segmented(listOf(0, 1, 2), rounds, { when (it) { 0 -> "None"; 1 -> "1 round"; else -> "2 rounds" } }, { rounds = it },
                        Modifier.fillMaxWidth(), colorOf = { if (it > 0) Palette.Violet else Palette.Accent })
                }
                if (rounds > 0 && state.aiEnabled) {
                    Spacer(Modifier.height(8.dp))
                    Field("Your idea (optional)", idea, { idea = it }, placeholder = "e.g. trend following, only longs")
                }
                Spacer(Modifier.height(14.dp))
                if (busy) {
                    Text(l?.optString("status") ?: "", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                    Spacer(Modifier.height(6.dp))
                    LinearProgressIndicator(progress = { (l?.optDouble("progress") ?: 0.0).toFloat() }, modifier = Modifier.fillMaxWidth().height(6.dp)
                        .clip(RoundedCornerShape(3.dp)), color = Palette.Accent, trackColor = Palette.Line)
                    Spacer(Modifier.height(10.dp))
                    GhostButton("Cancel", { Repo.send("labCancel") }, Modifier.fillMaxWidth())
                } else {
                    BigButton("Find the best strategy", {
                        Repo.send("labStart", "bars" to bars, "rounds" to (if (state.aiEnabled) rounds else 0), "idea" to idea) { r ->
                            error = r.optString("error")
                        }
                    }, Modifier.fillMaxWidth(), icon = Icons.Rounded.Science)
                }
                if (error.isNotEmpty()) Text(error, color = Palette.Warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
            }
        }
        if (runner?.optBoolean("running") == true || runner?.optJSONArray("log")?.length() ?: 0 > 0) item {
            Panel {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    if (runner?.optBoolean("running") == true) Pill("TRADING", Palette.Up, filled = true) else Pill("STOPPED", Palette.Dim)
                    Spacer(Modifier.width(8.dp))
                    Text(runner?.optString("name") ?: "", style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f),
                        maxLines = 1, overflow = TextOverflow.Ellipsis)
                }
                Text(runner?.optString("status") ?: "", color = Palette.Dim, style = MaterialTheme.typography.bodySmall,
                    modifier = Modifier.padding(vertical = 6.dp))
                for (line in runner?.optJSONArray("log").strings().takeLast(4)) Text(line, color = Palette.Faint, style = MaterialTheme.typography.labelSmall)
                if (runner?.optBoolean("running") == true) {
                    Spacer(Modifier.height(8.dp))
                    GhostButton("Stop trading this strategy", { Repo.send("runnerStop") }, Modifier.fillMaxWidth(), color = Palette.Down)
                }
            }
        }
        if (result == null && !busy) item {
            EmptyState(Icons.Rounded.Science, "No backtest yet", "Run the Lab to rank every built-in strategy on this market. " +
                "Expect \"nothing passed\" often: it means no real edge was found, and nothing gets traded.")
        }
        if (result != null) {
            val entries = result.optJSONArray("entries").objects()
            item {
                if (result.optString("error").isNotEmpty()) {
                    Panel { Text(result.optString("error"), color = Palette.Down) }
                } else {
                    val best = entries.firstOrNull()
                    val ok = best?.optBoolean("validated") == true
                    Panel {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Icon(if (ok) Icons.Rounded.CheckCircle else Icons.Rounded.Cancel, null, tint = if (ok) Palette.Up else Palette.Warn)
                            Spacer(Modifier.width(8.dp))
                            Text(if (ok) "Validated: ${best?.optString("name")}" else "No strategy passed every check",
                                style = MaterialTheme.typography.titleMedium, color = if (ok) Palette.Up else Palette.Warn)
                        }
                        Text(
                            "${result.optInt("library")} built-in + ${result.optInt("aiCount")} AI strategies on ${result.optInt("candles")} bars " +
                                "(${result.optDouble("from").time("dd MMM yy")} – ${result.optDouble("to").time("dd MMM yy")}), signals on " +
                                "${result.optInt("signalBars")} ${result.optString("bars")}. Buy and hold ${result.optDouble("buyHold").pct(1)}. " +
                                "Luck bar t = ${result.optDouble("luck").fixed(2)}.",
                            color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp),
                        )
                        if (!ok) Text("That is a normal outcome: it means no edge was found that beats luck, so nothing should be traded.",
                            color = Palette.Faint, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
                        for (w in result.optJSONArray("warnings").strings()) Text("• $w", color = Palette.Warn, style = MaterialTheme.typography.bodySmall)
                    }
                }
            }
            if (entries.isNotEmpty()) item {
                Row(Modifier.fillMaxWidth().padding(horizontal = 4.dp)) {
                    Text("Strategy", color = Palette.Faint, style = MaterialTheme.typography.labelSmall, modifier = Modifier.weight(1f))
                    Text("Dev", color = Palette.Faint, style = MaterialTheme.typography.labelSmall, modifier = Modifier.width(62.dp), textAlign = TextAlign.End)
                    Text("Holdout", color = Palette.Faint, style = MaterialTheme.typography.labelSmall, modifier = Modifier.width(66.dp), textAlign = TextAlign.End)
                }
            }
            itemsIndexed(entries.take(25)) { i, e ->
                val dev = e.optJSONObject("train") ?: JSONObject()
                val test = e.optJSONObject("test") ?: JSONObject()
                Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(14.dp)).background(Palette.Surface).clickable { detail = i }
                    .padding(horizontal = 12.dp, vertical = 10.dp), verticalAlignment = Alignment.CenterVertically) {
                    Text("${i + 1}", color = Palette.Faint, style = MaterialTheme.typography.labelLarge, modifier = Modifier.width(24.dp))
                    Column(Modifier.weight(1f)) {
                        Text(e.optString("name"), style = MaterialTheme.typography.bodyMedium, fontWeight = FontWeight.SemiBold, maxLines = 2,
                            overflow = TextOverflow.Ellipsis)
                        Row(horizontalArrangement = Arrangement.spacedBy(4.dp), modifier = Modifier.padding(top = 2.dp)) {
                            if (e.optBoolean("validated")) Pill("validated", Palette.Up)
                            else if (e.optBoolean("passesDev")) Pill("dev ok", Palette.Accent)
                            if (e.optString("source") != "built-in") Pill(e.optString("source"), Palette.Violet)
                            Text("${(e.optJSONObject("all") ?: JSONObject()).optInt("trades")} trades", color = Palette.Faint,
                                style = MaterialTheme.typography.labelSmall)
                        }
                    }
                    Text(dev.optDouble("netPct").pct(1), color = Palette.change(dev.optDouble("netPct")),
                        style = MaterialTheme.typography.bodyMedium.merge(Numbers), modifier = Modifier.width(62.dp), textAlign = TextAlign.End)
                    Text(test.optDouble("netPct").pct(1), color = Palette.change(test.optDouble("netPct")),
                        style = MaterialTheme.typography.bodyMedium.merge(Numbers), modifier = Modifier.width(66.dp), textAlign = TextAlign.End)
                }
            }
        }
    }
    detail?.let { LabDetailSheet(it, state, onShowChart, beforeTrading, onOpenAuto) { detail = null } }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun LabDetailSheet(index: Int, state: AppState, onShowChart: () -> Unit, beforeTrading: (() -> Unit) -> Unit,
                           onOpenAuto: () -> Unit, onClose: () -> Unit) {
    val sheet = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    var d by remember { mutableStateOf<JSONObject?>(null) }
    var confirm by remember { mutableStateOf(false) }
    LaunchedEffect(index) {
        Repo.call("labSelect", "index" to index)
        d = Repo.call("labDetail", "index" to index)
    }
    ModalBottomSheet(onDismissRequest = onClose, sheetState = sheet, containerColor = Palette.Raised, contentColor = Palette.Text) {
        val x = d ?: return@ModalBottomSheet
        Column(Modifier.padding(horizontal = 16.dp).verticalScroll(rememberScrollState()).navigationBarsPadding()) {
            Text("#${index + 1}  ${x.optString("name")}", style = MaterialTheme.typography.titleLarge)
            Text(x.optString("verdict"), color = if (x.optBoolean("validated")) Palette.Up else Palette.Dim,
                style = MaterialTheme.typography.bodyMedium, modifier = Modifier.padding(top = 4.dp))
            SectionTitle("Checks")
            Check("Profitable and steady in development (${x.optInt("foldsPositive")} of 4 periods)", x.optBoolean("passesDev"))
            Check("Edge beats the luck bar (t ${(x.optJSONObject("train") ?: JSONObject()).optDouble("t").fixed(2)} vs ${x.optDouble("luck").fixed(2)})",
                x.optBoolean("beatsLuck"))
            val rs = x.optDouble("robustShare", -1.0)
            Check("Nudged settings stay profitable" + if (rs >= 0) " (${(rs * 100).fixed(0)}%)" else " (not checked)", x.optBoolean("robust"))
            Check("Makes money on the holdout it never saw", x.optBoolean("holdoutOk"))
            SectionTitle("Equity")
            EquityChart(x.optJSONArray("equity").doubles(), x.optJSONArray("hold").doubles(), x.optDouble("split").toFloat(),
                Modifier.fillMaxWidth().height(160.dp))
            Row(Modifier.padding(top = 6.dp), verticalAlignment = Alignment.CenterVertically) {
                Box(Modifier.size(10.dp).background(Palette.Accent, RoundedCornerShape(3.dp)))
                Text("  strategy    ", color = Palette.Dim, style = MaterialTheme.typography.labelSmall)
                Box(Modifier.size(10.dp).background(Palette.Faint, RoundedCornerShape(3.dp)))
                Text("  buy and hold    ┊ holdout starts", color = Palette.Dim, style = MaterialTheme.typography.labelSmall)
            }
            SectionTitle("Development vs holdout")
            StatsTable(x.optJSONObject("train") ?: JSONObject(), x.optJSONObject("test") ?: JSONObject())
            SectionTitle("Rules")
            Text(x.optString("rules"), style = MaterialTheme.typography.bodyMedium)
            SectionTitle("Recent backtest trades")
            for (t in x.optJSONArray("trades").objects().take(12)) {
                Row(Modifier.fillMaxWidth().padding(vertical = 3.dp)) {
                    Text(if (t.optBoolean("long")) "Long" else "Short", color = if (t.optBoolean("long")) Palette.Up else Palette.Down,
                        style = MaterialTheme.typography.bodySmall, modifier = Modifier.width(46.dp))
                    Text(t.optDouble("entryTime").time("dd MMM HH:mm"), color = Palette.Dim, style = MaterialTheme.typography.bodySmall,
                        modifier = Modifier.weight(1f))
                    Text(t.optString("reason"), color = Palette.Faint, style = MaterialTheme.typography.bodySmall, modifier = Modifier.width(60.dp))
                    Text("${t.optDouble("r").fixed(2)}R", color = Palette.change(t.optDouble("r")), style = MaterialTheme.typography.bodySmall.merge(Numbers),
                        modifier = Modifier.width(56.dp), textAlign = TextAlign.End)
                }
            }
            Spacer(Modifier.height(14.dp))
            val matches = x.optBoolean("matchesChart")
            val sig = x.optInt("signalNow")
            if (matches) Text("Signal on the last closed bar: " + when { sig > 0 -> "LONG"; sig < 0 -> "SHORT"; else -> "none" },
                color = when { sig > 0 -> Palette.Up; sig < 0 -> Palette.Down; else -> Palette.Dim }, style = MaterialTheme.typography.bodyMedium)
            Spacer(Modifier.height(10.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                GhostButton("Show trades on chart", { onClose(); onShowChart() }, Modifier.weight(1f))
                BigButton("Trade it", { confirm = true }, Modifier.weight(1f), enabled = matches,
                    color = if (x.optBoolean("validated")) Palette.Up else Palette.Warn)
            }
            Text("The Auto Trader follows these rules on every closed bar of ${state.symbol} in the background, through your risk " +
                "limits, until you stop it in the Auto tab.",
                color = Palette.Faint, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp, bottom = 24.dp))
        }
    }
    if (confirm) {
        val live = state.env == TradeEnv.Live
        ConfirmDialog(
            "Trade \"${d?.optString("name")}\"?",
            "Trades ${state.symbol} with your ${state.env.label} account" + (if (d?.optBoolean("validated") != true) ". It did NOT pass every check." else ".") +
                " It runs " + (if (Repo.remote) "on your VPS, whatever this phone does," else
                    "in the background, also after the app closes or the phone restarts,") + " until you stop it in the Auto tab.",
            if (live) "Start with real money" else "Start", { beforeTrading { Repo.send("labPin") { onClose(); onOpenAuto() } } }, { confirm = false },
            color = if (live) Palette.Down else Palette.Up,
        )
    }
}

@Composable
internal fun Check(text: String, ok: Boolean) {
    Row(Modifier.padding(vertical = 3.dp), verticalAlignment = Alignment.CenterVertically) {
        Icon(if (ok) Icons.Rounded.CheckCircle else Icons.Rounded.Cancel, null, tint = if (ok) Palette.Up else Palette.Down, modifier = Modifier.size(18.dp))
        Spacer(Modifier.width(8.dp))
        Text(text, style = MaterialTheme.typography.bodyMedium)
    }
}

@Composable
internal fun StatsTable(dev: JSONObject, hold: JSONObject) {
    @Composable
    fun row(name: String, a: String, b: String, ca: Color = Palette.Text, cb: Color = Palette.Text) {
        Row(Modifier.fillMaxWidth().padding(vertical = 3.dp)) {
            Text(name, color = Palette.Dim, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f))
            Text(a, color = ca, style = MaterialTheme.typography.bodyMedium.merge(Numbers), modifier = Modifier.width(96.dp), textAlign = TextAlign.End)
            Text(b, color = cb, style = MaterialTheme.typography.bodyMedium.merge(Numbers), modifier = Modifier.width(96.dp), textAlign = TextAlign.End)
        }
    }
    row("", "Development", "Holdout", Palette.Faint, Palette.Faint)
    row("Net", dev.optDouble("netPct").pct(1), hold.optDouble("netPct").pct(1), Palette.change(dev.optDouble("netPct")), Palette.change(hold.optDouble("netPct")))
    row("Trades", dev.optInt("trades").toString(), hold.optInt("trades").toString())
    row("Win rate", dev.optDouble("winRate").pct(0, false), hold.optDouble("winRate").pct(0, false))
    row("Avg trade", "${dev.optDouble("avgR").fixed(2)}R", "${hold.optDouble("avgR").fixed(2)}R")
    row("Profit factor", dev.optDouble("pf").fixed(2), hold.optDouble("pf").fixed(2))
    row("Max drawdown", dev.optDouble("maxDd").pct(1, false), hold.optDouble("maxDd").pct(1, false))
}

@Composable
fun EquityChart(equity: List<Double>, hold: List<Double>, split: Float, modifier: Modifier) {
    Canvas(modifier.clip(RoundedCornerShape(12.dp)).background(Palette.ChartBg)) {
        if (equity.size < 2) return@Canvas
        val all = equity + hold
        val lo = all.min(); val hi = all.max()
        val span = (hi - lo).takeIf { it > 0 } ?: 1.0
        fun pt(i: Int, n: Int, v: Double) = Offset(i.toFloat() / (n - 1) * size.width, (size.height * (1 - (v - lo) / span * 0.9 - 0.05)).toFloat())
        if (split in 0f..1f) {
            val sx = split * size.width
            drawRect(Palette.Accent.copy(alpha = 0.05f), Offset(sx, 0f), androidx.compose.ui.geometry.Size(size.width - sx, size.height))
            drawLine(Palette.Faint, Offset(sx, 0f), Offset(sx, size.height), 1.5f, pathEffect = PathEffect.dashPathEffect(floatArrayOf(6f, 6f)))
        }
        fun line(v: List<Double>, c: Color, w: Float) {
            if (v.size < 2) return
            val p = Path()
            v.forEachIndexed { i, x -> val o = pt(i, v.size, x); if (i == 0) p.moveTo(o.x, o.y) else p.lineTo(o.x, o.y) }
            drawPath(p, c, style = Stroke(w))
        }
        line(hold, Palette.Faint, 2f)
        line(equity, Palette.Accent, 3f)
    }
}
