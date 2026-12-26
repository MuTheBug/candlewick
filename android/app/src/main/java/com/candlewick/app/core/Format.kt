package com.candlewick.app.core

import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import kotlin.math.abs

private val US = Locale.US

/** 1234.5 -> "1,234.50" with `decimals` decimals. */
fun Double.price(decimals: Int): String {
    if (isNaN() || isInfinite()) return "-"
    return String.format(US, "%,.${decimals.coerceIn(0, 10)}f", this)
}

fun Double.fixed(decimals: Int): String = if (isNaN()) "-" else String.format(US, "%.${decimals}f", this)

/** A position size without float noise: 15.600000000000001 -> "15.6", 748.0 -> "748". */
fun Double.qty(): String {
    if (isNaN() || isInfinite()) return "-"
    return java.math.BigDecimal(this).round(java.math.MathContext(10)).stripTrailingZeros().toPlainString()
}

/** "+1.23%" */
fun Double.pct(decimals: Int = 2, sign: Boolean = true): String =
    if (isNaN()) "-" else String.format(US, if (sign) "%+.${decimals}f%%" else "%.${decimals}f%%", this)

/** "+12.34" */
fun Double.signed(decimals: Int = 2): String = if (isNaN()) "-" else String.format(US, "%+,.${decimals}f", this)

/** 1.2K, 3.45M, 6.7B */
fun Double.compact(): String {
    val a = abs(this)
    return when {
        a >= 1e12 -> String.format(US, "%.2fT", this / 1e12)
        a >= 1e9 -> String.format(US, "%.2fB", this / 1e9)
        a >= 1e6 -> String.format(US, "%.2fM", this / 1e6)
        a >= 1e3 -> String.format(US, "%.1fK", this / 1e3)
        a >= 100 -> String.format(US, "%.0f", this)
        else -> String.format(US, "%.2f", this)
    }
}

/** Unix seconds as local "MM-dd HH:mm" (or with a pattern). */
fun Double.time(pattern: String = "MM-dd HH:mm"): String =
    if (this <= 0) "-" else SimpleDateFormat(pattern, US).format(Date((this * 1000).toLong()))

/** Decimals that make sense for a price when the instrument is unknown. */
fun guessDecimals(px: Double): Int = when {
    px <= 0 -> 2
    px < 0.01 -> 6
    px < 1 -> 4
    px < 100 -> 3
    else -> 2
}

fun floorToStep(v: Double, step: Double): Double = if (step <= 0) v else Math.floor(v / step + 1e-9) * step

/** "45m", "6h 15m", "3d 4h": how long something took (the same words as the desktop chart). */
fun durationText(seconds: Double): String {
    if (!(seconds > 0)) return ""
    var m = maxOf(1L, Math.round(seconds / 60))
    if (m < 60) return "${m}m"
    var h = m / 60
    m %= 60
    if (h < 48) return "${h}h" + if (m > 0) " ${m}m" else ""
    val d = h / 24
    h %= 24
    return "${d}d" + if (h > 0) " ${h}h" else ""
}
