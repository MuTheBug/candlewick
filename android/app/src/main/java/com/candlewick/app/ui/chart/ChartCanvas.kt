package com.candlewick.app.ui.chart

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.calculateCentroid
import androidx.compose.foundation.gestures.calculatePan
import androidx.compose.foundation.gestures.calculateZoom
import androidx.compose.foundation.gestures.detectDragGesturesAfterLongPress
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Box
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.input.pointer.positionChanged
import androidx.compose.ui.input.pointer.util.VelocityTracker
import androidx.compose.ui.text.TextMeasurer
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.candlewick.app.core.ChartFrame
import com.candlewick.app.core.ChartType
import com.candlewick.app.core.CompassCall
import com.candlewick.app.core.CompassData
import com.candlewick.app.core.FcEvent
import com.candlewick.app.core.ForecastData
import com.candlewick.app.core.OddsCall
import com.candlewick.app.core.OddsData
import com.candlewick.app.core.ProofSignal
import com.candlewick.app.core.Session
import com.candlewick.app.core.TideSignal
import com.candlewick.app.core.compact
import com.candlewick.app.core.durationText
import com.candlewick.app.core.price
import com.candlewick.app.core.time
import com.candlewick.app.ui.theme.Palette
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlin.math.abs
import kotlin.math.ceil
import kotlin.math.exp
import kotlin.math.floor
import kotlin.math.log10
import kotlin.math.max
import kotlin.math.min
import kotlin.math.pow
import kotlin.math.roundToInt
import kotlin.math.sqrt

private const val DEFAULT_BARS = 64f

/** Compass calls last days to weeks: it opens wider and zooms out further. Odds calls last hours to days. */
private fun defaultBars(t: ChartType?) = when (t) {
    ChartType.Compass -> 220f
    ChartType.Odds -> 110f
    else -> DEFAULT_BARS
}
private fun maxBars(t: ChartType?) = when (t) {
    ChartType.Compass -> 1500f
    ChartType.Odds -> 700f
    else -> 420f
}
private const val RIGHT_MARGIN = 4f
private const val PROOF_MARGIN = 15f  // room for the Proof chart's cone
private const val ODDS_MARGIN = 12f   // room for where price can reach next
private const val FORECAST_MARGIN = 11f  // room for the forecast 8 bars ahead and its chip

private fun rightMargin(t: ChartType?) = when (t) {
    ChartType.Proof -> PROOF_MARGIN
    ChartType.Odds -> ODDS_MARGIN
    ChartType.Forecast -> FORECAST_MARGIN
    else -> RIGHT_MARGIN
}

/** Where signal markers were drawn (Proof signals, Tide turns, Compass and Odds calls), so a tap can find them. */
internal class SignalHits {
    val list = ArrayList<Pair<Offset, Any>>()
}

/** The tap targets of the chart drawn last, in its own coordinates (tests tap them like a finger would). */
internal object ChartTaps {
    @Volatile var last: SignalHits? = null
}

/** Keeps the view (which bars are on screen) across frames. */
private class ViewState {
    var right by mutableFloatStateOf(0f)     // index at the right edge of the plot
    var count by mutableFloatStateOf(DEFAULT_BARS)  // bars across the plot
    var priceZoom by mutableFloatStateOf(1f)  // > 1 stretches the price axis
    var series = -1L
    var type: ChartType? = null
    var n = 0
    var firstT = 0.0
    var initialized = false
}

