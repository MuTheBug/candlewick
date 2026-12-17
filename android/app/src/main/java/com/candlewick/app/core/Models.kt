package com.candlewick.app.core

import org.json.JSONArray
import org.json.JSONObject

// Plain data for the UI, parsed from the engine's JSON.

enum class TradeEnv(val label: String, val short: String) {
    Paper("Paper", "PAPER"), Demo("Bybit Demo", "DEMO"), Testnet("Testnet", "TESTNET"), Live("Live", "LIVE");

    companion object {
        fun of(i: Int) = entries.getOrElse(i) { Paper }
    }
}

enum class ChartType(val id: Int, val label: String, val hint: String) {
    Candles(0, "Candles", "Classic open-high-low-close candles"),
    Hollow(1, "Hollow", "Hollow when the close is above the previous close"),
    HeikinAshi(2, "Heikin Ashi", "Smoothed candles that show trends calmly"),
    Bars(3, "OHLC bars", "Open and close ticks on a high-low line"),
    Line(4, "Line", "Closing prices joined by a line"),
    Step(5, "Step line", "Closing prices as steps"),
    Area(6, "Area", "A line with a filled area below"),
    Baseline(7, "Baseline", "Green above, red below the middle of the range"),
    Volume(8, "Volume candles", "Width follows volume, or equal-volume candles"),
    Renko(9, "Renko", "Bricks of a fixed price size; time is ignored"),
    Proof(10, "Proof", "Signals graded by their own track record, noise faded, a price cone"),
    Pulse(11, "Pulse", "Candles on the market's own clock: each one closes once the price has moved a fixed amount, " +
        "so every candle carries the same weight"),
    Tide(12, "Tide", "Tide bars instead of candles: grey unless the bar's own move beat noise. Under them, the trend at " +
        "every time scale at once, from minutes to months"),
    Compass(13, "Compass", "LONG, SHORT or NEUTRAL and what its calls made: a pearl at every close in the color of the " +
        "call. A side only calls while its own past calls on this market paid"),
    Odds(14, "Odds", "Calls made at a close that are likely to come true: price touches a target before a farther " +
        "stop. No candles: a glow shows where price can reach within a day, each call shows its chance, and a tick or a " +
        "cross shows how it ended"),
    Forecast(15, "Forecast", "Candles with their swings, breaks (BOS, CHoCH) and Wyckoff phase drawn on them, and a line " +
        "to where 58 weighted readings expect the price 1 to 8 bars ahead, inside the band where 8 in 10 closes landed");

    /** Forecast, Odds, Compass, Tide, Pulse and Proof have a summary box above the chart. */
    val hasSummary get() = this == Proof || this == Pulse || this == Tide || this == Compass || this == Odds || this == Forecast

    companion object {
        fun of(i: Int) = entries.firstOrNull { it.id == i } ?: Candles
        val menu = listOf(Forecast, Odds, Compass, Tide, Pulse, Proof, Candles, Hollow, Volume, HeikinAshi, Renko, Bars, Line, Step, Area,
            Baseline)
    }
}

val TIMEFRAMES = listOf("1m", "3m", "5m", "15m", "30m", "1h", "2h", "4h", "6h", "12h", "1D", "1W", "1M")

/**
 * [funding]: USDT in the Bybit Funding wallet, which cannot trade (-1 when not checked).
 * [heldTitle] and [heldText]: why less is available than the account holds, from the engine (empty when
 * enough is available). [im], [locked] and [nonMargin] are Bybit's numbers behind it (USD).
 */
data class Account(val valid: Boolean = false, val equity: Double = 0.0, val available: Double = 0.0,
                   val wallet: Double = 0.0, val upnl: Double = 0.0, val error: String = "", val funding: Double = -1.0,
                   val im: Double = -1.0, val locked: Double = 0.0, val nonMargin: Double = 0.0, val nonMarginCoins: String = "",
                   val marginMode: String = "", val heldTitle: String = "", val heldText: String = "")

data class Position(val symbol: String, val size: Double, val entry: Double, val mark: Double, val leverage: Double,
                    val upnl: Double, val liq: Double, val sl: Double, val tp: Double, val margin: Double, val pd: Int) {
    val isLong get() = size > 0
    val pnlPct get() = if (margin > 0) upnl / margin * 100 else 0.0
}

data class Order(val id: String, val symbol: String, val buy: Boolean, val limit: Boolean, val price: Double, val qty: Double,
                 val filled: Double, val reduceOnly: Boolean, val sl: Double, val tp: Double, val time: Double, val pd: Int)

data class Fill(val time: Double, val symbol: String, val buy: Boolean, val price: Double, val qty: Double,
                val fee: Double, val pnl: Double, val note: String)

