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
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.CandlestickChart
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material.icons.rounded.Fullscreen
import androidx.compose.material.icons.rounded.FullscreenExit
import androidx.compose.material.icons.rounded.ScreenRotation
import androidx.compose.material.icons.rounded.Functions
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material.icons.rounded.SmartToy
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
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.candlewick.app.core.AppState
import com.candlewick.app.core.ChartFrame
import com.candlewick.app.core.ChartType
import com.candlewick.app.core.CompassCall
import com.candlewick.app.core.CompassData
import com.candlewick.app.core.FcEvent
import com.candlewick.app.core.ForecastData
import com.candlewick.app.core.OddsCall
import com.candlewick.app.core.OddsData
import com.candlewick.app.core.ProofSignal
import com.candlewick.app.core.Repo
import com.candlewick.app.core.TIMEFRAMES
import com.candlewick.app.core.TideData
import com.candlewick.app.core.TideSignal
import com.candlewick.app.core.compact
import com.candlewick.app.core.objects
import com.candlewick.app.core.pct
import com.candlewick.app.core.price
import com.candlewick.app.core.qty
import com.candlewick.app.core.signed
import com.candlewick.app.core.time
import com.candlewick.app.ui.components.Chip
import com.candlewick.app.ui.components.EnvBadge
import com.candlewick.app.ui.components.Field
import com.candlewick.app.ui.components.Pill
import com.candlewick.app.ui.components.SectionTitle
import com.candlewick.app.ui.components.Segmented
import com.candlewick.app.ui.components.SwitchRow
import com.candlewick.app.ui.theme.Numbers
import com.candlewick.app.ui.theme.Palette
import com.candlewick.app.ui.trade.OrderPreset
import org.json.JSONArray
import kotlin.math.roundToInt
import org.json.JSONObject

private val QUICK_TF = listOf(0, 2, 3, 5, 7, 10)  // 1m 5m 15m 1h 4h 1D

@Composable
fun ChartScreen(
    state: AppState,
    onPickSymbol: () -> Unit,
    onOpenSettings: () -> Unit,
    onTrade: (OrderPreset) -> Unit,
    onOpenAi: () -> Unit,
    onOpenPosition: () -> Unit,
    // Auto-trade the open chart's own calls (Forecast, Odds, Compass, Tide, Proof).
    onAutoTrade: () -> Unit = {},
    // The Proof signal or Tide turn whose card is open, by its bar's time and side (so it survives new frames).
    pick: androidx.compose.runtime.MutableState<Pair<Double, Boolean>?> = remember { mutableStateOf(null) },
    // Full screen: just the chart and a slim bar, no system bars, landscape unless turned back.
    full: Boolean = false,
    onFull: (Boolean) -> Unit = {},
) {
    val frame by Repo.chart.collectAsState()
    val settings by Repo.settings.collectAsState()
    // The chart's own sheets (chart type, indicators, more timeframes) come back after a restart too.
    var sheet by com.candlewick.app.core.MappedState(com.candlewick.app.core.rememberSaved("chart.sheet", ""),
        { it.ifEmpty { null } }, { it ?: "" })
    var moreTf by com.candlewick.app.core.rememberSaved("chart.moreTf", false)
    // What the user chose to see: the summary box above the chart, and the text on the chart.
    var showSummary by com.candlewick.app.core.rememberSaved("chart.summary", true)
    var showLabels by com.candlewick.app.core.rememberSaved("chart.labels", true)
    val context = androidx.compose.ui.platform.LocalContext.current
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
    var pickedKey by pick
    val f = frame
    val picked = if (f != null && f.type == ChartType.Proof) pickedKey?.let { (t, long) ->
        f.proof?.signals?.firstOrNull { it.bar < f.n && f.t(it.bar) == t && it.long == long }
    } else null
    val pickedTurn = if (f != null && f.type == ChartType.Tide) pickedKey?.let { (t, up) ->
        f.tide?.signals?.firstOrNull { it.bar < f.n && f.t(it.bar) == t && it.up == up }
    } else null
    val pickedCall = if (f != null && f.type == ChartType.Compass) pickedKey?.let { (t, long) ->
        f.compass?.calls?.firstOrNull { it.start < f.n && f.t(it.start) == t && (it.side > 0) == long }
    } else null
    val pickedOdds = if (f != null && f.type == ChartType.Odds) pickedKey?.let { (t, long) ->
        f.odds?.calls?.firstOrNull { it.start < f.n && f.t(it.start) == t && (it.side > 0) == long }
    } else null
    val pickedEvent = if (f != null && f.type == ChartType.Forecast) pickedKey?.let { (t, bull) ->
        f.forecast?.events?.firstOrNull { it.bar < f.n && f.t(it.bar) == t && it.bull == bull }
    } else null

    // ---- the chart, and the card of a tapped signal or turn
    val chartArea: @Composable (Modifier) -> Unit = { mod ->
        Box(mod) {
            CandleChart(frame, Modifier.fillMaxSize(), onNeedOlder = { Repo.send("loadOlder") }, selected = picked ?: pickedTurn ?: pickedCall ?: pickedOdds ?: pickedEvent,
                labels = showLabels,
                onSignal = { g ->
                    pickedKey = when {
                        f == null -> null
                        g is ProofSignal && g.bar < f.n -> f.t(g.bar) to g.long
                        g is TideSignal && g.bar < f.n -> f.t(g.bar) to g.up
                        g is CompassCall && g.start < f.n -> f.t(g.start) to (g.side > 0)
                        g is OddsCall && g.start < f.n -> f.t(g.start) to (g.side > 0)
                        g is FcEvent && g.bar < f.n -> f.t(g.bar) to g.bull
                        else -> null
                    }
                })
            if (picked != null && f != null) {
                SignalCard(picked, f, Modifier.align(Alignment.BottomCenter).padding(10.dp),
                    onTrade = {
                        val entry = if (state.last > 0) state.last else picked.entry
                        val sl = kotlin.math.abs(picked.entry - picked.stop) / entry * 100
                        val tp = kotlin.math.abs(picked.target - picked.entry) / entry * 100
                        onTrade(OrderPreset(picked.long, sl, tp,
                            "From the Proof chart: ${if (picked.long) "long" else "short"} ${picked.setup}, stop 1.5 ATR, target 2R " +
                                "(it won ${(picked.winRate * 100).toInt()}% of ${picked.samples} times before)."))
                        pickedKey = null
                    },
                    onClose = { pickedKey = null })
            }
            if (pickedTurn != null && f?.tide != null) {
                TurnCard(pickedTurn, f, f.tide, Modifier.align(Alignment.BottomCenter).padding(10.dp),
                    onTrade = {
                        val g = pickedTurn
                        onTrade(OrderPreset(g.up, tideStopPct(f, f.tide.hold), null,
                            "From the Tide chart: the tide turned ${if (g.up) "up" else "down"} on ${f.tf}. Its record counts each " +
                                "turn over the next ${f.tide.hold} bars; the stop is about two typical ${f.tide.hold}-bar moves."))
                        pickedKey = null
                    },
                    onClose = { pickedKey = null })
            }
            if (pickedCall != null && f?.compass != null) {
                CallCard(pickedCall, f, f.compass, Modifier.align(Alignment.BottomCenter).padding(10.dp),
                    onTrade = {
                        val g = pickedCall
                        onTrade(OrderPreset(g.side > 0, tideStopPct(f, f.compass.spans.firstOrNull() ?: 24), null,
                            "From the Compass chart: ${if (g.side > 0) "LONG" else "SHORT"} since ${f.t(g.start).time()}. " +
                                "Compass ends a call when its trend fades, so watch the chart; the stop is only a safety net " +
                                "about two typical 4-day moves away."))
                        pickedKey = null
                    },
                    onClose = { pickedKey = null })
            }
            if (pickedOdds != null && f?.odds != null) {
                OddsCallCard(pickedOdds, f, f.odds, Modifier.align(Alignment.BottomCenter).padding(10.dp),
                    onTrade = {
                        val k = pickedOdds
                        // The call's own target and stop prices (the price is still between them while it is open).
                        onTrade(OrderPreset(k.side > 0, note =
                            "From the Odds chart: ${oddsCallText(k.side, k.chance)}, made ${f.t(k.start).time()} at " +
                                "${k.entry.price(f.pd)}. Target ${k.target.price(f.pd)}, stop ${k.stop.price(f.pd)}: a broken " +
                                "call costs about ${oddsLossInWins(f.odds.targetMoves, f.odds.stopMoves)} kept ones.",
                            slPrice = k.stop, tpPrice = k.target))
                        pickedKey = null
                    },
                    onClose = { pickedKey = null })
            }
            if (pickedEvent != null && f?.forecast != null) {
                FcEventCard(pickedEvent, f, Modifier.align(Alignment.BottomCenter).padding(10.dp), onClose = { pickedKey = null })
            }
        }
    }

    if (full) {
        var landscape by com.candlewick.app.core.rememberSaved("chart.fullLandscape", true)
        FullScreenWindow(landscape)
        androidx.activity.compose.BackHandler { onFull(false) }
        Column(Modifier.fillMaxSize().background(Palette.ChartBg)) {
            FullScreenBar(state, type, landscape, onRotate = { landscape = !landscape }, onType = { sheet = "type" },
                onPickSymbol = onPickSymbol, onTrade = onTrade, onExit = { onFull(false) },
                labels = showLabels, onLabels = { showLabels = it })
            chartArea(Modifier.weight(1f).fillMaxWidth())
        }
    } else Column(Modifier.fillMaxSize().background(Palette.Bg)) {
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
            IconButton(onClick = { onFull(true) }) { Icon(Icons.Rounded.Fullscreen, "full screen chart", tint = Palette.Dim) }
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
            if (state.aiEnabled)
                ToolButton(Icons.Rounded.AutoAwesome, "Ask AI", Modifier.weight(0.9f), tint = Palette.Violet, busy = state.aiBusy, onClick = onOpenAi)
            ShowMenuButton(type.hasSummary, showSummary, showLabels, onSummary = { showSummary = it }, onLabels = { showLabels = it })
        }
        Spacer(Modifier.height(8.dp))
        // The summary box can be closed; the eye button brings it back.
        val hideSummary = {
            showSummary = false
            android.widget.Toast.makeText(context, "Summary hidden. The eye button above the chart shows it again.",
                android.widget.Toast.LENGTH_SHORT).show()
        }
        // ---- the strategy of the trade opened from the Trade tab
        frame?.strategy?.let { StrategyStrip(it) }
        // ---- Proof chart: the state now and the chart's own record
        if (type == ChartType.Proof && showSummary) ProofStrip(frame, onHide = hideSummary, onAuto = onAutoTrade) { sheet = "proof" }
        // ---- Pulse chart: what one candle means, whether moves continue here, the forming candle
        if (type == ChartType.Pulse && showSummary) PulseStrip(frame, onHide = hideSummary) { sheet = "pulse" }
        // ---- Tide chart: the tide now, and what its turns did on this market
        if (type == ChartType.Tide && showSummary) TideStrip(frame, onHide = hideSummary, onAuto = onAutoTrade) { sheet = "tide" }
        // ---- Compass chart: LONG, SHORT or NEUTRAL, and what its calls made here
        if (type == ChartType.Compass && showSummary) CompassStrip(frame, onHide = hideSummary, onAuto = onAutoTrade) { sheet = "compass" }
        // ---- Odds chart: the call now and its chance, and how often its calls here came true
        if (type == ChartType.Odds && showSummary) OddsStrip(frame, onHide = hideSummary, onAuto = onAutoTrade) { sheet = "odds" }
        // ---- Forecast chart: the lean and the line ahead, what weighs, and its record here
        if (type == ChartType.Forecast && showSummary) ForecastStrip(frame, onHide = hideSummary, onAuto = onAutoTrade) { sheet = "forecast" }
        // ---- the chart
        chartArea(Modifier.weight(1f).fillMaxWidth())
        // ---- your position here
        state.positionHere?.let { p ->
            Row(Modifier.fillMaxWidth().background(Palette.Surface).clickable(onClick = onOpenPosition)
                .padding(horizontal = 16.dp, vertical = 10.dp), verticalAlignment = Alignment.CenterVertically) {
                Pill(if (p.isLong) "LONG ${p.leverage.toInt()}x" else "SHORT ${p.leverage.toInt()}x", if (p.isLong) Palette.Up else Palette.Down)
                Spacer(Modifier.width(10.dp))
                Text("${kotlin.math.abs(p.size).qty()} @ ${p.entry.price(p.pd)}", style = MaterialTheme.typography.bodyMedium.merge(Numbers),
                    modifier = Modifier.weight(1f), maxLines = 1, overflow = TextOverflow.Ellipsis)
                Text("${p.upnl.signed(2)} (${p.pnlPct.pct(1)})", color = Palette.change(p.upnl),
                    style = MaterialTheme.typography.bodyMedium.merge(Numbers), fontWeight = FontWeight.SemiBold)
            }
        }
        // ---- buy / sell
        Row(Modifier.fillMaxWidth().background(Palette.Bg).padding(horizontal = 12.dp, vertical = 10.dp),
            horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            TradeButton("Buy / Long", Palette.Up, Modifier.weight(1f)) { onTrade(OrderPreset(true)) }
            TradeButton("Sell / Short", Palette.Down, Modifier.weight(1f)) { onTrade(OrderPreset(false)) }
        }
    }

    when (sheet) {
        "type" -> ChartTypeSheet(chartJson) { sheet = null }
        "ind" -> IndicatorSheet(chartJson) { sheet = null }
        "proof" -> ProofSheet(frame) { sheet = null }
        "pulse" -> PulseSheet(frame) { sheet = null }
        "tide" -> TideSheet(frame) { sheet = null }
        "compass" -> CompassSheet(frame) { sheet = null }
        "odds" -> OddsSheet(frame) { sheet = null }
        "forecast" -> ForecastSheet(frame) { sheet = null }
    }
}

