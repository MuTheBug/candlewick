package com.candlewick.app.ui.chart

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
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
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.AutoAwesome
import androidx.compose.material.icons.rounded.CandlestickChart
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material.icons.rounded.Functions
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material.icons.rounded.Visibility
import androidx.compose.material.icons.rounded.VisibilityOff
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Text
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.candlewick.app.core.AppState
import com.candlewick.app.core.ChartType
import com.candlewick.app.core.Repo
import com.candlewick.app.core.TIMEFRAMES
import com.candlewick.app.core.compact
import com.candlewick.app.core.objects
import com.candlewick.app.core.pct
import com.candlewick.app.core.price
import com.candlewick.app.core.signed
import com.candlewick.app.ui.components.Chip
import com.candlewick.app.ui.components.EnvBadge
import com.candlewick.app.ui.components.Field
import com.candlewick.app.ui.components.Pill
import com.candlewick.app.ui.components.SectionTitle
import com.candlewick.app.ui.components.Segmented
import com.candlewick.app.ui.components.SwitchRow
import com.candlewick.app.ui.theme.Numbers
import com.candlewick.app.ui.theme.Palette
import org.json.JSONArray
import org.json.JSONObject

private val QUICK_TF = listOf(0, 2, 3, 5, 7, 10)  // 1m 5m 15m 1h 4h 1D