data class AppState(
    val ready: Boolean = false,
    val env: TradeEnv = TradeEnv.Paper,
    val symbol: String = "BTCUSDT",
    val category: Int = 1,
    val tf: Int = 5,
    val pd: Int = 2,
    val last: Double = 0.0,
    val chg: Double = 0.0,
    val high: Double = 0.0,
    val low: Double = 0.0,
    val turnover: Double = 0.0,
    val funding: Double = 0.0,
    val tradable: Boolean = false,
    val qtyStep: Double = 0.001,
    val qtyDecimals: Int = 3,
    val minQty: Double = 0.0,
    val maxLev: Double = 1.0,
    val base: String = "",
    val ws: Boolean = false,
    val wsStatus: String = "",
    val loading: Boolean = false,
    val error: String = "",
    val account: Account = Account(),
    val positions: List<Position> = emptyList(),
    val orders: List<Order> = emptyList(),
    val fills: List<Fill> = emptyList(),
    val runnerRunning: Boolean = false,
    val runnerStatus: String = "",
    val runnerName: String = "",
    val runnerSymbol: String = "",
    val autoRunning: Boolean = false,
    val autoPhase: String = "",
    val autoPairs: Int = 0,
    val autoPinned: Int = 0,
    val keepRunning: Boolean = false,
    val oddsRunning: Boolean = false,      // the Odds trader
    val oddsKeepRunning: Boolean = false,
    val oddsTaking: Boolean = false,       // taking new trades (else only managing open ones)
    val oddsOpen: Int = 0,
    val oddsPhase: String = "",
    val gainersRunning: Boolean = false,   // the Gainers trader
    val gainersKeepRunning: Boolean = false,
    val gainersTaking: Boolean = false,
    val gainersOpen: Int = 0,
    val echoRunning: Boolean = false,      // the Echo trader
    val echoKeepRunning: Boolean = false,
    val echoOpen: Int = 0,
    val echoValue: Double = 0.0,
    val echoBudget: Double = 0.0,
    val aiEnabled: Boolean = true,         // off: no AI anywhere
    val resumed: Boolean = false,
    val aiTradeBusy: Boolean = false,
    val autoEquity: Double = 0.0,
    val aiBusy: Boolean = false,
    val aiElapsed: Double = 0.0,
    val aiName: String = "Claude",
    val aiCount: Int = 0,
    val aiHasKey: Boolean = false,
    val labBusy: Boolean = false,
    val labProgress: Float = 0f,
    val labStatus: String = "",
    val labBars: String = "candles",
    val scanBusy: Boolean = false,
    val scanProgress: Float = 0f,
    val scanStatus: String = "",
    val keyTest: String = "",
    val aiTest: String = "",
    val alertTest: String = "",
    val notice: String = "",
    val noticeOk: Boolean = true,
    val noticeId: Long = 0,
    val confirmReal: Boolean = true,
    val paperBalance: Double = 10000.0,
    val keysDemo: Boolean = false,
    val keysTestnet: Boolean = false,
    val keysLive: Boolean = false,
) {
    val positionHere get() = positions.firstOrNull { it.symbol == symbol }
    fun hasKeys(e: TradeEnv) = when (e) {
        TradeEnv.Paper -> true
        TradeEnv.Demo -> keysDemo
        TradeEnv.Testnet -> keysTestnet
        TradeEnv.Live -> keysLive
    }

    companion object {
        fun parse(j: JSONObject): AppState {
            val a = j.optJSONObject("account") ?: JSONObject()
            val runner = j.optJSONObject("runner") ?: JSONObject()
            val auto = j.optJSONObject("auto") ?: JSONObject()
            val odds = j.optJSONObject("odds") ?: JSONObject()
            val gainers = j.optJSONObject("gainers") ?: JSONObject()
            val echo = j.optJSONObject("echo") ?: JSONObject()
            val ai = j.optJSONObject("ai") ?: JSONObject()
            val lab = j.optJSONObject("lab") ?: JSONObject()
            val scan = j.optJSONObject("scan") ?: JSONObject()
            val keys = j.optJSONObject("keys") ?: JSONObject()
            return AppState(
                ready = true,
                env = TradeEnv.of(j.optInt("env")),
                symbol = j.optString("symbol"),
                category = j.optInt("cat", 1),
                tf = j.optInt("tf", 5),
                pd = j.optInt("pd", 2),
                last = j.optDouble("last", 0.0),
                chg = j.optDouble("chg", 0.0),
                high = j.optDouble("high", 0.0),
                low = j.optDouble("low", 0.0),
                turnover = j.optDouble("turnover", 0.0),
                funding = j.optDouble("funding", 0.0),
                tradable = j.optBoolean("tradable"),
                qtyStep = j.optDouble("qtyStep", 0.001),
                qtyDecimals = j.optInt("qtyDecimals", 3),
                minQty = j.optDouble("minQty", 0.0),
                maxLev = j.optDouble("maxLev", 1.0),
                base = j.optString("base"),
                ws = j.optBoolean("ws"),
                wsStatus = j.optString("wsStatus"),
                loading = j.optBoolean("loading"),
                error = j.optString("marketError"),
                account = Account(a.optBoolean("valid"), a.optDouble("equity", 0.0), a.optDouble("available", 0.0),
                    a.optDouble("wallet", 0.0), a.optDouble("upnl", 0.0), a.optString("error"), a.optDouble("funding", -1.0),
                    a.optDouble("im", -1.0), a.optDouble("locked", 0.0), a.optDouble("nonMargin", 0.0),
                    a.optString("nonMarginCoins"), a.optString("marginMode"), a.optString("heldTitle"), a.optString("heldText")),
                positions = j.optJSONArray("positions").objects().map {
                    Position(it.optString("symbol"), it.optDouble("size", 0.0), it.optDouble("entry", 0.0),
                        it.optDouble("mark", 0.0), it.optDouble("lev", 1.0), it.optDouble("upnl", 0.0),
                        it.optDouble("liq", 0.0), it.optDouble("sl", 0.0), it.optDouble("tp", 0.0),
                        it.optDouble("margin", 0.0), it.optInt("pd", 2))
                },
                orders = j.optJSONArray("orders").objects().map {
                    Order(it.optString("id"), it.optString("symbol"), it.optBoolean("buy"), it.optBoolean("limit"),
                        it.optDouble("price", 0.0), it.optDouble("qty", 0.0), it.optDouble("filled", 0.0),
                        it.optBoolean("reduceOnly"), it.optDouble("sl", 0.0), it.optDouble("tp", 0.0),
                        it.optDouble("time", 0.0), it.optInt("pd", 2))
                },
                fills = j.optJSONArray("fills").objects().map {
                    Fill(it.optDouble("time", 0.0), it.optString("symbol"), it.optBoolean("buy"), it.optDouble("price", 0.0),
                        it.optDouble("qty", 0.0), it.optDouble("fee", 0.0), it.optDouble("pnl", 0.0), it.optString("note"))
                },
                runnerRunning = runner.optBoolean("running"),
                runnerStatus = runner.optString("status"),
                runnerName = runner.optString("name"),
                runnerSymbol = runner.optString("symbol"),
                autoRunning = auto.optBoolean("running"),
                autoPhase = auto.optString("phase"),
                autoPairs = auto.optInt("pairs"),
                autoPinned = auto.optInt("pinned"),
                keepRunning = j.optBoolean("keepRunning"),
                oddsRunning = odds.optBoolean("running"),
                oddsKeepRunning = odds.optBoolean("keepRunning"),
                oddsTaking = odds.optBoolean("taking"),
                oddsOpen = odds.optInt("open"),
                oddsPhase = odds.optString("phase"),
                gainersRunning = gainers.optBoolean("running"),
                gainersKeepRunning = gainers.optBoolean("keepRunning"),
                gainersTaking = gainers.optBoolean("taking"),
                gainersOpen = gainers.optInt("open"),
                echoRunning = echo.optBoolean("running"),
                echoKeepRunning = echo.optBoolean("keepRunning"),
                echoOpen = echo.optInt("open"),
                echoValue = echo.optDouble("value", 0.0),
                echoBudget = echo.optDouble("budget", 0.0),
                aiEnabled = j.optBoolean("aiEnabled", true),
                resumed = j.optBoolean("resumed"),
                aiTradeBusy = j.optBoolean("aiTradeBusy"),
                autoEquity = auto.optDouble("equity", 0.0),
                aiBusy = ai.optBoolean("busy"),
                aiElapsed = ai.optDouble("elapsed", 0.0),
                aiName = ai.optString("name", "AI"),
                aiCount = ai.optInt("count"),
                aiHasKey = ai.optBoolean("hasKey"),
                labBusy = lab.optBoolean("busy"),
                labProgress = lab.optDouble("progress", 0.0).toFloat(),
                labStatus = lab.optString("status"),
                labBars = lab.optString("bars", "candles"),
                scanBusy = scan.optBoolean("busy"),
                scanProgress = scan.optDouble("progress", 0.0).toFloat(),
                scanStatus = scan.optString("status"),
                keyTest = j.optString("keyTest"),
                aiTest = j.optString("aiTest"),
                alertTest = j.optString("alertTest"),
                notice = j.optString("notice"),
                noticeOk = j.optBoolean("noticeOk", true),
                noticeId = j.optLong("noticeId"),
                confirmReal = j.optBoolean("confirmReal", true),
                paperBalance = j.optDouble("paperBalance", 10000.0),
                keysDemo = keys.optBoolean("demo"),
                keysTestnet = keys.optBoolean("testnet"),
                keysLive = keys.optBoolean("live"),
            )
        }
    }
}