// ---- a trade's strategy -----------------------------------------------------------------

/** Who trades this market and with what: the strategy whose trades are drawn on the chart. */
@Composable
private fun StrategyStrip(s: com.candlewick.app.core.TradeChartInfo) {
    var more by remember { mutableStateOf(false) }
    Column(Modifier.fillMaxWidth().padding(horizontal = 12.dp).padding(bottom = 6.dp).clip(RoundedCornerShape(12.dp))
        .background(Palette.Surface).clickable { more = !more }.padding(horizontal = 12.dp, vertical = 8.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Pill(s.role.uppercase(), if (s.role == "Odds trader") Palette.Warn else Palette.Violet, filled = true)
            Spacer(Modifier.width(8.dp))
            Text(s.name + (if (s.bars.isNotEmpty()) " · ${s.bars}" else ""), style = MaterialTheme.typography.bodyMedium,
                fontWeight = FontWeight.SemiBold, maxLines = 1, overflow = TextOverflow.Ellipsis, modifier = Modifier.weight(1f))
            Icon(Icons.Rounded.Close, "Hide", tint = Palette.Dim, modifier = Modifier.size(20.dp).clickable { Repo.send("closeTradeChart") })
        }
        val line = if (s.role == "Odds trader") "Trades this market's Odds calls; the chart shows them."
            else s.summary.ifEmpty { "Its trades on the loaded bars appear once the chart has loaded." }
        Text(line, color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 2.dp))
        if (more && s.verdict.isNotEmpty()) Text("Backtest: ${s.verdict}", color = Palette.Faint, style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(top = 2.dp))
    }
}

// ---- full screen ------------------------------------------------------------------------

private fun android.content.Context.findActivity(): android.app.Activity? {
    var c: android.content.Context? = this
    while (c is android.content.ContextWrapper) {
        if (c is android.app.Activity) return c
        c = c.baseContext
    }
    return null
}

/** While shown: system bars hidden (a swipe brings them back for a moment), the screen kept on, and the
 *  orientation held in landscape or portrait. Leaving restores all three. */
@Composable
private fun FullScreenWindow(landscape: Boolean) {
    val view = androidx.compose.ui.platform.LocalView.current
    val activity = androidx.compose.ui.platform.LocalContext.current.findActivity()
    DisposableEffect(activity) {
        val controller = activity?.window?.let { androidx.core.view.WindowCompat.getInsetsController(it, view) }
        controller?.systemBarsBehavior = androidx.core.view.WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        controller?.hide(androidx.core.view.WindowInsetsCompat.Type.systemBars())
        view.keepScreenOn = true
        onDispose {
            controller?.show(androidx.core.view.WindowInsetsCompat.Type.systemBars())
            view.keepScreenOn = false
            activity?.requestedOrientation = android.content.pm.ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
        }
    }
    LaunchedEffect(activity, landscape) {
        activity?.requestedOrientation = if (landscape) android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
            else android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_PORTRAIT
    }
}

/** The slim bar of the full-screen chart: leave, market and price, timeframes, chart type, rotate, buy and sell. */
@Composable
private fun FullScreenBar(state: AppState, type: ChartType, landscape: Boolean, onRotate: () -> Unit, onType: () -> Unit,
                          onPickSymbol: () -> Unit, onTrade: (OrderPreset) -> Unit, onExit: () -> Unit,
                          labels: Boolean = true, onLabels: (Boolean) -> Unit = {}) {
    androidx.compose.foundation.layout.BoxWithConstraints(Modifier.fillMaxWidth().background(Palette.Bg)) {
        val wide = maxWidth >= 600.dp
        val market: @Composable () -> Unit = {
            IconButton(onClick = onExit, modifier = Modifier.size(40.dp)) {
                Icon(Icons.Rounded.FullscreenExit, "leave full screen", tint = Palette.Text)
            }
            Row(Modifier.clip(RoundedCornerShape(10.dp)).clickable(onClick = onPickSymbol).padding(horizontal = 4.dp, vertical = 4.dp),
                verticalAlignment = Alignment.CenterVertically) {
                Text(state.symbol, style = MaterialTheme.typography.titleMedium, maxLines = 1)
                Icon(Icons.Rounded.ExpandMore, "change symbol", tint = Palette.Dim, modifier = Modifier.size(18.dp))
            }
            Spacer(Modifier.width(6.dp))
            Text(if (state.last > 0) state.last.price(state.pd) else "—", color = Palette.change(state.chg),
                style = MaterialTheme.typography.titleMedium.merge(Numbers), maxLines = 1)
            Spacer(Modifier.width(6.dp))
            Text(state.chg.pct(2), color = Palette.change(state.chg), style = MaterialTheme.typography.labelMedium.merge(Numbers),
                maxLines = 1)
            if (Repo.remote) {
                Spacer(Modifier.width(8.dp))
                val st by com.candlewick.app.core.RemoteLink.status.collectAsState()
                Pill("VPS", if (st.connected) Palette.Up else Palette.Warn)
            }
        }
        val timeframes: @Composable (Modifier) -> Unit = { mod ->
            Row(mod.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(5.dp),
                verticalAlignment = Alignment.CenterVertically) {
                for (i in (QUICK_TF + state.tf).distinct().sorted()) Chip(TIMEFRAMES[i], i == state.tf, { Repo.send("setSeries", "tf" to i) })
            }
        }
        val tools: @Composable () -> Unit = {
            IconButton(onClick = onType, modifier = Modifier.size(40.dp)) {
                Icon(Icons.Rounded.CandlestickChart, "chart type: ${type.label}", tint = Palette.Text)
            }
            IconButton(onClick = onRotate, modifier = Modifier.size(40.dp)) {
                Icon(Icons.Rounded.ScreenRotation, if (landscape) "turn to portrait" else "turn to landscape", tint = Palette.Text)
            }
            IconButton(onClick = { onLabels(!labels) }, modifier = Modifier.size(40.dp)) {
                Icon(if (labels) Icons.Rounded.Visibility else Icons.Rounded.VisibilityOff,
                    if (labels) "hide the text on the chart" else "show the text on the chart",
                    tint = if (labels) Palette.Text else Palette.Dim)
            }
        }
        val trade: @Composable () -> Unit = {
            for ((label, buy) in listOf("Buy" to true, "Sell" to false)) {
                Box(Modifier.padding(start = 6.dp).clip(RoundedCornerShape(10.dp)).background(if (buy) Palette.Up else Palette.Down)
                    .clickable { onTrade(OrderPreset(buy)) }.padding(horizontal = 14.dp, vertical = 7.dp)) {
                    Text(label, color = Color(0xFF07090D), fontWeight = FontWeight.Bold, style = MaterialTheme.typography.labelLarge)
                }
            }
        }
        if (wide) {
            Row(Modifier.fillMaxWidth().padding(horizontal = 6.dp, vertical = 3.dp), verticalAlignment = Alignment.CenterVertically) {
                market()
                Spacer(Modifier.width(12.dp))
                timeframes(Modifier.weight(1f))
                tools()
                trade()
            }
        } else {
            Column(Modifier.fillMaxWidth().padding(horizontal = 6.dp, vertical = 3.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    market()
                    Spacer(Modifier.weight(1f))
                    tools()
                }
                Row(Modifier.padding(start = 6.dp, bottom = 3.dp), verticalAlignment = Alignment.CenterVertically) {
                    timeframes(Modifier.weight(1f))
                    trade()
                }
            }
        }
    }
}

// ---- Tide chart -------------------------------------------------------------------------

private fun pctText(v: Double) = (if (v >= 0) "+" else "−") + "%.2f".format(kotlin.math.abs(v)) + "%"

private fun tideState(level: Int): Pair<String, Color> = when (level) {
    2 -> "Rising tide" to Palette.Up
    1 -> "Leaning up" to Palette.Up.copy(alpha = 0.8f)
    -1 -> "Leaning down" to Palette.Down.copy(alpha = 0.8f)
    -2 -> "Falling tide" to Palette.Down
    0 -> "Slack water" to Palette.Dim
    else -> "Warming up" to Palette.Dim
}

/** What turns did on this market, as a pill: right-way count against the coin flip, colored by the tendency. */
private fun turnsPill(t: TideData): Pair<String, Color> {
    val a = t.all
    return when {
        a.finished < t.minSamples -> (if (a.signals == 0) "No turns yet" else "Learning this market") to Palette.Dim
        t.tendency > 0 -> "Turns carry on · ${a.wins}/${a.finished}" to Palette.Accent
        t.tendency < 0 -> "Turns snap back · ${a.wins}/${a.finished}" to Palette.Warn
        else -> "Turns: ${a.wins}/${a.finished} right way" to Palette.Dim
    }
}

/** A stop about two typical moves over the hold, from the visible closes (% of the price). */
private fun tideStopPct(f: ChartFrame, hold: Int): Double? {
    val from = maxOf(1, f.n - 200)
    if (f.n - from < 20) return null
    var sum = 0.0
    var cnt = 0
    for (i in from until f.n) {
        val a = f.c(i - 1); val b = f.c(i)
        if (a > 0 && b > 0) { val r = kotlin.math.ln(b / a); sum += r * r; cnt++ }
    }
    if (cnt < 20) return null
    val sd = kotlin.math.sqrt(sum / cnt)
    return (200 * sd * kotlin.math.sqrt(hold.toDouble())).coerceIn(0.2, 25.0)
}

/** One glance: the tide now, what turns did on this market, and the verdict. */
@Composable
private fun TideStrip(frame: ChartFrame?, onHide: () -> Unit = {}, onAuto: () -> Unit = {}, onMore: () -> Unit) {
    val f = frame ?: return
    val t = f.tide ?: return
    if (f.n == 0) return
    Column(Modifier.fillMaxWidth().padding(horizontal = 12.dp).padding(bottom = 6.dp).clip(RoundedCornerShape(12.dp))
        .background(Palette.Surface).clickable(onClick = onMore).padding(horizontal = 12.dp, vertical = 8.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            val (state, sc) = tideState(tideLevel(f.tideStrength(f.n - 1), t.turnAt))
            Pill(state, sc)
            val (text, color) = turnsPill(t)
            Pill(text, color)
            Spacer(Modifier.weight(1f))
            Text("How it works", color = Palette.Accent, style = MaterialTheme.typography.labelSmall)
            HideButton(onHide)
        }
        Spacer(Modifier.height(4.dp))
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(t.verdict, color = Palette.Dim, style = MaterialTheme.typography.bodySmall, maxLines = 2, overflow = TextOverflow.Ellipsis,
                modifier = Modifier.weight(1f))
            AutoTradeChip(onAuto)
        }
    }
}

