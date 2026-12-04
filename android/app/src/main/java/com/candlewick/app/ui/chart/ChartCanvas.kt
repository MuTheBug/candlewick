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
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.StrokeCap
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
import com.candlewick.app.core.ProofSignal
import com.candlewick.app.core.Session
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
import kotlin.math.floor
import kotlin.math.log10
import kotlin.math.max
import kotlin.math.min
import kotlin.math.pow
import kotlin.math.roundToInt
import kotlin.math.sqrt

private const val DEFAULT_BARS = 64f
private const val RIGHT_MARGIN = 4f
private const val PROOF_MARGIN = 15f  // room for the Proof chart's cone

private fun rightMargin(t: ChartType?) = if (t == ChartType.Proof) PROOF_MARGIN else RIGHT_MARGIN

/** Where the Proof chart's signal markers were drawn, so a tap can find them. */
private class SignalHits {
    val list = ArrayList<Pair<Offset, ProofSignal>>()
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
                selected: ProofSignal? = null, onSignal: (ProofSignal?) -> Unit = {}) {
    val view = remember { ViewState() }
    val hits = remember { SignalHits() }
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
            view.count = Session.get("$key.count", DEFAULT_BARS).coerceIn(12f, 420f)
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
                                    val nc = (view.count / zoom).coerceIn(12f, 420f)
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
                                    var last = System.nanoTime()
                                    while (isActive && abs(vel) > 40f) {
                                        androidx.compose.runtime.withFrameNanos { now ->
                                            val dt = (now - last) / 1e9f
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
                            view.count = DEFAULT_BARS
                            view.priceZoom = 1f
                            cross = null
                        },
                        onTap = { at ->
                            cross = null
                            // A tap on a Proof signal opens its card; anywhere else closes it.
                            val r = 30.dp.toPx()
                            val hit = hits.list.minByOrNull { (o, _) -> (o - at).getDistance() }
                            onSignal(hit?.takeIf { (it.first - at).getDistance() < r }?.second)
                        },
                    )
                },
        ) {
            val f = frame
            drawRect(Palette.ChartBg)
            if (f == null || f.n == 0) {
                val msg = f?.msg?.ifEmpty { null } ?: "Loading chart..."
                val layout = measurer.measure(msg, TextStyle(color = Palette.Dim, fontSize = 14.sp))
                drawText(layout, topLeft = Offset((size.width - layout.size.width) / 2, (size.height - layout.size.height) / 2))
                return@Canvas
            }
            drawChart(f, view, cross, measurer, hits, selected)
        }
    }
}

private fun viewKey(f: ChartFrame) = "view.${f.symbol}|${f.tf}|${f.type.id}|${if (f.volumeMode) 1 else 0}"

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

private fun DrawScope.drawChart(f: ChartFrame, view: ViewState, cross: Offset?, m: TextMeasurer, hits: SignalHits,
                                selected: ProofSignal?) {
    val axisW = 58.dp.toPx()
    val timeH = 20.dp.toPx()
    val plotW = size.width - axisW
    val panes = f.panes.take(3)
    val paneH = if (panes.isEmpty()) 0f else min(size.height * 0.2f, 120.dp.toPx())
    val mainTop = 0f
    val mainH = size.height - timeH - paneH * panes.size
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
        lo = min(lo, f.l(i)); hi = max(hi, f.h(i)); maxVol = max(maxVol, f.v(i))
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
    if (lo > hi) { lo = f.last * 0.99; hi = f.last * 1.01 }
    if (hi - lo < hi * 1e-6) { hi += hi * 0.001 + 1e-9; lo -= lo * 0.001 + 1e-9 }
    val mid = (hi + lo) / 2
    val half = (hi - lo) / 2 / view.priceZoom
    val padTop = 0.07 * 2 * half
    val padBot = (if (f.showVolume) 0.16 else 0.07) * 2 * half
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
        if (f.showVolume && maxVol > 0) {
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
            for (i in max(first, 1)..last) {
                val a0 = f.line(la, i - 1); val a1 = f.line(la, i); val b0 = f.line(lb, i - 1); val b1 = f.line(lb, i)
                if (a0.isNaN() || a1.isNaN() || b0.isNaN() || b1.isNaN()) continue
                val p = Path().apply {
                    moveTo(x(i - 1), y(a0)); lineTo(x(i), y(a1)); lineTo(x(i), y(b1)); lineTo(x(i - 1), y(b0)); close()
                }
                drawPath(p, Color(if ((a0 + a1) >= (b0 + b1)) b.above else b.below))
            }
        }
        for (li in f.lines) if (li.overlay) drawIndicatorLine(f, li, first, last, ::x, { y(it) }, barW)

        // ---- the bars
        drawBars(f, first, last, barW, ::x, ::y, maxVol)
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
            text(m, "${(full * 100).roundToInt()}%", x(i), gy + gh + 2.dp.toPx(), TextStyle(color = Palette.Accent, fontSize = 9.5.sp,
                fontWeight = FontWeight.SemiBold), center = true)
        }
        // ---- Proof chart: graded signals and the cone
        hits.list.clear()
        if (proof != null) drawProofOver(f, first, last, barW, ::x, ::y, m, hits, selected)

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

    // ---- indicator panes
    panes.forEachIndexed { k, pane ->
        val top = mainH + k * paneH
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
        text(m, pane.name, 6f, top + 3f, TextStyle(color = Palette.Dim, fontSize = 10.sp, fontWeight = FontWeight.SemiBold))
        text(m, pmax.compactOrPrice(), size.width - 6f, top + 3f, alignRight = true)
        text(m, pmin.compactOrPrice(), size.width - 6f, top + paneH - 14.sp.toPx(), alignRight = true)
    }

    // ---- legend: symbol, bars, OHLC of the bar under the crosshair (or the last one)
    val hi0 = if (cross != null && cross.x < plotW) ((view.right - (plotW - cross.x) / barW) + 0.0).roundToInt().coerceIn(0, n - 1) else n - 1
    val o = f.o(hi0); val h = f.h(hi0); val l = f.l(hi0); val c = f.c(hi0)
    val cc = if (c >= o) Palette.Up else Palette.Down
    val bars = when {
        f.volumeMode -> "  ·  equal-volume ${f.barVolume.compact()}"
        f.type == ChartType.Renko -> "  ·  box ${f.box.price(f.pd)}"
        f.type == ChartType.Proof -> "  ·  Proof"
        f.type == ChartType.Pulse && f.pulse != null -> "  ·  Pulse ${"%.2f".format(f.pulse.pct)}% per candle"
        else -> ""
    }
    val legendBg = Palette.ChartBg.copy(alpha = 0.75f)
    text(m, "${f.symbol}  ${f.tf}$bars", 8f, 6f, TextStyle(color = Palette.Text, fontSize = 11.sp, fontWeight = FontWeight.SemiBold), bg = legendBg)
    text(m, "O ${o.price(f.pd)}  H ${h.price(f.pd)}  L ${l.price(f.pd)}  C ${c.price(f.pd)}", 8f, 6f + 15.sp.toPx(),
        TextStyle(color = cc, fontSize = 10.5.sp, fontFeatureSettings = "tnum"), bg = legendBg)
    var ly = 6f + 31.sp.toPx()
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
                else if (li.draw == 3) { path.lineTo(xx, prevY); path.lineTo(xx, yy) }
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