data class Ticker(val symbol: String, val last: Double, val chg: Double, val turnover: Double, val funding: Double)

// ---- Chart ------------------------------------------------------------------------

data class IndLine(val uid: Int, val name: String, val label: String, val color: Int, val draw: Int, val width: Float, val shift: Int,
                   val off: Int, val signOff: Int, val overlay: Boolean)

data class IndBand(val a: Int, val b: Int, val above: Int, val below: Int)
/** One drawing of an overlay indicator (chart patterns, Elliott counts): a polyline over bar indices, named at its
 *  last point; [labels] (wave numbers) has one text per point, or is empty. */
data class IndPath(val bars: IntArray, val prices: DoubleArray, val color: Int, val width: Float, val dashed: Boolean,
                   val text: String, val above: Boolean, val labels: List<String> = emptyList())
/** The drawings of one overlay indicator, with its legend label and color. */
data class IndPaths(val uid: Int, val label: String, val color: Int, val items: List<IndPath>)
data class IndPane(val uid: Int, val name: String, val levels: List<Double>, val min: Double, val max: Double, val lines: List<Int>)
data class PriceLine(val price: Double, val label: String, val kind: String)
data class FillMarker(val t: Double, val price: Double, val buy: Boolean)
data class TradeMark(val et: Double, val ep: Double, val xt: Double, val xp: Double, val sl: Double, val tp: Double,
                     val long: Boolean, val win: Boolean, val ai: Boolean, val label: String)

/** A Proof chart signal: a setup that fired on [bar], with the record it had before. */
data class ProofSignal(
    val bar: Int,
    val long: Boolean,
    val setup: String,
    val samples: Int,      // finished past trades of this setup and direction
    val winRate: Double,   // 0..1
    val avgR: Double,
    val t: Double,
    val strong: Boolean,
    val entry: Double, val stop: Double, val target: Double,
    val done: Boolean,     // its own paper trade has finished
    val outcomeR: Double,
    val exitBar: Int,
)

data class ProofLedger(val signals: Int = 0, val wins: Int = 0, val open: Int = 0, val avgR: Double = 0.0, val t: Double = 0.0) {
    val finished get() = signals - open
}

data class ProofLuck(val runs: Int = 0, val per1000: Double = 0.0, val finished: Int = 0, val wins: Int = 0, val avgR: Double = 0.0)

class ProofData(
    val fairOff: Int, val hiOff: Int, val loOff: Int, val stateOff: Int, val salOff: Int, val strOff: Int,
    val signals: List<ProofSignal>,
    val ledger: ProofLedger,
    val luck: ProofLuck,
    val coneMid: List<Double>, val coneLo50: List<Double>, val coneHi50: List<Double>,
    val coneLo90: List<Double>, val coneHi90: List<Double>,
    val coneTests: Int, val cone50: Double, val cone90: Double,
    val verdict: String,
    val forming: Boolean,
    val strongT: Double,
    val minSamples: Int,
) {
    companion object {
        fun parse(j: JSONObject?): ProofData? {
            if (j == null) return null
            val cone = j.optJSONObject("cone")
            val l = j.optJSONObject("ledger") ?: JSONObject()
            val k = j.optJSONObject("luck") ?: JSONObject()
            return ProofData(
                j.optInt("fair"), j.optInt("hi"), j.optInt("lo"), j.optInt("state"), j.optInt("sal"), j.optInt("str"),
                j.optJSONArray("signals").objects().map {
                    ProofSignal(it.optInt("bar"), it.optInt("dir") > 0, it.optString("setup"), it.optInt("n"),
                        it.optDouble("win", 0.0), it.optDouble("avgR", 0.0), it.optDouble("t", 0.0), it.optBoolean("strong"),
                        it.optDouble("entry", 0.0), it.optDouble("stop", 0.0), it.optDouble("target", 0.0),
                        it.optBoolean("done"), it.optDouble("r", 0.0), it.optInt("exit"))
                },
                ProofLedger(l.optInt("signals"), l.optInt("wins"), l.optInt("open"), l.optDouble("avgR", 0.0), l.optDouble("t", 0.0)),
                ProofLuck(k.optInt("runs"), k.optDouble("per1000", 0.0), k.optInt("finished"), k.optInt("wins"), k.optDouble("avgR", 0.0)),
                cone?.optJSONArray("mid").doubles(), cone?.optJSONArray("lo50").doubles(), cone?.optJSONArray("hi50").doubles(),
                cone?.optJSONArray("lo90").doubles(), cone?.optJSONArray("hi90").doubles(),
                j.optInt("coneTests"), j.optDouble("cone50", 0.0), j.optDouble("cone90", 0.0),
                j.optString("verdict"), j.optBoolean("forming"), j.optDouble("strongT", 2.0), j.optInt("minSamples", 12),
            )
        }
    }
}