/** A tapped turn: what the scales said, the record turns the same way had before it, and what it did. */
@Composable
private fun TurnCard(g: TideSignal, f: ChartFrame, t: TideData, modifier: Modifier, onTrade: () -> Unit, onClose: () -> Unit) {
    val col = if (g.up) Palette.Up else Palette.Down
    val way = if (g.up) "up" else "down"
    val recent = g.bar >= f.n - 3 && !g.done
    Column(modifier.fillMaxWidth().clip(RoundedCornerShape(16.dp)).background(Palette.Raised)
        .border(1.dp, col.copy(alpha = 0.5f), RoundedCornerShape(16.dp)).padding(14.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Pill(if (g.up) "UP" else "DOWN", col)
            Spacer(Modifier.width(8.dp))
            Text("The tide turned $way", style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
            if (g.strong) Pill("Strong", col)
            IconButton(onClick = onClose, modifier = Modifier.size(32.dp)) {
                Icon(Icons.Rounded.Close, "close", tint = Palette.Dim)
            }
        }
        Spacer(Modifier.height(6.dp))
        val band = "${t.scales.getOrNull(t.bandFirst)?.label ?: ""} to ${t.scales.getOrNull(t.bandLast)?.label ?: ""}"
        Text("Strength reached ${"%+.2f".format(g.strength)}: nearly every time scale from $band agreed the trend was $way.",
            style = MaterialTheme.typography.bodySmall, color = Palette.Text)
        Spacer(Modifier.height(4.dp))
        Text(
            if (g.samples == 0) "No earlier turn $way had finished on this chart yet, so it has no record."
            else "Before it, ${g.wins} of ${g.samples} earlier turns $way went the right way over the next ${t.hold} bars, " +
                "${pctText(g.avgPct)} on average after costs (evidence ${"%.1f".format(g.t)}; strong needs ${"%.1f".format(t.strongT)}).",
            style = MaterialTheme.typography.bodySmall, color = Palette.Text)
        Spacer(Modifier.height(4.dp))
        Text(if (g.done) "What it did: ${pctText(g.pct)} after costs over the next ${t.hold} bars."
            else "Its ${t.hold} bars are still running.",
            style = MaterialTheme.typography.bodySmall, color = if (g.done) (if (g.pct > 0) Palette.Up else Palette.Down) else Palette.Dim)
        Spacer(Modifier.height(4.dp))
        Text("At ${g.entry.price(f.pd)}  ·  graded from the next bar's open", style = MaterialTheme.typography.bodySmall.merge(Numbers),
            color = Palette.Dim)
        if (recent) {
            Spacer(Modifier.height(10.dp))
            Box(Modifier.fillMaxWidth().height(44.dp).clip(RoundedCornerShape(12.dp)).background(col).clickable(onClick = onTrade),
                contentAlignment = Alignment.Center) {
                Text("Trade this turn", color = Color(0xFF07090D), fontWeight = FontWeight.Bold)
            }
        }
    }
}

/** What the Tide chart shows, how to read it, its record on this market and the luck check. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun TideSheet(frame: ChartFrame?, onClose: () -> Unit) {
    val sheet = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    val t = frame?.tide
    ModalBottomSheet(onDismissRequest = onClose, sheetState = sheet, containerColor = Palette.Raised, contentColor = Palette.Text) {
        Column(Modifier.padding(horizontal = 16.dp).padding(bottom = 24.dp).navigationBarsPadding().verticalScroll(rememberScrollState())) {
            Text("Tide", style = MaterialTheme.typography.titleLarge)
            Spacer(Modifier.height(6.dp))
            Text("A candle chart gives every wiggle the same weight: about three bars in four move no more than noise, yet " +
                "each is painted green or red, and by its own open, so a bar that gapped up and slipped back reads red. A moving " +
                "average looks at one time scale chosen in advance. Tide asks one question of every bar, and of every time scale " +
                "from 2 to 256 bars at once: was the move bigger than noise? What is left is where the market is really heading, " +
                "and how sure that is.",
                style = MaterialTheme.typography.bodyMedium)
            if (t != null && frame.n > 0) {
                Spacer(Modifier.height(8.dp))
                Text(t.verdict, style = MaterialTheme.typography.bodyMedium, color = Palette.Accent)
            }
            SectionTitle("How to read it")
            val band = if (t != null) "${t.scales.getOrNull(t.bandFirst)?.label} to ${t.scales.getOrNull(t.bandLast)?.label}" else "4 to 128 bars"
            for (line in listOf(
                "Each bar is a Tide bar: a pill from its high to its low, with a bright mark where it closed. It stays gray unless its own move (from the previous close, so a gap counts) was bigger than noise; then it is faint, solid or bright green or red, like the spectrum below. Most bars are gray: that is the noise a candle chart paints in color.",
                "The line through the closes is colored by the tide: green while the trend is up at most time scales, red while down, gray while the moves are no bigger than noise.",
                "Under it is the spectrum: one row per time scale, from the last 2 bars at the top to the last 256 at the bottom (the labels on the right say how long each is). Each cell is the move over that span measured in noise units.",
                "Dark cells are noise. Faint color is leaning (1 to 2 units: noise does that about a third of the time). Solid is clear (2 to 3: about 1 time in 22). Bright is very clear (3 or more: about 1 time in 370).",
                "The top row is the tide's strength, from −1 to +1: how much the scales from $band agree.",
                "A ring on the line is a turn: the tide turns up when nearly all of those scales agree the trend is up (strength +${"%.1f".format(t?.turnAt ?: 0.6)}), and down at −${"%.1f".format(t?.turnAt ?: 0.6)}. A solid ring is strong: earlier turns the same way had already done clearly well on this chart.",
                "Tap and hold to read any bar: its high, low and close, how big its own move was in noise units, the tide's strength, and in the spectrum the move over that span and how often noise alone does that.",
                "The eye button above the chart hides this summary box or the text on the chart; touching the chart still shows the readings.",
                "Tap a ring to see that turn's record before it, what it did over the next ${t?.hold ?: 10} bars, and to trade it.",
                "Each bar's move is measured against the volatility known before it, so a calm week and a wild one read alike, and nothing on the chart uses a later bar. The bar that is still forming never makes a turn.",
            )) {
                Row(Modifier.padding(vertical = 3.dp)) {
                    Text("•  ", color = Palette.Accent)
                    Text(line, style = MaterialTheme.typography.bodySmall, color = Palette.Dim)
                }
            }
            if (t != null && frame.n > 0) {
                SectionTitle("Its record on ${frame.symbol} ${frame.tf}")
                val a = t.all
                fun rec(name: String, r: com.candlewick.app.core.TideRecord) = if (r.finished == 0) "$name: ${r.signals}, none finished yet."
                    else "$name: ${r.signals}, finished ${r.finished}: ${r.wins} went the right way (${(r.rate * 100).toInt()}%), " +
                        "${pctText(r.avgPct)} on average after costs, evidence ${"%.1f".format(r.t)}."
                Text("Every turn is traded on paper the same way: in at the next bar's open, out ${t.hold} bars later, " +
                    "${"%.2f".format(t.cost)}% costs charged.", style = MaterialTheme.typography.bodySmall)
                Spacer(Modifier.height(4.dp))
                for ((name, r) in listOf("All turns" to a, "Turns up" to t.up, "Turns down" to t.down, "Strong turns" to t.strong)) {
                    Text(rec(name, r), style = MaterialTheme.typography.bodySmall.merge(Numbers), color = Palette.Text,
                        modifier = Modifier.padding(vertical = 2.dp))
                }
                Spacer(Modifier.height(4.dp))
                Text(when {
                    a.finished < t.minSamples -> "Too few finished turns to say anything yet."
                    t.tendency > 0 -> "Here, turns have tended to carry on."
                    t.tendency < 0 -> "Here, turns have tended to snap back: fading them did better than following them."
                    else -> "Here, turns have been no better than a coin flip so far."
                }, style = MaterialTheme.typography.bodySmall, color = if (t.tendency != 0) Palette.Accent else Palette.Dim)
                SectionTitle("Luck check")
                val k = t.luck
                Text(
                    if (k.runs == 0) "Not enough bars for the luck check yet."
                    else "The same chart on shuffled prices (the same moves in a random order, so no trend in them is real) " +
                        "turned ${"%.1f".format(k.per1000)} times per 1000 bars" +
                        (if (k.finished > 0) ", ${k.wins} of ${k.finished} the right way (${(k.rate * 100).toInt()}%), ${pctText(k.avgPct)} on average" else "") +
                        ". Here: ${"%.1f".format(1000.0 * a.signals / frame.n.coerceAtLeast(1))} per 1000 bars. " +
                        "The real record has to beat this to mean something.",
                    style = MaterialTheme.typography.bodySmall)
            }
            SectionTitle("Be careful")
            Text("Before it was built, Tide was tested on EURUSD hourly, Google, the S&P 500 and the Nasdaq. Turns came about as " +
                "often on real prices as on shuffled ones; they carried on slightly on EURUSD and snapped back slightly on the " +
                "stock indices, and no version beat chance by a margin that survived costs everywhere. A bright bar says a move was " +
                "real, not that the next one follows: after clear bars, the next ones went on slightly on Google, snapped back " +
                "slightly on the S&P 500 and did nothing in particular on EURUSD and the Nasdaq. Read it as a clear picture of " +
                "which way the market leans and how sure that is, not as a promise that the next turn wins.",
                style = MaterialTheme.typography.bodySmall, color = Palette.Dim)
        }
    }
}

// ---- Compass chart ----------------------------------------------------------------------

private fun pct1(v: Double) = (if (v >= 0) "+" else "−") + "%.1f".format(kotlin.math.abs(v)) + "%"

private fun callWord(side: Int) = if (side > 0) "LONG" else if (side < 0) "SHORT" else "NEUTRAL"

/** "4 days", "9 hours", "25 minutes". */
private fun durationText(seconds: Double): String {
    val d = seconds / 86400; val h = seconds / 3600
    return when {
        d >= 2 -> "${d.roundToInt()} days"
        h >= 2 -> "${h.roundToInt()} hours"
        h >= 1 -> "1 hour"
        else -> "${maxOf(1, (seconds / 60).roundToInt())} minutes"
    }
}

/** One glance: LONG, SHORT or NEUTRAL in big letters, the call's result so far, and what its calls here made. */
@Composable
private fun CompassStrip(frame: ChartFrame?, onHide: () -> Unit = {}, onAuto: () -> Unit = {}, onMore: () -> Unit) {
    val f = frame ?: return
    val c = f.compass ?: return
    if (f.n == 0) return
    Column(Modifier.fillMaxWidth().padding(horizontal = 12.dp).padding(bottom = 6.dp).clip(RoundedCornerShape(12.dp))
        .background(Palette.Surface).clickable(onClick = onMore).padding(horizontal = 12.dp, vertical = 8.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            val arrow = if (c.now > 0) "▲ " else if (c.now < 0) "▼ " else ""
            Text(arrow + callWord(c.now), color = callColor(c.now), style = MaterialTheme.typography.headlineSmall,
                fontWeight = FontWeight.Bold)
            if (c.now != 0) {
                Spacer(Modifier.width(10.dp))
                Text(pct1(c.nowPct), color = if (c.nowPct >= 0) Palette.Up else Palette.Down,
                    style = MaterialTheme.typography.headlineSmall.merge(Numbers), fontWeight = FontWeight.SemiBold)
            }
            Spacer(Modifier.weight(1f))
            Text("How it works", color = Palette.Accent, style = MaterialTheme.typography.labelSmall)
            HideButton(onHide)
        }
        val open = c.calls.lastOrNull { it.open }
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(
                if (c.now != 0 && open != null) "for ${durationText(c.nowBars.toDouble() * f.tfSec)}, since ${open.entry.price(f.pd)}"
                else c.reason,
                color = Palette.Dim, style = MaterialTheme.typography.bodySmall, maxLines = 2, overflow = TextOverflow.Ellipsis,
                modifier = Modifier.weight(1f))
            AutoTradeChip(onAuto)
        }
        val r = c.record
        Text(
            (if (r.calls > 0) "${r.calls} calls · ${(r.rate * 100).roundToInt()}% won · ${pct1(r.avg)} a call"
            else "No call has finished here yet") +
                "  ·  following ${pct1(c.follow)}, holding ${pct1(c.hold)}",
            color = if (r.calls > 0 && r.avg <= 0) Palette.Warn else Palette.Text,
            style = MaterialTheme.typography.bodySmall.merge(Numbers), maxLines = 2, overflow = TextOverflow.Ellipsis)
    }
}

/** A tapped call: when and where it was made, what it made, and a ticket while it is still on. */
@Composable
private fun CallCard(g: CompassCall, f: ChartFrame, c: CompassData, modifier: Modifier, onTrade: () -> Unit, onClose: () -> Unit) {
    val col = callColor(g.side)
    val end = if (g.open) f.n - 1 else g.end.coerceIn(0, f.n - 1)
    val bars = (end - g.start).coerceAtLeast(0)
    Column(modifier.fillMaxWidth().clip(RoundedCornerShape(16.dp)).background(Palette.Raised)
        .border(1.dp, col.copy(alpha = 0.5f), RoundedCornerShape(16.dp)).padding(14.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text((if (g.side > 0) "▲ " else "▼ ") + callWord(g.side), color = col, style = MaterialTheme.typography.titleLarge,
                fontWeight = FontWeight.Bold)
            Spacer(Modifier.width(10.dp))
            Text(pct1(g.pct), color = if (g.pct > 0) Palette.Up else Palette.Down,
                style = MaterialTheme.typography.titleLarge.merge(Numbers), fontWeight = FontWeight.SemiBold, modifier = Modifier.weight(1f))
            if (g.open) Pill("On now", col)
            IconButton(onClick = onClose, modifier = Modifier.size(32.dp)) {
                Icon(Icons.Rounded.Close, "close", tint = Palette.Dim)
            }
        }
        Spacer(Modifier.height(4.dp))
        Text("Made ${f.t(g.start).time()} at ${g.entry.price(f.pd)}", style = MaterialTheme.typography.bodySmall.merge(Numbers),
            color = Palette.Text)
        Text(
            if (g.open) "Still on after ${durationText(bars.toDouble() * f.tfSec)}: ${pct1(g.pct)} so far after costs."
            else "Ended ${f.t(end).time()} at ${g.exit.price(f.pd)} after ${durationText(bars.toDouble() * f.tfSec)}: " +
                "${pct1(g.pct)} after fees${if (c.funding > 0) " and funding" else ""}.",
            style = MaterialTheme.typography.bodySmall, color = if (g.pct > 0) Palette.Up else Palette.Down)
        if (g.open) {
            Spacer(Modifier.height(10.dp))
            Box(Modifier.fillMaxWidth().height(44.dp).clip(RoundedCornerShape(12.dp)).background(col).clickable(onClick = onTrade),
                contentAlignment = Alignment.Center) {
                Text("Trade this call", color = Color(0xFF07090D), fontWeight = FontWeight.Bold)
            }
        }
    }
}