@Composable
fun CandleChart(frame: ChartFrame?, modifier: Modifier = Modifier, onNeedOlder: () -> Unit = {},
                selected: Any? = null, onSignal: (Any?) -> Unit = {}, labels: Boolean = true) {
    val view = remember { ViewState() }
    val hits = remember { SignalHits() }
    ChartTaps.last = hits
    var cross by remember { mutableStateOf<Offset?>(null) }
    val measurer = rememberTextMeasurer(cacheSize = 256)
    val scope = rememberCoroutineScope()
    var fling by remember { mutableStateOf<Job?>(null) }

    // Keep the same bars on screen when history loads or new bars arrive.
    if (frame != null) {
        val n = frame.n
        val firstT = if (n > 0) frame.t(0) else 0.0
        if (!view.initialized || frame.series != view.series || frame.type != view.type) {
            // Each market, timeframe and chart type opens zoomed and scrolled the way you left it.
            val key = viewKey(frame)
            val offset = Session.get("$key.offset", Float.NaN)
            view.right = n - 1 + (if (offset.isNaN()) rightMargin(frame.type) else offset)
            view.count = Session.get("$key.count", defaultBars(frame.type)).coerceIn(12f, maxBars(frame.type))
            view.priceZoom = 1f
            view.initialized = n > 0
            if (n > 0) clampView(view.also { it.n = n })
            cross = null
        } else if (n != view.n) {
            val added = (n - view.n).toFloat()
            val prepended = firstT < view.firstT
            val following = view.right >= view.n - 1 - 0.5f
            if (prepended || following) view.right += added
        }
        view.series = frame.series
        view.type = frame.type
        view.n = n
        view.firstT = firstT
    }

    // Remember the zoom and how far back you scrolled (relative to the latest bar), a moment after you stop.
    LaunchedEffect(frame?.series, frame?.type) {
        val f = frame ?: return@LaunchedEffect
        val key = viewKey(f)
        snapshotFlow { view.count to (view.right - (view.n - 1)) }.distinctUntilChanged().collectLatest { (count, offset) ->
            delay(600)
            if (!view.initialized) return@collectLatest
            Session.put("$key.count", count)
            Session.put("$key.offset", offset)
        }
    }

    // Ask for older history when the left edge comes near the first bar.
    LaunchedEffect(frame?.series) {
        snapshotFlow { (view.right - view.count).toInt() }.distinctUntilChanged().collect { left ->
            val f = frame ?: return@collect
            if (left < 25 && !f.loading && !f.exhausted && f.n > 0) onNeedOlder()
        }
    }

    Box(modifier) {
        Canvas(
            Modifier
                .matchParentSize()
                .testTag("chart")
                .pointerInput(Unit) {
                    // Pan (with fling), pinch zoom, and price-axis stretch.
                    awaitEachGesture {
                        val down = awaitFirstDown(requireUnconsumed = false)
                        fling?.cancel()
                        val axisW = 58.dp.toPx()
                        val onAxis = down.position.x > size.width - axisW
                        val tracker = VelocityTracker()
                        tracker.addPosition(down.uptimeMillis, down.position)
                        var moved = 0f
                        var panning = false
                        var zoomed = false
                        while (true) {
                            val event = awaitPointerEvent()
                            if (event.changes.any { it.isConsumed }) return@awaitEachGesture  // crosshair took over
                            val pressed = event.changes.filter { it.pressed }
                            if (pressed.isEmpty()) break
                            val plotW = size.width - axisW
                            val barW = plotW / view.count
                            if (pressed.size >= 2) {
                                zoomed = true
                                val zoom = event.calculateZoom()
                                val c = event.calculateCentroid(useCurrent = true)
                                val pan = event.calculatePan()
                                if (zoom != 1f && zoom.isFinite()) {
                                    // Keep the bar under the fingers in place.
                                    val anchor = view.right - (plotW - c.x) / barW
                                    val nc = (view.count / zoom).coerceIn(12f, maxBars(view.type))
                                    view.count = nc
                                    view.right = anchor + (plotW - c.x) / (plotW / nc)
                                }
                                view.right -= pan.x / (plotW / view.count)
                                event.changes.forEach { if (it.positionChanged()) it.consume() }
                            } else {
                                val ch = pressed[0]
                                tracker.addPosition(ch.uptimeMillis, ch.position)
                                val d = ch.position - ch.previousPosition
                                if (!panning) {
                                    moved += abs(d.x) + abs(d.y)
                                    if (moved > viewConfiguration.touchSlop) panning = true
                                }
                                if (panning) {
                                    if (onAxis) {
                                        view.priceZoom = (view.priceZoom * (1f - d.y / 300f)).coerceIn(0.25f, 8f)
                                    } else {
                                        view.right -= d.x / barW
                                    }
                                    ch.consume()
                                }
                            }
                            clampView(view)
                        }
                        if (panning && !zoomed && !onAxis) {
                            val v = tracker.calculateVelocity().x
                            if (abs(v) > 300f) {
                                fling = scope.launch {
                                    var vel = v
                                    var last = 0L  // frame times have their own clock: start from the first frame
                                    while (isActive && abs(vel) > 40f) {
                                        androidx.compose.runtime.withFrameNanos { now ->
                                            val dt = if (last == 0L) 1f / 60f else ((now - last) / 1e9f).coerceIn(0f, 0.1f)
                                            last = now
                                            val plotW = size.width - axisW
                                            view.right -= vel * dt / (plotW / view.count)
                                            clampView(view)
                                            vel *= (1f - min(0.9f, 4.5f * dt))
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                .pointerInput(Unit) {
                    detectDragGesturesAfterLongPress(
                        onDragStart = { cross = it },
                        onDrag = { change, amount ->
                            change.consume()
                            cross = (cross ?: change.position) + amount
                        },
                    )
                }
                .pointerInput(Unit) {
                    detectTapGestures(
                        onDoubleTap = {
                            view.right = view.n - 1 + rightMargin(view.type)
                            view.count = defaultBars(view.type)
                            view.priceZoom = 1f
                            cross = null
                        },
                        onTap = { at ->
                            cross = null
                            // A tap on a Proof signal, a Tide turn, or a Compass or Odds call opens its card; anywhere else closes it.
                            val r = 30.dp.toPx()
                            val hit = hits.list.minByOrNull { (o, _) -> (o - at).getDistance() }
                            onSignal(hit?.takeIf { (it.first - at).getDistance() < r }?.second)
                        },
                    )
                },
        ) {
            val f = frame
            // Tap targets are collected afresh while drawing: Compass calls with the bars, Proof signals and Tide turns after.
            hits.list.clear()
            drawRect(Palette.ChartBg)
            if (f == null || f.n == 0) {
                val msg = f?.msg?.ifEmpty { null } ?: "Loading chart..."
                val layout = measurer.measure(msg, TextStyle(color = Palette.Dim, fontSize = 14.sp))
                drawText(layout, topLeft = Offset((size.width - layout.size.width) / 2, (size.height - layout.size.height) / 2))
                return@Canvas
            }
            drawChart(f, view, cross, measurer, hits, selected, labels)
        }
    }
}

internal fun viewKey(f: ChartFrame) = "view.${f.symbol}|${f.tf}|${f.type.id}|${if (f.volumeMode) 1 else 0}"

private fun clampView(v: ViewState) {
    if (v.n <= 0) return
    v.right = v.right.coerceIn(min(v.count * 0.3f, v.n - 1f), v.n - 1 + v.count * 0.6f)
}

// ---------------------------------------------------------------------------

private fun niceStep(range: Double, ticks: Int): Double {
    if (range <= 0 || range.isNaN()) return 1.0
    val raw = range / ticks
    val mag = 10.0.pow(floor(log10(raw)))
    for (m in doubleArrayOf(1.0, 2.0, 2.5, 5.0, 10.0)) if (m * mag >= raw) return m * mag
    return 10 * mag
}

private val label = TextStyle(color = Palette.Dim, fontSize = 10.5.sp, fontFeatureSettings = "tnum")

private fun DrawScope.text(m: TextMeasurer, s: String, x: Float, y: Float, style: TextStyle = label, alignRight: Boolean = false,
                           center: Boolean = false, bg: Color? = null) {
    val layout = m.measure(s, style)
    var px = if (alignRight) x - layout.size.width else if (center) x - layout.size.width / 2 else x
    px = px.coerceIn(0f, size.width - layout.size.width)
    if (bg != null) {
        drawRoundRect(bg, Offset(px - 4f, y - 2f), Size(layout.size.width + 8f, layout.size.height + 4f),
            cornerRadius = androidx.compose.ui.geometry.CornerRadius(6f, 6f))
    }
    drawText(layout, topLeft = Offset(px, y))
}

/** [labels] false: no legend or notes on the chart, except while the crosshair reads a bar. */
private fun DrawScope.drawChart(f: ChartFrame, view: ViewState, cross: Offset?, m: TextMeasurer, hits: SignalHits,
                                selected: Any?, labels: Boolean) {
    val axisW = 58.dp.toPx()
    val timeH = 20.dp.toPx()
    val plotW = size.width - axisW
    val panes = f.panes.take(3)
    val paneH = if (panes.isEmpty()) 0f else min(size.height * 0.2f, 120.dp.toPx())
    val mainTop = 0f
    // Tide: no candles; the price line on top, its spectrum (one row per time scale) under it.
    val tide = if (f.type == ChartType.Tide) f.tide?.takeIf { it.rowOffs.size == it.scales.size && it.rowOffs.isNotEmpty() } else null
    val specH = if (tide == null) 0f else  // a little less of a wide, short screen (landscape)
        ((size.height - timeH - paneH * panes.size) * (if (size.width > size.height * 1.3f) 0.34f else 0.40f))
            .coerceIn(96.dp.toPx(), 280.dp.toPx())
    val mainH = size.height - timeH - paneH * panes.size - specH
    // Compass: no candles or volume; pearls at the closes and the calls.
    val compass = if (f.type == ChartType.Compass) f.compass else null
    // Odds: no candles or volume either; where price can reach, the calls and how they ended.
    val odds = if (f.type == ChartType.Odds) f.odds?.takeIf { it.moveOff >= 0 } else null
    val showVol = f.showVolume && tide == null && compass == null && odds == null
    val barW = plotW / view.count
    val n = f.n
    val first = max(0, floor(view.right - view.count).toInt() - 1)
    val last = min(n - 1, ceil(view.right).toInt() + 1)
    fun x(i: Int) = plotW - (view.right - i + 0.5f) * barW
    fun xd(i: Double) = plotW - (view.right - i.toFloat() + 0.5f) * barW

    // ---- price range of the visible bars (and overlay lines)
    var lo = Double.MAX_VALUE
    var hi = -Double.MAX_VALUE
    var maxVol = 0.0
    for (i in first..last) {
        if (compass != null || odds != null) { lo = min(lo, f.c(i)); hi = max(hi, f.c(i)) }
        else { lo = min(lo, f.l(i)); hi = max(hi, f.h(i)) }
        maxVol = max(maxVol, f.v(i))
    }
    // Compass: the entry of every call made on screen stays in view (its lane is drawn against it).
    if (compass != null) for (k in compass.calls) if (k.start in first..last) { lo = min(lo, k.entry); hi = max(hi, k.entry) }
    // Odds: every target on screen, and both levels of the call open now and of broken calls: their boxes are the point.
    if (odds != null) for (k in odds.calls) {
        val end = if (k.open) n - 1 else k.end
        if (end < first || k.start > last) continue
        lo = min(lo, k.target); hi = max(hi, k.target)
        if (k.open || k.result < 0) { lo = min(lo, k.stop); hi = max(hi, k.stop) }
    }
    for (li in f.lines) if (li.overlay) for (i in first..last) {
        val v = f.line(li, i)
        if (!v.isNaN()) { lo = min(lo, v); hi = max(hi, v) }
    }
    val proof = if (f.type == ChartType.Proof) f.proof else null
    if (proof != null) {
        for (i in first..last) {
            val a = f.bandHi(i); val b = f.bandLo(i)
            if (!a.isNaN() && !b.isNaN()) { hi = max(hi, a); lo = min(lo, b) }
        }
        // The cone, as far as the space after the last bar is on screen.
        val shown = min(proof.coneMid.size, (view.right - (n - 1)).toInt())
        for (k in 0 until shown) { hi = max(hi, proof.coneHi90[k]); lo = min(lo, proof.coneLo90[k]) }
    }
    // Forecast: the band ahead, as far as the space after its last closed bar is on screen.
    val fc = if (f.type == ChartType.Forecast) f.forecast?.takeIf { it.phaseOff >= 0 } else null
    if (fc != null && fc.ok && fc.from < n) {
        val shown = min(fc.path.size, (view.right - fc.from).toInt())
        for (k in 0 until shown) {
            fc.hi.getOrNull(k)?.let { hi = max(hi, it) }
            fc.lo.getOrNull(k)?.let { lo = min(lo, it) }
        }
    }
    if (lo > hi) { lo = f.last * 0.99; hi = f.last * 1.01 }
    if (hi - lo < hi * 1e-6) { hi += hi * 0.001 + 1e-9; lo -= lo * 0.001 + 1e-9 }
    val mid = (hi + lo) / 2
    val half = (hi - lo) / 2 / view.priceZoom
    val padTop = 0.07 * 2 * half
    val padBot = (if (showVol) 0.16 else 0.07) * 2 * half
    val pHi = mid + half + padTop
    val pLo = mid - half - padBot
    fun y(p: Double) = (mainTop + (pHi - p) / (pHi - pLo) * mainH).toFloat()

    // ---- grid and price axis
    val step = niceStep(pHi - pLo, 6)
    var g = ceil(pLo / step) * step
    while (g < pHi) {
        val yy = y(g)
        drawLine(Palette.Grid, Offset(0f, yy), Offset(plotW, yy), 1f)
        text(m, g.price(f.pd), size.width - 6f, yy - 7.sp.toPx(), alignRight = true)
        g += step
    }
    // time axis
    val labelEvery = max(1, ceil(110.dp.toPx() / barW).toInt())
    // Renko, equal-volume and pulse candles are not one timeframe apart: measure the span from their times.
    val spanSec = if (f.indexMode && last > first) (f.t(last) - f.t(first)) / (last - first) * view.count else view.count * f.tfSec.toDouble()
    val pattern = when {
        f.tfSec >= 86400 -> "dd MMM"
        spanSec > 20 * 86400 -> "dd MMM"
        spanSec > 1.5 * 86400 -> "dd MMM HH:mm"
        else -> "HH:mm"
    }
    var i0 = (first / labelEvery) * labelEvery
    while (i0 <= last) {
        if (i0 in 0 until n) {
            val xx = x(i0)
            if (xx in 0f..plotW) {
                drawLine(Palette.Grid, Offset(xx, 0f), Offset(xx, size.height - timeH), 1f)
                text(m, f.t(i0).time(pattern), xx, size.height - timeH + 3.dp.toPx(), center = true)
            }
        }
        i0 += labelEvery
    }

    clipRect(0f, mainTop, plotW, mainTop + mainH) {
        // ---- volume
        if (showVol && maxVol > 0) {
            val volH = mainH * 0.16f
            for (i in first..last) {
                val vh = (f.v(i) / maxVol * volH).toFloat()
                val up = f.c(i) >= f.o(i)
                drawRect((if (up) Palette.Up else Palette.Down).copy(alpha = 0.22f),
                    Offset(x(i) - barW * 0.36f, mainTop + mainH - vh), Size(barW * 0.72f, vh))
            }
        }
        // ---- Proof chart: trend tint, noise band, fair value
        if (proof != null) drawProofUnder(f, first, last, barW, ::x, ::y, mainTop, mainH)
        // ---- bands, then overlay lines
        for (b in f.bands) {
            val la = f.lines.getOrNull(b.a) ?: continue
            val lb = f.lines.getOrNull(b.b) ?: continue
            if (!la.overlay) continue
            // Between two step lines the band steps too: each bar's value holds until the next bar.
            val steps = la.draw == 3 && lb.draw == 3
            for (i in max(first, 1)..last) {
                val a0 = f.line(la, i - 1); val b0 = f.line(lb, i - 1)
                val a1 = if (steps) a0 else f.line(la, i); val b1 = if (steps) b0 else f.line(lb, i)
                if (a0.isNaN() || a1.isNaN() || b0.isNaN() || b1.isNaN()) continue
                val p = Path().apply {
                    moveTo(x(i - 1), y(a0)); lineTo(x(i), y(a1)); lineTo(x(i), y(b1)); lineTo(x(i - 1), y(b0)); close()
                }
                drawPath(p, Color(if ((a0 + a1) >= (b0 + b1)) b.above else b.below))
            }
        }
        for (li in f.lines) if (li.overlay) drawIndicatorLine(f, li, first, last, ::x, { y(it) }, barW)

        // ---- the bars (Tide: the price line, colored by the tide)
        if (tide != null) drawTidePrice(f, first, last, barW, ::x, ::y, mainTop, mainTop + mainH)
        else if (compass != null) drawCompass(f, compass, first, last, barW, ::x, ::y, mainTop, mainH, m, hits,
            selected as? CompassCall, labels || cross != null)
        else if (odds != null) drawOdds(f, odds, first, last, barW, plotW, ::x, ::y, mainTop, mainH, m, hits, selected as? OddsCall)
        else {
            // Forecast: the Wyckoff phase of each bar, a strip along the bottom, under the candles.
            if (fc != null) drawForecastPhases(f, first, last, barW, ::x, mainTop + mainH, m, labels || cross != null)
            drawBars(f, first, last, barW, ::x, ::y, maxVol)
        }
        // ---- Forecast: swings, breaks, Wyckoff events, what came of each forecast, and the line ahead
        if (fc != null) drawForecast(f, fc, first, last, barW, ::x, ::y, m, hits, selected as? FcEvent, labels || cross != null)
        // ---- Pulse chart: how full the forming candle is (it closes at 100%)
        if (f.type == ChartType.Pulse && f.pulse != null && n > 0 && n - 1 in first..last) {
            val i = n - 1
            val full = f.fill(i).coerceIn(0.0, 1.0).toFloat()
            val w = (barW * 0.9f).coerceIn(16.dp.toPx(), 40.dp.toPx())
            val gh = 4.dp.toPx()
            val gy = y(f.l(i)) + 8.dp.toPx()
            val gx = x(i) - w / 2
            val r = androidx.compose.ui.geometry.CornerRadius(gh / 2)
            drawRoundRect(Palette.Line, Offset(gx, gy), Size(w, gh), cornerRadius = r)
            drawRoundRect(Palette.Accent, Offset(gx, gy), Size(max(gh, w * full), gh), cornerRadius = r)
            if (labels || cross != null) text(m, "${(full * 100).roundToInt()}%", x(i), gy + gh + 2.dp.toPx(), TextStyle(color = Palette.Accent, fontSize = 9.5.sp,
                fontWeight = FontWeight.SemiBold), center = true)
        }
        // ---- Proof chart: graded signals and the cone
        if (proof != null) drawProofOver(f, first, last, barW, ::x, ::y, m, hits, selected as? ProofSignal)
        // ---- Tide: where it turned, and for a tapped turn the bars its record counts
        if (tide != null) drawTideTurns(f, first, last, barW, ::x, ::y, mainTop, mainH, m, hits, selected as? TideSignal)
        // ---- chart patterns: each pattern's swings (dashed) and lines, named where it broke out;
        //      Elliott counts: their waves, numbered above highs and below lows
        for (g in f.paths) for (p in g.items) {
            val lo = p.bars.min(); val hi = p.bars.max()
            if (hi < first - 2 || lo > last + 2 || hi >= n) continue
            val path = Path()
            for (k in p.bars.indices) {
                val xx = x(p.bars[k]); val yy = y(p.prices[k])
                if (k == 0) path.moveTo(xx, yy) else path.lineTo(xx, yy)
            }
            drawPath(path, Color(p.color), style = Stroke((p.width * 1.6f).coerceAtLeast(1.5f), cap = StrokeCap.Round,
                pathEffect = if (p.dashed) PathEffect.dashPathEffect(floatArrayOf(9f, 7f)) else null))
            val numbered = p.labels.size == p.bars.size && barW >= 2f
            if (numbered) for (k in p.bars.indices) {
                val t = p.labels[k]
                if (t.isEmpty()) continue
                val nb = if (k > 0) p.prices[k - 1] else if (k + 1 < p.prices.size) p.prices[k + 1] else p.prices[k]
                val high = p.prices[k] >= nb
                val yy = y(p.prices[k])
                text(m, t, x(p.bars[k]), if (high) yy - 14.sp.toPx() else yy + 2f,
                    TextStyle(color = Color(p.color), fontSize = 10.sp, fontWeight = FontWeight.Bold), center = true)
            }
            if (p.text.isNotEmpty() && x(hi) - x(lo) >= 40f && (labels || cross != null)) {
                val ey = y(p.prices.last())
                val gap = if (numbered) 13.sp.toPx() else 0f  // past the last point's number
                text(m, p.text, x(p.bars.last()), if (p.above) ey - 16.sp.toPx() - gap else ey + 3f + gap,
                    TextStyle(color = Color(p.color), fontSize = 9.5.sp, fontWeight = FontWeight.SemiBold), alignRight = true)
            }
        }

        // ---- backtest / AI trades
        for (t in f.trades) {
            val ei = f.indexOfTime(t.et).toDouble()
            val xi = f.indexOfTime(t.xt).toDouble()
            if (xi < first - 2 || ei > last + 2) continue
            val c = if (t.ai) Palette.Violet else if (t.win) Palette.Up else Palette.Down
            val x0 = xd(ei); val x1 = max(xd(xi), x0 + barW)
            if (t.sl > 0) drawRect(Palette.Down.copy(alpha = 0.10f), Offset(x0, min(y(t.ep), y(t.sl))), Size(x1 - x0, abs(y(t.sl) - y(t.ep))))
            if (t.tp > 0 && t.tp != t.ep) drawRect(Palette.Up.copy(alpha = 0.10f), Offset(x0, min(y(t.ep), y(t.tp))), Size(x1 - x0, abs(y(t.tp) - y(t.ep))))
            drawLine(c, Offset(x0, y(t.ep)), Offset(x1, y(t.xp)), 2f, pathEffect = PathEffect.dashPathEffect(floatArrayOf(8f, 6f)))
            drawCircle(c, 4.dp.toPx(), Offset(x0, y(t.ep)))
            drawCircle(c, 3.dp.toPx(), Offset(x1, y(t.xp)), style = Stroke(2f))
            if (barW > 4) text(m, t.label, x0, y(t.ep) + (if (t.long) 6.dp.toPx() else -18.dp.toPx()), TextStyle(color = c, fontSize = 9.5.sp))
        }
        // ---- your fills
        for (mk in f.markers) {
            val i = f.indexOfTime(mk.t)
            if (i < first || i > last) continue
            val c = if (mk.buy) Palette.Up else Palette.Down
            val xx = x(i); val yy = y(mk.price); val s = 5.dp.toPx()
            val p = Path().apply {
                if (mk.buy) { moveTo(xx, yy + 2f); lineTo(xx - s, yy + s * 1.6f); lineTo(xx + s, yy + s * 1.6f) }
                else { moveTo(xx, yy - 2f); lineTo(xx - s, yy - s * 1.6f); lineTo(xx + s, yy - s * 1.6f) }
                close()
            }
            drawPath(p, c)
        }
    }

    // ---- price lines (positions, stops, orders, AI levels) with tags on the axis
    for (pl in f.priceLines) {
        if (pl.price < pLo || pl.price > pHi) continue
        val c = when (pl.kind) {
            "long", "tp" -> Palette.Up
            "short", "sl", "liq" -> Palette.Down
            "order" -> Palette.Warn
            "ai" -> Palette.Violet
            else -> Palette.Dim
        }
        val yy = y(pl.price)
        drawLine(c.copy(alpha = 0.8f), Offset(0f, yy), Offset(plotW, yy), 1.5f, pathEffect = PathEffect.dashPathEffect(floatArrayOf(10f, 8f)))
        text(m, pl.label, 6f, yy - 15.sp.toPx(), TextStyle(color = c, fontSize = 10.sp, fontWeight = FontWeight.SemiBold))
        text(m, pl.price.price(f.pd), size.width - 4f, yy - 7.sp.toPx(), TextStyle(color = Color(0xFF0A0D12), fontSize = 10.sp, fontWeight = FontWeight.Bold),
            alignRight = true, bg = c)
    }

    // ---- last price
    val lastPx = if (f.last > 0) f.last else f.c(n - 1)
    if (lastPx in pLo..pHi) {
        val up = f.c(n - 1) >= f.o(n - 1)
        val c = if (up) Palette.Up else Palette.Down
        val yy = y(lastPx)
        drawLine(c.copy(alpha = 0.7f), Offset(0f, yy), Offset(plotW, yy), 1f, pathEffect = PathEffect.dashPathEffect(floatArrayOf(4f, 4f)))
        text(m, lastPx.price(f.pd), size.width - 4f, yy - 7.sp.toPx(), TextStyle(color = Color.White, fontSize = 10.5.sp, fontWeight = FontWeight.Bold,
            fontFeatureSettings = "tnum"), alignRight = true, bg = c)
    }

    // ---- Tide spectrum
    val crossHi = if (cross != null && cross.x < plotW) ((view.right - (plotW - cross.x) / barW) + 0.0).roundToInt().coerceIn(0, n - 1) else -1
    val tideRows = if (tide != null) TideRows(mainTop + mainH, specH, tide.rowOffs.size, density) else null
    val crossRow = if (tideRows != null && cross != null && crossHi >= 0) tideRows.rowAt(cross.y) else null
    if (tide != null && tideRows != null) drawTideSpectrum(f, first, last, ::x, barW, plotW, tideRows, m, crossHi, crossRow)

    // ---- indicator panes
    panes.forEachIndexed { k, pane ->
        val top = mainH + specH + k * paneH
        drawLine(Palette.Line, Offset(0f, top), Offset(size.width, top), 1f)
        var pmin = pane.min
        var pmax = pane.max
        if (pmin == 0.0 && pmax == 0.0) {
            pmin = Double.MAX_VALUE; pmax = -Double.MAX_VALUE
            for (li in pane.lines) {
                val line = f.lines.getOrNull(li) ?: continue
                for (i in first..last) {
                    val v = f.line(line, i)
                    if (!v.isNaN()) { pmin = min(pmin, v); pmax = max(pmax, v) }
                }
            }
            if (pmin > pmax) { pmin = 0.0; pmax = 1.0 }
            val pad = (pmax - pmin) * 0.1 + 1e-12
            pmin -= pad; pmax += pad
        }
        fun py(v: Double) = (top + 4f + (pmax - v) / (pmax - pmin) * (paneH - 8f)).toFloat()
        clipRect(0f, top, plotW, top + paneH) {
            for (lv in pane.levels) {
                val yy = py(lv)
                drawLine(Palette.Faint.copy(alpha = 0.6f), Offset(0f, yy), Offset(plotW, yy), 1f, pathEffect = PathEffect.dashPathEffect(floatArrayOf(6f, 6f)))
            }
            for (li in pane.lines) {
                val line = f.lines.getOrNull(li) ?: continue
                drawIndicatorLine(f, line, first, last, { x(it) }, { py(it) }, barW, zeroY = py(0.0))
            }
        }
        if (labels || crossHi >= 0) text(m, pane.name, 6f, top + 3f, TextStyle(color = Palette.Dim, fontSize = 10.sp, fontWeight = FontWeight.SemiBold))
        text(m, pmax.compactOrPrice(), size.width - 6f, top + 3f, alignRight = true)
        text(m, pmin.compactOrPrice(), size.width - 6f, top + paneH - 14.sp.toPx(), alignRight = true)
    }

    // ---- legend: symbol, bars, OHLC of the bar under the crosshair (or the last one)
    val hi0 = if (crossHi >= 0) crossHi else n - 1
    val o = f.o(hi0); val h = f.h(hi0); val l = f.l(hi0); val c = f.c(hi0)
    val cc = if (c >= o) Palette.Up else Palette.Down
    val bars = when {
        f.volumeMode -> "  ·  equal-volume ${f.barVolume.compact()}"
        f.type == ChartType.Renko -> "  ·  box ${f.box.price(f.pd)}"
        f.type == ChartType.Proof -> "  ·  Proof"
        tide != null -> "  ·  Tide"
        compass != null -> "  ·  Compass"
        odds != null -> "  ·  Odds"
        fc != null -> "  ·  Forecast"
        f.type == ChartType.Pulse && f.pulse != null -> "  ·  Pulse ${"%.2f".format(f.pulse.pct)}% per candle"
        else -> ""
    }
    val legendBg = Palette.ChartBg.copy(alpha = 0.75f)
    if (labels || crossHi >= 0) {
        text(m, "${f.symbol}  ${f.tf}$bars", 8f, 6f, TextStyle(color = Palette.Text, fontSize = 11.sp, fontWeight = FontWeight.SemiBold), bg = legendBg)
        var ly = 6f + 15.sp.toPx()
        if (tide != null) {
            // The bar: its range and close, and how big its own move was against noise; then the tide on it.
            val zb = f.tideBar(hi0)
            val blv = zLevel(zb)
            text(m, "H ${h.price(f.pd)}  L ${l.price(f.pd)}  C ${c.price(f.pd)}", 8f, ly,
                TextStyle(color = if (blv == 0 || blv == 9) Palette.Text else closeColor(blv), fontSize = 10.5.sp, fontFeatureSettings = "tnum"),
                bg = legendBg)
            ly += 15.sp.toPx()
            val st = f.tideStrength(hi0)
            val lv = tideLevel(st, tide.turnAt)
            val barText = if (zb.isNaN()) "Bar: warming up" else "Bar ${if (zb >= 0) "up" else "down"} ${"%.1f".format(abs(zb))}σ · ${zWord(zb)}"
            val small = TextStyle(fontSize = 10.sp, fontFeatureSettings = "tnum")
            val barStyle = small.copy(color = if (blv == 0 || blv == 9) Palette.Dim else closeColor(blv))
            text(m, barText, 8f, ly, barStyle, bg = legendBg)
            val bw = m.measure(barText, barStyle).size.width
            text(m, "Tide ${if (st.isNaN()) "—" else "%+.2f".format(st)} · ${tideWord(lv)}", 8f + bw + 16f, ly,
                small.copy(color = tideLineColor(lv)), bg = legendBg)
            ly += 15.sp.toPx()
        } else if (compass != null) {
            // The close, then the call held after it and the reading it came from.
            val chg = if (hi0 > 0) (c / f.c(hi0 - 1) - 1) * 100 else 0.0
            text(m, "C ${c.price(f.pd)}  ${if (chg >= 0) "+" else "−"}${"%.2f".format(abs(chg))}%", 8f, ly,
                TextStyle(color = if (chg >= 0) Palette.Up else Palette.Down, fontSize = 10.5.sp, fontFeatureSettings = "tnum"), bg = legendBg)
            ly += 15.sp.toPx()
            val side = f.compassCall.getOrElse(hi0) { 0 }
            val rd = f.compassReading(hi0)
            val small = TextStyle(fontSize = 10.sp, fontFeatureSettings = "tnum", fontWeight = FontWeight.SemiBold)
            val word = when { side > 0 -> "LONG"; side < 0 -> "SHORT"; else -> "NEUTRAL" }
            val callStyle = small.copy(color = callColor(side))
            text(m, word, 8f, ly, callStyle, bg = legendBg)
            val ww = m.measure(word, callStyle).size.width
            val trend = if (rd.isNaN()) "warming up" else "%+.2f".format(rd) + when { rd > 0.5 -> " up"; rd < -0.5 -> " down"; else -> " no clear trend" }
            text(m, "Trend 4–30 days $trend", 8f + ww + 14f, ly, small.copy(color = Palette.Dim, fontWeight = FontWeight.Normal), bg = legendBg)
            ly += 15.sp.toPx()
        } else if (odds != null) {
            // The close, then the chance a call made at it comes true, each side, and the typical day move.
            val chg = if (hi0 > 0) (c / f.c(hi0 - 1) - 1) * 100 else 0.0
            text(m, "C ${c.price(f.pd)}  ${if (chg >= 0) "+" else "−"}${"%.2f".format(abs(chg))}%", 8f, ly,
                TextStyle(color = if (chg >= 0) Palette.Up else Palette.Down, fontSize = 10.5.sp, fontFeatureSettings = "tnum"), bg = legendBg)
            ly += 15.sp.toPx()
            val pl = f.chanceLong(hi0); val ps = f.chanceShort(hi0); val mv = f.oddsMove(hi0)
            val small = TextStyle(fontSize = 10.sp, fontFeatureSettings = "tnum")
            if (pl.isNaN() || ps.isNaN()) text(m, "Chance: warming up", 8f, ly, small.copy(color = Palette.Dim), bg = legendBg)
            else {
                // A side's chance is bright where it clears the bar a call needs.
                val ls = small.copy(color = if (pl >= odds.callLong) Palette.Up else Palette.Dim, fontWeight = FontWeight.SemiBold)
                val ss = small.copy(color = if (ps >= odds.callShort) Palette.Down else Palette.Dim, fontWeight = FontWeight.SemiBold)
                val lt = "LONG ${floor(pl * 100).toInt()}%"
                val st = "SHORT ${floor(ps * 100).toInt()}%"
                // The bar still forming makes no call: its chances are what a call would get if it closed now.
                val head = if (hi0 == n - 1 && odds.forming) "If it closed now:" else "Chance"
                text(m, head, 8f, ly, small.copy(color = Palette.Dim), bg = legendBg)
                var lx = 8f + m.measure(head, small).size.width + 8f
                text(m, lt, lx, ly, ls, bg = legendBg)
                lx += m.measure(lt, ls).size.width + 8f
                text(m, st, lx, ly, ss, bg = legendBg)
                lx += m.measure(st, ss).size.width + 12f
                if (!mv.isNaN()) text(m, "Day move ${"%.1f".format(mv * 100)}%", lx, ly, small.copy(color = Palette.Dim), bg = legendBg)
            }
            ly += 15.sp.toPx()
        } else {
            text(m, "O ${o.price(f.pd)}  H ${h.price(f.pd)}  L ${l.price(f.pd)}  C ${c.price(f.pd)}", 8f, ly,
                TextStyle(color = cc, fontSize = 10.5.sp, fontFeatureSettings = "tnum"), bg = legendBg)
            ly += 16.sp.toPx()
        }
        if (tide != null && crossRow != null && crossHi >= 0) {
            // Reading the spectrum: the move over that span in noise units, and how often noise alone does that.
            val line = if (crossRow < 0) {
                val st = f.tideStrength(crossHi)
                if (st.isNaN()) "Strength: warming up"
                else "Strength ${"%+.2f".format(st)}: how much the scales from ${tide.scales[tide.bandFirst].label} to " +
                    "${tide.scales[tide.bandLast].label} agree"
            } else {
                val z = f.tideZ(crossRow, crossHi)
                val span = tide.scales[crossRow].label
                if (z.isNaN()) "Over $span: warming up"
                else "Over $span: ${if (z >= 0) "up" else "down"} ${"%.1f".format(abs(z))}σ · ${zWord(z)} · " +
                    "noise does this ${chanceText(z)}"
            }
            text(m, line, 8f, ly, TextStyle(color = Palette.Text, fontSize = 10.sp, fontFeatureSettings = "tnum"), bg = legendBg)
            ly += 15.sp.toPx()
        }
        if (fc != null) {
            // The bar's Wyckoff phase, the forecast made at its close, and the close the forecast 4 bars before expected.
            val ph = f.fcPhase(hi0)
            // The bar still forming makes no forecast: it shows the one made at the last close.
            val atForming = fc.forming && hi0 > fc.from
            val z = f.fcZ(if (atForming) fc.from else hi0)
            val ex = f.fcExpect(hi0)
            val small = TextStyle(fontSize = 10.sp, fontFeatureSettings = "tnum")
            val phText = if (ph > 0) ForecastData.phaseName(ph) else "No phase"
            val phStyle = small.copy(color = if (ph > 0) phaseColor(ph) else Palette.Dim, fontWeight = FontWeight.SemiBold)
            text(m, phText, 8f, ly, phStyle, bg = legendBg)
            var lx = 8f + m.measure(phText, phStyle).size.width + 12f
            val head = if (atForming) "Last close's forecast" else "Forecast"
            val zText = when {
                z.isNaN() -> "$head: warming up"
                abs(z) < 0.1077 -> "$head: no clear lean"
                else -> "$head ${if (z > 0) "up" else "down"} ${"%+.2f".format(z)}"
            }
            val zStyle = small.copy(color = if (z.isNaN() || abs(z) < 0.1077) Palette.Dim else if (z > 0) Palette.Up else Palette.Down)
            text(m, zText, lx, ly, zStyle, bg = legendBg)
            lx += m.measure(zText, zStyle).size.width + 12f
            if (!ex.isNaN()) text(m, "Expected here ${ex.price(f.pd)}", lx, ly, small.copy(color = Palette.Dim), bg = legendBg)
            ly += 15.sp.toPx()
        }
        if (f.type == ChartType.Pulse && f.pulse != null) {
            // What this pulse candle is made of and how it moved.
            val z = f.conviction(hi0)
            val k = f.merged(hi0)
            val how = when { abs(z) >= 2 -> "moved one way"; abs(z) >= 1 -> "mostly one way"; else -> "back and forth" }
            val forming = if (hi0 == n - 1) "  ·  forming ${(f.fill(hi0).coerceIn(0.0, 1.0) * 100).roundToInt()}%" else ""
            text(m, "$k candle${if (k == 1) "" else "s"} · ${durationText(f.took(hi0))} · $how (${"%+.1f".format(z)}) · " +
                "effort ${"%.1f".format(f.effort(hi0))}x$forming", 8f, ly,
                TextStyle(color = Palette.Dim, fontSize = 10.sp, fontFeatureSettings = "tnum"), bg = legendBg)
            ly += 15.sp.toPx()
        }
        val shownUid = HashSet<Int>()
        for (li in f.lines) if (li.overlay && shownUid.add(li.uid)) {
            text(m, li.label, 8f, ly, TextStyle(color = Color(li.color), fontSize = 10.sp, fontWeight = FontWeight.SemiBold),
                bg = Palette.ChartBg.copy(alpha = 0.75f))
            ly += 15.sp.toPx()
        }
        for (g in f.paths) if (shownUid.add(g.uid)) {
            text(m, g.label, 8f, ly, TextStyle(color = Color(g.color), fontSize = 10.sp, fontWeight = FontWeight.SemiBold),
                bg = Palette.ChartBg.copy(alpha = 0.75f))
            ly += 15.sp.toPx()
        }
    }

    // ---- crosshair
    if (cross != null && cross.x < plotW && cross.y < size.height - timeH) {
        val xx = x(hi0)
        val dash = PathEffect.dashPathEffect(floatArrayOf(6f, 5f))
        drawLine(Palette.Dim.copy(alpha = 0.8f), Offset(xx, 0f), Offset(xx, size.height - timeH), 1f, pathEffect = dash)
        drawLine(Palette.Dim.copy(alpha = 0.8f), Offset(0f, cross.y), Offset(plotW, cross.y), 1f, pathEffect = dash)
        if (cross.y < mainH) {
            val p = pHi - (cross.y - mainTop) / mainH * (pHi - pLo)
            text(m, p.price(f.pd), size.width - 4f, cross.y - 7.sp.toPx(), TextStyle(color = Color(0xFF0A0D12), fontSize = 10.5.sp,
                fontWeight = FontWeight.Bold), alignRight = true, bg = Palette.Text)
        } else if (tide != null && crossRow != null) {
            // The cell's value on the axis: noise units, or the strength.
            val v = if (crossRow < 0) f.tideStrength(hi0) else f.tideZ(crossRow, hi0)
            val tag = if (v.isNaN()) "—" else if (crossRow < 0) "%+.2f".format(v) else "%+.1fσ".format(v)
            text(m, tag, size.width - 4f, cross.y - 7.sp.toPx(), TextStyle(color = Color(0xFF0A0D12), fontSize = 10.5.sp,
                fontWeight = FontWeight.Bold), alignRight = true, bg = Palette.Text)
        }
        text(m, f.t(hi0).time("dd MMM HH:mm"), xx, size.height - timeH + 2.dp.toPx(), TextStyle(color = Color(0xFF0A0D12), fontSize = 10.sp,
            fontWeight = FontWeight.Bold), center = true, bg = Palette.Text)
    }
}

private fun Double.compactOrPrice(): String = if (abs(this) >= 10000) compact() else if (abs(this) >= 100) "%.0f".format(this) else "%.2f".format(this)

private fun DrawScope.drawIndicatorLine(f: ChartFrame, li: com.candlewick.app.core.IndLine, first: Int, last: Int,
                                        x: (Int) -> Float, y: (Double) -> Float, barW: Float, zeroY: Float = Float.NaN) {
    val color = Color(li.color)
    val w = (li.width * 1.6f).coerceAtLeast(1.5f)
    when (li.draw) {
        1 -> { // histogram
            for (i in first..last) {
                val v = f.line(li, i)
                if (v.isNaN()) continue
                val s = f.sign(li, i)
                val c = when {
                    s > 0 -> Palette.Up.copy(alpha = 0.75f)
                    s < 0 -> Palette.Down.copy(alpha = 0.75f)
                    else -> color.copy(alpha = 0.75f)
                }
                val base = if (zeroY.isNaN()) y(0.0) else zeroY
                val yy = y(v)
                drawRect(c, Offset(x(i) - barW * 0.3f, min(base, yy)), Size(barW * 0.6f, abs(base - yy).coerceAtLeast(1f)))
            }
        }
        2 -> { // dots
            for (i in first..last) {
                val v = f.line(li, i + 0)
                if (!v.isNaN()) drawCircle(color, max(1.5f, min(barW * 0.18f, 3.5f)), Offset(x(i + li.shift), y(v)))
            }
        }
        else -> {
            val path = Path()
            var started = false
            var prevY = 0f
            for (i in first..last) {
                val v = f.line(li, i)
                if (v.isNaN()) { started = false; continue }
                val xx = x(i + li.shift); val yy = y(v)
                if (!started) { path.moveTo(xx, yy); started = true }
                else if (li.draw == 3) {
                    // Each bar's level holds until the next bar; a level that moves starts a new piece
                    // with no vertical joint (a replaced zone is not a wall).
                    path.lineTo(xx, prevY)
                    if (abs(yy - prevY) > 0.5f) path.moveTo(xx, yy)
                }
                else path.lineTo(xx, yy)
                prevY = yy
            }
            drawPath(path, color, style = Stroke(w, cap = StrokeCap.Round))
        }
    }
}

private fun DrawScope.drawBars(f: ChartFrame, first: Int, last: Int, barW: Float, x: (Int) -> Float, y: (Double) -> Float, maxVol: Double) {
    val type = f.type
    when (type) {
        ChartType.Line, ChartType.Step, ChartType.Area, ChartType.Baseline -> {
            val path = Path()
            var px = 0f; var py = 0f
            for (i in first..last) {
                val xx = x(i); val yy = y(f.c(i))
                if (i == first) path.moveTo(xx, yy)
                else if (type == ChartType.Step) { path.lineTo(xx, py); path.lineTo(xx, yy) }
                else path.lineTo(xx, yy)
                px = xx; py = yy
            }
            if (type == ChartType.Area) {
                val fill = Path().apply { addPath(path); lineTo(px, size.height); lineTo(x(first), size.height); close() }
                drawPath(fill, androidx.compose.ui.graphics.Brush.verticalGradient(
                    listOf(Palette.Accent.copy(alpha = 0.35f), Palette.Accent.copy(alpha = 0.02f))))
            }
            if (type == ChartType.Baseline) {
                var lo = Double.MAX_VALUE; var hi = -Double.MAX_VALUE
                for (i in first..last) { lo = min(lo, f.c(i)); hi = max(hi, f.c(i)) }
                val base = (lo + hi) / 2
                val yb = y(base)
                drawLine(Palette.Faint, Offset(0f, yb), Offset(size.width, yb), 1f, pathEffect = PathEffect.dashPathEffect(floatArrayOf(6f, 6f)))
                for (i in first until last) {
                    val a = Offset(x(i), y(f.c(i))); val b = Offset(x(i + 1), y(f.c(i + 1)))
                    val above = (f.c(i) + f.c(i + 1)) / 2 >= base
                    val c = if (above) Palette.Up else Palette.Down
                    val q = Path().apply { moveTo(a.x, a.y); lineTo(b.x, b.y); lineTo(b.x, yb); lineTo(a.x, yb); close() }
                    drawPath(q, c.copy(alpha = 0.16f))
                    drawLine(c, a, b, 3f, cap = StrokeCap.Round)
                }
                return
            }
            drawPath(path, Palette.Accent, style = Stroke(3f, cap = StrokeCap.Round))
        }
        else -> {
            val body = barW * (if (type == ChartType.Renko || f.volumeMode || type == ChartType.Pulse) 0.86f else 0.7f)
            val pulse = type == ChartType.Pulse && f.pulse != null
            for (i in first..last) {
                val o = f.o(i); val c = f.c(i); val h = f.h(i); val l = f.l(i)
                val up = c >= o
                var col = if (up) Palette.Up else Palette.Down
                if (type == ChartType.Hollow && i > 0) col = if (c >= f.c(i - 1)) Palette.Up else Palette.Down
                // Proof chart: candles that say little fade, the ones that matter stand out.
                if (type == ChartType.Proof) col = col.copy(alpha = 0.22f + 0.78f * f.salience(i).coerceIn(0f, 1f))
                val xx = x(i)
                var hw = body / 2
                if (type == ChartType.Volume && maxVol > 0) {
                    // Width follows volume (equal-volume candles are about equal; the filling one is narrower).
                    val share = (f.v(i) / maxVol).coerceIn(0.12, 1.0)
                    hw = (barW * 0.48f * share.toFloat()).coerceAtLeast(1f)
                }
                if (pulse) {
                    // Every pulse candle holds the same movement. Solid when that movement went one way, faint
                    // when it went back and forth; wider when it took more volume than usual to move the price.
                    val oneWay = ((abs(f.conviction(i)) - 0.4) / 1.6).coerceIn(0.0, 1.0).toFloat()
                    col = col.copy(alpha = 0.25f + 0.75f * oneWay)
                    hw = (barW * 0.48f * (0.62 * sqrt(max(0.0, f.effort(i)))).coerceIn(0.3, 1.0).toFloat()).coerceAtLeast(1f)
                }
                val yo = y(o); val yc = y(c); val yh = y(h); val yl = y(l)
                val top = min(yo, yc); val bot = max(max(yo, yc), top + 1.5f)
                when {
                    type == ChartType.Bars -> {
                        drawLine(col, Offset(xx, yh), Offset(xx, yl), 2f)
                        drawLine(col, Offset(xx - hw, yo), Offset(xx, yo), 2f)
                        drawLine(col, Offset(xx, yc), Offset(xx + hw, yc), 2f)
                    }
                    type == ChartType.Renko -> {
                        drawRect(col, Offset(xx - hw, top), Size(hw * 2, bot - top))
                        drawRect(Color.Black.copy(alpha = 0.35f), Offset(xx - hw, top), Size(hw * 2, bot - top), style = Stroke(1f))
                    }
                    hw < 1.3f -> drawLine(col, Offset(xx, yh), Offset(xx, yl), 1.5f)
                    type == ChartType.Hollow && up -> {
                        drawLine(col, Offset(xx, yh), Offset(xx, top), 1.5f)
                        drawLine(col, Offset(xx, bot), Offset(xx, yl), 1.5f)
                        drawRect(col, Offset(xx - hw, top), Size(hw * 2, bot - top), style = Stroke(1.6f))
                    }
                    else -> {
                        drawLine(col, Offset(xx, yh), Offset(xx, yl), 1.6f)
                        drawRoundRect(col, Offset(xx - hw, top), Size(hw * 2, bot - top),
                            cornerRadius = androidx.compose.ui.geometry.CornerRadius(min(2.5f, hw * 0.3f)))
                    }
                }
            }
        }
    }
}

// ---- Proof chart ----------------------------------------------------------------------

private val Noise = Color(0xFF96A0AF)

private fun DrawScope.drawProofUnder(f: ChartFrame, first: Int, last: Int, barW: Float, x: (Int) -> Float, y: (Double) -> Float,
                                     top: Float, height: Float) {
    // Green behind the bars while the trend is up, red while it is down; clearer trends tint more.
    for (i in first..last) {
        val st = f.state(i)
        if (st == 0) continue
        val a = 0.035f + 0.09f * f.clarity(i).coerceIn(0f, 1f)
        drawRect((if (st > 0) Palette.Up else Palette.Down).copy(alpha = a), Offset(x(i) - barW / 2, top), Size(barW + 0.5f, height))
    }
    // The noise band: closes inside it are noise.
    val band = Path()
    val upper = Path()
    val lower = Path()
    var i = max(first, 0)
    while (i <= last) {
        if (f.bandHi(i).isNaN()) { i++; continue }
        var j = i
        while (j + 1 <= last && !f.bandHi(j + 1).isNaN()) j++
        band.moveTo(x(i), y(f.bandHi(i)))
        upper.moveTo(x(i), y(f.bandHi(i)))
        lower.moveTo(x(i), y(f.bandLo(i)))
        for (k in i + 1..j) {
            band.lineTo(x(k), y(f.bandHi(k)))
            upper.lineTo(x(k), y(f.bandHi(k)))
            lower.lineTo(x(k), y(f.bandLo(k)))
        }
        for (k in j downTo i) band.lineTo(x(k), y(f.bandLo(k)))
        band.close()
        i = j + 1
    }
    drawPath(band, Noise.copy(alpha = 0.10f))
    drawPath(upper, Noise.copy(alpha = 0.35f), style = Stroke(1.2f))
    drawPath(lower, Noise.copy(alpha = 0.35f), style = Stroke(1.2f))
    // Fair value, colored by the state.
    val w = 2.4f * density
    for (k in max(first, 1)..last) {
        val a = f.fair(k - 1); val b = f.fair(k)
        if (a.isNaN() || b.isNaN()) continue
        val st = f.state(k)
        val c = if (st > 0) Palette.Up else if (st < 0) Palette.Down else Noise
        drawLine(c, Offset(x(k - 1), y(a)), Offset(x(k), y(b)), w, cap = StrokeCap.Round)
    }
}

private fun DrawScope.drawProofOver(f: ChartFrame, first: Int, last: Int, barW: Float, x: (Int) -> Float, y: (Double) -> Float,
                                    m: TextMeasurer, hits: SignalHits, selected: ProofSignal?) {
    val p = f.proof ?: return
    val n = f.n
    // ---- the cone: where price is likely to be over the next bars (50% and 90%)
    if (p.coneMid.isNotEmpty() && last >= n - 1) {
        val x0 = x(n - 1); val c0 = f.c(n - 1)
        fun xk(k: Int) = x(n + k)
        fun band(lo: List<Double>, hi: List<Double>) = Path().apply {
            moveTo(x0, y(c0))
            for (k in hi.indices) lineTo(xk(k), y(hi[k]))
            for (k in lo.indices.reversed()) lineTo(xk(k), y(lo[k]))
            close()
        }
        drawPath(band(p.coneLo90, p.coneHi90), Palette.Accent.copy(alpha = 0.10f))
        drawPath(band(p.coneLo50, p.coneHi50), Palette.Accent.copy(alpha = 0.18f))
        val mid = Path().apply { moveTo(x0, y(c0)); for (k in p.coneMid.indices) lineTo(xk(k), y(p.coneMid[k])) }
        drawPath(mid, Palette.Accent.copy(alpha = 0.85f), style = Stroke(1.6f * density, pathEffect = PathEffect.dashPathEffect(floatArrayOf(7f, 6f))))
        val end = p.coneMid.size - 1
        val small = TextStyle(color = Palette.Accent.copy(alpha = 0.9f), fontSize = 9.sp, fontWeight = FontWeight.SemiBold)
        text(m, "90%", xk(end) + 4f, y(p.coneHi90[end]) - 6.sp.toPx(), small)
        text(m, "50%", xk(end) + 4f, y(p.coneHi50[end]) - 6.sp.toPx(), small)
    }
    // ---- signals: strong ones solid with their past win rate, promising ones hollow
    for (g in p.signals) {
        if (g.bar < first || g.bar > last) continue
        val col = if (g.long) Palette.Up else Palette.Down
        val xx = x(g.bar)
        val s = (if (g.strong) 6.5f else 4.5f) * density
        val gap = 5f * density
        val tipY = if (g.long) y(f.l(g.bar)) + gap else y(f.h(g.bar)) - gap
        val baseY = if (g.long) tipY + s * 1.6f else tipY - s * 1.6f
        val path = Path().apply { moveTo(xx, tipY); lineTo(xx - s, baseY); lineTo(xx + s, baseY); close() }
        val forming = p.forming && g.bar == n - 1
        if (g == selected) drawCircle(col.copy(alpha = 0.25f), s * 2.6f, Offset(xx, (tipY + baseY) / 2))
        if (g.strong && !forming) drawPath(path, col)
        else drawPath(path, col.copy(alpha = if (g.strong) 1f else 0.7f), style = Stroke(1.6f * density))
        if (g.strong && barW > 3f) {
            val label = "${(g.winRate * 100).roundToInt()}%"
            val ty = if (g.long) baseY + 2f else baseY - 13.sp.toPx()
            text(m, label, xx, ty, TextStyle(color = col, fontSize = 9.5.sp, fontWeight = FontWeight.Bold), center = true)
        }
        hits.list.add(Offset(xx, (tipY + baseY) / 2) to g)
    }
}

// ---- Tide chart -----------------------------------------------------------------------

private val TideSlack = Color(0xFF8A93A3)   // the line while the tide is slack
private val TideNoise = Color(0xFF1B212B)   // a spectrum cell no bigger than noise

/** Strength as a level: ±2 a tide (at or beyond the turn level), ±1 leaning, 0 slack; 9 while warming up. */
internal fun tideLevel(s: Double, turnAt: Double): Int = when {
    s.isNaN() -> 9
    s >= turnAt -> 2
    s >= 0.3 -> 1
    s <= -turnAt -> -2
    s <= -0.3 -> -1
    else -> 0
}

internal fun tideWord(level: Int) = when (level) {
    2 -> "rising tide"
    1 -> "leaning up"
    0 -> "slack"
    -1 -> "leaning down"
    -2 -> "falling tide"
    else -> "warming up"
}

internal fun tideLineColor(level: Int): Color = when (level) {
    2 -> Palette.Up
    1 -> lerp(TideSlack, Palette.Up, 0.6f)
    -1 -> lerp(TideSlack, Palette.Down, 0.6f)
    -2 -> Palette.Down
    9 -> Palette.Faint
    else -> TideSlack
}

/** The move over a span in noise units, as a level: 0 noise, ±1 leaning, ±2 clear, ±3 very clear; 9 not measured yet. */
internal fun zLevel(z: Double): Int = when {
    z.isNaN() -> 9
    z >= 3 -> 3
    z >= 2 -> 2
    z >= 1 -> 1
    z <= -3 -> -3
    z <= -2 -> -2
    z <= -1 -> -1
    else -> 0
}

private val cellColors: Array<Color> = Array(7) { k ->
    val lv = k - 3
    if (lv == 0) TideNoise
    else lerp(TideNoise, if (lv > 0) Palette.Up else Palette.Down, when (abs(lv)) { 1 -> 0.32f; 2 -> 0.68f; else -> 1f })
}

private fun cellColor(level: Int): Color = if (level == 9) Palette.ChartBg else cellColors[level.coerceIn(-3, 3) + 3]

internal fun zWord(z: Double): String {
    val a = abs(z)
    return if (a < 1) "noise" else if (a < 2) "leaning" else if (a < 3) "clear" else "very clear"
}

/** How often noise alone moves at least this far either way: "32% of the time", "1 time in 370". */
internal fun chanceText(z: Double): String {
    val p = erfc(abs(z) / sqrt(2.0))
    if (p >= 0.1) return "${(p * 100).roundToInt()}% of the time"
    if (p < 1e-6) return "almost never"
    val inv = 1 / p
    val mag = 10.0.pow(floor(log10(inv)) - 1)
    return "1 time in ${"%,d".format((kotlin.math.round(inv / mag) * mag).toLong())}"
}

/** The complementary error function (Numerical Recipes' erfcc: relative error below 1.2e-7). */
internal fun erfc(x: Double): Double {
    val z = abs(x)
    val t = 1.0 / (1.0 + 0.5 * z)
    val r = t * exp(-z * z - 1.26551223 + t * (1.00002368 + t * (0.37409196 + t * (0.09678418 + t * (-0.18628806 +
        t * (0.27886807 + t * (-1.13520398 + t * (1.48851587 + t * (-0.82215223 + t * 0.17087277)))))))))
    return if (x >= 0) r else 2.0 - r
}

/** Where the Tide spectrum's rows are: the strength row on top, then one row per time scale, shortest first. */
private class TideRows(val top: Float, val height: Float, val scales: Int, density: Float) {
    private val padTop = 4f * density
    private val gap = 4f * density
    val unit = max(1f, (height - padTop - gap - 3f * density) / (scales + 1.6f))
    val strTop = top + padTop
    val strBottom = strTop + unit * 1.6f
    val rowsTop = strBottom + gap
    fun rowTop(k: Int) = rowsTop + k * unit

    /** The row at [y]: -1 the strength row, 0 until [scales] a time scale, null outside them. */
    fun rowAt(y: Float): Int? = when {
        y >= strTop - gap / 2 && y < strBottom + gap / 2 -> -1
        y >= rowsTop && y < rowsTop + scales * unit -> ((y - rowsTop) / unit).toInt().coerceIn(0, scales - 1)
        else -> null
    }
}

/**
 * Tide bars and the tide line. Each bar is its high-low range with a bright mark where it closed:
 * gray unless its own move since the previous close was bigger than noise, then faint, solid or
 * bright green / red (leaning, clear, very clear: the spectrum's scale). The closes are joined by
 * a line colored by the tide, with a soft fill under it while the tide runs.
 */
private fun DrawScope.drawTidePrice(f: ChartFrame, first: Int, last: Int, barW: Float, x: (Int) -> Float, y: (Double) -> Float,
                                    top: Float, bottom: Float) {
    val td = f.tide ?: return
    // Runs of bars with the same tide, each joined to the bar before so the line has no gaps.
    val runs = ArrayList<Triple<Int, Int, Int>>()
    var i = first
    while (i <= last) {
        val lv = tideLevel(f.tideStrength(i), td.turnAt)
        var j = i
        while (j + 1 <= last && tideLevel(f.tideStrength(j + 1), td.turnAt) == lv) j++
        runs.add(Triple(max(first, i - 1), j, lv))
        i = j + 1
    }
    fun linePath(s: Int, j: Int) = Path().apply {
        moveTo(x(s), y(f.c(s)))
        for (k in s + 1..j) lineTo(x(k), y(f.c(k)))
    }
    // The water: a soft fill under the line while the tide runs (slack water has none).
    for ((s, j, lv) in runs) {
        if (j <= s || !(abs(lv) == 1 || abs(lv) == 2)) continue
        val col = tideLineColor(lv)
        val a = if (abs(lv) == 2) 0.20f else 0.10f
        val fill = Path().apply { addPath(linePath(s, j)); lineTo(x(j), bottom); lineTo(x(s), bottom); close() }
        drawPath(fill, androidx.compose.ui.graphics.Brush.verticalGradient(listOf(col.copy(alpha = a), col.copy(alpha = 0f)),
            startY = top, endY = bottom))
    }
    // The bars.
    val thin = barW < 2.5f
    val w = (barW * 0.62f).coerceIn(1f, 12f * density)
    val minH = 1.5f * density
    val r = androidx.compose.ui.geometry.CornerRadius(min(w / 2, 3f * density))
    for (k in first..last) {
        val lv = zLevel(f.tideBar(k))
        val yh = y(f.h(k)); val yl = y(f.l(k))
        val h = max(yl - yh, minH)
        val col = barColor(lv)
        if (thin) drawLine(col, Offset(x(k), yh), Offset(x(k), yh + h), max(1f, barW * 0.8f))
        else drawRoundRect(col, Offset(x(k) - w / 2, yh), Size(w, h), cornerRadius = r)
    }
    // The tide line over them.
    for ((s, j, lv) in runs) {
        if (j <= s) continue
        drawPath(linePath(s, j), tideLineColor(lv),
            style = Stroke((if (abs(lv) == 2) 2.0f else 1.4f) * density, cap = StrokeCap.Round, join = StrokeJoin.Round))
    }
    // Where each bar closed.
    if (!thin) {
        val tw = w + 3f * density
        val th = max(1.5f * density, min(2.2f * density, barW * 0.3f))
        for (k in first..last) {
            val yc = y(f.c(k))
            drawRect(closeColor(zLevel(f.tideBar(k))), Offset(x(k) - tw / 2, yc - th / 2), Size(tw, th))
        }
    }
}

private val BarNoise = Color(0xFF353D4A)    // a Tide bar whose move was no bigger than noise
private val CloseNoise = Color(0xFFAEB5C2)  // where it closed

/** A Tide bar's color by its own move: gray noise, then leaning, clear and very clear (the spectrum's scale). */
internal fun barColor(level: Int): Color = when (level) {
    9 -> Palette.Line
    0 -> BarNoise
    else -> lerp(BarNoise, if (level > 0) Palette.Up else Palette.Down, when (abs(level)) { 1 -> 0.42f; 2 -> 0.74f; else -> 1f })
}

private fun closeColor(level: Int): Color = when (level) {
    9 -> Palette.Faint
    0 -> CloseNoise
    else -> {
        val c = if (level > 0) Palette.Up else Palette.Down
        when (abs(level)) { 1 -> lerp(CloseNoise, c, 0.6f); 2 -> c; else -> lerp(c, Color.White, 0.35f) }
    }
}

/** Where the tide turned, and for a tapped turn the bars its paper trade covers and how it did. */
private fun DrawScope.drawTideTurns(f: ChartFrame, first: Int, last: Int, barW: Float, x: (Int) -> Float, y: (Double) -> Float,
                                    top: Float, height: Float, m: TextMeasurer, hits: SignalHits, selected: TideSignal?) {
    val td = f.tide ?: return
    val n = f.n
    if (selected != null && selected.bar in 0 until n) {
        val g = selected
        // In at the next bar's open, out at the close `hold` bars later.
        val end = if (g.done) g.exitBar.coerceIn(0, n - 1) else min(n - 1, g.bar + td.hold)
        val oc = if (!g.done) Palette.Accent else if (g.pct > 0) Palette.Up else Palette.Down
        if (end > g.bar) {
            val x0 = x(g.bar) + barW / 2
            val x1 = x(end) + barW / 2
            drawRect(oc.copy(alpha = 0.08f), Offset(x0, top), Size(x1 - x0, height))
            drawLine(oc.copy(alpha = 0.5f), Offset(x1, top), Offset(x1, top + height), 1f,
                pathEffect = PathEffect.dashPathEffect(floatArrayOf(6f, 5f)))
        }
        if (g.done) {
            val e = Offset(x(end), y(f.c(end)))
            drawCircle(oc, 3.5f * density, e)
            text(m, (if (g.pct >= 0) "+" else "−") + "%.2f".format(abs(g.pct)) + "%", e.x, e.y - 20.sp.toPx(),
                TextStyle(color = oc, fontSize = 10.sp, fontWeight = FontWeight.Bold), center = true,
                bg = Palette.ChartBg.copy(alpha = 0.85f))
        }
    }
    for (g in td.signals) {
        if (g.bar < first || g.bar > last || g.bar >= n) continue
        val col = if (g.up) Palette.Up else Palette.Down
        val c = Offset(x(g.bar), y(f.c(g.bar)))
        val r = (if (g.strong) 5.5f else 4.5f) * density
        if (g == selected) drawCircle(col.copy(alpha = 0.25f), r * 2.6f, c)
        // A ring on the line where it turned (solid when strong), and a chevron pointing the new way.
        drawCircle(Palette.ChartBg, r, c)
        if (g.strong) drawCircle(col, r, c) else drawCircle(col, r - density, c, style = Stroke(2f * density))
        val d = if (g.up) -1f else 1f
        val w = 4f * density
        val cy = c.y + d * (r + 6f * density)
        val chev = Path().apply {
            moveTo(c.x - w, cy - d * w * 0.5f); lineTo(c.x, cy + d * w * 0.5f); lineTo(c.x + w, cy - d * w * 0.5f)
        }
        drawPath(chev, col, style = Stroke(2f * density, cap = StrokeCap.Round, join = StrokeJoin.Round))
        if (g.strong && barW > 3f && g.samples > 0) {
            val ty = if (g.up) cy - w - 14.sp.toPx() else cy + w + 2f
            text(m, "${g.wins * 100 / g.samples}%", c.x, ty, TextStyle(color = col, fontSize = 9.5.sp, fontWeight = FontWeight.Bold), center = true)
        }
        hits.list.add(c to g)
    }
}

/** The spectrum: for every bar and time scale, was the move over that span bigger than noise? */
private fun DrawScope.drawTideSpectrum(f: ChartFrame, first: Int, last: Int, x: (Int) -> Float, barW: Float, plotW: Float,
                                       rows: TideRows, m: TextMeasurer, crossBar: Int, crossRow: Int?) {
    val td = f.tide ?: return
    drawLine(Palette.Line, Offset(0f, rows.top), Offset(size.width, rows.top), 1f)
    // Bar edges on whole pixels, so neighbouring cells meet without seams.
    fun edge(i: Int) = (x(i) - barW / 2).roundToInt().toFloat()
    fun runs(y0: Float, y1: Float, level: (Int) -> Int, color: (Int) -> Color) {
        var i = first
        while (i <= last) {
            val lv = level(i)
            var j = i
            while (j + 1 <= last && level(j + 1) == lv) j++
            if (lv != 9) {
                val a = edge(i)
                drawRect(color(lv), Offset(a, y0), Size(edge(j + 1) - a, y1 - y0))
            }
            i = j + 1
        }
    }
    clipRect(0f, rows.top, plotW, rows.top + rows.height) {
        drawRect(Palette.ChartBg, Offset(0f, rows.top), Size(plotW, rows.height))
        runs(rows.strTop.roundToInt().toFloat(), rows.strBottom.roundToInt().toFloat(), { tideLevel(f.tideStrength(it), td.turnAt) }) { lv ->
            when (lv) { 2 -> cellColor(3); 1 -> cellColor(1); -1 -> cellColor(-1); -2 -> cellColor(-3); else -> cellColor(0) }
        }
        for (k in 0 until rows.scales) {
            runs(rows.rowTop(k).roundToInt().toFloat(), rows.rowTop(k + 1).roundToInt().toFloat(), { zLevel(f.tideZ(k, it)) }, ::cellColor)
        }
        // The cell under the crosshair.
        if (crossRow != null && crossBar >= 0) {
            val y0 = if (crossRow < 0) rows.strTop else rows.rowTop(crossRow)
            val y1 = if (crossRow < 0) rows.strBottom else rows.rowTop(crossRow + 1)
            val a = edge(crossBar)
            drawRect(Color.White, Offset(a, y0), Size(max(2f, edge(crossBar + 1) - a), y1 - y0), style = Stroke(1.5f))
        }
    }
    // On the axis: the strength row, then how long each scale is (as many as fit).
    val small = TextStyle(color = Palette.Dim, fontSize = 9.sp, fontFeatureSettings = "tnum")
    text(m, "Tide", size.width - 6f, (rows.strTop + rows.strBottom) / 2 - 6.5.sp.toPx(),
        small.copy(color = Palette.Text, fontWeight = FontWeight.SemiBold), alignRight = true)
    val every = max(1, ceil(11.sp.toPx() / rows.unit).toInt())
    for (k in 0 until rows.scales step every) {
        text(m, td.scales[k].label, size.width - 6f, rows.rowTop(k) + rows.unit / 2 - 6.sp.toPx(), small, alignRight = true)
    }
}

// ---- Compass ------------------------------------------------------------------------------

private val CompassNeutral = Color(0xFF808998)

internal fun callColor(side: Int) = when { side > 0 -> Palette.Up; side < 0 -> Palette.Down; else -> CompassNeutral }

private fun signedPct(v: Double, d: Int = 1) = (if (v >= 0) "+" else "−") + "%.${d}f".format(abs(v)) + "%"

/**
 * Compass: each call's lane (green where the call was ahead of its entry, red where behind), the path through the
 * closes in the colour of the call held, pearls at the closes, an arrow where each call was made and what it made
 * where it ended. A tapped call is highlighted.
 */
private fun DrawScope.drawCompass(f: ChartFrame, cp: CompassData, first: Int, last: Int, barW: Float, x: (Int) -> Float,
                                  y: (Double) -> Float, top: Float, height: Float, m: TextMeasurer, hits: SignalHits,
                                  selected: CompassCall?, labels: Boolean) {
    val n = f.n
    if (n == 0) return
    val calls = f.compassCall
    val from = max(0, first - 1)
    val to = min(n - 1, last + 1)
    // A tapped call: its bars.
    if (selected != null && selected.start in 0 until n) {
        val end = if (selected.open) n - 1 else selected.end.coerceIn(0, n - 1)
        val x0 = x(selected.start); val x1 = max(x(end), x0 + 2f)
        drawRect(callColor(selected.side).copy(alpha = 0.08f), Offset(x0, top), Size(x1 - x0, height))
    }
    // Lanes against the entry.
    val ahead = Path(); val behind = Path()
    for (k in cp.calls) {
        val end = if (k.open) n - 1 else k.end
        if (end < from || k.start > to || k.start !in 0 until n) continue
        val ye = y(k.entry)
        for (j in max(k.start, from) until min(end, to)) {
            val ax = x(j); val ay = y(f.c(j)); val bx = x(j + 1); val by = y(f.c(j + 1))
            val da = k.side * (f.c(j) - k.entry); val db = k.side * (f.c(j + 1) - k.entry)
            fun quad(p: Path, x0: Float, y0: Float, x1: Float, y1: Float) {
                p.moveTo(x0, y0); p.lineTo(x1, y1); p.lineTo(x1, ye); p.lineTo(x0, ye); p.close()
            }
            if ((da >= 0) == (db >= 0)) quad(if (da >= 0) ahead else behind, ax, ay, bx, by)
            else {
                val t = (da / (da - db)).toFloat()
                val mx = ax + (bx - ax) * t
                quad(if (da >= 0) ahead else behind, ax, ay, mx, ye)
                quad(if (db >= 0) ahead else behind, mx, ye, bx, by)
            }
        }
        drawLine(callColor(k.side).copy(alpha = 0.6f), Offset(x(k.start), ye), Offset(x(end), ye), 1.2f * density,
            pathEffect = PathEffect.dashPathEffect(floatArrayOf(6f * density, 5f * density)))
    }
    drawPath(ahead, Palette.Up.copy(alpha = 0.17f))
    drawPath(behind, Palette.Down.copy(alpha = 0.17f))
    // The path through the closes, in runs of the same call.
    var j = max(1, from)
    while (j <= to) {
        val side = calls[j - 1]
        val p = Path().apply { moveTo(x(j - 1), y(f.c(j - 1))) }
        while (j <= to && calls[j - 1] == side) { p.lineTo(x(j), y(f.c(j))); j++ }
        drawPath(p, if (side == 0) CompassNeutral.copy(alpha = 0.7f) else callColor(side),
            style = Stroke((if (side == 0) 1.3f else 2f) * density, cap = StrokeCap.Round, join = StrokeJoin.Round))
    }
    // Pearls: solid while a call is on, small rings while NEUTRAL.
    val r = (barW * 0.34f).coerceIn(0f, 4.5f * density)
    if (r >= 1.6f * density) for (i in first..min(last, n - 1)) {
        val c = Offset(x(i), y(f.c(i)))
        val side = calls[i]
        if (side == 0) {
            drawCircle(Palette.ChartBg, r * 0.8f, c)
            drawCircle(CompassNeutral, r * 0.8f, c, style = Stroke(1.2f * density))
        } else drawCircle(callColor(side), r, c)
    }
    // Where each call was made: an arrow pointing its way. Tapping it opens the call's card.
    val a = (barW * 0.5f).coerceIn(4.5f * density, 7f * density)
    for (k in cp.calls) {
        if (k.start < first || k.start > last || k.start >= n) continue
        val c = Offset(x(k.start), y(f.c(k.start)))
        val d = if (k.side > 0) 1f else -1f
        val tip = Offset(c.x, c.y + d * (r + 3f * density))
        val tri = Path().apply {
            moveTo(tip.x, tip.y); lineTo(tip.x - a, tip.y + d * a * 1.5f); lineTo(tip.x + a, tip.y + d * a * 1.5f); close()
        }
        if (k == selected) drawCircle(callColor(k.side).copy(alpha = 0.25f), a * 2.6f, Offset(tip.x, tip.y + d * a))
        drawPath(tri, callColor(k.side))
        drawPath(tri, Palette.ChartBg, style = Stroke(1f * density))
        hits.list.add(Offset(tip.x, tip.y + d * a) to k)
    }
    // What each call made, where it ended (the call now: at the last bar).
    var lastRight = -1e9f
    val style = TextStyle(fontSize = 9.5.sp, fontWeight = FontWeight.Bold, fontFeatureSettings = "tnum")
    for (k in cp.calls) {
        val end = if (k.open) n - 1 else k.end
        if (end < first || end > last || end >= n) continue
        val e = Offset(x(end), y(f.c(end)))
        val won = k.pct > 0
        val col = if (won) Palette.Up else Palette.Down
        if (!k.open) drawRect(col, Offset(e.x - 2.5f * density, e.y - 2.5f * density), Size(5f * density, 5f * density))
        if (!labels && !k.open) continue
        val txt = if (k.open) (if (k.side > 0) "LONG " else "SHORT ") + signedPct(k.pct) else signedPct(k.pct)
        val w = m.measure(txt, style).size.width
        val above = f.c(end) >= k.entry
        val ty = if (above) e.y - 22f * density else e.y + 8f * density
        val tx = if (k.open) min(e.x - w / 2f, size.width - w - 70f * density) else e.x - w / 2f
        if (tx > lastRight + 4f || k.open) {
            if (k.open) text(m, txt, tx, ty, style.copy(color = Color(0xFF07090D)), bg = callColor(k.side))
            else text(m, txt, tx, ty, style.copy(color = col), bg = Palette.ChartBg.copy(alpha = 0.85f))
            lastRight = tx + w
        }
    }
}


// ---- Odds ---------------------------------------------------------------------------------

private val Reach = Color(0xFF96B9FF)
private val OddsInk = Color(0xFF0C0E12)
private val OddsEnded = Color(0xFF808998)

/** The levels of the reach, in typical day moves from the close. */
private val ReachSteps = doubleArrayOf(0.0, 0.05, 0.12, 0.2, 0.3, 0.42, 0.56, 0.72, 0.9, 1.15, 1.5)

/**
 * How bright the reach is at each level: the chance price touches a level that many day moves away within a day (a
 * random walk's touch chance, twice the chance of ending beyond it), cubed so the likely levels glow and the long
 * shots fade out.
 */
private val ReachAlpha = FloatArray(ReachSteps.size) {
    val c = erfc(ReachSteps[it] / sqrt(2.0))
    (175.0 / 255.0 * c * c * c).toFloat()
}

/** A column of reach around [close]: as bright as the chance price touches each level, [m] the move (log units). */
private fun DrawScope.reachColumn(xl: Float, xr: Float, close: Double, m: Double, strength: Float, y: (Double) -> Float) {
    val k = ReachSteps.size - 1
    val top = y(close * exp(ReachSteps[k] * m))
    val bottom = y(close * exp(-ReachSteps[k] * m))
    if (bottom - top < 1f || xr <= xl) return
    val stops = ArrayList<Pair<Float, Color>>(2 * k + 1)
    for (j in k downTo 0) stops.add(((y(close * exp(ReachSteps[j] * m)) - top) / (bottom - top)).coerceIn(0f, 1f) to
        Reach.copy(alpha = ReachAlpha[j] * strength))
    for (j in 1..k) stops.add(((y(close * exp(-ReachSteps[j] * m)) - top) / (bottom - top)).coerceIn(0f, 1f) to
        Reach.copy(alpha = ReachAlpha[j] * strength))
    drawRect(Brush.verticalGradient(*stops.toTypedArray(), startY = top, endY = bottom), Offset(xl, top), Size(xr - xl, bottom - top))
}

internal fun oddsColor(side: Int) = if (side > 0) Palette.Up else Palette.Down

/** A tick in a circle (kept), a cross (broken) or a dash (ended unanswered). */
private fun DrawScope.resultBadge(c: Offset, result: Int, r: Float) {
    drawCircle(when { result > 0 -> Palette.Up; result < 0 -> Palette.Down; else -> OddsEnded }, r, c)
    val w = max(1.5f, r * 0.28f)
    val ink = OddsInk
    when {
        result > 0 -> {
            drawLine(ink, Offset(c.x - r * 0.5f, c.y), Offset(c.x - r * 0.12f, c.y + r * 0.4f), w, cap = StrokeCap.Round)
            drawLine(ink, Offset(c.x - r * 0.12f, c.y + r * 0.4f), Offset(c.x + r * 0.52f, c.y - r * 0.42f), w, cap = StrokeCap.Round)
        }
        result < 0 -> {
            drawLine(ink, Offset(c.x - r * 0.42f, c.y - r * 0.42f), Offset(c.x + r * 0.42f, c.y + r * 0.42f), w, cap = StrokeCap.Round)
            drawLine(ink, Offset(c.x - r * 0.42f, c.y + r * 0.42f), Offset(c.x + r * 0.42f, c.y - r * 0.42f), w, cap = StrokeCap.Round)
        }
        else -> drawLine(ink, Offset(c.x - r * 0.45f, c.y), Offset(c.x + r * 0.45f, c.y), w, cap = StrokeCap.Round)
    }
}

/** "SHORT 88%": a side and the chance it was given, rounded down. */
internal fun oddsCallText(side: Int, chance: Double) =
    if (side == 0) "NEUTRAL" else "${if (side > 0) "LONG" else "SHORT"} ${floor(chance * 100).toInt()}%"

/** The colour of a Wyckoff phase: accumulation blue, markup green, distribution amber, markdown red. */
internal fun phaseColor(p: Int) = when (p) {
    1 -> Color(0xFF50A0FF)
    2 -> Palette.Up
    3 -> Color(0xFFF5AA3C)
    4 -> Palette.Down
    else -> Palette.Faint
}

/** Forecast: the Wyckoff phase of each bar, a strip along the bottom, named where a phase of 5+ bars starts. */
private fun DrawScope.drawForecastPhases(f: ChartFrame, first: Int, last: Int, barW: Float, x: (Int) -> Float, bottom: Float,
                                         m: TextMeasurer, labels: Boolean) {
    val h = 5.dp.toPx()
    for (i in first..last) {
        val p = f.fcPhase(i)
        if (p == 0) continue
        drawRect(phaseColor(p).copy(alpha = 0.6f), Offset(x(i) - barW / 2, bottom - h), Size(barW + 0.5f, h))
    }
    if (!labels) return
    var lastX = -1e9f
    for (i in max(first, 1)..last) {
        val p = f.fcPhase(i)
        if (p == 0 || p == f.fcPhase(i - 1)) continue
        var j = i
        while (j < f.n && f.fcPhase(j) == p && j - i < 5) j++
        if (j - i < 5) continue
        val xx = x(i)
        if (xx - lastX < 90.dp.toPx()) continue
        text(m, ForecastData.phaseName(p), xx + 2f, bottom - h - 13.sp.toPx(),
            TextStyle(color = phaseColor(p).copy(alpha = 0.85f), fontSize = 9.sp, fontWeight = FontWeight.SemiBold))
        lastX = xx
    }
}

/**
 * Forecast: breaks of a swing (dashed, BOS or CHoCH), swing highs and lows (HH, HL, LH, LL), Wyckoff events (tags a
 * tap opens), a dotted line of what each forecast expected 4 bars later, and the forecast 1 to 8 bars ahead in its band.
 */
private fun DrawScope.drawForecast(f: ChartFrame, fc: ForecastData, first: Int, last: Int, barW: Float, x: (Int) -> Float,
                                   y: (Double) -> Float, m: TextMeasurer, hits: SignalHits, selected: FcEvent?, labels: Boolean) {
    val n = f.n
    val small = TextStyle(fontSize = 9.sp, fontWeight = FontWeight.SemiBold)
    // Labels are skipped where they would sit on one already drawn.
    val taken = ArrayList<androidx.compose.ui.geometry.Rect>()
    fun free(r: androidx.compose.ui.geometry.Rect): Boolean {
        if (taken.any { it.overlaps(r) }) return false
        taken.add(r)
        return true
    }
    val plotW = size.width - 58.dp.toPx()
    // ---- breaks
    for (b in fc.breaks) {
        if (b.bar < first || b.from > last || b.bar >= n) continue
        val col = (if (b.dir > 0) Palette.Up else Palette.Down).copy(alpha = if (b.choch) 0.9f else 0.6f)
        val x0 = x(b.from); val x1 = x(b.bar); val yy = y(b.level)
        drawLine(col, Offset(x0, yy), Offset(x1, yy), (if (b.choch) 1.6f else 1f) * density,
            pathEffect = PathEffect.dashPathEffect(if (b.choch) floatArrayOf(12f, 6f) else floatArrayOf(6f, 6f)))
        if (labels) {
            val word = if (b.choch) "CHoCH" else "BOS"
            val st = small.copy(color = col)
            val sz = m.measure(word, st).size
            val a = max(x0, 0f); val z = min(x1, plotW)
            val ty = if (b.dir > 0) yy - 13.sp.toPx() else yy + 1.dp.toPx()
            val cx = (a + z) / 2
            if (z - a > sz.width + 6f && free(androidx.compose.ui.geometry.Rect(cx - sz.width / 2f - 2f, ty, cx + sz.width / 2f + 2f, ty + sz.height)))
                text(m, word, cx, ty, st, center = true)
        }
    }
    // ---- swings
    if (labels && barW >= 3f) for (w in fc.swings) {
        if (w.bar < first || w.bar > last || w.label == 0) continue
        val col = (if (w.up) Palette.Up else Palette.Down).copy(alpha = 0.85f)
        val yy = y(w.price)
        val st = small.copy(color = col)
        val sz = m.measure(w.word, st).size
        val ty = if (w.high) yy - 15.sp.toPx() else yy + 3.dp.toPx()
        val xx = x(w.bar)
        if (free(androidx.compose.ui.geometry.Rect(xx - sz.width / 2f - 1f, ty, xx + sz.width / 2f + 1f, ty + sz.height)))
            text(m, w.word, xx, ty, st, center = true)
    }
    // ---- Wyckoff events: under the bar (spring, weakness, selling climax) or over it
    for (e in fc.events) {
        if (e.bar < first || e.bar > last || e.bar >= n) continue
        val bg = if (e.bull) Color(0xFF50A0FF) else Color(0xFFF5AA3C)
        val st = TextStyle(color = Color(0xFF0C0E12), fontSize = 9.sp, fontWeight = FontWeight.Bold)
        val ts = m.measure(e.name, st).size
        val xx = x(e.bar)
        val gap = 16.dp.toPx()
        val top = if (e.low) y(f.l(e.bar)) + gap else y(f.h(e.bar)) - gap - ts.height
        val sel = selected != null && selected.bar == e.bar && selected.kind == e.kind
        val r = androidx.compose.ui.geometry.CornerRadius(4f, 4f)
        val a = Offset(xx - ts.width / 2f - 4f, top - 1f)
        val sz = Size(ts.width + 8f, ts.height + 2f)
        drawRoundRect(bg.copy(alpha = if (sel) 1f else 0.88f), a, sz, cornerRadius = r)
        if (sel) drawRoundRect(Palette.Text, a, sz, cornerRadius = r, style = Stroke(1.5f * density))
        drawText(m.measure(e.name, st), topLeft = Offset(xx - ts.width / 2f, top))
        hits.list.add(Offset(xx, top + ts.height / 2f) to e)
    }
    // ---- what each forecast expected 4 bars later, a faint dotted line to hold against the candles
    run {
        val p = Path()
        var open = false
        for (i in first..last) {
            val v = f.fcExpect(i)
            if (v.isNaN()) { open = false; continue }
            if (open) p.lineTo(x(i), y(v)) else p.moveTo(x(i), y(v))
            open = true
        }
        drawPath(p, Color(0xFFC8CDD7).copy(alpha = 0.45f),
            style = Stroke(1f * density, pathEffect = PathEffect.dashPathEffect(floatArrayOf(2f * density, 3f * density))))
    }
    // ---- the forecast: from the last closed bar, 1 to 8 bars ahead, inside the band where 8 in 10 closes landed
    if (!fc.ok || fc.from >= n || fc.path.isEmpty() || fc.lo.size != fc.path.size || fc.hi.size != fc.path.size) return
    if (fc.from + fc.path.size < first) return
    val col = if (fc.strength == 0) Color(0xFFBEC4CE) else if (fc.dir > 0) Palette.Up else Palette.Down
    val x0 = x(fc.from); val y0 = y(fc.base)
    fun xk(k: Int) = x(fc.from + 1 + k)
    val band = Path().apply {
        moveTo(x0, y0)
        for (k in fc.hi.indices) lineTo(xk(k), y(fc.hi[k]))
        for (k in fc.lo.indices.reversed()) lineTo(xk(k), y(fc.lo[k]))
        close()
    }
    drawPath(band, col.copy(alpha = 0.13f))
    val edge = Stroke(1f * density)
    drawPath(Path().apply { moveTo(x0, y0); for (k in fc.hi.indices) lineTo(xk(k), y(fc.hi[k])) }, col.copy(alpha = 0.45f), style = edge)
    drawPath(Path().apply { moveTo(x0, y0); for (k in fc.lo.indices) lineTo(xk(k), y(fc.lo[k])) }, col.copy(alpha = 0.45f), style = edge)
    drawPath(Path().apply { moveTo(x0, y0); for (k in fc.path.indices) lineTo(xk(k), y(fc.path[k])) }, col,
        style = Stroke(2.4f * density, cap = androidx.compose.ui.graphics.StrokeCap.Round, join = androidx.compose.ui.graphics.StrokeJoin.Round))
    val judge = (fc.judge - 1).coerceIn(0, fc.path.size - 1)
    for (k in fc.path.indices) drawCircle(col, (if (k == judge) 4f else 2.4f) * density, Offset(xk(k), y(fc.path[k])))
    // The chip: the move expected in 4 bars, by the 4th dot.
    val chip = "${if (fc.move >= 0) "+" else "−"}${"%.2f".format(abs(fc.move))}% in ${fc.judge} bars"
    val cs = TextStyle(color = Color(0xFF0C0E12), fontSize = 9.5.sp, fontWeight = FontWeight.Bold, fontFeatureSettings = "tnum")
    val pj = Offset(xk(judge), y(fc.path[judge]))
    // Beside the 4th dot, kept inside the plot (the price axis is outside the clip).
    val cw = m.measure(chip, cs).size.width
    val cx = min(pj.x + 6.dp.toPx(), plotW - cw - 6f)
    text(m, chip, cx, if (fc.dir >= 0) pj.y - 22.dp.toPx() else pj.y + 8.dp.toPx(), cs, bg = col.copy(alpha = 0.92f))
    if (labels) {
        val end = fc.path.size - 1
        text(m, "80%", xk(end) + 4f, y(fc.hi[end]) - 6.sp.toPx(), small.copy(color = col.copy(alpha = 0.8f)))
    }
}

/**
 * Odds: no candles. Around each close, a glow as bright as the chance price touches that level within a day; ahead of
 * the last bar, where it can reach by then. Each call: green from its entry to the target, faint red to the stop, its
 * chance where it was made and a tick (came true), a cross (the stop came first) or a dash (neither) where it ended.
 * Tapping a chance or a result opens the call's card.
 */
private fun DrawScope.drawOdds(f: ChartFrame, od: OddsData, first: Int, last: Int, barW: Float, plotW: Float, x: (Int) -> Float,
                               y: (Double) -> Float, top: Float, height: Float, m: TextMeasurer, hits: SignalHits,
                               selected: OddsCall?) {
    val n = f.n
    if (n == 0) return
    val from = max(0, first - 1)
    val to = min(n - 1, last + 1)
    val half = barW / 2
    // A tapped call: its bars.
    if (selected != null && selected.start in 0 until n) {
        val x0 = x(selected.start)
        val x1 = if (selected.open) plotW else max(x(selected.end.coerceIn(0, n - 1)), x0 + 2f)
        drawRect(oddsColor(selected.side).copy(alpha = 0.10f), Offset(x0, top), Size(x1 - x0, height))
    }
    // Each call: green from the entry to its target, red (fainter) from the entry to its stop.
    val dash = PathEffect.dashPathEffect(floatArrayOf(4f * density, 4f * density))
    for (k in od.calls) {
        val end = if (k.open) n - 1 else k.end
        if (end < from || k.start > to || k.start !in 0 until n) continue
        val x0 = x(k.start)
        val x1 = if (k.open) plotW else max(x(end.coerceIn(0, n - 1)), x0 + 1f)
        val ye = y(k.entry); val yt = y(k.target); val ys = y(k.stop)
        drawRect(Palette.Up.copy(alpha = if (k.open) 0.24f else 0.16f), Offset(x0, min(ye, yt)), Size(x1 - x0, abs(yt - ye)))
        drawRect(Palette.Down.copy(alpha = if (k.open) 0.10f else 0.06f), Offset(x0, min(ye, ys)), Size(x1 - x0, abs(ys - ye)))
        drawLine(Palette.Up.copy(alpha = 0.92f), Offset(x0, yt), Offset(x1, yt), 1.6f * density)
        drawLine(Palette.Down.copy(alpha = 0.75f), Offset(x0, ys), Offset(x1, ys), 1f * density)
        drawLine(Reach.copy(alpha = 0.5f), Offset(x0, ye), Offset(x1, ye), 0.8f * density, pathEffect = dash)
    }
    // The reach: around each close, columns that meet edge to edge halfway between bars.
    for (j in from..to) {
        val mv = f.oddsMove(j)
        if (mv.isNaN() || mv <= 0) continue
        val xc = x(j)
        reachColumn(floor(xc - half), floor(xc + half), f.c(j), mv, 1f, y)
    }
    // Ahead of the last bar: where price could reach by then, widening with time.
    val mLast = f.oddsMove(n - 1)
    if (!mLast.isNaN() && mLast > 0 && !f.indexMode && last >= n - 1) {
        val perDay = 86400.0 / max(60, f.tfSec)
        for (j in 1..48) {
            val xc = x(n - 1 + j)
            if (xc - half > plotW) break
            reachColumn(floor(xc - half), floor(xc + half), f.c(n - 1), mLast * sqrt(j / perDay), 0.6f, y)
        }
    }
    // The close itself: a bright ember on each bar.
    val ew = max(1f, half * 0.7f)
    val eh = max(1.2f, 0.9f * density)
    for (j in first..min(last, n - 1)) {
        val yc = y(f.c(j))
        drawRect(Color(0xFFECF3FF), Offset(x(j) - ew, yc - eh), Size(2 * ew, 2 * eh))
    }

    // Each call's chance where it was made, on the stop side of the entry (the target side stays clear), and how it ended.
    val chip = TextStyle(color = OddsInk, fontSize = 9.5.sp, fontWeight = FontWeight.Bold, fontFeatureSettings = "tnum")
    val r = 6.5f * density
    for (k in od.calls) {
        val end = if (k.open) n - 1 else k.end
        if (end < first || k.start > last || k.start !in 0 until n) continue
        val x0 = x(k.start); val ye = y(k.entry)
        val t = "${floor(k.chance * 100).toInt()}%"
        val ts = m.measure(t, chip).size
        val cy = if (k.side < 0) ye - ts.height - 6f * density else ye + 4f * density
        if (k == selected) drawCircle(oddsColor(k.side).copy(alpha = 0.3f), max(ts.width.toFloat(), ts.height.toFloat()) * 0.95f,
            Offset(x0 + 2f * density + ts.width / 2f + 4f, cy + ts.height / 2f))
        text(m, t, x0 + 2f * density + 4f, cy, chip, bg = oddsColor(k.side).copy(alpha = 0.9f))
        hits.list.add(Offset(x0 + 2f * density + ts.width / 2f + 4f, cy + ts.height / 2f) to k)
        if (!k.open && end < n) {
            val c = Offset(x(end), y(k.exit))
            resultBadge(c, k.result, r)
            hits.list.add(c to k)
        }
    }
    // The call open now: its word and chance at the right edge, by its target.
    od.open?.let { k ->
        val t = oddsCallText(k.side, k.chance)
        val st = chip.copy(fontSize = 10.5.sp)
        val ts = m.measure(t, st).size
        val yt = y(k.target)
        val ax = plotW - ts.width - 12f * density
        val ay = if (k.side < 0) yt + 5f * density else yt - ts.height - 7f * density
        text(m, t, ax, ay, st, bg = oddsColor(k.side))
        hits.list.add(Offset(ax + ts.width / 2f, ay + ts.height / 2f) to k)
    }
}