/** Pulse candles: where their per-candle arrays are in the frame, and what they say together. */
class PulseData(
    val zOff: Int, val effortOff: Int, val fillOff: Int, val countOff: Int, val durOff: Int,
    val size: Double,        // one candle moves as much as `size` average candles
    val pct: Double,         // about how far one candle moves, in % of the price
    val pairs: Int,          // candles compared with the one before
    val sameRate: Double,    // share that moved the same way as the one before
    val tendency: Int,       // +1 moves tend to continue, -1 to reverse, 0 no clear tendency
    val characterText: String,
    val qualityText: String,
    val sizeVarPulse: Double, val sizeVarClock: Double,
    val extremePulse: Double, val extremeClock: Double,
) {
    companion object {
        fun parse(j: JSONObject?): PulseData? {
            if (j == null) return null
            val ch = j.optJSONObject("character") ?: JSONObject()
            val q = j.optJSONObject("quality") ?: JSONObject()
            return PulseData(
                j.optInt("z"), j.optInt("effort"), j.optInt("fill"), j.optInt("count"), j.optInt("dur"),
                j.optDouble("size", 4.0), j.optDouble("pct", 0.0),
                ch.optInt("n"), ch.optDouble("rate", 0.5), ch.optInt("tendency"), ch.optString("text"),
                q.optString("text"), q.optDouble("sizeVarPulse", 0.0), q.optDouble("sizeVarClock", 0.0),
                q.optDouble("extremePulse", 0.0), q.optDouble("extremeClock", 0.0),
            )
        }
    }
}

/** A Tide turn: strength crossed the turn level on [bar]; the record turns the same way had before it. */
data class TideSignal(
    val bar: Int,
    val up: Boolean,
    val strength: Double,
    val entry: Double,     // close of the turn bar
    val samples: Int,      // finished past turns the same way
    val wins: Int,         // how many of them went the right way, after costs
    val avgPct: Double,    // their average result after costs, % of the price
    val t: Double,         // evidence
    val strong: Boolean,
    val done: Boolean,     // its own paper trade has finished
    val pct: Double,       // its own result after costs, % of the price
    val exitBar: Int,
)

/** What turns did afterwards on this series. */
data class TideRecord(val signals: Int = 0, val finished: Int = 0, val wins: Int = 0, val avgPct: Double = 0.0, val t: Double = 0.0) {
    val rate get() = if (finished > 0) wins.toDouble() / finished else 0.0
}

data class TideLuck(val runs: Int = 0, val per1000: Double = 0.0, val finished: Int = 0, val wins: Int = 0,
                    val avgPct: Double = 0.0, val strongPer1000: Double = 0.0) {
    val rate get() = if (finished > 0) wins.toDouble() / finished else 0.0
}

data class TideScale(val bars: Int, val label: String)

/** The Tide chart: where its rows are in the frame (one per time scale, then strength), and what it says. */
class TideData(
    val rowOffs: List<Int>, val strOff: Int,
    val barOff: Int,                         // each bar's own move in noise units (-1: a server without Tide bars)
    val scales: List<TideScale>,
    val bandFirst: Int, val bandLast: Int,   // the scales strength is made of
    val signals: List<TideSignal>,
    val all: TideRecord, val strong: TideRecord, val up: TideRecord, val down: TideRecord,
    val tendency: Int,                       // +1 turns carry on here, -1 they snap back, 0 neither (yet)
    val luck: TideLuck,
    val verdict: String,
    val forming: Boolean,
    val hold: Int, val turnAt: Double, val strongT: Double, val minSamples: Int, val cost: Double,
) {
    companion object {
        fun parse(j: JSONObject?): TideData? {
            if (j == null) return null
            fun rec(o: JSONObject?) = if (o == null) TideRecord() else
                TideRecord(o.optInt("signals"), o.optInt("finished"), o.optInt("wins"), o.optDouble("avg", 0.0), o.optDouble("t", 0.0))
            val k = j.optJSONObject("luck") ?: JSONObject()
            val band = j.optJSONArray("band").ints()
            return TideData(
                j.optJSONArray("rows").ints(), j.optInt("str"), j.optInt("bar", -1),
                j.optJSONArray("scales").objects().map { TideScale(it.optInt("bars"), it.optString("label")) },
                band.getOrElse(0) { 2 }, band.getOrElse(1) { 12 },
                j.optJSONArray("signals").objects().map {
                    TideSignal(it.optInt("bar"), it.optInt("dir") > 0, it.optDouble("strength", 0.0), it.optDouble("entry", 0.0),
                        it.optInt("n"), it.optInt("wins"), it.optDouble("avg", 0.0), it.optDouble("t", 0.0), it.optBoolean("strong"),
                        it.optBoolean("done"), it.optDouble("pct", 0.0), it.optInt("exit"))
                },
                rec(j.optJSONObject("all")), rec(j.optJSONObject("strong")), rec(j.optJSONObject("up")), rec(j.optJSONObject("down")),
                j.optInt("tendency"),
                TideLuck(k.optInt("runs"), k.optDouble("per1000", 0.0), k.optInt("finished"), k.optInt("wins"),
                    k.optDouble("avg", 0.0), k.optDouble("strongPer1000", 0.0)),
                j.optString("verdict"), j.optBoolean("forming"), j.optInt("hold", 10), j.optDouble("turnAt", 0.6),
                j.optDouble("strongT", 2.0), j.optInt("minSamples", 12), j.optDouble("cost", 0.15),
            )
        }
    }
}