@Composable
fun ChartScreen(
    state: AppState,
    onPickSymbol: () -> Unit,
    onOpenSettings: () -> Unit,
    onTrade: (buy: Boolean) -> Unit,
    onOpenAi: () -> Unit,
    onOpenPosition: () -> Unit,
) {
    val frame by Repo.chart.collectAsState()
    val settings by Repo.settings.collectAsState()
    var sheet by remember { mutableStateOf<String?>(null) }
    var moreTf by remember { mutableStateOf(false) }
    DisposableEffect(Unit) {
        Repo.chartVisible = true
        Repo.fast = true
        onDispose {
            Repo.chartVisible = false
            Repo.fast = false
        }
    }
    val chartJson = settings?.optJSONObject("chart")
    val type = ChartType.of(chartJson?.optInt("type") ?: 0)
    val volumeEqual = chartJson?.optBoolean("volumeEqual") == true
    val indicatorCount = chartJson?.optJSONArray("indicators")?.length() ?: 0

    Column(Modifier.fillMaxSize().background(Palette.Bg)) {
        // ---- header: symbol, price, environment
        Row(Modifier.fillMaxWidth().padding(start = 16.dp, end = 6.dp, top = 10.dp), verticalAlignment = Alignment.CenterVertically) {
            Row(Modifier.clip(RoundedCornerShape(10.dp)).clickable(onClick = onPickSymbol).padding(vertical = 4.dp, horizontal = 2.dp),
                verticalAlignment = Alignment.CenterVertically) {
                Text(state.symbol, style = MaterialTheme.typography.titleLarge)
                Icon(Icons.Rounded.ExpandMore, "change symbol", tint = Palette.Dim)
            }
            Spacer(Modifier.width(6.dp))
            Pill(when (state.category) { 0 -> "Spot"; 2 -> "Inverse"; else -> "Perp" }, Palette.Dim)
            Spacer(Modifier.weight(1f))
            EnvBadge(state.env)
            IconButton(onClick = onOpenSettings) { Icon(Icons.Rounded.Settings, "settings", tint = Palette.Dim) }
        }
        Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp), verticalAlignment = Alignment.Bottom) {
            Text(if (state.last > 0) state.last.price(state.pd) else "—", style = MaterialTheme.typography.headlineMedium,
                color = Palette.change(state.chg))
            Spacer(Modifier.width(10.dp))
            Text(state.chg.pct(2), color = Palette.change(state.chg), style = MaterialTheme.typography.titleMedium.merge(Numbers),
                modifier = Modifier.padding(bottom = 4.dp))
            Spacer(Modifier.weight(1f))
            Column(horizontalAlignment = Alignment.End, modifier = Modifier.padding(bottom = 2.dp)) {
                Text("24h H ${state.high.price(state.pd)}  L ${state.low.price(state.pd)}", color = Palette.Dim,
                    style = MaterialTheme.typography.labelSmall.merge(Numbers))
                Text("Vol ${state.turnover.compact()}" + if (state.category == 1) "  ·  Fund ${(state.funding * 100).pct(4, sign = false)}" else "",
                    color = Palette.Dim, style = MaterialTheme.typography.labelSmall.merge(Numbers))
            }
        }
        // ---- timeframes
        Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()).padding(horizontal = 12.dp, vertical = 8.dp),
            horizontalArrangement = Arrangement.spacedBy(6.dp), verticalAlignment = Alignment.CenterVertically) {
            val shown = if (moreTf) TIMEFRAMES.indices.toList() else (QUICK_TF + state.tf).distinct().sorted()
            for (i in shown) Chip(TIMEFRAMES[i], i == state.tf, { Repo.send("setSeries", "tf" to i) })
            Chip(if (moreTf) "Less" else "More", false, { moreTf = !moreTf })
        }
        // ---- tools
        Row(Modifier.fillMaxWidth().padding(horizontal = 12.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            ToolButton(Icons.Rounded.CandlestickChart, if (type == ChartType.Volume && volumeEqual) "Equal volume" else type.label,
                Modifier.weight(1.2f)) { sheet = "type" }
            ToolButton(Icons.Rounded.Functions, if (indicatorCount > 0) "Indicators" else "Add indicator", Modifier.weight(1.1f)) { sheet = "ind" }
            ToolButton(Icons.Rounded.AutoAwesome, "Ask AI", Modifier.weight(0.9f), tint = Palette.Violet, busy = state.aiBusy, onClick = onOpenAi)
        }
        Spacer(Modifier.height(8.dp))
        // ---- the chart
        CandleChart(frame, Modifier.weight(1f).fillMaxWidth(), onNeedOlder = { Repo.send("loadOlder") })
        // ---- your position here
        state.positionHere?.let { p ->
            Row(Modifier.fillMaxWidth().background(Palette.Surface).clickable(onClick = onOpenPosition)
                .padding(horizontal = 16.dp, vertical = 10.dp), verticalAlignment = Alignment.CenterVertically) {
                Pill(if (p.isLong) "LONG ${p.leverage.toInt()}x" else "SHORT ${p.leverage.toInt()}x", if (p.isLong) Palette.Up else Palette.Down)
                Spacer(Modifier.width(10.dp))
                Text("${kotlin.math.abs(p.size)} @ ${p.entry.price(p.pd)}", style = MaterialTheme.typography.bodyMedium.merge(Numbers),
                    modifier = Modifier.weight(1f), maxLines = 1, overflow = TextOverflow.Ellipsis)
                Text("${p.upnl.signed(2)} (${p.pnlPct.pct(1)})", color = Palette.change(p.upnl),
                    style = MaterialTheme.typography.bodyMedium.merge(Numbers), fontWeight = FontWeight.SemiBold)
            }
        }
        // ---- buy / sell
        Row(Modifier.fillMaxWidth().background(Palette.Bg).padding(horizontal = 12.dp, vertical = 10.dp),
            horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            TradeButton("Buy / Long", Palette.Up, Modifier.weight(1f)) { onTrade(true) }
            TradeButton("Sell / Short", Palette.Down, Modifier.weight(1f)) { onTrade(false) }
        }
    }

    when (sheet) {
        "type" -> ChartTypeSheet(chartJson) { sheet = null }
        "ind" -> IndicatorSheet(chartJson) { sheet = null }
    }
}

@Composable
private fun ToolButton(icon: androidx.compose.ui.graphics.vector.ImageVector, text: String, modifier: Modifier = Modifier,
                       tint: Color = Palette.Text, busy: Boolean = false, onClick: () -> Unit) {
    Row(
        modifier.clip(RoundedCornerShape(12.dp)).background(Palette.Surface).border(1.dp, Palette.Line, RoundedCornerShape(12.dp))
            .clickable(onClick = onClick).padding(horizontal = 10.dp, vertical = 9.dp),
        verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.Center,
    ) {
        Icon(icon, null, tint = tint, modifier = Modifier.size(18.dp))
        Spacer(Modifier.width(6.dp))
        Text(if (busy) "Thinking..." else text, style = MaterialTheme.typography.labelLarge, color = tint, maxLines = 1,
            overflow = TextOverflow.Ellipsis)
    }
}

@Composable
private fun TradeButton(text: String, color: Color, modifier: Modifier, onClick: () -> Unit) {
    Box(
        modifier.height(50.dp).clip(RoundedCornerShape(14.dp)).background(color).clickable(onClick = onClick),
        contentAlignment = Alignment.Center,
    ) {
        Text(text, color = Color(0xFF07090D), fontWeight = FontWeight.Bold, style = MaterialTheme.typography.titleMedium)
    }
}

