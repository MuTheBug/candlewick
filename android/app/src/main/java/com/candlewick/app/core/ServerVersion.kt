package com.candlewick.app.core

import com.candlewick.app.BuildConfig

/** What the VPS server's version means for this app: an older server lacks what came after it. */
object ServerVersion {
    /** Updates the server on the VPS (server/README.md). */
    const val UPDATE_COMMAND = "cd candlewick && git pull && sudo sh server/install.sh"

    /** The first server that explains every kind of Bybit balance the app does. */
    const val BALANCES = "0.6.1"

    /** The first server with the Odds watch (and the Odds scan). */
    const val WATCH = "0.8.0"

    /** The first server with the Odds trader as a trader of its own (its own tab, caps, risk up to 100%, AI off). */
    const val ODDS = "0.9.0"

    /** The first server that takes over the Odds trader when the phone's setup moves there (and hands it back). */
    const val MOVE_ODDS = "0.9.1"

    /** The first server with the risk setup (every risk setting from one mode and the balance) and chart links from trades. */
    const val RISK_SETUP = "0.10.0"

    /** The first server whose Odds calls use the chosen stop (tight by default) and rest a market after a loss. */
    const val ODDS_EXITS = "0.11.0"

    /** The first server with the Gainers radar and the Gainers trader. */
    const val GAINERS = "0.12.0"

    /** The first server whose Odds calls aim at the far target (0.6 day moves) on 1h bars and longer. */
    const val ODDS_TARGET = "0.13.0"

    /** The first server with the Echo trader (echobot's daily trend book). */
    const val ECHO = "0.14.0"

    /** The first server with the Forecast chart (structure, Wyckoff phases and a line 1 to 8 bars ahead). */
    const val FORECAST = "0.15.0"

    /** The first server whose Echo trader can lock profit away (and move it to the Funding wallet). */
    const val ECHO_LOCK = "0.16.0"

    /** The first server with the Fibonacci cluster and MTF support / resistance indicators and their strategies. */
    const val LEVELS = "0.17.0"

    /** The first server with the chart patterns indicator, its drawings and the pattern strategies. */
    const val PATTERNS = "0.18.0"

    /** The first server with the Turtle and Elliott wave indicators, their strategies and numbered wave drawings. */
    const val TURTLE_ELLIOTT = "0.19.0"

    /** The first server whose Auto Trader scan can search only the trend rules (4h and 1D). */
    const val TREND_RULES = "0.20.0"

    /** The first server whose Echo trader can trade the order-flow book beside its trend book. */
    const val ECHO_FLOW = "0.21.0"

    /** The first server with the indicators and strategies of the twelve-methods study (market profile to smart money). */
    const val METHODS = "0.21.0"

    /** The first server whose Auto Trader can trade one rule on every big coin, the default since then. */
    const val EVERY_COIN = "0.21.0"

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