/** What the Compass chart shows, its rule, its record here, the luck check and what was measured before it was built. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun CompassSheet(frame: ChartFrame?, onClose: () -> Unit) {
    val sheet = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    val c = frame?.compass
    ModalBottomSheet(onDismissRequest = onClose, sheetState = sheet, containerColor = Palette.Raised, contentColor = Palette.Text) {
        Column(Modifier.padding(horizontal = 16.dp).padding(bottom = 24.dp).navigationBarsPadding().verticalScroll(rememberScrollState())) {
            Text("Compass chart", style = MaterialTheme.typography.titleLarge)
            Spacer(Modifier.height(6.dp))
            Text("One word: LONG, SHORT or NEUTRAL, and what its calls made.", style = MaterialTheme.typography.bodyMedium)
            for (line in listOf(
                "A pearl at every close, in the colour of the call: green LONG, red SHORT, grey NEUTRAL.",
                "▲ or ▼ where a call was made, a square where it ended, with what it made after costs. Tap an arrow for the call.",
                "Shading from the dashed entry line: green while the call is ahead, red while it is behind.",
            )) {
                Row(Modifier.padding(vertical = 3.dp)) {
                    Text("•  ", color = Palette.Accent)
                    Text(line, style = MaterialTheme.typography.bodySmall, color = Palette.Dim)
                }
            }
            SectionTitle("The rule")
            Text("It measures the trend over 4, 7, 14 and 30 days, each in units of the market's normal noise, and averages " +
                "them. A call starts when the average passes +${"%.1f".format(c?.enterAt ?: 0.5)} (LONG) or " +
                "−${"%.1f".format(c?.enterAt ?: 0.5)} (SHORT) and ends when it falls back through 0. The chart never looks " +
                "ahead: each call is made at a close, with only what was known then.",
                style = MaterialTheme.typography.bodySmall)
            SectionTitle("Strict")
            Text("Every possible call of each side is also traded on paper, fees${if ((c?.funding ?: 0.01) > 0) " and funding" else ""} " +
                "charged. A side only calls while its own paper calls here have paid: after ${c?.minCalls ?: 5} finished ones it " +
                "turns on when their evidence reaches +${"%.0f".format(c?.proveT ?: 1.0)} and off at −${"%.0f".format(c?.proveT ?: 1.0)}. " +
                "Until then LONG is on and SHORT is off, because short calls lost money on crypto when it was tested.",
                style = MaterialTheme.typography.bodySmall)
            if (c != null && frame.n > 0) {
                SectionTitle("Its record on ${frame.symbol} ${frame.tf}")
                fun side(name: String, r: com.candlewick.app.core.CompassRecord, on: Boolean) =
                    "$name ${if (on) "on" else "off"}: " + (if (r.calls == 0) "no finished paper call yet."
                    else "${r.calls} paper calls, ${(r.rate * 100).roundToInt()}% won, ${pct1(r.avg)} a call, evidence ${"%.1f".format(r.t)}.")
                val r = c.record
                for (line in listOf(
                    if (r.calls == 0) "No call of the chart has finished yet."
                    else "The chart's calls: ${r.calls} finished, ${(r.rate * 100).roundToInt()}% won, ${pct1(r.avg)} a call on average after costs.",
                    side("LONG", c.longs, c.longOn),
                    side("SHORT", c.shorts, c.shortOn),
                    "Following the calls: ${pct1(c.follow)} (worst drop ${"%.0f".format(c.followDrop)}%). Holding: ${pct1(c.hold)} " +
                        "(worst drop ${"%.0f".format(c.holdDrop)}%).",
                )) Text(line, style = MaterialTheme.typography.bodySmall.merge(Numbers), color = Palette.Text,
                    modifier = Modifier.padding(vertical = 2.dp))
                SectionTitle("Luck check")
                val k = c.luck
                Text(
                    if (k.runs == 0 || k.calls == 0) "Not enough bars for the luck check yet."
                    else "The same rules on shuffled prices (the same moves in a random order, so no trend in them is real): " +
                        "${(100.0 * k.wins / k.calls).roundToInt()}% won, ${pct1(k.avg)} a call, following them ${pct1(k.follow)}. " +
                        "The real record has to beat this to mean something.",
                    style = MaterialTheme.typography.bodySmall)
            }
            SectionTitle("Tested before it was built")
            Text("On 8 coins (BTC, ETH, SOL, BNB, XRP, DOGE, ADA, LINK), the rule was fixed on 2020 to 2023 and then run on " +
                "2024 to 2026, which played no part in choosing it. Following its calls on 1h and 4h bars made about +21% a " +
                "year on average, against about +4% for the same rule on shuffled prices; on 15m bars (5 coins) +34% against " +
                "+16%. Per coin it was mixed: it lost a little on SOL, and on LINK on 4h bars.",
                style = MaterialTheme.typography.bodySmall)
            SectionTitle("Be careful")
            Text("Only about one call in three wins; the wins were about three times the size of the losses. Holding the " +
                "coins outright made more over 2024 to 2026: the calls earn their keep by sitting out the big falls (in 2022 " +
                "they lost 17% while holding lost 83%). 1m and 3m charts do not have the months of history it needs. " +
                "Nothing here promises that the next call wins.",
                style = MaterialTheme.typography.bodySmall, color = Palette.Dim)
        }
    }
}

// ---- Forecast chart ----------------------------------------------------------------------

private fun fcColor(fc: ForecastData) = when {
    !fc.ok || fc.strength == 0 -> Palette.Text
    fc.dir > 0 -> Palette.Up
    else -> Palette.Down
}

/** One glance: the lean and the move expected in 4 bars, Wyckoff and structure now, and how often it was right here. */
@Composable
private fun ForecastStrip(frame: ChartFrame?, onHide: () -> Unit = {}, onAuto: () -> Unit = {}, onMore: () -> Unit) {
    val f = frame ?: return
    val fc = f.forecast ?: return
    if (f.n == 0) return
    Column(Modifier.fillMaxWidth().padding(horizontal = 12.dp).padding(bottom = 6.dp).clip(RoundedCornerShape(12.dp))
        .background(Palette.Surface).clickable(onClick = onMore).padding(horizontal = 12.dp, vertical = 8.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            val arrow = if (fc.ok && fc.strength > 0) (if (fc.dir > 0) "▲ " else "▼ ") else ""
            Text(arrow + fc.word, color = fcColor(fc), style = MaterialTheme.typography.headlineSmall, fontWeight = FontWeight.Bold)
            if (fc.ok) {
                Spacer(Modifier.width(10.dp))
                Text("${pct2(fc.move)} in ${fc.judge} bars", color = if (fc.strength == 0) Palette.Dim else fcColor(fc),
                    style = MaterialTheme.typography.titleMedium.merge(Numbers), fontWeight = FontWeight.SemiBold)
            }
            Spacer(Modifier.weight(1f))
            Text("How it works", color = Palette.Accent, style = MaterialTheme.typography.labelSmall)
            HideButton(onHide)
        }
        Row(verticalAlignment = Alignment.CenterVertically) {
            val trend = when { fc.trend > 0 -> "higher highs and lows"; fc.trend < 0 -> "lower highs and lows"; else -> "mixed swings" }
            val brk = if (fc.lastBreak != 0) ", last break ${if (fc.lastBreak > 0) "up" else "down"} (${if (fc.lastChoch) "CHoCH" else "BOS"})" else ""
            Text(
                if (!fc.ok) fc.verdict
                else "Wyckoff ${if (fc.phaseNow > 0) fc.phaseName.ifEmpty { ForecastData.phaseName(fc.phaseNow) } else "none yet"} · $trend$brk" +
                    (fc.chance.getOrNull(fc.judge - 1)?.let { " · ends higher ${(it * 100).roundToInt()}%" } ?: ""),
                color = Palette.Dim, style = MaterialTheme.typography.bodySmall.merge(Numbers), maxLines = 2,
                overflow = TextOverflow.Ellipsis, modifier = Modifier.weight(1f))
            AutoTradeChip(onAuto)
        }
        Text(
            (if (fc.recN > 0) "Right ${"%.1f".format(100.0 * fc.recHits / fc.recN)}% of ${fc.recN} here · " +
                "${(100.0 * fc.recInBand / fc.recN).roundToInt()}% inside its band"
            else "No forecast answered here yet") + "  ·  2024-26: right 50.5-52%",
            color = Palette.Text, style = MaterialTheme.typography.bodySmall.merge(Numbers), maxLines = 2, overflow = TextOverflow.Ellipsis)
    }
}

/** A tapped Wyckoff event: what it is, when and where, and what it weighs. */
@Composable
private fun FcEventCard(e: FcEvent, f: ChartFrame, modifier: Modifier, onClose: () -> Unit) {
    val col = if (e.bull) Color(0xFF50A0FF) else Color(0xFFF5AA3C)
    Column(modifier.fillMaxWidth().clip(RoundedCornerShape(16.dp)).background(Palette.Raised)
        .border(1.dp, col.copy(alpha = 0.5f), RoundedCornerShape(16.dp)).padding(14.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(e.words.substringBefore(":"), color = col, style = MaterialTheme.typography.titleLarge, fontWeight = FontWeight.Bold,
                modifier = Modifier.weight(1f))
            Pill(if (e.bull) "Leans up" else "Leans down", col)
            IconButton(onClick = onClose, modifier = Modifier.size(32.dp)) {
                Icon(Icons.Rounded.Close, "close", tint = Palette.Dim)
            }
        }
        Spacer(Modifier.height(4.dp))
        Text("${f.t(e.bar).time()} at ${e.price.price(f.pd)}", style = MaterialTheme.typography.bodySmall.merge(Numbers), color = Palette.Text)
        Text(e.words.substringAfter(": ", e.words).replaceFirstChar { it.uppercase() } + ".",
            style = MaterialTheme.typography.bodySmall, color = Palette.Text)
        Text("One of the Wyckoff readings, which together carry about a fifth of the forecast. One event alone is not a trade.",
            style = MaterialTheme.typography.bodySmall, color = Palette.Dim)
    }
}

/** What the Forecast chart shows, how it weighs the readings, its record here, and what was measured before it was built. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun ForecastSheet(frame: ChartFrame?, onClose: () -> Unit) {
    val sheet = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    val fc = frame?.forecast
    ModalBottomSheet(onDismissRequest = onClose, sheetState = sheet, containerColor = Palette.Raised, contentColor = Palette.Text) {
        Column(Modifier.padding(horizontal = 16.dp).padding(bottom = 24.dp).navigationBarsPadding().verticalScroll(rememberScrollState())) {
            Text("Forecast chart", style = MaterialTheme.typography.titleLarge)
            Spacer(Modifier.height(6.dp))
            Text("Candles, and a line to where price is expected 1 to 8 bars ahead, from every indicator, market structure " +
                "and the Wyckoff phase, each weighed by how much it helped in the past.", style = MaterialTheme.typography.bodyMedium)
            for (line in listOf(
                "The line ahead starts at the last closed candle; the dot on the 4th bar carries the chip with the move expected. " +
                    "The shaded band is where 8 in 10 closes landed in testing.",
                "Green line: leans up. Red: leans down. Grey: no clear lean (the readings cancel out).",
                "HH, HL, LH, LL: each swing high or low against the one before. Dashed lines: a close through a swing, BOS " +
                    "with the trend, CHoCH against it.",
                "The strip along the bottom: the Wyckoff phase, blue accumulation, green markup, amber distribution, red markdown. " +
                    "Tags: Spring, UT (upthrust), SOS, SOW, SC and BC climaxes. Tap a tag for what it means.",
                "The faint dotted line: what each past forecast expected 4 bars later, to hold against what came.",
            )) {
                Row(Modifier.padding(vertical = 3.dp)) {
                    Text("•  ", color = Palette.Accent)
                    Text(line, style = MaterialTheme.typography.bodySmall, color = Palette.Dim)
                }
            }
            SectionTitle("How it weighs them")
            Text("58 readings: trend (Supertrend, PSAR, Ichimoku, ADX, moving averages), momentum (RSI, Stoch RSI, Stochastic, " +
                "Williams %R, CCI, rate of change), volume (OBV, MFI, CMF, VWAP, volume surges), volatility (ATR, Bollinger), " +
                "the candle's body and wicks, market structure on two swing sizes, and Wyckoff phase and events. Each is put in " +
                "units of the market's own noise, and one weight per reading was fitted on 678 Binance coins over 2020 to 2023, " +
                "on 1h, 4h and daily bars together. The chart never looks ahead: each forecast uses only what was known at its close.",
                style = MaterialTheme.typography.bodySmall)
            if (fc != null && fc.ok) {
                SectionTitle("What weighs now")
                for (p in fc.groups) Text("${p.name}  ${if (p.v >= 0) "+" else "−"}${"%.2f".format(kotlin.math.abs(p.v))}",
                    style = MaterialTheme.typography.bodySmall.merge(Numbers),
                    color = if (kotlin.math.abs(p.v) < 0.02) Palette.Dim else if (p.v > 0) Palette.Up else Palette.Down)
                if (fc.top.isNotEmpty()) Text("Most weight: " + fc.top.take(3).joinToString(", ") { it.name },
                    style = MaterialTheme.typography.bodySmall, color = Palette.Dim, modifier = Modifier.padding(top = 2.dp))
            }
            if (fc != null && frame.n > 0) {
                SectionTitle("Its record on ${frame.symbol} ${frame.tf}")
                Text(
                    if (fc.recN == 0) "No forecast here has reached its 4th bar yet."
                    else "Right about the direction 4 bars ahead ${"%.1f".format(100.0 * fc.recHits / fc.recN)}% of ${fc.recN} times" +
                        (if (fc.recStrongN > 0) "; the strong ones ${(100.0 * fc.recStrongHits / fc.recStrongN).roundToInt()}% of ${fc.recStrongN}" else "") +
                        ". ${(100.0 * fc.recInBand / fc.recN).roundToInt()}% of closes landed inside its band.",
                    style = MaterialTheme.typography.bodySmall.merge(Numbers))
            }
            SectionTitle("Tested before it was built")
            Text("Fitted on 2020 to 2023 and then run on 2024 to 2026, which played no part in fitting it. It was right about " +
                "the direction 4 bars ahead 50.5% of the time on 1h bars, 50.6% on 4h and 51.8% on daily; its strongest tenth " +
                "51.7%, 53.5% and 54.4%. The band held: 8 in 10 closes landed inside it on every timeframe.",
                style = MaterialTheme.typography.bodySmall)
            SectionTitle("Be careful")
            Text("That is close to a coin toss. Trading its strong calls on the 50 busiest coins, in and out after 4 bars, " +
                "made about +0.05% a trade on 1h and +0.1% on 4h after fees, too little to tell from luck, and lost on daily bars. " +
                "The Auto Trader does not pick it; auto-trading this chart backtests it here first. Use the line as a map of " +
                "what the indicators say together and the band as the likely range, not as a promise.",
                style = MaterialTheme.typography.bodySmall, color = Palette.Dim)
        }
    }
}

// ---- Odds chart -------------------------------------------------------------------------

private fun pct2(v: Double) = (if (v >= 0) "+" else "−") + "%.2f".format(kotlin.math.abs(v)) + "%"

/** How far a level is from a call's entry, in % ("−1.1%"). */
private fun awayText(k: OddsCall, level: Double) = pct1((level / k.entry - 1) * 100)

