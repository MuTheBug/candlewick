package com.candlewick.app.core

import com.candlewick.app.BuildConfig

/** What the VPS server's version means for this app: an older server lacks what came after it. */
object ServerVersion {
    /** Updates the server on the VPS (server/README.md). */
    const val UPDATE_COMMAND = "cd candlewick && git pull && sudo sh server/install.sh"

    /** The first server that explains every kind of Bybit balance the app does. */
    const val BALANCES = "0.6.1"

    /** The first server with the Forecast chart (structure, Wyckoff phases and a line 1 to 8 bars ahead). */
    const val FORECAST = "0.15.0"

    /** The first server with the Fibonacci cluster and MTF support / resistance indicators. */
    const val LEVELS = "0.17.0"

    /** The first server with the chart patterns indicator and its drawings. */
    const val PATTERNS = "0.18.0"

    /** The first server with the Turtle and Elliott wave indicators and numbered wave drawings. */
    const val TURTLE_ELLIOTT = "0.19.0"

    /** The first server that trades the one strategy, and only that. Older ones still have the strategies removed since. */
    const val STRATEGY = "0.21.0"

    /** The first server with the learned engine that trades a few hundred coins every hour. */
    const val HOURLY = "0.25.0"

    /** The first server with the strategy's hedge guard and emergency stop. */
    const val SAFEGUARDS = "0.27.0"

    /** The first server that takes the stake out, counts what its orders cost, and says when something is wrong. */
    const val STAKE = "0.28.0"

    /** The first server with the better Max and the risk level above it. An older one would trade that level with positions far too big. */
    const val EXTREME = "0.29.0"

    /** The first server whose learned engine decides before the full hour, not after it. */
    const val EARLY = "0.30.0"

    val app: String get() = BuildConfig.VERSION_NAME

    /** Dotted versions compared number by number: 0.5.0 < 0.6.0 < 0.10.0; missing parts count as 0. */
    fun less(a: String, b: String): Boolean {
        fun parts(v: String) = v.trim().split('.').map { p -> p.takeWhile(Char::isDigit).toIntOrNull() ?: 0 }
        val x = parts(a)
        val y = parts(b)
        for (i in 0 until maxOf(x.size, y.size)) {
            val p = x.getOrElse(i) { 0 }
            val q = y.getOrElse(i) { 0 }
            if (p != q) return p < q
        }
        return false
    }

    /** The server is known to be older than [than] (this app by default); unknown is not older. */
    fun older(server: String, than: String = app) = server.isNotBlank() && less(server, than)

    /** The first server version with a chart type, for types added after the VPS server came out. */
    fun since(type: ChartType): String? = when (type) {
        ChartType.Compass -> "0.6.0"
        ChartType.Odds -> "0.7.0"
        ChartType.Forecast -> FORECAST
        else -> null
    }

    /** A server of this version has that chart type (unknown version: assume it does). */
    fun hasChart(server: String, type: ChartType) = since(type)?.let { !older(server, it) } ?: true
}