/** A Compass side's finished calls: how many, how many made money, the average after costs, evidence (mean / SE). */
data class CompassRecord(val calls: Int = 0, val wins: Int = 0, val avg: Double = 0.0, val t: Double = 0.0, val sum: Double = 0.0) {
    val rate get() = if (calls > 0) wins.toDouble() / calls else 0.0
}

/** One call on the chart: made at the close of [start], ended at the close of [end] (the last bar while [open]). */
data class CompassCall(val side: Int, val start: Int, val end: Int, val entry: Double, val exit: Double, val pct: Double,
                       val open: Boolean)

/** The same rules on the same moves in a random order, where no trend is real. */
data class CompassLuck(val runs: Int = 0, val calls: Int = 0, val wins: Int = 0, val avg: Double = 0.0, val follow: Double = 0.0)

/** The Compass chart: LONG, SHORT or NEUTRAL from the trend over 4 to 30 days, and what its calls made. */
class CompassData(
    val readingOff: Int,
    val calls: List<CompassCall>,            // the chart's calls, in bar order
    val record: CompassRecord,               // the chart's finished calls
    val longs: CompassRecord, val shorts: CompassRecord,  // every candidate call per side, on paper
    val longOn: Boolean, val shortOn: Boolean,
    val now: Int, val nowPct: Double, val nowBars: Int,
    val follow: Double, val hold: Double,    // % gained following the calls / holding, compounded, after costs
    val followDrop: Double, val holdDrop: Double,
    val verdict: String, val reason: String,
    val warm: Int, val spans: List<Int>,
    val enterAt: Double, val fee: Double, val funding: Double, val minCalls: Int, val proveT: Double,
    val luck: CompassLuck,
    val forming: Boolean,
) {
    companion object {
        fun parse(j: JSONObject?): CompassData? {
            if (j == null) return null
            fun rec(o: JSONObject?) = if (o == null) CompassRecord() else
                CompassRecord(o.optInt("calls"), o.optInt("wins"), o.optDouble("avg", 0.0), o.optDouble("t", 0.0), o.optDouble("sum", 0.0))
            val k = j.optJSONObject("luck") ?: JSONObject()
            return CompassData(
                j.optInt("reading", -1),
                j.optJSONArray("calls").objects().map {
                    CompassCall(it.optInt("side"), it.optInt("start"), it.optInt("end"), it.optDouble("entry", 0.0),
                        it.optDouble("exit", 0.0), it.optDouble("pct", 0.0), it.optBoolean("open"))
                },
                rec(j.optJSONObject("record")), rec(j.optJSONObject("longs")), rec(j.optJSONObject("shorts")),
                j.optBoolean("longOn", true), j.optBoolean("shortOn"),
                j.optInt("now"), j.optDouble("nowPct", 0.0), j.optInt("nowBars"),
                j.optDouble("follow", 0.0), j.optDouble("hold", 0.0), j.optDouble("followDrop", 0.0), j.optDouble("holdDrop", 0.0),
                j.optString("verdict"), j.optString("reason"), j.optInt("warm"), j.optJSONArray("spans").ints(),
                j.optDouble("enterAt", 0.5), j.optDouble("fee", 0.06), j.optDouble("funding", 0.01), j.optInt("minCalls", 5),
                j.optDouble("proveT", 1.0),
                CompassLuck(k.optInt("runs"), k.optInt("calls"), k.optInt("wins"), k.optDouble("avg", 0.0), k.optDouble("follow", 0.0)),
                j.optBoolean("forming"),
            )
        }
    }
}

/** What a set of Odds calls did: answered or ended ones, how many came true, broke or ran out of time, after costs. */
data class OddsRecord(val calls: Int = 0, val kept: Int = 0, val broken: Int = 0, val ended: Int = 0, val avg: Double = 0.0,
                      val sum: Double = 0.0, val t: Double = 0.0, val chance: Double = 0.0) {
    val rate get() = if (calls > 0) kept.toDouble() / calls else 0.0
}

/**
 * One Odds call: made at the close of [start] at [entry], "price touches [target] before [stop]", with the [chance] it
 * was given (0-1). [result] +1 kept, -1 broken, 0 ended unanswered (or still [open]); [end] is the bar it was answered
 * in (the last bar while open), [exit] the price, [pct] what it made after costs.
 */
data class OddsCall(val side: Int, val start: Int, val end: Int, val entry: Double, val target: Double, val stop: Double,
                    val chance: Double, val result: Int, val open: Boolean, val exit: Double, val pct: Double)