/** How often the same calls would have come true at any bar of their sides: chance alone (0-1, -1 unknown). */
private fun oddsChanceAlone(o: OddsData): Double {
    var nl = 0; var ns = 0
    for (k in o.calls) if (!k.open) { if (k.side > 0) nl++ else ns++ }
    if (nl == 0 && ns == 0) {  // no answered call yet: the sides that are on
        if (o.longOn) nl = 1
        if (o.shortOn) ns = 1
    }
    if ((nl > 0 && o.chanceAllLong < 0) || (ns > 0 && o.chanceAllShort < 0) || nl + ns == 0) return -1.0
    return (nl * o.chanceAllLong.coerceAtLeast(0.0) + ns * o.chanceAllShort.coerceAtLeast(0.0)) / (nl + ns)
}

/** One glance: the call now with its chance (or NEUTRAL and why), and how often its calls here came true. */
@Composable
private fun OddsStrip(frame: ChartFrame?, onHide: () -> Unit = {}, onAuto: () -> Unit = {}, onMore: () -> Unit) {
    val f = frame ?: return
    val o = f.odds ?: return
    if (f.n == 0) return
    val k = o.open
    Column(Modifier.fillMaxWidth().padding(horizontal = 12.dp).padding(bottom = 6.dp).clip(RoundedCornerShape(12.dp))
        .background(Palette.Surface).clickable(onClick = onMore).padding(horizontal = 12.dp, vertical = 8.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            val arrow = if (o.now > 0) "▲ " else if (o.now < 0) "▼ " else ""
            Text(arrow + o.verdict, color = callColor(o.now), style = MaterialTheme.typography.headlineSmall,
                fontWeight = FontWeight.Bold)
            if (k != null) {
                Spacer(Modifier.width(10.dp))
                Text(pct2(k.pct), color = if (k.pct >= 0) Palette.Up else Palette.Down,
                    style = MaterialTheme.typography.titleMedium.merge(Numbers), fontWeight = FontWeight.SemiBold)
            }
            Spacer(Modifier.weight(1f))
            Text("How it works", color = Palette.Accent, style = MaterialTheme.typography.labelSmall)
            HideButton(onHide)
        }
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(
                if (k != null) "Target ${k.target.price(f.pd)} (${awayText(k, k.target)}) before stop ${k.stop.price(f.pd)} " +
                    "(${awayText(k, k.stop)}) · ${durationText((f.n - 1 - k.start).coerceAtLeast(0).toDouble() * f.tfSec)} so far"
                else o.reason,
                color = Palette.Dim, style = MaterialTheme.typography.bodySmall.merge(Numbers), maxLines = 2,
                overflow = TextOverflow.Ellipsis, modifier = Modifier.weight(1f))
            AutoTradeChip(onAuto)
        }
        val r = o.record
        val alone = oddsChanceAlone(o)
        Text(
            (if (r.calls > 0) "${r.calls} calls · ${(r.rate * 100).roundToInt()}% came true · ${pct2(r.avg)} a call"
            else "No call answered here yet") +
                (if (alone >= 0) "  ·  by chance ${(alone * 100).roundToInt()}%" else ""),
            color = if (r.calls > 0 && r.avg <= 0) Palette.Warn else Palette.Text,
            style = MaterialTheme.typography.bodySmall.merge(Numbers), maxLines = 2, overflow = TextOverflow.Ellipsis)
    }
}

/** A tapped call: its chance, its target and stop, how it ended, and a ticket while it is still open. */
@Composable
private fun OddsCallCard(k: OddsCall, f: ChartFrame, o: OddsData, modifier: Modifier, onTrade: () -> Unit, onClose: () -> Unit) {
    val col = oddsColor(k.side)
    val end = if (k.open) f.n - 1 else k.end.coerceIn(0, f.n - 1)
    val took = durationText((end - k.start).coerceAtLeast(0).toDouble() * f.tfSec)
    val (word, wordColor) = when {
        k.open -> "Waiting" to col
        k.result > 0 -> "✓ Came true" to Palette.Up
        k.result < 0 -> "✗ Broken" to Palette.Down
        else -> "Ran out of time" to Palette.Dim
    }
    Column(modifier.fillMaxWidth().clip(RoundedCornerShape(16.dp)).background(Palette.Raised)
        .border(1.dp, col.copy(alpha = 0.5f), RoundedCornerShape(16.dp)).padding(14.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text((if (k.side > 0) "▲ " else "▼ ") + oddsCallText(k.side, k.chance), color = col,
                style = MaterialTheme.typography.titleLarge, fontWeight = FontWeight.Bold)
            Spacer(Modifier.width(10.dp))
            Text(word, color = wordColor, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold,
                modifier = Modifier.weight(1f))
            IconButton(onClick = onClose, modifier = Modifier.size(32.dp)) {
                Icon(Icons.Rounded.Close, "close", tint = Palette.Dim)
            }
        }
        Spacer(Modifier.height(4.dp))
        Text("Made ${f.t(k.start).time()} at ${k.entry.price(f.pd)}", style = MaterialTheme.typography.bodySmall.merge(Numbers),
            color = Palette.Text)
        Text("Target ${k.target.price(f.pd)} (${awayText(k, k.target)}) before the stop ${k.stop.price(f.pd)} " +
            "(${awayText(k, k.stop)})", style = MaterialTheme.typography.bodySmall.merge(Numbers), color = Palette.Text)
        val costs = if (o.funding > 0) "fees and funding" else "fees"
        Text(
            when {
                k.open -> "$took so far, ${pct2(k.pct)} now after $costs."
                k.result > 0 -> "Came true in $took: ${pct2(k.pct)} after $costs."
                k.result < 0 -> "The stop came first, after $took: ${pct2(k.pct)} after $costs."
                else -> "Neither in $took: ended at ${k.exit.price(f.pd)}, ${pct2(k.pct)} after $costs."
            },
            style = MaterialTheme.typography.bodySmall.merge(Numbers), color = if (k.open) Palette.Dim else wordColor)
        if (k.open) {
            Spacer(Modifier.height(10.dp))
            Box(Modifier.fillMaxWidth().height(44.dp).clip(RoundedCornerShape(12.dp)).background(col).clickable(onClick = onTrade),
                contentAlignment = Alignment.Center) {
                Text("Trade this call", color = Color(0xFF07090D), fontWeight = FontWeight.Bold)
            }
        }
    }
}

/** About how many kept calls one broken call costs, for a target and stop in day moves (8 coins, 1h, after costs). */
internal fun oddsLossInWins(target: Double, stop: Double): String = if (target >= 0.45) when {
    stop > 1.25 -> "2.6"
    stop > 0.9 -> "1.8"
    else -> "1.4"
} else when {
    stop > 1.25 -> "5"
    stop > 0.9 -> "3.5"
    else -> "3"
}