// ---- chart type -------------------------------------------------------------------------

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun ChartTypeSheet(chart: JSONObject?, onClose: () -> Unit) {
    val sheet = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    val type = ChartType.of(chart?.optInt("type") ?: 0)
    ModalBottomSheet(onDismissRequest = onClose, sheetState = sheet, containerColor = Palette.Raised, contentColor = Palette.Text) {
        Column(Modifier.padding(horizontal = 16.dp).padding(bottom = 24.dp).navigationBarsPadding()
            .verticalScroll(rememberScrollState())) {
            Text("Chart type", style = MaterialTheme.typography.titleLarge)
            Spacer(Modifier.height(12.dp))
            for (row in ChartType.menu.chunked(3)) {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.padding(bottom = 8.dp)) {
                    for (t in row) {
                        val on = t == type
                        Column(
                            Modifier.weight(1f).clip(RoundedCornerShape(14.dp))
                                .background(if (on) Palette.Accent.copy(alpha = 0.14f) else Palette.Surface)
                                .border(1.dp, if (on) Palette.Accent.copy(alpha = 0.6f) else Palette.Line, RoundedCornerShape(14.dp))
                                .clickable { Repo.send("setChart", "type" to t.id, reloadSettings = true) }
                                .padding(10.dp),
                            horizontalAlignment = Alignment.CenterHorizontally,
                        ) {
                            ChartGlyph(t, Modifier.fillMaxWidth().height(40.dp))
                            Spacer(Modifier.height(6.dp))
                            Text(t.label, style = MaterialTheme.typography.labelMedium, color = if (on) Palette.Accent else Palette.Text,
                                maxLines = 1, overflow = TextOverflow.Ellipsis)
                        }
                    }
                    repeat(3 - row.size) { Spacer(Modifier.weight(1f)) }
                }
            }
            Text(type.hint, color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
            if (type == ChartType.Volume) {
                SectionTitle("Volume candles")
                val equal = chart?.optBoolean("volumeEqual") == true
                Segmented(listOf(false, true), equal, { if (it) "Equal volume" else "Width = volume" },
                    { Repo.send("setChart", "volumeEqual" to it, reloadSettings = true) }, Modifier.fillMaxWidth())
                Spacer(Modifier.height(8.dp))
                if (equal) {
                    val avg = chart?.optBoolean("volumeUseAverage") != false
                    Text("Each candle closes once this much has traded (USDT). Quiet hours merge into one candle; a busy candle stands alone. " +
                        "The Strategy Lab backtests on these candles and the Auto Trader can trade them.",
                        color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                    SwitchRow("Average candle volume", avg, { Repo.send("setChart", "volumeUseAverage" to it, reloadSettings = true) },
                        subtitle = "In use: ${(chart?.optDouble("volumeInUse") ?: 0.0).compact()}")
                    if (!avg) {
                        var v by remember { mutableStateOf((chart?.optDouble("volumePerCandle") ?: 0.0).let { if (it > 0) "%.0f".format(it) else "" }) }
                        Field("Volume per candle", v, {
                            v = it
                            it.toDoubleOrNull()?.let { d -> Repo.send("setChart", "volumePerCandle" to d, reloadSettings = true) }
                        }, number = true, suffix = "USDT")
                    }
                } else {
                    Text("Ordinary time candles drawn wider when more volume traded.", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                }
            }
            if (type == ChartType.Renko) {
                SectionTitle("Renko box")
                val atr = chart?.optBoolean("renkoUseAtr") != false
                SwitchRow("Box from ATR (14)", atr, { Repo.send("setChart", "renkoUseAtr" to it, reloadSettings = true) },
                    subtitle = "In use: ${chart?.optDouble("boxInUse") ?: 0.0}")
                if (!atr) {
                    var v by remember { mutableStateOf((chart?.optDouble("renkoBox") ?: 0.0).let { if (it > 0) it.toString() else "" }) }
                    Field("Box size", v, {
                        v = it
                        it.toDoubleOrNull()?.let { d -> Repo.send("setChart", "renkoBox" to d, reloadSettings = true) }
                    }, number = true)
                }
            }
            SectionTitle("Show")
            SwitchRow("Volume", chart?.optBoolean("showVolume") != false, { Repo.send("setChart", "showVolume" to it, reloadSettings = true) })
            SwitchRow("Positions and orders", chart?.optBoolean("showPositions") != false,
                { Repo.send("setChart", "showPositions" to it, reloadSettings = true) })
            SwitchRow("Backtest trades (Strategy Lab)", chart?.optBoolean("showBacktestTrades") != false,
                { Repo.send("setChart", "showBacktestTrades" to it, reloadSettings = true) })
        }
    }
}

/** A tiny drawing of each chart type for the picker. */
@Composable
fun ChartGlyph(t: ChartType, modifier: Modifier) {
    Canvas(modifier) {
        val ys = floatArrayOf(0.62f, 0.48f, 0.56f, 0.34f, 0.42f, 0.22f)
        val w = size.width / ys.size
        fun y(f: Float) = size.height * f
        when (t) {
            ChartType.Line, ChartType.Step, ChartType.Area, ChartType.Baseline -> {
                val p = Path()
                ys.forEachIndexed { i, v ->
                    val x = w * (i + 0.5f)
                    if (i == 0) p.moveTo(x, y(v)) else if (t == ChartType.Step) { p.lineTo(x, y(ys[i - 1])); p.lineTo(x, y(v)) } else p.lineTo(x, y(v))
                }
                if (t == ChartType.Area) {
                    val fill = Path().apply { addPath(p); lineTo(w * 5.5f, size.height); lineTo(w * 0.5f, size.height); close() }
                    drawPath(fill, Palette.Accent.copy(alpha = 0.25f))
                }
                drawPath(p, if (t == ChartType.Baseline) Palette.Up else Palette.Accent, style = Stroke(2.5f))
                if (t == ChartType.Baseline) drawLine(Palette.Down, Offset(0f, y(0.5f)), Offset(size.width, y(0.5f)), 1.5f)
            }
            ChartType.Renko -> {
                val steps = intArrayOf(0, 1, 2, 3, 2, 3)
                steps.forEachIndexed { i, s ->
                    val up = i == 0 || s > steps[i - 1]
                    val top = y(0.8f - (s + if (up) 1 else 0) * 0.18f)
                    drawRect(if (up) Palette.Up else Palette.Down, Offset(w * i + 2f, top), Size(w - 4f, y(0.18f)))
                }
            }
            else -> {
                // Six candles climbing: open, close, high, low as shares of the height (0 = top).
                val oc = arrayOf(0.78f to 0.55f, 0.55f to 0.68f, 0.66f to 0.40f, 0.42f to 0.52f, 0.50f to 0.26f, 0.28f to 0.12f)
                val widths = if (t == ChartType.Volume) floatArrayOf(0.35f, 0.75f, 0.5f, 0.95f, 0.45f, 0.7f) else FloatArray(6) { 0.62f }
                oc.forEachIndexed { i, (o0, c0) ->
                    // Heikin Ashi: smoothed, so the trend shows as same-colored candles.
                    val o = if (t == ChartType.HeikinAshi && i > 0) (oc[i - 1].first + oc[i - 1].second) / 2 else o0
                    val c = if (t == ChartType.HeikinAshi) (o0 + c0) / 2 - 0.04f else c0
                    val up = c < o
                    val col = if (up) Palette.Up else Palette.Down
                    val x = w * (i + 0.5f)
                    val top = y(minOf(o, c)); val bot = y(maxOf(o, c))
                    val hw = w * widths[i] / 2
                    val wickTop = top - size.height * 0.08f; val wickBot = bot + size.height * 0.08f
                    if (t == ChartType.Bars) {
                        drawLine(col, Offset(x, wickTop), Offset(x, wickBot), 2.5f)
                        drawLine(col, Offset(x - hw, y(o)), Offset(x, y(o)), 2.5f)
                        drawLine(col, Offset(x, y(c)), Offset(x + hw, y(c)), 2.5f)
                    } else {
                        drawLine(col, Offset(x, wickTop), Offset(x, wickBot), 2f)
                        if (t == ChartType.Hollow && up) drawRect(col, Offset(x - hw, top), Size(hw * 2, bot - top), style = Stroke(2.5f))
                        else drawRect(col, Offset(x - hw, top), Size(hw * 2, maxOf(bot - top, 2f)))
                    }
                }
            }
        }
    }
}

// ---- indicators -----------------------------------------------------------------------

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun IndicatorSheet(chart: JSONObject?, onClose: () -> Unit) {
    val sheet = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    var defs by remember { mutableStateOf<List<JSONObject>>(emptyList()) }
    var editing by remember { mutableStateOf<JSONObject?>(null) }
    LaunchedEffect(Unit) { defs = Repo.call("indicatorDefs").optJSONArray("defs").objects() }
    val active = chart?.optJSONArray("indicators").objects()
    ModalBottomSheet(onDismissRequest = onClose, sheetState = sheet, containerColor = Palette.Raised, contentColor = Palette.Text) {
        LazyColumn(Modifier.padding(horizontal = 16.dp).navigationBarsPadding().fillMaxWidth()) {
            item { Text("Indicators", style = MaterialTheme.typography.titleLarge) }
            item { SectionTitle("On the chart") }
            if (active.isEmpty()) item { Text("None yet: add one below.", color = Palette.Dim) }
            items(active, key = { it.optInt("uid") }) { ind ->
                val uid = ind.optInt("uid")
                Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(12.dp)).clickable { editing = ind }.padding(vertical = 6.dp),
                    verticalAlignment = Alignment.CenterVertically) {
                    Box(Modifier.size(10.dp).clip(RoundedCornerShape(50)).background(Color(ind.optLong("color").toInt())))
                    Spacer(Modifier.width(10.dp))
                    Text(ind.optString("label"), modifier = Modifier.weight(1f), style = MaterialTheme.typography.bodyLarge)
                    val visible = ind.optBoolean("visible", true)
                    IconButton(onClick = { Repo.send("updateIndicator", "uid" to uid, "visible" to !visible, reloadSettings = true) }) {
                        Icon(if (visible) Icons.Rounded.Visibility else Icons.Rounded.VisibilityOff, "show", tint = Palette.Dim)
                    }
                    IconButton(onClick = { Repo.send("removeIndicator", "uid" to uid, reloadSettings = true) }) {
                        Icon(Icons.Rounded.Delete, "remove", tint = Palette.Dim)
                    }
                }
            }
            for ((title, pane) in listOf("Add on the price" to 0, "Add in its own pane" to 1)) {
                item { SectionTitle(title) }
                items(defs.filter { it.optInt("pane") == pane }, key = { "def" + it.optString("id") }) { d ->
                    Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(12.dp))
                        .clickable { Repo.send("addIndicator", "id" to d.optString("id"), reloadSettings = true) }
                        .padding(vertical = 8.dp)) {
                        Text(d.optString("name"), style = MaterialTheme.typography.bodyLarge)
                        Text(d.optString("description"), color = Palette.Dim, style = MaterialTheme.typography.bodySmall, maxLines = 2,
                            overflow = TextOverflow.Ellipsis)
                    }
                    HorizontalDivider(color = Palette.Line)
                }
            }
            item { Spacer(Modifier.height(24.dp)) }
        }
    }
    editing?.let { ind ->
        val def = defs.firstOrNull { it.optString("id") == ind.optString("id") }
        if (def != null) IndicatorEditor(ind, def) { editing = null }
    }
}