/** The Odds chart: calls very likely to come true, how often they did, and how often the same call came true anyway. */
class OddsData(
    val moveOff: Int, val longOff: Int, val shortOff: Int,
    val calls: List<OddsCall>,                // the chart's calls, in bar order
    val now: Int, val nowCall: Int,           // the side of the call open now (0: none) and its index in calls
    val record: OddsRecord,                   // the chart's answered calls
    val longs: OddsRecord, val shorts: OddsRecord,  // every candidate call per side, on paper
    val longOn: Boolean, val shortOn: Boolean,
    val chanceAllLong: Double, val chanceAllShort: Double,  // the same call at every bar: how often it came true (-1: too few)
    val racesLong: Int, val racesShort: Int,
    val verdict: String, val reason: String, val warm: Int,
    val targetMoves: Double, val stopMoves: Double, val callLong: Double, val callShort: Double,
    val taker: Double, val maker: Double, val slip: Double, val funding: Double, val maxDays: Double,
    val minCalls: Int, val proveT: Double, val forming: Boolean,
    val pauseHours: Double = 0.0,             // after a call that lost, no new call for this long (0: no rest)
    val restUntil: Double = 0.0,              // resting now: no new call before this time (0: not resting)
) {
    val open get() = calls.getOrNull(nowCall)?.takeIf { it.open }

    companion object {
        fun parse(j: JSONObject?): OddsData? {
            if (j == null) return null
            fun rec(o: JSONObject?) = if (o == null) OddsRecord() else
                OddsRecord(o.optInt("calls"), o.optInt("kept"), o.optInt("broken"), o.optInt("ended"), o.optDouble("avg", 0.0),
                    o.optDouble("sum", 0.0), o.optDouble("t", 0.0), o.optDouble("chance", 0.0))
            val a = j.optJSONObject("chanceAll") ?: JSONObject()
            return OddsData(
                j.optInt("move", -1), j.optInt("long", -1), j.optInt("short", -1),
                j.optJSONArray("calls").objects().map {
                    OddsCall(it.optInt("side"), it.optInt("start"), it.optInt("end"), it.optDouble("entry", 0.0),
                        it.optDouble("target", 0.0), it.optDouble("stop", 0.0), it.optDouble("chance", 0.0), it.optInt("result"),
                        it.optBoolean("open"), it.optDouble("exit", 0.0), it.optDouble("pct", 0.0))
                },
                j.optInt("now"), j.optInt("nowCall", -1),
                rec(j.optJSONObject("record")), rec(j.optJSONObject("longs")), rec(j.optJSONObject("shorts")),
                j.optBoolean("longOn"), j.optBoolean("shortOn", true),
                a.optDouble("long", -1.0), a.optDouble("short", -1.0), a.optInt("racesLong"), a.optInt("racesShort"),
                j.optString("verdict", "NEUTRAL"), j.optString("reason"), j.optInt("warm"),
                j.optDouble("targetMoves", 0.3), j.optDouble("stopMoves", 1.5), j.optDouble("callLong", 0.851),
                j.optDouble("callShort", 0.872), j.optDouble("taker", 0.055), j.optDouble("maker", 0.02),
                j.optDouble("slip", 0.05), j.optDouble("funding", 0.01), j.optDouble("maxDays", 7.0),
                j.optInt("minCalls", 30), j.optDouble("proveT", 1.0), j.optBoolean("forming"),
                j.optDouble("pauseHours", 0.0), j.optDouble("restUntil", 0.0),
            )
        }
    }
}

/** A swing high or low 8 bars each side; [label] 1 higher high, 2 lower high, 3 higher low, 4 lower low, 0 the first. */
data class FcSwing(val bar: Int, val price: Double, val high: Boolean, val label: Int) {
    val word get() = when (label) { 1 -> "HH"; 2 -> "LH"; 3 -> "HL"; 4 -> "LL"; else -> "" }
    val up get() = label == 1 || label == 3
}

/** A close through the last swing ([dir] +1 up through a high, -1 down through a low); [choch]: against the break before. */
data class FcBreak(val from: Int, val bar: Int, val level: Double, val dir: Int, val choch: Boolean)

/** A Wyckoff event at a bar: 1 spring, 2 upthrust, 3 sign of strength, 4 sign of weakness, 5 selling climax, 6 buying climax. */
data class FcEvent(val bar: Int, val kind: Int, val price: Double, val name: String) {
    val low get() = kind == 1 || kind == 4 || kind == 5
    val bull get() = kind == 1 || kind == 3 || kind == 5
    val words get() = when (kind) {
        1 -> "Spring: dipped under the range and closed back inside"
        2 -> "Upthrust: poked over the range and closed back inside"
        3 -> "Sign of strength: closed over the range on high volume"
        4 -> "Sign of weakness: closed under the range on high volume"
        5 -> "Selling climax: a big down bar on heavy volume after a fall"
        6 -> "Buying climax: a big up bar on heavy volume after a rise"
        else -> name
    }
}

/** A part of the 4-bar forecast (noise units): a group of readings, or one reading. */
data class FcPart(val name: String, val v: Double)

/**
 * The Forecast chart: per bar the Wyckoff phase (0 none, 1 accumulation, 2 markup, 3 distribution, 4 markdown), the
 * close the forecast 4 bars earlier expected there, and the 4-bar forecast in noise units; the swings, breaks and
 * events; and the forecast from the last closed bar [from]: the path 1 to 8 bars ahead inside its band.
 */
class ForecastData(
    val phaseOff: Int, val expectOff: Int, val zOff: Int,
    val swings: List<FcSwing>, val breaks: List<FcBreak>, val events: List<FcEvent>,
    val ok: Boolean, val from: Int, val base: Double, val sigma: Double,
    val path: List<Double>, val lo: List<Double>, val hi: List<Double>, val chance: List<Double>,
    val z4: Double, val strength: Int, val dir: Int, val move: Double,
    val groups: List<FcPart>, val top: List<FcPart>,
    val phaseNow: Int, val phaseName: String, val trend: Int, val lastBreak: Int, val lastChoch: Boolean,
    val recN: Int, val recHits: Int, val recInBand: Int, val recStrongN: Int, val recStrongHits: Int,
    val verdict: String, val ahead: Int, val judge: Int, val forming: Boolean,
) {
    /** The forecast in a word. */
    val word get() = when {
        !ok -> "WARMING UP"
        strength == 0 -> "NO CLEAR LEAN"
        dir > 0 -> "UP"
        else -> "DOWN"
    }

    companion object {
        fun phaseName(p: Int) = when (p) { 1 -> "Accumulation"; 2 -> "Markup"; 3 -> "Distribution"; 4 -> "Markdown"; else -> "" }

        fun parse(j: JSONObject?): ForecastData? {
            if (j == null) return null
            fun parts(a: JSONArray?) = a.objects().map { FcPart(it.optString("name"), it.optDouble("v", 0.0)) }
            val r = j.optJSONObject("record") ?: JSONObject()
            return ForecastData(
                j.optInt("phase", -1), j.optInt("expect", -1), j.optInt("z", -1),
                j.optJSONArray("swings").objects().map { FcSwing(it.optInt("b"), it.optDouble("p", 0.0), it.optBoolean("h"), it.optInt("l")) },
                j.optJSONArray("breaks").objects().map {
                    FcBreak(it.optInt("f"), it.optInt("b"), it.optDouble("p", 0.0), it.optInt("d"), it.optBoolean("c"))
                },
                j.optJSONArray("events").objects().map { FcEvent(it.optInt("b"), it.optInt("k"), it.optDouble("p", 0.0), it.optString("n")) },
                j.optBoolean("ok"), j.optInt("from"), j.optDouble("base", 0.0), j.optDouble("sigma", 0.0),
                j.optJSONArray("path").doubles(), j.optJSONArray("lo").doubles(), j.optJSONArray("hi").doubles(),
                j.optJSONArray("chance").doubles(),
                j.optDouble("z4", 0.0), j.optInt("strength"), j.optInt("dir"), j.optDouble("move", 0.0),
                parts(j.optJSONArray("groups")), parts(j.optJSONArray("top")),
                j.optInt("phaseNow"), j.optString("phaseName"), j.optInt("trend"), j.optInt("lastBreak"), j.optBoolean("lastChoch"),
                r.optInt("n"), r.optInt("hits"), r.optInt("inBand"), r.optInt("strongN"), r.optInt("strongHits"),
                j.optString("verdict"), j.optInt("ahead", 8), j.optInt("judge", 4), j.optBoolean("forming"),
            )
        }
    }
}