/** What the Odds chart shows, its rule, its record here against chance, and what was measured before it was built. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun OddsSheet(frame: ChartFrame?, onClose: () -> Unit) {
    val sheet = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    val o = frame?.odds
    val tm = o?.targetMoves ?: 0.3
    val sm = o?.stopMoves ?: 0.75
    val rest = o?.pauseHours ?: 0.0
    ModalBottomSheet(onDismissRequest = onClose, sheetState = sheet, containerColor = Palette.Raised, contentColor = Palette.Text) {
        Column(Modifier.padding(horizontal = 16.dp).padding(bottom = 24.dp).navigationBarsPadding().verticalScroll(rememberScrollState())) {
            Text("Odds chart", style = MaterialTheme.typography.titleLarge)
            Spacer(Modifier.height(6.dp))
            Text("Calls that likely come true: LONG or SHORT with their chance, like SHORT 60%.",
                style = MaterialTheme.typography.bodyMedium)
            for (line in listOf(
                "No candles. Around each close, a glow as bright as the chance price touches that level within a day. " +
                    "Ahead of the last bar, the glow shows where price can reach next.",
                "Each call: a green box from its entry to its target, a faint red one to its stop, and its chance where it " +
                    "was made.",
                "Where it ended: ✓ the target came first, ✗ the stop came first, – neither within ${"%.0f".format(o?.maxDays ?: 7.0)} days. " +
                    "Tap a chance or a mark for the call.",
            )) {
                Row(Modifier.padding(vertical = 3.dp)) {
                    Text("•  ", color = Palette.Accent)
                    Text(line, style = MaterialTheme.typography.bodySmall, color = Palette.Dim)
                }
            }
            SectionTitle("The call")
            Text("A call is made at a bar's close and promises one thing: price touches the target before the stop. The " +
                "target is ${"%.2f".format(tm).trimEnd('0').trimEnd('.')} of a typical day's move from the entry (0.6 on 1h bars " +
                "and longer, 0.3 on shorter ones); the stop is ${if (sm / tm < 1.5) "a little farther" else "farther"}, " +
                "${"%.2f".format(sm).trimEnd('0').trimEnd('.')} day moves the other way. So most calls are answered within a " +
                "day. The chart never looks ahead: each call uses only what was known at its close.",
                style = MaterialTheme.typography.bodySmall)
            SectionTitle("Its stop and its rest")
            Text("The stop and the rest are the Odds trader's (Odds tab, How it trades, Loss control), so this chart shows the " +
                "calls that trader makes. " + (if (sm > 1.25) "Wide" else if (sm > 0.9) "Medium" else "Tight") +
                " stop: a broken call costs about ${oddsLossInWins(tm, sm)} kept ones" +
                (if (sm <= 0.9) ", and fewer calls come true than with a wide one. " else ". ") +
                (if (rest > 0) "After a call that lost, it makes no new call here for ${"%.0f".format(rest)} hours: broken calls " +
                    "come in runs." else "No rest after a call that lost."),
                style = MaterialTheme.typography.bodySmall)
            SectionTitle("Its chance")
            Text("Each call's chance comes from seven readings, all in units of the market's own noise: the trend over 4 to 30 " +
                "days, where price sits in its 7-day range, the move over the last bar, 4 bars and a day, the last bar's " +
                "volume and the last day's noise. They were fitted with the near target and the wide stop, then measured again for " +
                "the target and stop in use, so the chance shown is how often such a call came true with them. A LONG call needs " +
                "${"%.0f".format(kotlin.math.floor((o?.callLong ?: 0.58) * 100))}% or more, a SHORT call " +
                "${"%.0f".format(kotlin.math.floor((o?.callShort ?: 0.59) * 100))}%: the most likely tenth of the bars when it " +
                "was fitted. One call is shown at a time.", style = MaterialTheme.typography.bodySmall)
            SectionTitle("Strict")
            Text("Every candidate call of each side is also traded on paper: in at the close, the target as a resting " +
                "order, the stop as a market order with slippage, ${if ((o?.funding ?: 0.01) > 0) "fees and funding" else "fees"} " +
                "charged. After ${o?.minCalls ?: 30} answered paper calls a side turns on when their evidence reaches " +
                "+${"%.0f".format(o?.proveT ?: 1.0)} and off at −${"%.0f".format(o?.proveT ?: 1.0)}. Until then SHORT is on " +
                "and LONG is off, because LONG calls lost money after fees when it was tested.",
                style = MaterialTheme.typography.bodySmall)
            if (o != null && frame.n > 0) {
                SectionTitle("Its record on ${frame.symbol} ${frame.tf}")
                fun side(name: String, r: com.candlewick.app.core.OddsRecord, on: Boolean) =
                    "$name ${if (on) "on" else "off"}: " + (if (r.calls == 0) "no answered paper call yet."
                    else "${r.calls} paper calls, ${(r.rate * 100).roundToInt()}% came true, ${pct2(r.avg)} a call, " +
                        "evidence ${"%.1f".format(r.t)}.")
                val r = o.record
                for (line in listOf(
                    if (r.calls == 0) "No call of the chart has been answered yet."
                    else "The chart's calls: ${r.calls} answered, ${r.kept} came true (${(r.rate * 100).roundToInt()}%), " +
                        "${r.broken} broken, ${r.ended} ran out of time. ${pct2(r.avg)} a call on average after costs " +
                        "(${pct1(r.sum)} in all, one call at a time). They were given ${(r.chance * 100).roundToInt()}% on average.",
                    side("LONG", o.longs, o.longOn),
                    side("SHORT", o.shorts, o.shortOn),
                )) Text(line, style = MaterialTheme.typography.bodySmall.merge(Numbers), color = Palette.Text,
                    modifier = Modifier.padding(vertical = 2.dp))
                SectionTitle("Chance alone")
                Text(
                    if (o.chanceAllShort < 0 || o.chanceAllLong < 0) "Not enough bars to say how often a call at any bar comes true yet."
                    else "The same target and stop at every bar here came true ${(o.chanceAllShort * 100).roundToInt()}% of " +
                        "the time for SHORT and ${(o.chanceAllLong * 100).roundToInt()}% for LONG (${"%,d".format(o.racesShort)} " +
                        "and ${"%,d".format(o.racesLong)} bars). That much needs no skill: the target is " +
                        "${"%.1f".format(sm / tm)} times closer than the stop. The calls have to beat it to mean something.",
                    style = MaterialTheme.typography.bodySmall)
            }
            SectionTitle("Tested before it was built")
            Text("On 8 coins (BTC, ETH, SOL, BNB, XRP, DOGE, ADA, LINK), Binance 1h bars, one call at a time per coin, " +
                "results in R (the loss at the stop) after fees and funding. The chances were fitted on 2020 to 2023 and judged " +
                "on 2024 to 2026, which played no part in fitting them. With the old wide stop (1.5 day moves) and the near " +
                "target (0.3), 84% came true, but a broken call cost 5.5 kept ones and the losses ate all the wins: −0.012 R a " +
                "call. The tight stop (0.75) with a 48-hour rest made one loss cost 2.9 kept ones: +0.017 R a call. Since 0.13.0 " +
                "the target on 1h bars and longer is twice as far (0.6): 61% come true and a loss costs 1.4 kept ones. Replayed " +
                "as it runs (each month from the year of bars before it) it made +0.039 R a call in 2020-2023 and +0.063 R in " +
                "2024-2026 (1,921 calls), against +0.014 R and +0.016 R with the near target; ahead in 2024 and 2026, about " +
                "flat in 2025, on 5 coins of 8, worst run −45 R. On 678 Binance markets, as the Odds trader runs (the 10 most " +
                "traded, 3 trades open), about 26 R a year in 2024-2026 against 14 R, ahead in every year since 2020. On 15m " +
                "bars the far target did worse, so they keep the near one (+0.019 R a call). Rules that closed trades early " +
                "all did worse.",
                style = MaterialTheme.typography.bodySmall)
            SectionTitle("Be careful")
            Text("A broken call costs more than a kept one earns (about 1.4 times with the far target and the tight stop, 3 " +
                "times with the near one), so it has to come true often just to break even: about 57% on 1h bars, 74% on " +
                "shorter ones. Part of its hit rate is chance, and the edge over chance is thin: a run of broken calls can wipe " +
                "out weeks of kept ones. Bybit fills a take-profit as a market order, which costs part of the edge (about an " +
                "eighth on 1h, most of it with the near target). 1m to 5m charts do not have the history it needs. Nothing " +
                "here promises that the next call comes true.",
                style = MaterialTheme.typography.bodySmall, color = Palette.Dim)
        }
    }
}

// ---- Pulse chart ------------------------------------------------------------------------

private fun tendencyPill(p: com.candlewick.app.core.PulseData): Pair<String, Color> = when {
    p.pairs < 50 -> "Learning this market" to Palette.Dim
    p.tendency > 0 -> "Moves tend to continue · ${(p.sameRate * 100).toInt()}%" to Palette.Accent
    p.tendency < 0 -> "Moves tend to reverse · ${(p.sameRate * 100).toInt()}%" to Palette.Warn
    else -> "No clear tendency · ${(p.sameRate * 100).toInt()}%" to Palette.Dim
}

/** One glance: how much one candle moves, whether moves here continue or reverse, and the forming candle. */
@Composable
private fun PulseStrip(frame: ChartFrame?, onHide: () -> Unit = {}, onMore: () -> Unit) {
    val f = frame ?: return
    val p = f.pulse ?: return
    if (f.n == 0) return
    Column(Modifier.fillMaxWidth().padding(horizontal = 12.dp).padding(bottom = 6.dp).clip(RoundedCornerShape(12.dp))
        .background(Palette.Surface).clickable(onClick = onMore).padding(horizontal = 12.dp, vertical = 8.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            val (text, color) = tendencyPill(p)
            Pill(text, color)
            Pill("${"%.2f".format(p.pct)}% per candle", Palette.Dim)
            Spacer(Modifier.weight(1f))
            Text("How it works", color = Palette.Accent, style = MaterialTheme.typography.labelSmall)
            HideButton(onHide)
        }
        Spacer(Modifier.height(4.dp))
        val full = (f.fill(f.n - 1).coerceIn(0.0, 1.0) * 100).toInt()
        Text("Each candle closes once the price has moved as much as ${"%.0f".format(p.size)} average ${f.tf} candles. " +
            "The forming one is $full% full.",
            color = Palette.Dim, style = MaterialTheme.typography.bodySmall, maxLines = 2, overflow = TextOverflow.Ellipsis)
    }
}

/** What pulse candles are, how to read them, and how they compare with ordinary candles on this market. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun PulseSheet(frame: ChartFrame?, onClose: () -> Unit) {
    val sheet = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    val p = frame?.pulse
    ModalBottomSheet(onDismissRequest = onClose, sheetState = sheet, containerColor = Palette.Raised, contentColor = Palette.Text) {
        Column(Modifier.padding(horizontal = 16.dp).padding(bottom = 24.dp).navigationBarsPadding().verticalScroll(rememberScrollState())) {
            Text("Pulse candles", style = MaterialTheme.typography.titleLarge)
            Spacer(Modifier.height(6.dp))
            Text("Ordinary candles last a fixed time, so a quiet night gives a row of meaningless dashes and a burst of news is " +
                "crammed into one giant candle. A pulse candle lasts a fixed amount of price movement instead: it closes once " +
                "the price has moved as much as ${"%.0f".format(p?.size ?: 4.0)} average candles. Quiet hours merge into one candle, " +
                "busy ones unfold over several, and every candle carries about the same weight, so shapes compare anywhere on the chart.",
                style = MaterialTheme.typography.bodyMedium)
            if (p != null && frame.n > 0) {
                SectionTitle("On ${frame.symbol} ${frame.tf}")
                Text("One candle moves about ${"%.2f".format(p.pct)}% of the price.", style = MaterialTheme.typography.bodySmall)
                Spacer(Modifier.height(4.dp))
                Text(p.characterText, style = MaterialTheme.typography.bodySmall,
                    color = if (p.tendency != 0) Palette.Accent else Palette.Text)
                if (p.qualityText.isNotEmpty()) {
                    SectionTitle("Against ordinary candles")
                    Text(p.qualityText, style = MaterialTheme.typography.bodySmall)
                    Spacer(Modifier.height(8.dp))
                    CompareBar("Size spread", p.sizeVarPulse, p.sizeVarClock)
                    CompareBar("Extreme moves", p.extremePulse * 100, p.extremeClock * 100, suffix = "%")
                    Text("Shorter is better: candles of an even size, and fewer freak moves (beyond 3 standard deviations).",
                        color = Palette.Faint, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
                }
            }
            SectionTitle("How to read it")
            for (line in listOf(
                "Every candle holds the same amount of movement, so a tall body means the movement went one way, and long wicks mean it went back and forth.",
                "Solid candles moved one way; faint ones went back and forth. This is the candle's conviction.",
                "Wide candles took more volume than usual to move the price (effort); narrow ones moved easily.",
                "The candle on the right is still filling: the bar under it shows how full it is. It closes at 100%.",
                "Tap and hold a candle to see how many ordinary candles it merged, how long it took, its conviction and effort.",
                "The time labels are uneven on purpose: busy hours take more room, quiet days less.",
                "The Strategy Lab backtests on these candles when the chart shows them, and the Auto Trader can trade on them. Orders always fill at real prices.",
                "Conviction and effort describe a candle; on their own they do not predict the next one. Whether moves tend to continue or reverse is measured on this market's own history, and is shown only when the evidence is clear.",
            )) {
                Row(Modifier.padding(vertical = 3.dp)) {
                    Text("•  ", color = Palette.Accent)
                    Text(line, style = MaterialTheme.typography.bodySmall, color = Palette.Dim)
                }
            }
        }
    }
}

/** Two horizontal bars: pulse candles against ordinary candles (shorter is better). */
@Composable
private fun CompareBar(label: String, pulse: Double, clock: Double, suffix: String = "") {
    val top = maxOf(pulse, clock, 1e-9)
    Column(Modifier.fillMaxWidth().padding(vertical = 4.dp)) {
        Text(label, style = MaterialTheme.typography.labelMedium, color = Palette.Dim)
        for ((name, v, col) in listOf(Triple("Pulse", pulse, Palette.Accent), Triple("Ordinary", clock, Palette.Faint))) {
            Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.padding(top = 3.dp)) {
                Text(name, style = MaterialTheme.typography.labelSmall, color = Palette.Dim, modifier = Modifier.width(62.dp))
                Box(Modifier.weight(1f).height(10.dp)) {
                    Box(Modifier.fillMaxWidth((v / top).toFloat().coerceIn(0.02f, 1f)).height(10.dp).clip(RoundedCornerShape(5.dp))
                        .background(col))
                }
                Text(" " + (if (suffix == "%") "%.1f".format(v) else "%.2f".format(v)) + suffix,
                    style = MaterialTheme.typography.labelSmall.merge(Numbers), color = Palette.Text, modifier = Modifier.width(52.dp))
            }
        }
    }
}

// ---- Proof chart ------------------------------------------------------------------------

private fun stateText(st: Int, clarity: Float) = when {
    st > 0 -> "Uptrend · ${(clarity * 100).toInt()}% clear"
    st < 0 -> "Downtrend · ${(clarity * 100).toInt()}% clear"
    else -> "No trend · noise"
}

private fun rText(r: Double) = (if (r >= 0) "+" else "−") + "%.2f".format(kotlin.math.abs(r)) + "R"

/** One glance: the state now, the chart's record here, and what it says, in a line or two. */
@Composable
private fun ProofStrip(frame: ChartFrame?, onHide: () -> Unit = {}, onAuto: () -> Unit = {}, onMore: () -> Unit) {
    val f = frame ?: return
    val p = f.proof ?: return
    if (f.n == 0) return
    val st = f.state(f.n - 1)
    val stColor = if (st > 0) Palette.Up else if (st < 0) Palette.Down else Palette.Dim
    Column(Modifier.fillMaxWidth().padding(horizontal = 12.dp).padding(bottom = 6.dp).clip(RoundedCornerShape(12.dp))
        .background(Palette.Surface).clickable(onClick = onMore).padding(horizontal = 12.dp, vertical = 8.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            Pill(stateText(st, f.clarity(f.n - 1)), stColor)
            val l = p.ledger
            if (l.signals > 0) {
                val good = l.finished > 0 && l.avgR > 0
                Pill(if (l.finished > 0) "Strong: ${l.wins}/${l.finished} won · ${rText(l.avgR)}" else "Strong: ${l.open} open",
                    if (good) Palette.Up else Palette.Warn)
            } else {
                Pill("No strong signal yet", Palette.Dim)
            }
            Spacer(Modifier.weight(1f))
            Text("How it works", color = Palette.Accent, style = MaterialTheme.typography.labelSmall)
            HideButton(onHide)
        }
        Spacer(Modifier.height(4.dp))
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(p.verdict, color = Palette.Dim, style = MaterialTheme.typography.bodySmall, maxLines = 2, overflow = TextOverflow.Ellipsis,
                modifier = Modifier.weight(1f))
            AutoTradeChip(onAuto)
        }
    }
}