@Composable
private fun IndicatorEditor(ind: JSONObject, def: JSONObject, onClose: () -> Unit) {
    val specs = def.optJSONArray("params").objects()
    val current = ind.optJSONArray("params") ?: JSONArray()
    val values = remember { specs.indices.map { mutableStateOf(current.optDouble(it, specs[it].optDouble("def")).let { v -> if (specs[it].optBoolean("integer")) v.toInt().toString() else v.toString() }) } }
    androidx.compose.material3.AlertDialog(
        onDismissRequest = onClose,
        containerColor = Palette.Raised,
        title = { Text(def.optString("name")) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                specs.forEachIndexed { i, p ->
                    Field(p.optString("name"), values[i].value, { values[i].value = it }, number = true)
                }
            }
        },
        confirmButton = {
            androidx.compose.material3.TextButton(onClick = {
                val ps = values.mapIndexed { i, s -> s.value.toDoubleOrNull() ?: specs[i].optDouble("def") }
                Repo.send("updateIndicator", "uid" to ind.optInt("uid"), "params" to ps, reloadSettings = true)
                onClose()
            }) { Text("Apply", color = Palette.Accent, fontWeight = FontWeight.Bold) }
        },
        dismissButton = { androidx.compose.material3.TextButton(onClick = onClose) { Text("Cancel", color = Palette.Dim) } },
    )
}