/** Who trades the chart's market and with what: "Auto Trader", "Your strategy" or "Odds trader". */
data class TradeChartInfo(val role: String, val name: String, val bars: String, val summary: String, val verdict: String)

class ChartFrame(
    val symbol: String,
    val tf: String,
    val tfSec: Int,
    val series: Long,
    val type: ChartType,
    val indexMode: Boolean,
    val volumeMode: Boolean,
    val n: Int,
    val pd: Int,
    val box: Double,
    val barVolume: Double,
    val showVolume: Boolean,
    val msg: String,
    val loading: Boolean,
    val exhausted: Boolean,
    val last: Double,
    val data: DoubleArray,
    val lines: List<IndLine>,
    val bands: List<IndBand>,
    val panes: List<IndPane>,
    val priceLines: List<PriceLine>,
    val markers: List<FillMarker>,
    val trades: List<TradeMark>,
    val proof: ProofData? = null,
    val pulse: PulseData? = null,
    val tide: TideData? = null,
    val compass: CompassData? = null,
    val odds: OddsData? = null,
    val forecast: ForecastData? = null,
    /** The strategy of the trade opened from the Trade tab, drawn on this chart (null: none). */
    val strategy: TradeChartInfo? = null,
    /** Overlay drawings (chart patterns, Elliott counts); empty from engines before 0.18.0, no wave numbers before 0.19.0. */
    val paths: List<IndPaths> = emptyList(),
) {
    fun t(i: Int) = data[i]
    /** Odds: the typical day move at bar [i] as a fraction of the price, and the chance a LONG or SHORT call made
     *  there comes true (0-1); NaN while warming up. */
    fun oddsMove(i: Int) = odds?.takeIf { it.moveOff >= 0 }?.let { data[it.moveOff + i] } ?: Double.NaN
    fun chanceLong(i: Int) = odds?.takeIf { it.longOff >= 0 }?.let { data[it.longOff + i] } ?: Double.NaN
    fun chanceShort(i: Int) = odds?.takeIf { it.shortOff >= 0 }?.let { data[it.shortOff + i] } ?: Double.NaN
    /** Forecast: the Wyckoff phase at bar [i] (0 none, 1-4), the close the forecast 4 bars earlier expected there, and
     *  the 4-bar forecast made at its close in noise units (NaN while warming up). */
    fun fcPhase(i: Int) = forecast?.takeIf { it.phaseOff >= 0 }?.let { data[it.phaseOff + i].toInt() } ?: 0
    fun fcExpect(i: Int) = forecast?.takeIf { it.expectOff >= 0 }?.let { data[it.expectOff + i] } ?: Double.NaN
    fun fcZ(i: Int) = forecast?.takeIf { it.zOff >= 0 }?.let { data[it.zOff + i] } ?: Double.NaN
    /** Compass: the trend over 4 to 30 days in noise units (NaN while warming up). */
    fun compassReading(i: Int) = compass?.takeIf { it.readingOff >= 0 }?.let { data[it.readingOff + i] } ?: Double.NaN
    /** Compass: the call held after each bar's close, +1 LONG, -1 SHORT, 0 NEUTRAL. */
    val compassCall: IntArray by lazy {
        val a = IntArray(n)
        compass?.calls?.forEach { k ->
            val to = if (k.open) n else minOf(n, k.end)
            for (i in k.start.coerceAtLeast(0) until to) a[i] = k.side
        }
        a
    }
    /** Tide: the trend over the scale [k] at bar [i] in noise units (NaN while warming up), and strength (-1..+1). */
    fun tideZ(k: Int, i: Int) = tide?.let { data[it.rowOffs[k] + i] } ?: Double.NaN
    fun tideStrength(i: Int) = tide?.let { data[it.strOff + i] } ?: Double.NaN
    /** Tide bars: the bar's own move since the previous close, in noise units (NaN while warming up). */
    fun tideBar(i: Int) = tide?.takeIf { it.barOff >= 0 }?.let { data[it.barOff + i] } ?: Double.NaN
    /** Pulse candles: conviction (how one-way the movement inside was), effort (volume per movement, 1 = usual),
     *  how full the candle is (1 = closed), and how many real candles and seconds it took. */
    fun conviction(i: Int) = pulse?.let { data[it.zOff + i] } ?: 0.0
    fun effort(i: Int) = pulse?.let { data[it.effortOff + i] } ?: 1.0
    fun fill(i: Int) = pulse?.let { data[it.fillOff + i] } ?: 1.0
    fun merged(i: Int) = pulse?.let { data[it.countOff + i].toInt() } ?: 1
    fun took(i: Int) = pulse?.let { data[it.durOff + i] } ?: 0.0
    fun fair(i: Int) = proof?.let { data[it.fairOff + i] } ?: Double.NaN
    fun bandHi(i: Int) = proof?.let { data[it.hiOff + i] } ?: Double.NaN
    fun bandLo(i: Int) = proof?.let { data[it.loOff + i] } ?: Double.NaN
    fun state(i: Int) = proof?.let { data[it.stateOff + i].toInt() } ?: 0
    fun salience(i: Int) = proof?.let { data[it.salOff + i].toFloat() } ?: 1f
    fun clarity(i: Int) = proof?.let { data[it.strOff + i].toFloat() } ?: 0f
    fun o(i: Int) = data[n + i]
    fun h(i: Int) = data[2 * n + i]
    fun l(i: Int) = data[3 * n + i]
    fun c(i: Int) = data[4 * n + i]
    fun v(i: Int) = data[5 * n + i]
    fun line(li: IndLine, i: Int) = data[li.off + i]
    fun sign(li: IndLine, i: Int) = if (li.signOff >= 0) data[li.signOff + i] else 0.0

    /** Bar index for a time (the bar that contains it). */
    fun indexOfTime(time: Double): Int {
        var lo = 0
        var hi = n - 1
        if (n == 0) return 0
        if (time < t(0)) return 0
        while (lo < hi) {
            val mid = (lo + hi + 1) / 2
            if (t(mid) <= time) lo = mid else hi = mid - 1
        }
        return lo
    }

    companion object {
        fun parse(header: String, data: DoubleArray): ChartFrame {
            val j = JSONObject(header)
            return ChartFrame(
                symbol = j.optString("symbol"),
                tf = j.optString("tf"),
                tfSec = j.optInt("tfSec", 3600),
                series = j.optLong("series"),
                type = ChartType.of(j.optInt("type")),
                indexMode = j.optBoolean("indexMode"),
                volumeMode = j.optBoolean("volumeMode"),
                n = j.optInt("n"),
                pd = j.optInt("pd", 2),
                box = j.optDouble("box", 0.0),
                barVolume = j.optDouble("barVolume", 0.0),
                showVolume = j.optBoolean("showVolume", true),
                msg = j.optString("msg"),
                loading = j.optBoolean("loading"),
                exhausted = j.optBoolean("exhausted"),
                last = j.optDouble("last", 0.0),
                data = data,
                lines = j.optJSONArray("lines").objects().map {
                    IndLine(it.optInt("uid"), it.optString("name"), it.optString("label", it.optString("name")), it.optLong("color").toInt(), it.optInt("draw"),
                        it.optDouble("width", 1.5).toFloat(), it.optInt("shift"), it.optInt("off"), it.optInt("signOff", -1),
                        it.optBoolean("overlay"))
                },
                bands = j.optJSONArray("bands").objects().map {
                    IndBand(it.optInt("a"), it.optInt("b"), it.optLong("above").toInt(), it.optLong("below").toInt())
                },
                panes = j.optJSONArray("panes").objects().map {
                    IndPane(it.optInt("uid"), it.optString("name"), it.optJSONArray("levels").doubles(),
                        it.optDouble("min", 0.0), it.optDouble("max", 0.0), it.optJSONArray("lines").ints())
                },
                priceLines = j.optJSONArray("priceLines").objects().map {
                    PriceLine(it.optDouble("price", 0.0), it.optString("label"), it.optString("kind"))
                },
                markers = j.optJSONArray("markers").objects().map {
                    FillMarker(it.optDouble("t", 0.0), it.optDouble("price", 0.0), it.optBoolean("buy"))
                },
                trades = j.optJSONArray("trades").objects().map {
                    TradeMark(it.optDouble("et", 0.0), it.optDouble("ep", 0.0), it.optDouble("xt", 0.0), it.optDouble("xp", 0.0),
                        it.optDouble("sl", 0.0), it.optDouble("tp", 0.0), it.optBoolean("long"), it.optBoolean("win"),
                        it.optBoolean("ai"), it.optString("label"))
                },
                proof = ProofData.parse(j.optJSONObject("proof")),
                pulse = PulseData.parse(j.optJSONObject("pulse")),
                tide = TideData.parse(j.optJSONObject("tide")),
                compass = CompassData.parse(j.optJSONObject("compass")),
                odds = OddsData.parse(j.optJSONObject("odds")),
                forecast = ForecastData.parse(j.optJSONObject("forecast")),
                paths = j.optJSONArray("paths").objects().map { g ->
                    IndPaths(g.optInt("uid"), g.optString("label"), g.optLong("color").toInt(),
                        g.optJSONArray("items").objects().mapNotNull {
                            val bars = it.optJSONArray("bar").ints().toIntArray()
                            val prices = it.optJSONArray("price").doubles().toDoubleArray()
                            if (bars.isEmpty() || bars.size != prices.size) null
                            else IndPath(bars, prices, it.optLong("color").toInt(), it.optDouble("width", 1.5).toFloat(),
                                it.optBoolean("dashed"), it.optString("text"), it.optBoolean("above", true),
                                it.optJSONArray("labels").strings().let { l -> if (l.size == bars.size) l else emptyList() })
                        })
                },
                strategy = j.optJSONObject("strategy")?.let {
                    TradeChartInfo(it.optString("role"), it.optString("name"), it.optString("bars"), it.optString("summary"),
                        it.optString("verdict"))
                },
            )
        }
    }
}

// ---- JSON helpers ---------------------------------------------------------------------

fun JSONArray?.objects(): List<JSONObject> {
    if (this == null) return emptyList()
    return (0 until length()).mapNotNull { optJSONObject(it) }
}

fun JSONArray?.strings(): List<String> {
    if (this == null) return emptyList()
    return (0 until length()).map { optString(it) }
}

fun JSONArray?.doubles(): List<Double> {
    if (this == null) return emptyList()
    return (0 until length()).map { optDouble(it, 0.0) }
}

fun JSONArray?.ints(): List<Int> {
    if (this == null) return emptyList()
    return (0 until length()).map { optInt(it) }
}

fun json(vararg pairs: Pair<String, Any?>): JSONObject {
    val o = JSONObject()
    for ((k, v) in pairs) {
        when (v) {
            null -> o.put(k, JSONObject.NULL)
            is List<*> -> o.put(k, JSONArray(v))
            is Map<*, *> -> o.put(k, JSONObject(v))
            else -> o.put(k, v)
        }
    }
    return o
}