/** A tapped signal: its record before it fired, what it did, and a ticket with its stop and target. */
@Composable
private fun SignalCard(g: ProofSignal, f: ChartFrame, modifier: Modifier, onTrade: () -> Unit, onClose: () -> Unit) {
    val col = if (g.long) Palette.Up else Palette.Down
    val p = f.proof
    val forming = p?.forming == true && g.bar == f.n - 1
    val recent = g.bar >= f.n - 2 && !g.done
    Column(modifier.fillMaxWidth().clip(RoundedCornerShape(16.dp)).background(Palette.Raised)
        .border(1.dp, col.copy(alpha = 0.5f), RoundedCornerShape(16.dp)).padding(14.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Pill(if (g.long) "LONG" else "SHORT", col)
            Spacer(Modifier.width(8.dp))
            Text(g.setup.replaceFirstChar { it.uppercase() }, style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
            Pill(if (g.strong) "Strong" else "Promising", if (g.strong) col else Palette.Warn)
            IconButton(onClick = onClose, modifier = Modifier.size(32.dp)) {
                Icon(androidx.compose.material.icons.Icons.Rounded.Close, "close", tint = Palette.Dim)
            }
        }
        Spacer(Modifier.height(6.dp))
        Text("Before this signal, the same setup won ${(g.winRate * 100).toInt()}% of ${g.samples} times on this chart, " +
            "${rText(g.avgR)} on average after costs (evidence ${"%.1f".format(g.t)}; strong needs ${"%.1f".format(p?.strongT ?: 2.0)}).",
            style = MaterialTheme.typography.bodySmall, color = Palette.Text)
        Spacer(Modifier.height(4.dp))
        val outcome = when {
            forming -> "This bar has not closed yet: the signal can still disappear."
            g.done -> "What it did: " + (if (g.outcomeR > 0) "won " else "lost ") + rText(g.outcomeR) +
                " after ${g.exitBar - g.bar} bars."
            else -> "Its trade is still running."
        }
        Text(outcome, style = MaterialTheme.typography.bodySmall, color = if (g.done) (if (g.outcomeR > 0) Palette.Up else Palette.Down) else Palette.Dim)
        Spacer(Modifier.height(4.dp))
        Text("Entry ≈ ${g.entry.price(f.pd)}  ·  Stop ${g.stop.price(f.pd)}  ·  Target ${g.target.price(f.pd)}",
            style = MaterialTheme.typography.bodySmall.merge(Numbers), color = Palette.Dim)
        if (recent) {
            Spacer(Modifier.height(10.dp))
            Box(Modifier.fillMaxWidth().height(44.dp).clip(RoundedCornerShape(12.dp)).background(col).clickable(onClick = onTrade),
                contentAlignment = Alignment.Center) {
                Text("Trade this signal", color = Color(0xFF07090D), fontWeight = FontWeight.Bold)
            }
        }
    }
}

/** What the Proof chart shows, its record on this market, the luck check and how often the cone was right. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun ProofSheet(frame: ChartFrame?, onClose: () -> Unit) {
    val sheet = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    val p = frame?.proof
    ModalBottomSheet(onDismissRequest = onClose, sheetState = sheet, containerColor = Palette.Raised, contentColor = Palette.Text) {
        Column(Modifier.padding(horizontal = 16.dp).padding(bottom = 24.dp).navigationBarsPadding().verticalScroll(rememberScrollState())) {
            Text("Proof chart", style = MaterialTheme.typography.titleLarge)
            Spacer(Modifier.height(6.dp))
            if (p != null) {
                Text(p.verdict, style = MaterialTheme.typography.bodyMedium)
                SectionTitle("Its record on ${frame.symbol} ${frame.tf}")
                val l = p.ledger
                Text(
                    if (l.signals == 0) "No strong signal on these bars yet: no setup has earned a clear winning record here. " +
                        "That is the chart being honest, not broken."
                    else "Strong signals shown: ${l.signals}. Finished: ${l.finished}, won ${l.wins}" +
                        (if (l.finished > 0) " (${l.wins * 100 / l.finished}%), ${rText(l.avgR)} per trade on average after costs" else "") +
                        (if (l.open > 0) ". Still open: ${l.open}." else "."),
                    style = MaterialTheme.typography.bodySmall)
                SectionTitle("Luck check")
                val k = p.luck
                Text(
                    if (k.runs == 0) "Not enough bars for the luck check yet."
                    else "The same rules on shuffled prices (the same candles in a random order, so no pattern in them is real) " +
                        "gave ${"%.1f".format(k.per1000)} strong signals per 1000 bars" +
                        (if (k.finished > 0) ", ${rText(k.avgR)} on average" else "") +
                        ". Here: ${"%.1f".format(1000.0 * l.signals / frame.n.coerceAtLeast(1))} per 1000 bars. " +
                        "The real record has to beat this to mean something.",
                    style = MaterialTheme.typography.bodySmall)
                if (p.coneTests > 50) {
                    SectionTitle("Cone accuracy")
                    Text("On this chart, the 90% range held the price ${(p.cone90 * 100).toInt()}% of the time and the 50% range " +
                        "${(p.cone50 * 100).toInt()}% (${p.coneTests} checks, each made only with what was known at the time).",
                        style = MaterialTheme.typography.bodySmall)
                }
            }
            SectionTitle("How to read it")
            for (line in listOf(
                "Candles are the real prices. Faint candles said little (small, quiet, inside the noise); bold ones moved more than usual.",
                "The line is fair value: green while the trend is up, red while down, gray when there is no trend. The gray band around it is the noise: closes inside it mean little.",
                "Triangles are signals. Solid means strong: before it fired, that setup in that direction had already won clearly on this market and timeframe, counting only trades that had finished, with costs. The number is its past win rate. Hollow means promising: some evidence, not enough.",
                "On the bar that is still forming, a signal is drawn hollow: it can still disappear before the bar closes.",
                "The cone on the right is where the price is likely to be over the next 12 bars: 50% of the time inside the darker part, 90% inside the whole cone.",
                "Tap a triangle to see its record and what it did, and to trade it with its stop (1.5 ATR) and target (2R).",
                "Nothing predicts markets. A strong signal is evidence from the past, not a promise; size your trades so a loss is fine.",
            )) {
                Row(Modifier.padding(vertical = 3.dp)) {
                    Text("•  ", color = Palette.Accent)
                    Text(line, style = MaterialTheme.typography.bodySmall, color = Palette.Dim)
                }
            }
        }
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

/** The eye: what to show around the chart. Each choice is remembered. */
@Composable
private fun ShowMenuButton(hasSummary: Boolean, summary: Boolean, labels: Boolean, onSummary: (Boolean) -> Unit,
                           onLabels: (Boolean) -> Unit) {
    var open by remember { mutableStateOf(false) }
    val allShown = labels && (summary || !hasSummary)
    Box {
        Box(Modifier.size(width = 44.dp, height = 38.dp).clip(RoundedCornerShape(12.dp)).background(Palette.Surface)
            .border(1.dp, Palette.Line, RoundedCornerShape(12.dp)).clickable { open = true },
            contentAlignment = Alignment.Center) {
            Icon(if (allShown) Icons.Rounded.Visibility else Icons.Rounded.VisibilityOff, "what to show on the chart",
                tint = if (allShown) Palette.Text else Palette.Accent, modifier = Modifier.size(18.dp))
        }
        androidx.compose.material3.DropdownMenu(open, onDismissRequest = { open = false },
            containerColor = Palette.Raised) {
            Text("Show", color = Palette.Dim, style = MaterialTheme.typography.labelMedium,
                modifier = Modifier.padding(horizontal = 16.dp, vertical = 6.dp))
            ShowItem("Summary above the chart",
                if (hasSummary) "What the chart says now and its record. Tap it for how it works."
                else "Forecast, Odds, Compass, Tide, Pulse and Proof charts have one.", summary) { onSummary(!summary) }
            ShowItem("Text on the chart", "Symbol, prices and readings at the top left. Touching the chart still shows them.",
                labels) { onLabels(!labels) }
        }
    }
}

@Composable
private fun ShowItem(title: String, detail: String, checked: Boolean, onClick: () -> Unit) {
    androidx.compose.material3.DropdownMenuItem(
        text = {
            Column(Modifier.width(220.dp)) {
                Text(title, style = MaterialTheme.typography.bodyMedium, color = Palette.Text)
                Text(detail, style = MaterialTheme.typography.bodySmall, color = Palette.Dim)
            }
        },
        trailingIcon = { androidx.compose.material3.Switch(checked = checked, onCheckedChange = null) },
        onClick = onClick,
    )
}

/** Auto-trade the open chart's own calls: backtested on this market first, then traded in the background. */
@Composable
private fun AutoTradeChip(onClick: () -> Unit) {
    Row(Modifier.padding(start = 6.dp).clip(RoundedCornerShape(8.dp)).background(Palette.Up.copy(alpha = 0.14f))
        .clickable(onClick = onClick).padding(horizontal = 8.dp, vertical = 5.dp), verticalAlignment = Alignment.CenterVertically) {
        Icon(Icons.Rounded.SmartToy, null, tint = Palette.Up, modifier = Modifier.size(14.dp))
        Spacer(Modifier.width(4.dp))
        Text("Auto-trade", color = Palette.Up, style = MaterialTheme.typography.labelSmall, fontWeight = FontWeight.SemiBold)
    }
}

/** The small × on a summary box. */
@Composable
private fun HideButton(onClick: () -> Unit) {
    Box(Modifier.size(26.dp).clip(RoundedCornerShape(13.dp)).clickable(onClick = onClick), contentAlignment = Alignment.Center) {
        Icon(Icons.Rounded.Close, "hide this summary", tint = Palette.Dim, modifier = Modifier.size(16.dp))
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
fun ChartTypeSheet(chart: JSONObject?, remote: Boolean = Repo.remote, serverVersion: String? = null, onClose: () -> Unit) {
    val sheet = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    val type = ChartType.of(chart?.optInt("type") ?: 0)
    // On a VPS whose server is older than a chart type: say so instead of showing another chart.
    val status by com.candlewick.app.core.RemoteLink.status.collectAsState()
    val version = serverVersion ?: status.version
    var needsUpdate by remember { mutableStateOf(false) }
    var refused by remember { mutableStateOf("") }
    ModalBottomSheet(onDismissRequest = onClose, sheetState = sheet, containerColor = Palette.Raised, contentColor = Palette.Text) {
        Column(Modifier.padding(horizontal = 16.dp).padding(bottom = 24.dp).navigationBarsPadding()
            .verticalScroll(rememberScrollState())) {
            Text("Chart type", style = MaterialTheme.typography.titleLarge)
            Spacer(Modifier.height(12.dp))
            for (row in ChartType.menu.chunked(3)) {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.padding(bottom = 8.dp)) {
                    for (t in row) {
                        val on = t == type
                        val missing = remote && !com.candlewick.app.core.ServerVersion.hasChart(version, t)
                        Column(
                            Modifier.weight(1f).clip(RoundedCornerShape(14.dp))
                                .background(if (on) Palette.Accent.copy(alpha = 0.14f) else Palette.Surface)
                                .border(1.dp, if (on) Palette.Accent.copy(alpha = 0.6f) else Palette.Line, RoundedCornerShape(14.dp))
                                .clickable {
                                    needsUpdate = missing
                                    refused = ""
                                    if (!missing) Repo.send("setChart", "type" to t.id, reloadSettings = true,
                                        then = { r -> refused = r.optString("error") })
                                }
                                .padding(10.dp),
                            horizontalAlignment = Alignment.CenterHorizontally,
                        ) {
                            ChartGlyph(t, Modifier.fillMaxWidth().height(40.dp))
                            Spacer(Modifier.height(6.dp))
                            Text(t.label, style = MaterialTheme.typography.labelMedium, color = if (on) Palette.Accent else Palette.Text,
                                maxLines = 1, overflow = TextOverflow.Ellipsis)
                            if (missing) Text("update VPS", style = MaterialTheme.typography.labelSmall, color = Palette.Warn, maxLines = 1)
                        }
                    }
                    repeat(3 - row.size) { Spacer(Modifier.weight(1f)) }
                }
            }
            if (needsUpdate) com.candlewick.app.ui.settings.UpdateServer(version)
            if (refused.isNotEmpty()) Text(refused, color = Palette.Warn, style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.padding(bottom = 8.dp))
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
            if (type == ChartType.Pulse) {
                SectionTitle("Pulse size")
                val size = chart?.optDouble("pulseSize", 4.0) ?: 4.0
                Text("One candle moves as much as this many average candles. Smaller: more, finer candles. Larger: fewer, calmer ones.",
                    color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                Spacer(Modifier.height(8.dp))
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    for (v in listOf(2.0, 3.0, 4.0, 6.0, 8.0))
                        Chip("${v.toInt()}×", size == v, { Repo.send("setChart", "pulseSize" to v, reloadSettings = true) })
                }
                val pct = chart?.optDouble("pulsePctInUse", 0.0) ?: 0.0
                if (pct > 0) Text("In use: about ${"%.2f".format(pct)}% of the price per candle. The Strategy Lab backtests on these " +
                    "candles and the Auto Trader can trade them.", color = Palette.Faint, style = MaterialTheme.typography.bodySmall,
                    modifier = Modifier.padding(top = 6.dp))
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
            ChartType.Proof -> {
                // A noise band around a green fair value, faint and bold candles, a solid signal and a cone.
                val oc = arrayOf(0.70f to 0.62f, 0.62f to 0.66f, 0.66f to 0.46f, 0.47f to 0.44f, 0.44f to 0.30f)
                val bw = size.width * 0.72f / oc.size
                val band = Path().apply {
                    moveTo(0f, y(0.56f)); lineTo(bw * 5f, y(0.24f)); lineTo(bw * 5f, y(0.44f)); lineTo(0f, y(0.78f)); close()
                }
                drawPath(band, Color(0xFF96A0AF).copy(alpha = 0.16f))
                drawLine(Palette.Up, Offset(0f, y(0.67f)), Offset(bw * 5f, y(0.34f)), 2.5f)
                oc.forEachIndexed { i, (o, c) ->
                    val up = c < o
                    val bold = i == 2 || i == 4
                    val col = (if (up) Palette.Up else Palette.Down).copy(alpha = if (bold) 1f else 0.35f)
                    val x = bw * (i + 0.5f)
                    drawLine(col, Offset(x, y(minOf(o, c)) - 4f), Offset(x, y(maxOf(o, c)) + 4f), 1.5f)
                    drawRect(col, Offset(x - bw * 0.3f, y(minOf(o, c))), Size(bw * 0.6f, (y(maxOf(o, c)) - y(minOf(o, c))).coerceAtLeast(2f)))
                }
                val tx = bw * 2.5f; val ty = y(0.80f)
                drawPath(Path().apply { moveTo(tx, ty); lineTo(tx - 5f, ty + 8f); lineTo(tx + 5f, ty + 8f); close() }, Palette.Up)
                val cx = bw * 5f
                val cone = Path().apply { moveTo(cx, y(0.30f)); lineTo(size.width, y(0.08f)); lineTo(size.width, y(0.50f)); close() }
                drawPath(cone, Palette.Accent.copy(alpha = 0.25f))
            }
            ChartType.Pulse -> {
                // Candles of one size: solid when they moved one way, faint when back and forth, wide when heavy;
                // the last one is still filling.
                val oc = arrayOf(0.72f to 0.50f, 0.50f to 0.58f, 0.58f to 0.36f, 0.36f to 0.44f, 0.44f to 0.22f)
                val alpha = floatArrayOf(1f, 0.35f, 1f, 0.35f, 0.9f)
                val widths = floatArrayOf(0.55f, 0.4f, 0.8f, 0.45f, 0.6f)
                val bw = size.width * 0.84f / oc.size
                oc.forEachIndexed { i, (o, c) ->
                    val up = c < o
                    val col = (if (up) Palette.Up else Palette.Down).copy(alpha = alpha[i])
                    val x = bw * (i + 0.5f)
                    drawLine(col, Offset(x, y(minOf(o, c)) - 5f), Offset(x, y(maxOf(o, c)) + 5f), 1.5f)
                    val hw = bw * widths[i] / 2
                    drawRect(col, Offset(x - hw, y(minOf(o, c))), Size(hw * 2, y(maxOf(o, c)) - y(minOf(o, c))))
                }
                val gx = bw * 4.5f
                drawLine(Palette.Line, Offset(gx - bw * 0.45f, y(0.86f)), Offset(gx + bw * 0.45f, y(0.86f)), 4f, cap = StrokeCap.Round)
                drawLine(Palette.Accent, Offset(gx - bw * 0.45f, y(0.86f)), Offset(gx + bw * 0.1f, y(0.86f)), 4f, cap = StrokeCap.Round)
            }
            ChartType.Tide -> {
                // A line that falls (red), goes slack (gray) and rises (green), over a small spectrum.
                val cols = 10
                val cw = size.width / cols
                val lineYs = floatArrayOf(0.18f, 0.26f, 0.36f, 0.40f, 0.38f, 0.40f, 0.33f, 0.24f, 0.14f, 0.06f)
                val lv = intArrayOf(-2, -2, -2, 0, 0, 0, 1, 2, 2, 2)
                for (i in 1 until cols) {
                    val c = when (lv[i]) { 2 -> Palette.Up; 1 -> Palette.Up.copy(alpha = 0.7f); -2 -> Palette.Down; else -> Color(0xFF8A93A3) }
                    drawLine(c, Offset(cw * (i - 0.5f), y(lineYs[i - 1])), Offset(cw * (i + 0.5f), y(lineYs[i])), 2.5f, cap = StrokeCap.Round)
                }
                // Rows: short scales react first, long ones follow.
                val grid = arrayOf(
                    intArrayOf(-1, -2, 0, 0, 1, 0, 2, 3, 2, 2),
                    intArrayOf(-2, -2, -1, 0, 0, 0, 1, 2, 3, 3),
                    intArrayOf(-1, -2, -2, -1, 0, 0, 0, 1, 2, 3),
                    intArrayOf(-1, -1, -2, -2, -1, 0, 0, 0, 1, 2),
                )
                val top = y(0.54f)
                val rh = (size.height - top) / grid.size
                grid.forEachIndexed { r, row ->
                    row.forEachIndexed { i, v ->
                        val base = Color(0xFF1B212B)
                        val c = if (v == 0) base else androidx.compose.ui.graphics.lerp(base, if (v > 0) Palette.Up else Palette.Down,
                            when (kotlin.math.abs(v)) { 1 -> 0.32f; 2 -> 0.68f; else -> 1f })
                        drawRect(c, Offset(cw * i, top + rh * r), Size(cw + 0.5f, rh + 0.5f))
                    }
                }
            }
            ChartType.Forecast -> {
                // Five candles over a phase strip, then the forecast: a line 4+ bars ahead inside its band.
                val oc = arrayOf(0.70f to 0.58f, 0.58f to 0.64f, 0.62f to 0.46f, 0.46f to 0.50f, 0.50f to 0.40f)
                val cw = size.width * 0.56f / oc.size
                oc.forEachIndexed { i, (o, c) ->
                    val up = c < o
                    val col = if (up) Palette.Up else Palette.Down
                    val x = cw * (i + 0.5f)
                    drawLine(col, Offset(x, y(minOf(o, c)) - 4f), Offset(x, y(maxOf(o, c)) + 4f), 1.5f)
                    drawRect(col, Offset(x - cw * 0.3f, y(minOf(o, c))), Size(cw * 0.6f, y(maxOf(o, c)) - y(minOf(o, c))))
                }
                drawRect(Color(0xFF50A0FF).copy(alpha = 0.7f), Offset(0f, y(0.92f)), Size(cw * 2.5f, y(0.08f)))
                drawRect(Palette.Up.copy(alpha = 0.7f), Offset(cw * 2.5f, y(0.92f)), Size(cw * 2.5f, y(0.08f)))
                val x0 = cw * 4.5f; val y0 = y(0.40f); val x1 = size.width * 0.96f
                drawPath(Path().apply { moveTo(x0, y0); lineTo(x1, y(0.02f)); lineTo(x1, y(0.52f)); close() }, Palette.Up.copy(alpha = 0.22f))
                drawLine(Palette.Up, Offset(x0, y0), Offset(x1, y(0.24f)), 2.5f, cap = StrokeCap.Round)
                for (k in 1..4) drawCircle(Palette.Up, if (k == 4) 3.5f else 2f, Offset(x0 + (x1 - x0) * k / 4f, y0 + (y(0.24f) - y0) * k / 4f))
            }
            ChartType.Odds -> {
                // Closes as embers in a soft glow; a call's green box up to its target, ended by a tick.
                val cy = floatArrayOf(0.62f, 0.55f, 0.60f, 0.50f, 0.44f, 0.40f, 0.30f, 0.26f)
                val cw = size.width / cy.size
                val glow = Color(0xFF96B9FF)
                cy.forEachIndexed { i, v ->
                    drawRect(Brush.verticalGradient(listOf(glow.copy(alpha = 0f), glow.copy(alpha = 0.55f), glow.copy(alpha = 0f)),
                        startY = y(v - 0.30f), endY = y(v + 0.30f)), Offset(cw * i, y(v - 0.30f)), Size(cw + 0.5f, y(0.60f)))
                }
                val x0 = cw * 1.5f; val x1 = cw * 6.5f
                drawRect(Palette.Up.copy(alpha = 0.22f), Offset(x0, y(0.30f)), Size(x1 - x0, y(0.25f)))
                drawLine(Palette.Up, Offset(x0, y(0.30f)), Offset(x1, y(0.30f)), 2.5f)
                cy.forEachIndexed { i, v -> drawRect(Color(0xFFECF3FF), Offset(cw * (i + 0.5f) - cw * 0.3f, y(v) - 1.5f), Size(cw * 0.6f, 3f)) }
                val r = size.height * 0.11f
                val c = Offset(x1, y(0.30f))
                drawCircle(Palette.Up, r, c)
                drawLine(Color(0xFF0C0E12), Offset(c.x - r * 0.5f, c.y), Offset(c.x - r * 0.12f, c.y + r * 0.4f), 2f)
                drawLine(Color(0xFF0C0E12), Offset(c.x - r * 0.12f, c.y + r * 0.4f), Offset(c.x + r * 0.52f, c.y - r * 0.42f), 2f)
            }
            ChartType.Compass -> {
                // Pearls on a path, grey while NEUTRAL and green once a LONG call is on, with its arrow.
                val cy = floatArrayOf(0.66f, 0.60f, 0.64f, 0.52f, 0.42f, 0.36f, 0.24f)
                val cw = size.width / cy.size
                for (i in 1 until cy.size) drawLine(if (i > 3) Palette.Up else Color(0xFF808998),
                    Offset(cw * (i - 0.5f), y(cy[i - 1])), Offset(cw * (i + 0.5f), y(cy[i])), 2f)
                cy.forEachIndexed { i, v ->
                    val c = Offset(cw * (i + 0.5f), y(v))
                    if (i >= 3) drawCircle(Palette.Up, size.height * 0.07f, c)
                    else {
                        drawCircle(Palette.Surface, size.height * 0.06f, c)
                        drawCircle(Color(0xFF808998), size.height * 0.06f, c, style = Stroke(1.5f))
                    }
                }
                val tx = cw * 3.5f; val ty = y(cy[3]) + size.height * 0.12f
                drawPath(Path().apply { moveTo(tx, ty); lineTo(tx - 5f, ty + 8f); lineTo(tx + 5f, ty + 8f); close() }, Palette.Up)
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
fun IndicatorSheet(chart: JSONObject?, remote: Boolean = Repo.remote, serverVersion: String? = null, onClose: () -> Unit) {
    val sheet = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    val status by com.candlewick.app.core.RemoteLink.status.collectAsState()
    val version = serverVersion ?: status.version
    // What an older VPS lacks, newest last: it lists only the indicators it has.
    val missing = listOf(
        com.candlewick.app.core.ServerVersion.LEVELS to "Fibonacci clusters and MTF support / resistance",
        com.candlewick.app.core.ServerVersion.PATTERNS to "chart patterns",
        com.candlewick.app.core.ServerVersion.TURTLE_ELLIOTT to "Turtle channels and Elliott waves",
        com.candlewick.app.core.ServerVersion.METHODS to "market profile, Gann HiLo, volume spread analysis, point and figure, " +
            "Renko, pitchfork and smart-money structure",
    ).filter { remote && com.candlewick.app.core.ServerVersion.older(version, it.first) }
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
                // The VPS lists its own indicators: an older server lacks the newer ones.
                if (pane == 0 && missing.isNotEmpty()) item(key = "serverNeedsUpdate") {
                    val parts = missing.map { "${it.second} (server ${it.first})" }
                    Text((if (parts.size > 1) parts.dropLast(1).joinToString(", ") + " and " + parts.last() else parts.first())
                        .replaceFirstChar { it.uppercase() } +
                        " need a newer VPS server; yours runs $version. Update it with: " +
                        com.candlewick.app.core.ServerVersion.UPDATE_COMMAND,
                        color = Palette.Warn, style = MaterialTheme.typography.bodySmall,
                        modifier = Modifier.padding(vertical = 6.dp).testTag("serverNeedsUpdate"))
                }
                items(defs.filter { it.optInt("pane") == pane }, key = { "def" + it.optString("id") }) { d ->
                    Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(12.dp))
                        .clickable { Repo.send("addIndicator", "id" to d.optString("id"), reloadSettings = true) }
                        .padding(vertical = 8.dp)) {
                        Text(d.optString("name"), style = MaterialTheme.typography.bodyLarge)
                        // A tap on the description opens all of it (how it works and, where measured, how it did).
                        var open by remember { mutableStateOf(false) }
                        Text(d.optString("description"), color = Palette.Dim, style = MaterialTheme.typography.bodySmall,
                            maxLines = if (open) Int.MAX_VALUE else 2, overflow = TextOverflow.Ellipsis,
                            modifier = Modifier.clickable { open = !open }.testTag("about_" + d.optString("id")))
                        if (d.optString("description").length > 110)
                            Text(if (open) "Less" else "More", color = Palette.Accent, style = MaterialTheme.typography.bodySmall,
                                modifier = Modifier.clickable { open = !open }.padding(top = 2.dp))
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
            Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                // The whole description: what it draws, its signal lines and, where measured, how it did.
                Text(def.optString("description"), color = Palette.Dim, style = MaterialTheme.typography.bodySmall,
                    modifier = Modifier.testTag("indicatorAbout"))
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
