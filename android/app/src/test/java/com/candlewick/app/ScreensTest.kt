package com.candlewick.app

import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.mutableStateOf
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.onFirst
import androidx.compose.ui.test.onRoot
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.click
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.onAllNodesWithTag
import androidx.compose.ui.test.performTouchInput
import androidx.test.ext.junit.runners.AndroidJUnit4
import com.candlewick.app.core.PinnedTrust
import com.candlewick.app.core.RemoteClient
import com.candlewick.app.core.RemoteLink
import com.candlewick.app.core.Repo
import com.candlewick.app.core.ServerSummary
import com.candlewick.app.core.SyncCodec
import com.candlewick.app.core.VpsConfig
import com.candlewick.app.core.VpsSetup
import com.candlewick.app.core.ChartType
import com.candlewick.app.core.objects
import com.candlewick.app.core.strings
import com.candlewick.app.ui.AppRoot
import com.candlewick.app.ui.Tab
import com.candlewick.app.ui.ai.AiSheet
import com.candlewick.app.ui.ai.AiTradeSheet
import com.candlewick.app.ui.trade.OrderPreset
import com.candlewick.app.ui.settings.SettingsScreen
import androidx.compose.ui.test.assertCountEquals
import androidx.compose.ui.test.hasScrollAction
import androidx.compose.ui.test.hasTestTag
import androidx.compose.ui.test.hasText
import androidx.compose.ui.test.performScrollToNode
import androidx.compose.ui.test.performScrollToKey
import com.candlewick.app.ui.chart.ChartTypeSheet
import com.candlewick.app.ui.chart.IndicatorSheet
import com.candlewick.app.ui.theme.CandlewickTheme
import com.candlewick.app.ui.trade.OrderSheet
import com.github.takahirom.roborazzi.ExperimentalRoborazziApi
import com.github.takahirom.roborazzi.captureRoboImage
import com.github.takahirom.roborazzi.captureScreenRoboImage
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Before
import org.junit.FixMethodOrder
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.junit.runners.MethodSorters
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/**
 * Renders the real screens with the real engine (a desktop build of
 * libcandlewick.so, see build.gradle.kts) reading a market data server.
 * Skipped when that library is not on java.library.path.
 */
@RunWith(AndroidJUnit4::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35], qualifiers = "w411dp-h900dp-xhdpi")
@FixMethodOrder(MethodSorters.NAME_ASCENDING)
@OptIn(ExperimentalRoborazziApi::class)
class ScreensTest {
    @get:Rule val compose = createComposeRule()

    private fun waitFor(ms: Long = 30_000, cond: () -> Boolean): Boolean {
        val end = System.currentTimeMillis() + ms
        while (!cond()) {
            if (System.currentTimeMillis() > end) return false
            Thread.sleep(100)
        }
        return true
    }

    private fun call(op: String, vararg args: Pair<String, Any?>) = runBlocking { Repo.call(op, *args) }

    // Waits while the screen keeps running (frames, effects and main-thread callbacks), unlike waitFor.
    private fun waitUi(ms: Long = 30_000, cond: () -> Boolean): Boolean {
        val end = System.currentTimeMillis() + ms
        while (!cond()) {
            if (System.currentTimeMillis() > end) return false
            compose.mainClock.advanceTimeBy(100)
            Thread.sleep(50)
            compose.waitForIdle()
        }
        return true
    }

    private fun settle(ms: Long = 1500) {
        val end = System.currentTimeMillis() + ms
        while (System.currentTimeMillis() < end) {
            compose.mainClock.advanceTimeBy(100)
            Thread.sleep(50)
        }
        compose.waitForIdle()
    }

    @Before
    fun ready() {
        assumeTrue("native engine not available", Repo.available)
        val ok = waitFor { Repo.state.value.last > 0 && !Repo.state.value.loading }
        if (!ok) {
            val s = Repo.state.value
            println("engine state: ready=${s.ready} last=${s.last} loading=${s.loading} error='${s.error}' ws='${s.wsStatus}'")
            println(call("log").toString().take(3000))
        }
        assumeTrue("no market data from the engine", ok)
        runBlocking { Repo.loadSettings() }
    }

    // The tab shown; a test that shows a second tab switches to it (content is set once per test).
    private val tabNow = androidx.compose.runtime.mutableStateOf<Tab?>(null)

    private fun show(tab: Tab) {
        val first = tabNow.value == null
        tabNow.value = tab
        if (first) compose.setContent {
            CandlewickTheme { androidx.compose.runtime.key(tabNow.value) { AppRoot(initialTab = tabNow.value) } }
        } else compose.waitForIdle()
    }

    @Test
    fun a01_chart_candles() {
        show(Tab.Chart)
        compose.waitUntil(30_000) { (Repo.chart.value?.n ?: 0) > 0 }
        settle()
        compose.onRoot().captureRoboImage("screens/01_chart.png")
    }

    @Test
    fun a02_chart_volume_candles_with_position() {
        val last = Repo.state.value.last
        if (Repo.state.value.positions.isEmpty())
            call("order", "side" to "buy", "type" to "market", "usdt" to 2000.0, "leverage" to 5, "sl" to last * 0.985, "tp" to last * 1.03)
        call("setChart", "type" to 8, "volumeEqual" to true)
        runBlocking { Repo.loadSettings(); Repo.refreshState() }
        show(Tab.Chart)
        compose.waitUntil(30_000) { Repo.chart.value?.volumeMode == true && Repo.state.value.positions.isNotEmpty() }
        settle(2500)
        compose.onRoot().captureRoboImage("screens/02_chart_volume_candles.png")
    }

    @Test
    fun a03_chart_type_sheet() {
        compose.setContent { CandlewickTheme { ChartTypeSheet(Repo.settings.value?.optJSONObject("chart")) {} } }
        settle(2000)
        captureScreenRoboImage("screens/03_chart_types.png")
    }

    @Test
    fun a04_order_sheet() {
        compose.setContent { CandlewickTheme { OrderSheet(Repo.state.value, com.candlewick.app.ui.trade.OrderPreset(true)) {} } }
        settle(2000)
        captureScreenRoboImage("screens/04_order.png")
    }

    @Test
    fun a05_markets() {
        show(Tab.Markets)
        settle(3000)
        compose.onAllNodesWithText("USDT Perps").onFirst().performClick()
        settle(5000)
        compose.onRoot().captureRoboImage("screens/05_markets.png")
    }

    @Test
    fun a06_trade() {
        show(Tab.Trade)
        settle(2500)
        compose.onRoot().captureRoboImage("screens/06_trade.png")
    }

    @Test
    fun a07_lab() {
        call("labStart", "bars" to 3000, "rounds" to 0)
        waitFor(300_000) { call("lab").let { !it.optBoolean("busy") && it.optBoolean("has") } }
        show(Tab.Lab)
        settle(4000)
        compose.onRoot().captureRoboImage("screens/07_lab.png")
        compose.onAllNodesWithText("1").onFirst().performClick()
        settle(4000)
        captureScreenRoboImage("screens/08_lab_detail.png")
    }

    @Test
    fun a09_auto() {
        // By default the Auto Trader trades one rule on every big coin (docs/methods-study.md): the coins, and what the rule made on each.
        val coins = lookCoinsUp()
        assertTrue(coins.toString().take(2000), coins.optBoolean("everyCoin") && coins.optString("error").isEmpty())
        val rows = coins.optJSONArray("pairs").objects()
        println("Every coin: " + rows.joinToString(" | ") {
            "${it.optString("symbol")} ${it.optDouble("dayTurnover") / 1e6}M ${it.getJSONObject("all").optInt("trades")} ${it.getJSONObject("all").optDouble("avgR")} ${it.optString("skip")}"
        })
        assertEquals(20, rows.count { it.optBoolean("picked") })
        assertTrue(rows.filter { it.optBoolean("picked") }.all { it.optString("strategy").startsWith("Gann HiLo 20") && it.optString("tf") == "4h" })
        assertTrue(rows.filter { it.optBoolean("picked") }.zipWithNext().all { (a, b) -> a.optDouble("dayTurnover") >= b.optDouble("dayTurnover") })
        assertTrue(rows.none { it.optString("symbol") == "ADAUSDT" })  // the one coin that trades little
        runBlocking { Repo.loadSettings() }
        show(Tab.Auto)
        settle(3000)
        compose.onAllNodesWithText("Gann HiLo with the cloud on the 20 most traded coins", substring = true).onFirst().assertExists()
        compose.onAllNodesWithText("How it trades").onFirst().performClick()
        settle(2500)
        compose.onRoot().captureRoboImage("screens/09_auto.png")
        compose.onNode(hasScrollAction()).performScrollToNode(hasTestTag("whatNote"))
        settle(1000)
        compose.onAllNodesWithText("26% a year in 2024–26", substring = true).onFirst().assertExists()
        for (scanOnly in listOf("Pairs to scan", "Pairs to trade", "Watchdog", "AI reviews the scan with the news", "BARS TO SEARCH", "TIMEFRAMES"))
            compose.onAllNodesWithText(scanOnly).assertCountEquals(0)  // section titles are upper case
        compose.onAllNodesWithText("Coins to trade").onFirst().assertExists()
        compose.onRoot().captureRoboImage("screens/61_every_coin_settings.png")
        compose.onNode(hasScrollAction()).performScrollToKey("scan" + rows.first().optString("symbol"))
        settle(1500)
        compose.onAllNodesWithText("R a trade", substring = true).onFirst().assertExists()
        compose.onRoot().captureRoboImage("screens/62_every_coin.png")
    }

    /** The most traded coins of a simulated market with 40 of them, as the Auto Trader looks them up. */
    private fun lookCoinsUp(): org.json.JSONObject {
        call("setSettings", "auto" to mapOf("scanRules" to "every", "universe" to 20))
        assertEquals("40", fake("coins?n=28"))
        fake("busy?on=1")
        try {
            return scan()
        } finally {
            fake("busy?on=0")
            fake("coins?n=0")
        }
    }

    private fun scan(): org.json.JSONObject {
        call("autoScan")
        assertTrue(waitFor(600_000) { call("autoStatus").let { !it.optBoolean("scanBusy") && it.has("scan") } })
        return call("autoStatus").getJSONObject("scan")
    }

    @Test
    fun a49_pairs_from_a_scan() {
        // The two scans: the trend rules only (docs/tuning-study.md), or everything.
        call("setSettings", "auto" to mapOf("scanRules" to "every", "allTimeframes" to false, "tf" to 7, "universe" to 4, "aiInScan" to false,
            "useNews" to false, "minTurnover" to 0.0, "bars" to 2500))
        runBlocking { Repo.loadSettings() }
        show(Tab.Auto)
        settle(2000)
        compose.onAllNodesWithText("How it trades").onFirst().performClick()
        settle(1500)
        compose.onNode(hasScrollAction()).performScrollToNode(hasTestTag("whatNote"))
        compose.onAllNodesWithText("Trend scan").onFirst().performClick()
        assertTrue(waitFor(10_000) { call("settings").getJSONObject("auto").let { it.optString("scanRules") == "trend" && it.optBoolean("trendOnly") } })
        val pairs = scan().optJSONArray("pairs").objects()
        val names = pairs.map { it.optString("strategy") }.filter { it.isNotEmpty() }
        println("Trend scan picks: $names")
        assertTrue(names.isNotEmpty())
        assertTrue(names.toString(), names.all { n -> listOf("EMA ", "Supertrend ", "Donchian ", "Turtle System").any { n.startsWith(it) } })
        assertTrue(pairs.all { it.optString("bars").isEmpty() })  // plain candles have no bar label
        settle(2000)
        compose.onAllNodesWithText("lost a little in 2024–26", substring = true).onFirst().assertExists()
        compose.onAllNodesWithText("Pairs to scan").onFirst().assertExists()
        compose.onAllNodesWithText("BARS TO SEARCH").assertCountEquals(0)
        compose.onAllNodesWithText("Heikin-Ashi").assertCountEquals(0)
        compose.onAllNodesWithText("AI designs strategies for").assertCountEquals(0)
        compose.onRoot().captureRoboImage("screens/68_trend_scan.png")
        // Everything: every strategy, bar type and chart call, with the warning.
        compose.onAllNodesWithText("Full scan").onFirst().performClick()
        assertTrue(waitFor(10_000) { call("settings").getJSONObject("auto").let { it.optString("scanRules") == "all" && !it.optBoolean("trendOnly", true) } })
        settle(1500)
        compose.onAllNodesWithText("BARS TO SEARCH").onFirst().assertExists()
        compose.onAllNodesWithText("did not pay in the months after", substring = true).onFirst().assertExists()
        call("setSettings", "auto" to mapOf("scanRules" to "every", "tf" to 5, "universe" to 20, "bars" to 4000))
        runBlocking { Repo.loadSettings() }
    }

    @Test
    fun a52_every_coin_running() {
        // Started, it trades the rule on all 20 coins: a line for each that waits, a card for each open trade.
        call("autoStop")
        assertTrue(waitFor(30_000) { !call("autoStatus").optBoolean("running") })
        call("setSettings", "auto" to mapOf("scanRules" to "every", "universe" to 20, "scanPairs" to true))
        fake("coins?n=28")
        fake("busy?on=1")
        try {
            assertEquals(call("autoStatus").toString().take(500), true, call("autoStart").optBoolean("ok"))
            fun slots() = call("autoStatus").optJSONObject("status")?.optJSONArray("slots").objects().filter { it.optBoolean("every") }
            assertTrue("${slots().size} coins " + call("autoStatus").toString().take(3000),
                waitFor(300_000) { slots().size == 20 && slots().all { it.optString("state").isNotEmpty() } })
            println("Every coin, running: " + slots().joinToString(" | ") { "${it.optString("symbol")} ${it.optString("state")} ${it.optDouble("riskPct")}" })
            assertTrue(slots().all { it.optDouble("riskPct") == 1.0 && it.optString("strategy").startsWith("Gann HiLo 20") })
            runBlocking { Repo.refreshState(); Repo.loadSettings() }
            show(Tab.Auto)
            settle(3000)
            compose.onAllNodesWithText("Trades the 20 most traded coins and your strategies").onFirst().assertExists()
            compose.onNode(hasScrollAction()).performScrollToKey("s" + slots().first().optString("symbol"))
            settle(1500)
            compose.onRoot().captureRoboImage("screens/69_every_coin_running.png")
            println("log: " + call("autoStatus").getJSONObject("status").optJSONArray("log").strings().take(12).joinToString(" | "))
        } finally {
            call("autoStop")
            waitFor(30_000) { !call("autoStatus").optBoolean("running") }
            fake("busy?on=0")
            fake("coins?n=0")
        }
    }

    @Test
    fun a10_ai_strategy() {
        // The test server also answers as a simulated OpenAI-compatible AI.
        val market = System.getenv("CANDLEWICK_BYBIT_REST") ?: "http://127.0.0.1:8099"
        call("setSettings", "ai" to mapOf("name" to "Claude", "baseUrl" to "$market/v1", "model" to "simulated"))
        call("setAiKey", "key" to "test")
        call("aiAsk", "strategy" to true, "question" to "")
        waitFor(60_000) { call("analyses").let { !it.optBoolean("busy") && (it.optJSONArray("analyses")?.length() ?: 0) > 0 } }
        runBlocking { Repo.refreshState(); Repo.loadSettings() }
        compose.setContent { CandlewickTheme { AiSheet(Repo.state.value, onOpenSettings = {}) {} } }
        settle(3000)
        captureScreenRoboImage("screens/10_ai_strategy.png")
    }

    @Test
    fun a11_ai_auto_trade() {
        val index = call("analyses").optJSONArray("analyses")?.optJSONObject(0)?.optInt("index") ?: 0
        compose.setContent { CandlewickTheme { AiTradeSheet(index, Repo.state.value, beforeTrading = { it() }, onOpenAuto = {}) {} } }
        settle(1000)
        waitFor(120_000) { call("aiTrade").let { !it.optBoolean("busy") && it.has("result") } }
        settle(3000)
        captureScreenRoboImage("screens/11_ai_auto_trade.png")
        call("aiTradeStart", "riskPct" to 0.5)
        waitFor(30_000) { Repo.state.value.autoRunning && Repo.state.value.keepRunning }
    }

    @Test
    fun a12_auto_with_your_strategy() {
        waitFor(30_000) { call("autoStatus").optJSONObject("status")?.optJSONArray("slots")?.length() ?: 0 > 0 }
        runBlocking { Repo.refreshState(); Repo.loadSettings() }
        show(Tab.Auto)
        settle(3000)
        compose.onRoot().captureRoboImage("screens/12_auto_your_strategy.png")
        // Its chart, as the Auto Trader trades it: the strategy's trades drawn on its own bars.
        val slot = call("autoStatus").getJSONObject("status").getJSONArray("slots").getJSONObject(0)
        val r = call("openTradeChart", "symbol" to slot.optString("symbol"))
        assertEquals(r.toString(), "Your strategy", r.optString("role"))
        assertEquals(slot.optString("strategy"), r.optString("strategy"))
        Repo.chartVisible = true  // frames are read while the chart is on screen
        try {
            assertTrue(waitFor(30_000) {
                Repo.chart.value?.strategy?.let { it.role == "Your strategy" && it.summary.isNotEmpty() } == true
            })
            println("trade chart: " + Repo.chart.value?.strategy)
            call("closeTradeChart")
            assertTrue(waitFor(10_000) { Repo.chart.value?.strategy == null })
        } finally {
            Repo.chartVisible = false
        }
    }

    @Test
    fun a14_proof_chart() {
        call("setChart", "type" to 10)
        runBlocking { Repo.loadSettings() }
        show(Tab.Chart)
        // The Proof chart fetches a few thousand bars of history for its evidence.
        compose.waitUntil(90_000) { Repo.chart.value?.let { it.proof != null && it.n >= 2500 } == true }
        settle(3000)
        compose.onRoot().captureRoboImage("screens/14_proof_chart.png")
        compose.onAllNodesWithText("How it works").onFirst().performClick()
        settle(2500)
        captureScreenRoboImage("screens/15_proof_explained.png")
    }

    @Test
    fun a16_proof_signal() {
        val f = Repo.chart.value
        val p = f?.proof
        assumeTrue("no Proof chart", f != null && p != null)
        // The latest strong signal (or, failing that, the latest graded one), with its card open.
        val sig = p!!.signals.lastOrNull { it.strong && it.bar < f!!.n - 2 } ?: p.signals.lastOrNull()
        assumeTrue("no signal on the Proof chart", sig != null)
        println("proof: ${p.signals.size} graded signals, ${p.signals.count { it.strong }} strong, ledger ${p.ledger}, luck ${p.luck}, " +
            "cone ${p.cone50}/${p.cone90} of ${p.coneTests}; verdict: ${p.verdict}")
        val pick = androidx.compose.runtime.mutableStateOf<Pair<Double, Boolean>?>(f!!.t(sig!!.bar) to sig.long)
        compose.setContent {
            CandlewickTheme {
                // In the app the chart sits in AppRoot's Scaffold, which sets the text color.
                androidx.compose.runtime.CompositionLocalProvider(androidx.compose.material3.LocalContentColor provides
                    com.candlewick.app.ui.theme.Palette.Text) {
                    com.candlewick.app.ui.chart.ChartScreen(Repo.state.value, {}, {}, {}, {}, {}, pick = pick)
                }
            }
        }
        settle(3000)
        compose.onRoot().captureRoboImage("screens/16_proof_signal.png")
    }

    @Test
    fun a17_remembers_where_you_were() {
        // What a previous run of the app left behind: the Lab tab with an idea typed in.
        com.candlewick.app.core.Session.put("tab", "Lab")
        com.candlewick.app.core.Session.put("lab.rounds", 1)
        com.candlewick.app.core.Session.put("lab.bars", 5000)
        com.candlewick.app.core.Session.put("lab.idea", "breakouts after quiet weeks")
        compose.setContent { CandlewickTheme { AppRoot() } }
        settle(2500)
        compose.onAllNodesWithText("Strategy Lab").onFirst().assertExists()
        compose.onAllNodesWithText("breakouts after quiet weeks").onFirst().assertExists()
        compose.onRoot().captureRoboImage("screens/17_remembered.png")
    }

    @Test
    fun a18_pulse_chart() {
        call("setChart", "type" to 11, "pulseSize" to 4.0)
        runBlocking { Repo.loadSettings() }
        show(Tab.Chart)
        compose.waitUntil(60_000) { Repo.chart.value?.let { it.pulse != null && it.n > 60 } == true }
        settle(3000)
        val f = Repo.chart.value!!
        val p = f.pulse!!
        // Every candle is whole real candles merged: the closed ones are full, the forming one is not.
        val merged = (0 until f.n).sumOf { f.merged(it) }
        println("pulse: ${f.n} candles from $merged real ones, ${"%.2f".format(p.pct)}% each; ${p.characterText} ${p.qualityText}")
        org.junit.Assert.assertTrue((0 until f.n - 1).all { f.fill(it) >= 1.0 })
        // The last one holds the forming real candle: usually still filling, and already full when
        // that candle has moved it a whole unit (it then closes when the real candle closes).
        org.junit.Assert.assertTrue(f.fill(f.n - 1) > 0.0)
        org.junit.Assert.assertTrue(f.indexMode)
        compose.onRoot().captureRoboImage("screens/18_pulse_chart.png")
        compose.onAllNodesWithText("How it works").onFirst().performClick()
        settle(2500)
        captureScreenRoboImage("screens/19_pulse_explained.png")
    }

    @Test
    fun a19_pulse_size() {
        runBlocking { Repo.loadSettings() }
        compose.setContent { CandlewickTheme { ChartTypeSheet(Repo.settings.value?.optJSONObject("chart")) {} } }
        settle(2000)
        compose.onAllNodesWithText("PULSE SIZE").onFirst().assertExists()  // section titles are in capitals
        captureScreenRoboImage("screens/20_pulse_size.png")
    }

    @Test
    fun a20_lab_on_pulse_candles() {
        // The chart shows pulse candles, so the Strategy Lab backtests on them.
        val r = call("labStart", "bars" to 3000, "rounds" to 0)
        org.junit.Assert.assertFalse(r.toString(), r.has("error"))
        waitFor(300_000) { call("lab").let { !it.optBoolean("busy") && it.optBoolean("has") } }
        val lab = call("lab")
        val bars = lab.optJSONObject("result")?.optString("bars") ?: lab.optString("bars")
        println("lab on pulse candles: ${lab.optJSONObject("result")?.optJSONArray("entries")?.length()} strategies, bars '$bars'")
        org.junit.Assert.assertTrue(lab.toString().take(400), lab.toString().contains("pulse candles"))
        show(Tab.Lab)
        settle(4000)
        compose.onRoot().captureRoboImage("screens/21_lab_pulse.png")
        call("setChart", "type" to 0)  // back to ordinary candles for the next run
    }

    @Test
    fun a13_settings_background() {
        compose.setContent { CandlewickTheme { SettingsScreen(Repo.state.value) {} } }
        settle(2500)
        compose.onNode(hasScrollAction()).performScrollToNode(hasText("Background trading"))
        settle(1500)
        compose.onRoot().captureRoboImage("screens/13_settings_background.png")
        call("autoStop")  // leave nothing running
    }

    @Test
    fun a22_tide_chart() {
        call("setChart", "type" to 12)
        runBlocking { Repo.loadSettings() }
        show(Tab.Chart)
        // Tide fetches a few thousand bars of history for its record.
        compose.waitUntil(90_000) { Repo.chart.value?.let { it.tide != null && it.n >= 2500 } == true }
        settle(3000)
        val f = Repo.chart.value!!
        val t = f.tide!!
        // Every time scale is measured on the last bar, in noise units, and strength stays in -1..+1.
        assertEquals(15, t.scales.size)
        for (k in t.scales.indices) assertTrue("scale $k", f.tideZ(k, f.n - 1).isFinite())
        assertTrue((0 until f.n).all { f.tideStrength(it).let { s -> s.isNaN() || s in -1.0..1.0 } })
        assertTrue(t.signals.all { it.bar < f.n - 1 || !t.forming })
        println("tide: ${t.signals.size} turns (${t.signals.count { it.strong }} strong), all ${t.all}, up ${t.up}, down ${t.down}, " +
            "tendency ${t.tendency}, luck ${t.luck}; verdict: ${t.verdict}")
        compose.onRoot().captureRoboImage("screens/23_tide_chart.png")
        compose.onAllNodesWithText("How it works").onFirst().performClick()
        settle(2500)
        captureScreenRoboImage("screens/24_tide_explained.png")
    }

    @Test
    fun a23_tide_turn() {
        val f = Repo.chart.value
        val t = f?.tide
        assumeTrue("no Tide chart", f != null && t != null)
        // The latest finished turn, with its card open.
        val g = t!!.signals.lastOrNull { it.done } ?: t.signals.lastOrNull()
        assumeTrue("no turn on the Tide chart", g != null)
        val pick = androidx.compose.runtime.mutableStateOf<Pair<Double, Boolean>?>(f!!.t(g!!.bar) to g.up)
        compose.setContent {
            CandlewickTheme {
                androidx.compose.runtime.CompositionLocalProvider(androidx.compose.material3.LocalContentColor provides
                    com.candlewick.app.ui.theme.Palette.Text) {
                    com.candlewick.app.ui.chart.ChartScreen(Repo.state.value, {}, {}, {}, {}, {}, pick = pick)
                }
            }
        }
        settle(3000)
        compose.onAllNodesWithText("The tide turned ${if (g.up) "up" else "down"}").onFirst().assertExists()
        compose.onRoot().captureRoboImage("screens/25_tide_turn.png")
        call("setChart", "type" to 0)  // back to ordinary candles for the next run
    }

    @Test
    fun a26_compass_chart() {
        call("setChart", "type" to 13)
        runBlocking { Repo.loadSettings() }
        show(Tab.Chart)
        // Compass reads 30 days and judges itself on up to a year of its calls: it loads that much history.
        compose.waitUntil(120_000) { Repo.chart.value?.let { it.compass != null && it.n >= 8000 && !it.loading } == true }
        settle(3000)
        val f = Repo.chart.value!!
        val c = f.compass!!
        assertTrue("warm-up ${c.warm} bars", c.warm in 300 until f.n)
        assertTrue(f.compassReading(f.n - 1).isFinite())
        assertTrue((0 until c.warm).all { f.compassReading(it).isNaN() })
        // Calls take turns, never overlap, and only the last can still be on.
        assertTrue(c.calls.all { it.side == 1 || it.side == -1 })
        assertTrue(c.calls.zipWithNext().all { (a, b) -> a.end <= b.start })
        assertTrue(c.calls.dropLast(1).none { it.open })
        assertEquals(c.now, c.calls.lastOrNull()?.takeIf { it.open }?.side ?: 0)
        assertEquals(c.now, f.compassCall[f.n - 1])
        assertTrue(c.verdict.isNotEmpty())
        println("compass: ${c.calls.size} calls, record ${c.record}, longs ${c.longs} on=${c.longOn}, shorts ${c.shorts} " +
            "on=${c.shortOn}, follow ${c.follow}% hold ${c.hold}%, luck ${c.luck}; ${c.verdict} ${c.reason}")
        compose.onRoot().captureRoboImage("screens/28_compass_chart.png")
        compose.onAllNodesWithText("How it works").onFirst().performClick()
        settle(2500)
        captureScreenRoboImage("screens/29_compass_explained.png")
    }

    @Test
    fun a27_compass_call() {
        val f = Repo.chart.value
        val c = f?.compass
        assumeTrue("no Compass chart", f != null && c != null)
        assumeTrue("no call on the Compass chart", c!!.calls.isNotEmpty())
        // Open the chart where its last finished call was made, so that call's arrow is on screen
        // (on real history the latest days can be all NEUTRAL).
        val made = c.calls.lastOrNull { !it.open } ?: c.calls.last()
        val view = "view.${f!!.symbol}|${f.tf}|${f.type.id}|${if (f.volumeMode) 1 else 0}"
        com.candlewick.app.core.Session.put("$view.count", 220f)
        com.candlewick.app.core.Session.put("$view.offset", (made.start + 60 - (f.n - 1)).toFloat())
        // Tap a call's arrow on the chart the way a finger does: its card opens.
        val pick = androidx.compose.runtime.mutableStateOf<Pair<Double, Boolean>?>(null)
        compose.setContent {
            CandlewickTheme {
                androidx.compose.runtime.CompositionLocalProvider(androidx.compose.material3.LocalContentColor provides
                    com.candlewick.app.ui.theme.Palette.Text) {
                    com.candlewick.app.ui.chart.ChartScreen(Repo.state.value, {}, {}, {}, {}, {}, pick = pick)
                }
            }
        }
        settle(3000)
        fun arrows() = com.candlewick.app.ui.chart.ChartTaps.last?.list.orEmpty()
            .filter { it.second is com.candlewick.app.core.CompassCall }
        if (arrows().isEmpty()) compose.onRoot().captureRoboImage("screens/30_compass_call.png")  // makes sure it has drawn
        val target = arrows().lastOrNull { !(it.second as com.candlewick.app.core.CompassCall).open } ?: arrows().lastOrNull()
        assertNotNull("the Compass chart drew no call arrow to tap", target)
        compose.onNodeWithTag("chart").performTouchInput { click(target!!.first) }
        settle(1500)
        val tapped = target!!.second as com.candlewick.app.core.CompassCall
        assertEquals(f!!.t(tapped.start) to (tapped.side > 0), pick.value)
        compose.onAllNodesWithText("Made", substring = true).onFirst().assertExists()
        compose.onRoot().captureRoboImage("screens/30_compass_call.png")
    }

    @Test
    fun a28_compass_auto_trade() {
        assumeTrue("no Compass chart", Repo.chart.value?.compass != null)
        // Auto-trade this chart: its calls backtested on this market with the Lab's checks, no AI involved.
        compose.setContent { CandlewickTheme { AiTradeSheet(-1, Repo.state.value, beforeTrading = { it() }, onOpenAuto = {}) {} } }
        settle(1000)
        assertTrue(waitFor(300_000) { call("aiTrade").let { !it.optBoolean("busy") && (it.has("result") || it.optString("error").isNotEmpty()) } })
        val j = call("aiTrade")
        assertEquals("Compass", j.optString("chart"))
        assertEquals("", j.optString("error"))
        assertEquals("Compass calls (LONG, SHORT or out)", j.optJSONObject("result")?.optString("name"))
        settle(3000)
        compose.onAllNodesWithText("Auto-trade the Compass chart").onFirst().assertExists()
        captureScreenRoboImage("screens/31_compass_auto_trade.png")
        // A chart without calls of its own says where to go instead.
        call("setChart", "type" to 0)
        assertTrue(call("chartTradePrepare").optString("error").contains("Compass, Tide, Proof and Forecast"))
    }

    @Test
    fun a30_chart_menu_with_an_older_vps() {
        // A VPS still on 0.5.0 has no Compass chart: the menu says so and how to update, instead of showing Tide.
        val before = call("settings").optJSONObject("chart")?.optInt("type")
        compose.setContent {
            CandlewickTheme { ChartTypeSheet(Repo.settings.value?.optJSONObject("chart"), remote = true, serverVersion = "0.5.0") {} }
        }
        settle(1500)
        compose.onAllNodesWithText("update VPS").onFirst().assertExists()
        compose.onAllNodesWithText("Compass").onFirst().performClick()
        settle(1500)
        compose.onAllNodesWithText("Update the server on your VPS").onFirst().assertExists()
        compose.onAllNodesWithText(com.candlewick.app.core.ServerVersion.UPDATE_COMMAND).onFirst().assertExists()
        assertEquals(before, call("settings").optJSONObject("chart")?.optInt("type"))  // nothing was sent
        captureScreenRoboImage("screens/33_chart_menu_old_vps.png")
        // The engine itself refuses a chart type it does not have, instead of showing another one.
        assertTrue(call("setChart", "type" to 99).optString("error").contains("does not have that chart type"))
    }

    @Test
    fun a31_odds_chart() {
        // A clean picture: the indicators, position lines and backtest trades earlier tests left are hidden
        // until a33 shows them again.
        setIndicatorsVisible(false)
        call("setChart", "type" to 14, "showPositions" to false, "showBacktestTrades" to false, "showFills" to false,
            "showAiTrades" to false, "showAiLevels" to false)
        runBlocking { Repo.loadSettings() }
        show(Tab.Chart)
        // Odds reads 30 days and judges each side on up to a year of its calls: it loads that much history.
        compose.waitUntil(120_000) { Repo.chart.value?.let { it.odds != null && it.n >= 8000 && !it.loading } == true }
        settle(3000)
        val f = Repo.chart.value!!
        val o = f.odds!!
        assertTrue("warm-up ${o.warm} bars", o.warm in 300 until f.n)
        assertTrue(f.chanceLong(f.n - 1).isFinite() && f.chanceShort(f.n - 1).isFinite() && f.oddsMove(f.n - 1) > 0)
        assertTrue((0 until o.warm).all { f.chanceLong(it).isNaN() && f.chanceShort(it).isNaN() })
        // One call at a time, each a target before a farther stop on its side, answered where it says.
        // On 1h bars the target is 0.6 day moves (since 0.13.0). The stop is the Odds trader's: tight
        // (0.75 day moves) with a 48 h rest after a loss, unless changed.
        assertEquals(0.6, o.targetMoves, 1e-9)
        assertEquals(0.75, o.stopMoves, 1e-9)
        assertEquals(48.0, o.pauseHours, 1e-9)
        assertTrue(o.calls.isNotEmpty())
        assertTrue(o.calls.all { it.side == 1 || it.side == -1 })
        assertTrue(o.calls.zipWithNext().all { (a, b) -> a.end <= b.start })
        assertTrue(o.calls.dropLast(1).none { it.open })
        for (k in o.calls) {
            assertTrue(k.side * (k.target - k.entry) > 0 && k.side * (k.entry - k.stop) > 0)
            assertTrue(kotlin.math.abs(k.stop - k.entry) > 1.1 * kotlin.math.abs(k.target - k.entry))
            assertTrue(k.chance >= (if (k.side > 0) o.callLong else o.callShort) - 1e-3)
            if (k.result > 0) assertEquals(k.target, k.exit, k.entry * 1e-6)
            if (k.result < 0) assertEquals(k.stop, k.exit, k.entry * 1e-6)
        }
        // After a call that lost, the next one comes 48 h after it ended at the earliest.
        for ((a, b) in o.calls.zipWithNext()) if (!a.open && a.pct < 0) assertTrue(f.t(b.start) - f.t(a.end) >= 48 * 3600 - 1)
        // The chances shown are measured for this target and stop: the thresholds are lower than the model's own.
        assertTrue("${o.callShort} ${o.callLong}", o.callShort in 0.55..0.65 && o.callLong in 0.5..0.65)
        assertEquals(o.now, o.calls.lastOrNull()?.takeIf { it.open }?.side ?: 0)
        assertEquals(o.now != 0, o.open != null)
        assertTrue(o.verdict.isNotEmpty() && o.reason.isNotEmpty())
        // The same call at every bar: with the 0.6 target only a little nearer than the stop, about half come true.
        assertTrue("${o.chanceAllShort} ${o.chanceAllLong}", o.chanceAllShort in 0.3..0.9 && o.chanceAllLong in 0.3..0.9)
        assertEquals(o.record.calls, o.calls.count { !it.open })
        assertEquals(o.record.kept, o.calls.count { !it.open && it.result > 0 })
        println("odds: ${o.calls.size} calls, record ${o.record}, longs ${o.longs} on=${o.longOn}, shorts ${o.shorts} " +
            "on=${o.shortOn}, chance alone long ${o.chanceAllLong} short ${o.chanceAllShort}; ${o.verdict}: ${o.reason}")
        compose.onAllNodesWithText("calls ·", substring = true).onFirst().assertExists()
        compose.onRoot().captureRoboImage("screens/34_odds_chart.png")
        compose.onAllNodesWithText("How it works").onFirst().performClick()
        settle(2500)
        compose.onAllNodesWithText("CHANCE ALONE").onFirst().assertExists()
        compose.onAllNodesWithText("needs no skill", substring = true).onFirst().assertExists()
        compose.onAllNodesWithText("ITS STOP AND ITS REST").onFirst().assertExists()
        compose.onAllNodesWithText("Tight stop: a broken call costs about 1.4 kept ones", substring = true).onFirst().assertExists()
        captureScreenRoboImage("screens/35_odds_explained.png")
    }

    @Test
    fun a32_odds_call() {
        val f = Repo.chart.value
        val o = f?.odds
        assumeTrue("no Odds chart", f != null && o != null)
        assumeTrue("no call on the Odds chart", o!!.calls.isNotEmpty())
        // The latest bars may hold no call: open the chart at its last finished one, as if scrolled back to it.
        val viewOffset = com.candlewick.app.ui.chart.viewKey(f!!) + ".offset"
        o.calls.lastOrNull { !it.open && it.end < f.n }?.let { k ->
            if (f.n - 1 - k.end > 60) com.candlewick.app.core.Session.put(viewOffset, (k.end + 30 - (f.n - 1)).toFloat())
        }
        // Tap a call's result mark the way a finger does: its card opens.
        val pick = androidx.compose.runtime.mutableStateOf<Pair<Double, Boolean>?>(null)
        compose.setContent {
            CandlewickTheme {
                androidx.compose.runtime.CompositionLocalProvider(androidx.compose.material3.LocalContentColor provides
                    com.candlewick.app.ui.theme.Palette.Text) {
                    com.candlewick.app.ui.chart.ChartScreen(Repo.state.value, {}, {}, {}, {}, {}, pick = pick)
                }
            }
        }
        settle(3000)
        fun marks() = com.candlewick.app.ui.chart.ChartTaps.last?.list.orEmpty()
            .filter { it.second is com.candlewick.app.core.OddsCall }
        if (marks().isEmpty()) compose.onRoot().captureRoboImage("screens/36_odds_call.png")  // makes sure it has drawn
        // A finished call whose mark is clear of the others, so the finger lands on it.
        val all = marks()
        val target = all.lastOrNull { (at, k) ->
            !(k as com.candlewick.app.core.OddsCall).open && all.none { (b, g) -> g != k && (b - at).getDistance() < 70f }
        } ?: all.lastOrNull()
        assertNotNull("the Odds chart drew no call to tap", target)
        compose.onNodeWithTag("chart").performTouchInput { click(target!!.first) }
        settle(1500)
        val tapped = target!!.second as com.candlewick.app.core.OddsCall
        assertEquals(f!!.t(tapped.start) to (tapped.side > 0), pick.value)
        compose.onAllNodesWithText("Made", substring = true).onFirst().assertExists()
        compose.onAllNodesWithText("before the stop", substring = true).onFirst().assertExists()
        compose.onRoot().captureRoboImage("screens/36_odds_call.png")
        com.candlewick.app.core.Session.put(viewOffset, null)
    }

    @Test
    fun a33_odds_auto_trade() {
        assumeTrue("no Odds chart", Repo.chart.value?.odds != null)
        // Auto-trade this chart: its calls backtested on this market with the Lab's checks, no AI involved.
        compose.setContent { CandlewickTheme { AiTradeSheet(-1, Repo.state.value, beforeTrading = { it() }, onOpenAuto = {}) {} } }
        settle(1000)
        assertTrue(waitFor(300_000) { call("aiTrade").let { !it.optBoolean("busy") && (it.has("result") || it.optString("error").isNotEmpty()) } })
        val j = call("aiTrade")
        assertEquals("Odds", j.optString("chart"))
        assertEquals("", j.optString("error"))
        assertEquals("Odds calls (the chart's target, stop 0.75 day moves)", j.optJSONObject("result")?.optString("name"))
        println("odds auto-trade: ${j.optJSONObject("result")?.optString("verdict")}")
        settle(3000)
        compose.onAllNodesWithText("Auto-trade the Odds chart").onFirst().assertExists()
        captureScreenRoboImage("screens/37_odds_auto_trade.png")
        // Back to ordinary candles, with everything shown, for the next run.
        call("setChart", "type" to 0, "showPositions" to true, "showBacktestTrades" to true, "showFills" to true,
            "showAiTrades" to true, "showAiLevels" to true)
        setIndicatorsVisible(true)
    }

    private fun setIndicatorsVisible(on: Boolean) {
        val list = call("settings").optJSONObject("chart")?.optJSONArray("indicators") ?: return
        for (i in 0 until list.length()) call("updateIndicator", "uid" to list.getJSONObject(i).optInt("uid"), "visible" to on)
        runBlocking { Repo.loadSettings() }
    }

    @Test
    fun a34_odds_menu_with_an_older_vps() {
        // A VPS on 0.6.1 has Compass but not Odds (nor Forecast, 0.15.0): only those two tiles say "update VPS".
        compose.setContent {
            CandlewickTheme { ChartTypeSheet(Repo.settings.value?.optJSONObject("chart"), remote = true, serverVersion = "0.6.1") {} }
        }
        settle(1500)
        assertEquals(2, compose.onAllNodesWithText("update VPS").fetchSemanticsNodes().size)
        compose.onAllNodesWithText("Odds").onFirst().performClick()
        settle(1500)
        compose.onAllNodesWithText("Update the server on your VPS").onFirst().assertExists()
    }

    @Test
    fun a35_odds_watch() {
        // Ten markets of the test server, read on 1h (its turnover is too small for "the most traded").
        val list = "BTCUSDT, ETHUSDT, SOLUSDT, XRPUSDT, DOGEUSDT, BNBUSDT, ADAUSDT, AVAXUSDT, LINKUSDT, SUIUSDT"
        val args = arrayOf<Pair<String, Any?>>("watchList" to list, "watchTf" to 5, "watchMaxTrades" to 3, "watchRiskPct" to 0.5)
        com.candlewick.app.core.Session.put("oddsWatch.listMode", true)
        com.candlewick.app.core.Session.put("oddsWatch.list", list)
        com.candlewick.app.core.Session.put("oddsWatch.setup", true)  // its settings unfolded
        // A scan reads every market's Odds chart once, without trading.
        call("oddsScan", *args)
        assertTrue(waitFor(600_000) { call("autoStatus").optJSONObject("oddsScan")?.let { !it.optBoolean("busy") && it.has("rows") } == true })
        val scan = call("autoStatus").getJSONObject("oddsScan")
        assertEquals("", scan.optString("error"))
        val rows = scan.getJSONArray("rows").objects()
        assertEquals(10, rows.size)
        for (r in rows) assertEquals(r.optString("symbol"), "", r.optString("error"))
        // Open calls first, the most likely first.
        val open = rows.takeWhile { it.optJSONObject("call")?.optBoolean("open") == true }
        assertTrue(rows.drop(open.size).none { it.optJSONObject("call")?.optBoolean("open") == true })
        assertEquals(open.sortedByDescending { it.getJSONObject("call").optDouble("chance") }, open)
        println("odds scan: " + rows.joinToString { it.optString("symbol") + " " + it.optString("verdict") })
        // The Odds trader, a trader of its own: it reads each market, then trades their calls at bar closes,
        // joining calls still open while most of their move is left. Markets the Auto Trader trades are left out.
        val symbols = list.split(", ")
        try {
            assertEquals(true, call("oddsWatchStart", *args).optBoolean("ok"))
            assertTrue(waitFor(300_000) {
                val o = call("oddsStatus")
                val m = o.optJSONArray("markets").objects()
                o.optBoolean("running") && o.optBoolean("taking") && m.size == symbols.size && m.all { !it.isNull("odds") }
            })
            val odds = call("oddsStatus")
            assertEquals(3, odds.getJSONObject("settings").optInt("maxTrades"))
            assertEquals("1h", odds.getJSONObject("settings").optString("tf"))
            assertEquals(true, odds.getJSONObject("settings").optBoolean("capsOn"))
            // Loss control: the tight stop and a 48 h rest after a loss, unless changed.
            assertEquals(0.75, odds.getJSONObject("settings").optDouble("stopMoves"), 1e-9)
            assertEquals(48.0, odds.getJSONObject("settings").optDouble("pauseHours"), 1e-9)
            assertTrue(odds.getJSONObject("status").optJSONArray("log").strings().any { it.contains("stop 0.75 day moves (tight), rests 48 h") })
            // The Auto Trader is not running: the Odds trader is on its own.
            assertEquals(false, call("autoStatus").optBoolean("running"))
            assertEquals(true, call("state").optJSONObject("odds")?.optBoolean("running"))
            // Open calls with most of their move left are joined (paper orders placed), up to 3 at once.
            val joinable = odds.optJSONArray("markets").objects().count { m ->
                m.optJSONObject("odds")?.optJSONObject("call")?.optBoolean("open") == true
            }
            if (joinable > 0) waitFor(60_000) { call("oddsStatus").optJSONObject("status")?.optInt("open", 0)?.let { it > 0 } == true }
            val st = call("oddsStatus").getJSONObject("status")
            println("odds trader: ${st.optInt("open")} open of $joinable markets with an open call; " +
                st.optJSONArray("log").strings().take(8).joinToString(" | "))
            assertTrue(st.optInt("open") <= 3)
            for (m in call("oddsStatus").optJSONArray("markets").objects().filter { it.optBoolean("open") })
                assertTrue(Repo.state.value.positions.isEmpty() || waitFor(10_000) {
                    runBlocking { Repo.refreshState() }
                    Repo.state.value.positions.any { it.symbol == m.optString("symbol") } || Repo.state.value.symbol != m.optString("symbol")
                })
            runBlocking { Repo.refreshState(); Repo.loadSettings() }
            show(Tab.Odds)
            settle(3000)
            compose.onAllNodesWithText("RUNNING").onFirst().assertExists()
            compose.onAllNodesWithText("Stop taking trades").onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/38_odds_trader.png")
            compose.onNode(hasScrollAction()).performScrollToKey("oddsSetup")
            settle(1500)
            compose.onAllNodesWithText("Join open calls").onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/39_odds_trader_settings.png")
            // Loss control: the stop and the rest after a loss, changed here and kept by the engine.
            compose.onNode(hasScrollAction()).performScrollToNode(hasText("LOSS CONTROL"))
            settle(1000)
            compose.onAllNodesWithText("Tight").onFirst().assertExists()
            compose.onAllNodesWithText("48 h").onFirst().assertExists()
            compose.onAllNodesWithText("About 3 in 5 calls come true", substring = true).onFirst().assertExists()
            compose.onAllNodesWithText("Wide").onFirst().performClick()
            assertTrue(waitFor(10_000) { call("settings").optJSONObject("auto")?.optDouble("watchStop") == 1.5 })
            settle(1500)
            compose.onAllNodesWithText("less than tight", substring = true).onFirst().assertExists()
            assertEquals(1.5, call("oddsStatus").getJSONObject("settings").optDouble("stopMoves"), 1e-9)
            compose.onNode(hasScrollAction()).performScrollToNode(hasText("72 h"))
            settle(500)
            compose.onAllNodesWithText("72 h").onFirst().performClick()
            assertTrue(waitFor(10_000) { call("settings").optJSONObject("auto")?.optDouble("watchPause") == 72.0 })
            compose.onNode(hasScrollAction()).performScrollToNode(hasText("Tight"))
            settle(500)
            compose.onAllNodesWithText("Tight").onFirst().performClick()
            assertTrue(waitFor(10_000) { call("settings").optJSONObject("auto")?.optDouble("watchStop") == 0.75 })
            settle(1500)
            compose.onNode(hasScrollAction()).performScrollToNode(hasText("no new trade for 72 hours", substring = true))
            settle(1000)
            compose.onAllNodesWithText("no new trade for 72 hours", substring = true).onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/44_odds_loss_control.png")
            call("setSettings", "auto" to mapOf("watchPause" to 48.0))
            runBlocking { Repo.loadSettings() }
            compose.onNode(hasScrollAction()).performScrollToKey("oddsWatchTitle")
            settle(1500)
            compose.onAllNodesWithText("Watched markets", substring = true, ignoreCase = true).onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/40_odds_trader_markets.png")
            // Stopping: no new trades, and its markets wind down; with nothing open it ends by itself.
            call("oddsWatchStop")
            assertTrue(waitFor(30_000) {
                call("oddsStatus").let { o ->
                    !o.optBoolean("taking") && o.optJSONArray("markets").objects().all { it.optBoolean("retiring") || it.optBoolean("open") }
                }
            })
        } finally {
            call("oddsStopNow")
            call("setSettings", "auto" to mapOf("watchStop" to 0.75, "watchPause" to 48.0))
            // Close what it opened, for the next tests.
            for (p in call("state").optJSONArray("positions").objects()) if (p.optString("symbol") in symbols && p.optString("symbol") != "BTCUSDT")
                call("close", "symbol" to p.optString("symbol"))
            com.candlewick.app.core.Session.put("oddsWatch.listMode", null)
            com.candlewick.app.core.Session.put("oddsWatch.list", null)
            com.candlewick.app.core.Session.put("oddsWatch.setup", null)
            com.candlewick.app.core.Session.put("odds.scroll.i", null)
            com.candlewick.app.core.Session.put("odds.scroll.o", null)
        }
    }

    @Test
    fun a37_setup_moves_with_the_odds_trader() {
        // Moving to a VPS of 0.9.1 or later: the Odds trader's on/off and state travel with the setup.
        assertEquals(true, call("oddsWatchStart", "watchList" to "BTCUSDT, ETHUSDT", "watchTf" to 5).optBoolean("ok"))
        try {
            val old = call("exportSetup", "odds" to false)  // an older server refuses its files
            assertEquals(true, old.optBoolean("oddsTrading"))
            assertTrue(old.getJSONObject("files").keys().asSequence().none { it.contains("/odds_") })
            assertEquals(false, call("oddsStatus").optBoolean("running"))
            // The move failed: trading carries on here as before.
            call("resumeTrading", "env" to old.optInt("env"), "auto" to false, "odds" to true)
            assertEquals(true, call("oddsStatus").optBoolean("running"))
            assertEquals(false, call("autoStatus").optBoolean("running"))
            val ex = call("exportSetup", "odds" to true)
            val names = ex.getJSONObject("files").keys().asSequence().toList()
            assertTrue(names.toString(), "data/candlewick/odds_keep_running.json" in names)
            assertTrue(names.toString(), "data/candlewick/odds_state_paper.json" in names)
            assertEquals(false, call("oddsStatus").optBoolean("running"))
            assertEquals(false, call("state").optJSONObject("odds")?.optBoolean("keepRunning"))
        } finally {
            call("oddsStopNow")
        }
    }

    @Test
    fun a38_risk_setup() {
        // One choice sets every risk setting from the balance; here the built-in rules decide (no AI key in tests).
        val before = call("settings")
        try {
            val r = call("setRiskSetup", "on" to true, "mode" to "aggressive", "useAi" to false)
            assertEquals(r.toString(), "aggressive", r.optString("mode"))
            assertTrue(waitFor(30_000) { call("riskSetup").optDouble("lastAt", 0.0) > 0 })
            val rs = call("riskSetup")
            assertEquals("rules", rs.optString("lastBy"))
            assertEquals(4, rs.getJSONArray("modes").length())
            assertTrue(rs.optString("lastReason"), rs.optString("lastReason").startsWith("Aggressive"))
            val equity = rs.optDouble("lastEquity")
            assertTrue(equity > 500 && equity < 50_000)  // a paper balance: the middle of the mode
            val s = call("settings")
            val limits = s.getJSONObject("limits")
            val auto = s.getJSONObject("auto")
            assertEquals(2.0, limits.optDouble("maxRiskPerTradePct"), 1e-9)
            assertEquals(20, limits.optInt("maxLeverage"))
            assertEquals(1.5, auto.optDouble("watchRiskPct"), 1e-9)
            assertEquals(5, auto.optInt("watchMaxTrades"))
            assertEquals(true, auto.optBoolean("capsOn"))
            assertEquals(true, s.getJSONObject("riskSetup").optBoolean("on"))
            runBlocking { Repo.loadSettings() }
            show(Tab.Auto)
            settle(2000)
            compose.onNode(hasScrollAction()).performScrollToKey("riskSetup")
            settle(2500)
            compose.onAllNodesWithText("Decide every risk setting for me").onFirst().assertExists()
            compose.onAllNodesWithText("Gambler").onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/42_risk_setup.png")
            // Another mode: set again at once.
            call("setRiskSetup", "mode" to "gambler")
            assertTrue(waitFor(30_000) {
                call("settings").getJSONObject("limits").optDouble("maxRiskPerTradePct") == 8.0
            })
            assertEquals("gambler", call("riskSetup").optString("mode"))
            assertEquals(50, call("settings").getJSONObject("limits").optInt("maxLeverage"))
            // The traders' own risk controls say who sets them.
            runBlocking { Repo.loadSettings() }
            com.candlewick.app.core.Session.put("oddsWatch.setup", true)
            show(Tab.Odds)
            settle(2000)
            compose.onNode(hasScrollAction()).performScrollToKey("oddsSetup")
            settle(1500)
            compose.onAllNodesWithText("set by the risk setup", substring = true).onFirst().assertExists()
            // Off: the settings stay as they are and are yours again.
            call("setRiskSetup", "on" to false)
            assertEquals(false, call("riskSetup").optBoolean("on"))
            assertEquals(8.0, call("settings").getJSONObject("limits").optDouble("maxRiskPerTradePct"), 1e-9)
        } finally {
            call("setRiskSetup", "on" to false, "mode" to "balanced")
            call("setSettings", "limits" to before.getJSONObject("limits").let { l ->
                mapOf("maxRiskPerTradePct" to l.optDouble("maxRiskPerTradePct"), "maxLeverage" to l.optInt("maxLeverage"),
                    "maxDailyLossPct" to l.optDouble("maxDailyLossPct"), "maxTradesPerDay" to l.optInt("maxTradesPerDay"),
                    "maxPositionUsdt" to l.optDouble("maxPositionUsdt"))
            })
            val a = before.getJSONObject("auto")
            call("setSettings", "auto" to listOf("sizing", "pairs", "maxTotalRiskPct", "maxSameSideRiskPct", "maxPositionPctEquity",
                "ddHalf", "ddQuarter", "ddStop", "capsOn", "watchRiskPct", "watchMaxTrades", "watchMaxLeverage", "watchCapsOn",
                "watchMaxTotalRisk", "watchMaxSideRisk", "watchDailyLoss").associateWith { a.opt(it) })
            com.candlewick.app.core.Session.put("oddsWatch.setup", null)
            runBlocking { Repo.loadSettings() }
        }
    }

    @Test
    fun a39_trade_opens_its_chart() {
        // A trade held by the Odds trader opens on the Odds chart, its timeframe, with who trades it.
        val list = "BTCUSDT, ETHUSDT, SOLUSDT, XRPUSDT, DOGEUSDT, BNBUSDT, ADAUSDT, AVAXUSDT, LINKUSDT, SUIUSDT"
        val symbols = list.split(", ")
        try {
            assertEquals(true, call("oddsWatchStart", "watchList" to list, "watchTf" to 5, "watchMaxTrades" to 3,
                "watchRiskPct" to 0.5).optBoolean("ok"))
            assertTrue(waitFor(300_000) {
                val o = call("oddsStatus")
                o.optBoolean("running") && o.optJSONArray("markets").objects().let { m -> m.size == symbols.size && m.all { !it.isNull("odds") } }
            })
            // A trade of its own when a call is open now; otherwise a position on one of its markets.
            waitFor(60_000) { call("oddsStatus").optJSONObject("status")?.optInt("open", 0)?.let { it > 0 } == true }
            val held = call("oddsStatus").optJSONArray("markets").objects().firstOrNull { it.optBoolean("open") }?.optString("symbol")
                ?: "ETHUSDT".also { sym ->
                    call("setSeries", "cat" to 1, "symbol" to sym, "tf" to 3)
                    assertTrue(waitFor(30_000) { runBlocking { Repo.refreshState() }; Repo.state.value.symbol == sym && Repo.state.value.last > 0 })
                    val last = Repo.state.value.last
                    val o = call("order", "symbol" to sym, "side" to "sell", "type" to "market", "usdt" to 500.0, "leverage" to 3,
                        "sl" to last * 1.02, "tp" to last * 0.99)
                    assertTrue(o.toString(), o.optBoolean("ok"))
                    assertTrue(waitFor(20_000) { call("orderResult", "ticket" to o.optLong("ticket")).optBoolean("done") })
                    val done = call("orderResult", "ticket" to o.optLong("ticket"))
                    assertTrue(done.toString(), done.optBoolean("ok"))
                }
            println("trade chart from the Trade tab: $held")
            assertTrue(waitFor(20_000) { runBlocking { Repo.refreshState() }; Repo.state.value.positions.any { it.symbol == held } })
            // The chart shows another market first.
            call("setSeries", "cat" to 1, "symbol" to symbols.first { it != held }, "tf" to 3)
            call("setChart", "type" to 0)
            com.candlewick.app.core.Session.put("trade.tab", null)  // the positions list
            show(Tab.Trade)
            settle(2500)
            compose.onNode(hasScrollAction()).performScrollToKey("p$held")
            settle(1000)
            compose.onNodeWithTag("position_$held").performClick()
            // The tap switches tabs on the main thread: wait with the screen running.
            assertTrue(waitUi(30_000) { Repo.chart.value?.let { it.symbol == held && it.strategy?.role == "Odds trader" } == true })
            settle(3000)
            assertEquals(ChartType.Odds, Repo.chart.value?.type)
            assertEquals("1h", Repo.chart.value?.tf)
            compose.onAllNodesWithText("ODDS TRADER").onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/43_trade_opens_its_chart.png")
            // A market no trader holds: just its chart.
            call("oddsStopNow")
            val plain = call("openTradeChart", "symbol" to held)
            assertEquals(plain.toString(), true, plain.optBoolean("ok"))
        } finally {
            call("oddsStopNow")
            call("closeTradeChart")
            for (p in call("state").optJSONArray("positions").objects()) if (p.optString("symbol") in symbols && p.optString("symbol") != "BTCUSDT")
                call("close", "symbol" to p.optString("symbol"))
            call("setChart", "type" to 0)
            call("setSeries", "cat" to 1, "symbol" to "BTCUSDT", "tf" to 5)
        }
    }

    @Test
    fun a40_gainers_trader() {
        // The test server's most traded markets: BTC and two lively coins (the others trade under 5M a day).
        val hotOnes = setOf("WIFUSDT", "ORDIUSDT")
        try {
            assertEquals(true, call("gainersScan", "gainersCount" to 30, "gainersList" to "").optBoolean("ok"))
            assertTrue(waitFor(300_000) { call("gainersStatus").optJSONObject("scan")?.let { it.has("finishedAt") && !it.optBoolean("busy") } == true })
            val rows = call("gainersStatus").getJSONObject("scan").optJSONArray("rows").objects()
            println("gainers scan: " + rows.joinToString(" | ") { "${it.optString("symbol")} up ${it.optDouble("up")} down ${it.optDouble("down")} " +
                "${it.optString("verdict")} ${it.optString("pattern")} ${it.optString("error")}" })
            assertEquals(setOf("BTCUSDT") + hotOnes, rows.map { it.optString("symbol") }.toSet())
            assertTrue(rows.zipWithNext().all { (x, y) -> x.optDouble("up") >= y.optDouble("up") })  // the likeliest first
            for (r in rows) {
                assertEquals("gainers", r.optString("kind"))
                assertEquals("1h", r.optString("tf"))
                assertTrue(r.optString("error"), r.optString("error").isEmpty())
            }
            val setups = rows.filter { it.optDouble("up") >= 0.15 }
            assertTrue("no setup in " + rows, setups.isNotEmpty())
            for (r in setups) {
                assertTrue(r.optString("symbol") in hotOnes)
                assertTrue(r.optBoolean("setup") && r.optString("verdict").startsWith("GAINER") && r.optString("pattern").isNotEmpty())
                assertTrue(r.optDouble("stop") < r.optDouble("price"))
            }
            assertTrue(rows.first { it.optString("symbol") == "BTCUSDT" }.optDouble("up") < 0.05)
            runBlocking { Repo.loadSettings() }
            show(Tab.Gainers)
            settle(3000)
            compose.onAllNodesWithText("Start the Gainers trader").onFirst().assertExists()
            compose.onAllNodesWithText("Gainers").onFirst().assertExists()  // its tab
            compose.onNode(hasScrollAction()).performScrollToKey("gScanRows")
            settle(1500)
            compose.onAllNodesWithText("+10% ", substring = true).onFirst().assertExists()
            compose.onAllNodesWithText("swings", substring = true).onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/45_gainers_scan.png")

            // The trader: it buys the setups of the latest close soon after it starts.
            assertEquals(true, call("gainersStart", "gainersCount" to 30, "gainersList" to "", "gainersMaxTrades" to 3,
                "gainersRiskPct" to 0.5).optBoolean("ok"))
            assertTrue(waitFor(300_000) {
                val o = call("gainersStatus")
                o.optBoolean("running") && o.optBoolean("taking") && o.optJSONArray("markets").objects().let { m -> m.size == 3 && m.all { !it.isNull("reading") } }
            })
            assertTrue(waitFor(60_000) { call("gainersStatus").optJSONObject("status")?.optInt("open", 0)?.let { it > 0 } == true })
            val g = call("gainersStatus")
            val st = g.getJSONObject("status")
            println("gainers trader: ${st.optInt("open")} open; " + st.optJSONArray("log").strings().take(10).joinToString(" | "))
            val held = g.optJSONArray("markets").objects().filter { it.optBoolean("open") }.map { it.optString("symbol") }
            assertTrue(held.isNotEmpty() && held.all { it in hotOnes })
            assertTrue(st.optInt("open") <= 3)
            assertEquals(false, call("autoStatus").optBoolean("running"))
            assertEquals(true, call("state").optJSONObject("gainers")?.optBoolean("running"))
            assertTrue(waitFor(20_000) { runBlocking { Repo.refreshState() }; Repo.state.value.positions.any { it.symbol == held.first() } })
            val pos = Repo.state.value.positions.first { it.symbol == held.first() }
            assertTrue(pos.toString(), pos.size > 0 && pos.sl > 0 && pos.sl < pos.entry && pos.tp == 0.0)
            assertTrue(Repo.state.value.gainersRunning)
            runBlocking { Repo.loadSettings() }
            compose.onNode(hasScrollAction()).performScrollToKey("gStatus")
            settle(3000)
            compose.onAllNodesWithText("RUNNING").onFirst().assertExists()
            compose.onAllNodesWithText("Stop taking trades").onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/46_gainers_trader.png")
            compose.onNode(hasScrollAction()).performScrollToKey("gWatchMarkets")
            settle(1500)
            compose.onAllNodesWithText("IN LONG").onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/47_gainers_markets.png")
            // What the history showed, honestly: the chances that came true and the losing years.
            compose.onNode(hasScrollAction()).performScrollToKey("gMeasured")
            settle(1000)
            compose.onAllNodesWithText("What the history showed").onFirst().performClick()
            settle(1500)
            compose.onAllNodesWithText("Radar said 20-30%").onFirst().assertExists()
            compose.onAllNodesWithText("2022").onFirst().assertExists()
            compose.onAllNodesWithText("not a promise", substring = true).onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/48_gainers_record.png")
            // Its settings: another line is kept by the engine and said not to be the tested one.
            compose.onNode(hasScrollAction()).performScrollToKey("gSetup")
            settle(1000)
            compose.onAllNodesWithText("How it trades").onFirst().performClick()
            settle(1500)
            compose.onNode(hasScrollAction()).performScrollToNode(hasTestTag("gainersChance"))
            settle(1000)
            compose.onAllNodesWithText("20%").onFirst().performClick()
            assertTrue(waitFor(10_000) { call("settings").optJSONObject("auto")?.optDouble("gainersMinChance") == 0.2 })
            assertEquals(0.2, call("gainersStatus").getJSONObject("settings").optDouble("minChance"), 1e-9)
            settle(2000)
            compose.onAllNodesWithText("differ from the tested ones", substring = true).onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/49_gainers_settings.png")
            call("setSettings", "auto" to mapOf("gainersMinChance" to 0.15))

            // Its trade opens on 1h candles with the Gainers radar under them.
            call("setSeries", "cat" to 1, "symbol" to "BTCUSDT", "tf" to 3)
            show(Tab.Chart)
            settle(2000)
            val tc = call("openTradeChart", "symbol" to held.first())
            assertEquals(tc.toString(), true, tc.optBoolean("ok"))
            assertTrue(call("settings").optJSONObject("chart")?.optJSONArray("indicators").objects().any { it.optString("id") == "gainers" })
            assertTrue(waitUi(30_000) { Repo.chart.value?.let { it.symbol == held.first() && it.strategy?.role == "Gainers trader" } == true })
            settle(4000)
            assertEquals("1h", Repo.chart.value?.tf)
            compose.onAllNodesWithText("GAINERS TRADER").onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/50_gainers_chart.png")
        } finally {
            call("gainersStopNow")
            call("closeTradeChart")
            for (i in call("settings").optJSONObject("chart")?.optJSONArray("indicators").objects())
                if (i.optString("id") == "gainers") call("removeIndicator", "uid" to i.optInt("uid"))
            call("setSettings", "auto" to mapOf("gainersMinChance" to 0.15))
            for (p in call("state").optJSONArray("positions").objects()) if (p.optString("symbol") in hotOnes)
                call("close", "symbol" to p.optString("symbol"))
            call("setChart", "type" to 0)
            call("setSeries", "cat" to 1, "symbol" to "BTCUSDT", "tf" to 5)
        }
    }

    @Test
    fun a41_echo_trader() {
        // The test server's coins trade 50M a day on daily bars, ADA 12M (under the 20M line). On $200 the smallest
        // order of BTC ($97), ETH ($36) and SOL ($21) is above 10% of the money, so those are skipped.
        val coarse = setOf("BTCUSDT", "ETHUSDT", "SOLUSDT")
        var held = emptyList<String>()
        try {
            // The trend book alone; the order-flow book beside it has its own test (a50).
            assertEquals(true, call("echoSettings", "echoFlow" to false).optBoolean("ok"))
            assertEquals(true, call("echoPreview", "echoBudget" to 200.0).optBoolean("ok"))
            assertTrue(waitFor(300_000) { call("echoStatus").optJSONObject("preview")?.let { it.has("finishedAt") && !it.optBoolean("busy") } == true })
            val pv = call("echoStatus").getJSONObject("preview")
            val picks = pv.optJSONArray("rows").objects()
            println("echo preview: universe ${pv.optInt("universe")} eligible ${pv.optInt("eligible")} gross ${pv.optDouble("gross")} " +
                "scale ${pv.optDouble("scale")} skipped ${pv.optJSONArray("skipped").strings()} error '${pv.optString("error")}' · " +
                picks.joinToString(" | ") { "${it.optString("symbol")} ${it.optDouble("weight")} ${it.optDouble("usdt")}" })
            assertTrue(pv.optString("error"), pv.optString("error").isEmpty())
            assertEquals(12, pv.optInt("universe"))
            // 11 coins pass the volume line; BTC, ETH and SOL are too coarse for $200 and left out.
            assertEquals(setOf("BTC", "ETH", "SOL"), pv.optJSONArray("skipped").strings().toSet())
            assertEquals(8, pv.optInt("eligible"))
            assertEquals(200.0, pv.optDouble("money"), 1e-6)
            assertTrue(picks.isNotEmpty() && picks.size <= 8)
            assertTrue(picks.none { it.optString("symbol") in coarse || it.optString("symbol") == "ADAUSDT" })
            assertTrue(pv.optDouble("gross") <= 3.0 + 1e-9)
            runBlocking { Repo.loadSettings() }
            show(Tab.Echo)
            settle(3000)
            compose.onAllNodesWithText("Start the Echo trader").onFirst().assertExists()
            compose.onAllNodesWithText("Echo").onFirst().assertExists()  // its tab
            compose.onNode(hasScrollAction()).performScrollToKey("ePreviewTitle")
            settle(1500)
            compose.onAllNodesWithText("nothing was traded", substring = true).onFirst().assertExists()
            compose.onAllNodesWithText("3 skipped", substring = true).onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/51_echo_picks.png")

            // The trader: it rebalances as it starts, with market orders on paper.
            assertEquals(true, call("echoStart", "echoBudget" to 200.0).optBoolean("ok"))
            assertTrue(waitFor(300_000) {
                val o = call("echoStatus")
                o.optBoolean("running") && (o.optJSONObject("status")?.optDouble("lastRebalance", 0.0) ?: 0.0) > 0 &&
                    o.optJSONArray("holdings").objects().any { it.optDouble("qty") != 0.0 }
            })
            val e = call("echoStatus")
            val st = e.getJSONObject("status")
            val hs = e.optJSONArray("holdings").objects().filter { it.optDouble("qty") != 0.0 }
            println("echo trader: value ${st.optDouble("value")} cash ${st.optDouble("cash")} fees ${st.optDouble("feesPaid")} · " +
                hs.joinToString(" | ") { "${it.optString("symbol")} ${it.optDouble("qty")} ${it.optDouble("usdt")} / ${it.optDouble("targetUsdt")}" } +
                " · " + st.optJSONArray("log").strings().take(12).joinToString(" | "))
            held = hs.map { it.optString("symbol") }
            assertTrue(held.none { it in coarse })
            assertTrue(held.size <= 8)
            assertEquals(200.0, st.optDouble("value"), 2.0)  // its money, less fees and the spread
            assertTrue(st.optDouble("feesPaid") > 0)
            assertEquals(200.0, st.optDouble("budget"), 1e-9)
            assertTrue(st.optDouble("nextRebalance") > System.currentTimeMillis() / 1000.0)
            assertEquals(true, call("state").optJSONObject("echo")?.optBoolean("running"))
            assertTrue(waitFor(20_000) { runBlocking { Repo.refreshState() }; Repo.state.value.echoRunning && Repo.state.value.positions.any { it.symbol == held.first() } })
            assertEquals(held.size, Repo.state.value.echoOpen)
            compose.onNode(hasScrollAction()).performScrollToKey("eStatus")
            settle(3000)
            compose.onAllNodesWithText("RUNNING").onFirst().assertExists()
            compose.onAllNodesWithText("Its money").onFirst().assertExists()
            compose.onAllNodesWithText("Stop and close its positions").onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/52_echo_trader.png")
            // Profit lock: off by default; "All" sets aside every profit above its 200 USDT budget from the next rebalance.
            assertEquals(0.0, e.getJSONObject("settings").optDouble("lockShare", -1.0), 1e-12)
            assertEquals(0.0, st.optDouble("locked", -1.0), 1e-12)
            assertEquals(st.optDouble("value"), st.optDouble("trading"), 1e-6)
            compose.onNode(hasScrollAction()).performScrollToKey("eLock")
            settle(1000)
            compose.onAllNodesWithText("Lock profit").onFirst().assertExists()
            compose.onNodeWithTag("echoLockAll").performClick()
            assertTrue(waitFor(20_000) { call("echoStatus").optJSONObject("settings")?.optDouble("lockShare") == 1.0 })
            val lk = call("echoStatus")
            assertEquals(200.0, lk.getJSONObject("status").optDouble("lockMark"), 1e-9)
            // The running trader takes new settings within a second, and logs them.
            assertTrue(waitFor(20_000) {
                call("echoStatus").optJSONObject("status")?.optJSONArray("log").strings().any {
                    it.contains("profit lock on: at each rebalance all of its trading money above 200.00 USDT is set aside")
                }
            })
            settle(2500)
            compose.onAllNodesWithText("All profit above its budget is set aside", substring = true).onFirst().assertExists()
            compose.onAllNodesWithText("Set aside").onFirst().assertExists()
            compose.onAllNodesWithText("New profit counts above \$200", substring = true).onFirst().assertExists()
            assertTrue(compose.onAllNodesWithText("Move it to the Funding wallet").fetchSemanticsNodes().isEmpty())  // not on Paper
            compose.onRoot().captureRoboImage("screens/56_echo_lock.png")
            compose.onNode(hasScrollAction()).performScrollToKey("eHoldings")
            settle(1500)
            compose.onAllNodesWithText(held.first()).onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/53_echo_positions.png")
            // What the replay showed, with the held-out years and the worst days.
            compose.onNode(hasScrollAction()).performScrollToKey("eMeasured")
            settle(1000)
            compose.onAllNodesWithText("What the replay showed").onFirst().performClick()
            settle(1500)
            compose.onAllNodesWithText("Held out while building (2025-2026)").onFirst().assertExists()
            compose.onAllNodesWithText("Making \$2 every day", substring = true).onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/54_echo_record.png")

            // A position opens on daily candles as the Echo trader's.
            val tc = call("openTradeChart", "symbol" to held.first())
            assertEquals(tc.toString(), true, tc.optBoolean("ok"))
            show(Tab.Chart)
            assertTrue(waitUi(30_000) { Repo.chart.value?.let { it.symbol == held.first() && it.strategy?.role == "Echo trader" } == true })
            settle(4000)
            println("echo chart tf: ${Repo.chart.value?.tf}")
            assertEquals("1D", Repo.chart.value?.tf)
            compose.onAllNodesWithText("ECHO TRADER").onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/55_echo_chart.png")

            // Stop and close: it closes what it holds, then stops by itself.
            assertEquals(true, call("echoStop").optBoolean("ok"))
            assertTrue(waitFor(120_000) {
                val o = call("echoStatus")
                !o.optBoolean("running") && o.optJSONArray("holdings").objects().none { it.optDouble("qty") != 0.0 }
            })
            assertTrue(waitFor(20_000) { call("state").optJSONArray("positions").objects().none { it.optString("symbol") in held } })
            assertEquals(false, call("state").optJSONObject("echo")?.optBoolean("keepRunning"))
        } finally {
            if (call("echoStatus").optBoolean("running")) {
                call("echoStop")
                waitFor(120_000) { !call("echoStatus").optBoolean("running") }
            }
            call("echoSettings", "echoLockShare" to 0.0, "echoFlow" to true)
            call("echoPause")
            call("closeTradeChart")
            for (p in call("state").optJSONArray("positions").objects()) if (p.optString("symbol") in held)
                call("close", "symbol" to p.optString("symbol"))
            call("setChart", "type" to 0)
            call("setSeries", "cat" to 1, "symbol" to "BTCUSDT", "tf" to 5)
        }
    }

    /** Asks the simulated exchange (tools/fake_bybit.py) for something a test needs. */
    private fun fake(what: String) = java.net.URL(System.getenv("CANDLEWICK_BYBIT_REST") + "/fake/" + what).readText()

    @Test
    fun a50_echo_order_flow() {
        // 28 more coins while this test runs: the order-flow book ranks 20 or more.
        assertEquals("40", fake("coins?n=28"))
        val today = java.time.LocalDate.now(java.time.ZoneOffset.UTC)
        var held = emptyList<String>()
        fun preview(): org.json.JSONObject {
            assertEquals(true, call("echoPreview", "echoBudget" to 200.0).optBoolean("ok"))
            assertTrue(waitFor(300_000) { call("echoStatus").optJSONObject("preview")?.let { it.has("finishedAt") && !it.optBoolean("busy") } == true })
            return call("echoStatus").getJSONObject("preview")
        }
        try {
            assertEquals(true, call("echoStatus").getJSONObject("settings").optBoolean("flow"))  // on by default
            // Binance refuses its candles, as in some countries: the volumes come from its archive, zip files, a day behind.
            fake("binance?status=451")
            val pv = preview()
            println("echo order flow preview: universe ${pv.optInt("universe")} eligible ${pv.optInt("eligible")} ranked ${pv.optInt("flowCoins")} " +
                "volumes to ${pv.optString("flowAsof")} note '${pv.optString("flowNote")}' error '${pv.optString("error")}' gross ${pv.optDouble("gross")} · " +
                pv.optJSONArray("rows").objects().take(6).joinToString(" | ") { "${it.optString("symbol")} ${it.optDouble("weight")} ${it.optString("why")}" })
            assertTrue(pv.optString("error"), pv.optString("error").isEmpty())
            assertEquals(40, pv.optInt("universe"))
            assertTrue(pv.optString("flowNote"), pv.optBoolean("flowUsed"))
            assertEquals(36, pv.optInt("flowCoins"))  // less ADA (too little volume) and BTC, ETH and SOL (too coarse for \$200)
            assertEquals(today.minusDays(2).toString(), pv.optString("flowAsof"))
            val rows = pv.optJSONArray("rows").objects()
            assertTrue("${rows.size} picks", rows.size in 14..30)  // 7 a side by order flow, up to 8 by trend, and those on their way out
            assertTrue(rows.all { it.optString("why").contains(" lead by ") })
            assertTrue(pv.optDouble("gross") <= 3.0 + 1e-9)
            runBlocking { Repo.loadSettings() }
            show(Tab.Echo)
            settle(3000)
            compose.onNode(hasScrollAction()).performScrollToKey("ePreviewTitle")
            settle(1500)
            compose.onAllNodesWithText("Order flow: 36 coins ranked on Binance's volumes to ${today.minusDays(2)}.").onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/57_echo_flow_picks.png")

            // Its candles answer again: the volumes are those of the day that just closed.
            fake("binance?status=200")
            assertEquals(true, call("echoStart", "echoBudget" to 200.0).optBoolean("ok"))
            assertTrue(waitFor(300_000) {
                val o = call("echoStatus")
                o.optBoolean("running") && (o.optJSONObject("status")?.optDouble("lastRebalance", 0.0) ?: 0.0) > 0 &&
                    o.optJSONArray("holdings").objects().any { it.optDouble("qty") != 0.0 }
            })
            val e = call("echoStatus")
            val st = e.getJSONObject("status")
            val hs = e.optJSONArray("holdings").objects().filter { it.optDouble("qty") != 0.0 }
            held = hs.map { it.optString("symbol") }
            println("echo order flow trader: ${st.optJSONArray("log").strings().take(12).joinToString(" | ")}")
            assertTrue(st.optString("flowNote"), st.optBoolean("flowUsed"))
            assertEquals(today.minusDays(1).toString(), st.optString("flowAsof"))
            assertTrue("${held.size} positions", held.size in 10..30)
            assertTrue(hs.all { it.optString("why").isNotEmpty() })
            assertEquals(200.0, st.optDouble("value"), 2.0)
            compose.onNode(hasScrollAction()).performScrollToKey("eFlow")
            settle(3000)
            compose.onNodeWithTag("echoFlow").assertExists()
            compose.onAllNodesWithText("Also trade order flow").onFirst().assertExists()
            compose.onAllNodesWithText("253% a year with a worst fall of 38%", substring = true).onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/58_echo_flow.png")
            compose.onNode(hasScrollAction()).performScrollToKey("eHoldings")
            settle(1500)
            compose.onAllNodesWithText(" lead by ", substring = true).onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/59_echo_flow_positions.png")
            compose.onNode(hasScrollAction()).performScrollToKey("eMeasured")
            settle(1000)
            compose.onAllNodesWithText("What the replay showed").onFirst().performClick()
            settle(1500)
            compose.onAllNodesWithText("  the trend book alone").onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/60_echo_flow_record.png")
            // The switch turns it off for the next rebalance.
            compose.onNode(hasScrollAction()).performScrollToKey("eFlow")
            settle(1000)
            compose.onNodeWithTag("echoFlowSwitch").performClick()
            assertTrue(waitFor(20_000) { call("echoStatus").optJSONObject("settings")?.optBoolean("flow", true) == false })
            assertTrue(waitFor(20_000) {
                call("echoStatus").optJSONObject("status")?.optJSONArray("log").strings().any { it.contains("order flow off: from the next rebalance") }
            })
            assertEquals(true, call("echoStop").optBoolean("ok"))
            assertTrue(waitFor(120_000) {
                val o = call("echoStatus")
                !o.optBoolean("running") && o.optJSONArray("holdings").objects().none { it.optDouble("qty") != 0.0 }
            })
        } finally {
            fake("binance?status=200")
            if (call("echoStatus").optBoolean("running")) {
                call("echoStop")
                waitFor(120_000) { !call("echoStatus").optBoolean("running") }
            }
            call("echoSettings", "echoFlow" to true)
            call("echoPause")
            for (p in call("state").optJSONArray("positions").objects()) if (p.optString("symbol") in held)
                call("close", "symbol" to p.optString("symbol"))
            fake("coins?n=0")
        }
    }

    @Test
    fun a42_forecast_chart() {
        // A clean picture, as for the Odds chart: earlier tests' indicators, lines and trades hidden until a44.
        setIndicatorsVisible(false)
        call("setSeries", "cat" to 1, "symbol" to "BTCUSDT", "tf" to 5)
        call("setChart", "type" to 15, "showPositions" to false, "showBacktestTrades" to false, "showFills" to false,
            "showAiTrades" to false, "showAiLevels" to false)
        runBlocking { Repo.loadSettings() }
        show(Tab.Chart)
        // It reads up to a year of bars (1500 to 6000) to warm up and keep its record.
        compose.waitUntil(120_000) { Repo.chart.value?.let { it.forecast?.ok == true && it.n >= 1500 && !it.loading } == true }
        settle(3000)
        val f = Repo.chart.value!!
        val fc = f.forecast!!
        assertEquals(ChartType.Forecast, f.type)
        // A line at least 4 bars ahead (8), from the last closed bar, inside its band.
        assertEquals(8, fc.ahead)
        assertEquals(4, fc.judge)
        assertEquals(8, fc.path.size)
        assertEquals(if (fc.forming) f.n - 2 else f.n - 1, fc.from)
        assertEquals(f.c(fc.from), fc.base, fc.base * 1e-9)
        for (k in 0 until 8) {
            assertTrue("step $k", fc.lo[k] < fc.path[k] && fc.path[k] < fc.hi[k])
            assertTrue(fc.chance[k] in 0.0..1.0)
        }
        // The band widens with the bars ahead.
        assertTrue(fc.hi[7] - fc.lo[7] > fc.hi[0] - fc.lo[0])
        assertEquals((fc.path[3] / fc.base - 1) * 100, fc.move, 0.006)
        if (fc.move != 0.0) assertEquals(fc.dir > 0, fc.move > 0)
        assertTrue(fc.strength in 0..2)
        // Every reading and group: never looking ahead, nothing before 250 bars of history.
        assertTrue((0 until 250).all { f.fcZ(it).isNaN() })
        assertTrue(f.fcZ(fc.from).isFinite())
        assertEquals(fc.z4, f.fcZ(fc.from), 2e-3)
        assertTrue((0 until f.n).all { f.fcPhase(it) in 0..4 })
        assertTrue((0 until f.n).any { f.fcPhase(it) != 0 })
        assertEquals(7, fc.groups.size)
        assertTrue(fc.top.isNotEmpty() && fc.top.size <= 6)
        // Market structure: swings labelled against the one before, breaks of a swing after it.
        assertTrue(fc.swings.isNotEmpty() && fc.breaks.isNotEmpty())
        assertTrue(fc.swings.all { it.label in 0..4 && it.bar < f.n })
        assertTrue(fc.swings.filter { it.label != 0 }.all { if (it.high) it.label in 1..2 else it.label in 3..4 })
        assertTrue(fc.breaks.all { it.from < it.bar && it.bar < f.n && (it.dir == 1 || it.dir == -1) })
        assertTrue(fc.events.all { it.kind in 1..6 && it.bar < f.n })
        // Its record here: each forecast 4 bars ahead against what came.
        assertTrue(fc.recN > 1000 && fc.recHits in 0..fc.recN && fc.recInBand in 0..fc.recN && fc.recStrongHits <= fc.recStrongN)
        assertTrue(fc.verdict.isNotEmpty())
        println("forecast: ${fc.word} move ${fc.move} z4 ${fc.z4} phase ${fc.phaseName} trend ${fc.trend}; record ${fc.recHits}/${fc.recN} " +
            "band ${fc.recInBand} strong ${fc.recStrongHits}/${fc.recStrongN}; ${fc.swings.size} swings ${fc.breaks.size} breaks " +
            "${fc.events.size} events; ${fc.verdict}")
        compose.onAllNodesWithText("2024-26: right 50.5-52%", substring = true).onFirst().assertExists()
        compose.onRoot().captureRoboImage("screens/38_forecast_chart.png")
        compose.onAllNodesWithText("How it works").onFirst().performClick()
        settle(2500)
        compose.onAllNodesWithText("HOW IT WEIGHS THEM").onFirst().assertExists()
        compose.onAllNodesWithText("TESTED BEFORE IT WAS BUILT").onFirst().assertExists()
        compose.onAllNodesWithText("close to a coin toss", substring = true).onFirst().assertExists()
        captureScreenRoboImage("screens/39_forecast_explained.png")
    }

    @Test
    fun a43_forecast_event() {
        val f = Repo.chart.value
        val fc = f?.forecast
        assumeTrue("no Forecast chart", f != null && fc != null && f.type == ChartType.Forecast)
        assumeTrue("no Wyckoff event on the Forecast chart", fc!!.events.isNotEmpty())
        // Open the chart at its last event, as if scrolled back to it.
        val viewOffset = com.candlewick.app.ui.chart.viewKey(f!!) + ".offset"
        val e = fc.events.last()
        if (f.n - 1 - e.bar > 40) com.candlewick.app.core.Session.put(viewOffset, (e.bar + 20 - (f.n - 1)).toFloat())
        val pick = androidx.compose.runtime.mutableStateOf<Pair<Double, Boolean>?>(null)
        compose.setContent {
            CandlewickTheme {
                androidx.compose.runtime.CompositionLocalProvider(androidx.compose.material3.LocalContentColor provides
                    com.candlewick.app.ui.theme.Palette.Text) {
                    com.candlewick.app.ui.chart.ChartScreen(Repo.state.value, {}, {}, {}, {}, {}, pick = pick)
                }
            }
        }
        settle(3000)
        fun tags() = com.candlewick.app.ui.chart.ChartTaps.last?.list.orEmpty().filter { it.second is com.candlewick.app.core.FcEvent }
        if (tags().isEmpty()) compose.onRoot().captureRoboImage("screens/40_forecast_event.png")  // makes sure it has drawn
        val all = tags()
        val target = all.lastOrNull { (at, g) -> all.none { (b, h) -> h != g && (b - at).getDistance() < 70f } } ?: all.lastOrNull()
        assertNotNull("the Forecast chart drew no event to tap", target)
        compose.onNodeWithTag("chart").performTouchInput { click(target!!.first) }
        settle(1500)
        val tapped = target!!.second as com.candlewick.app.core.FcEvent
        assertEquals(f.t(tapped.bar) to tapped.bull, pick.value)
        compose.onAllNodesWithText("about a fifth of the forecast", substring = true).onFirst().assertExists()
        compose.onRoot().captureRoboImage("screens/40_forecast_event.png")
        com.candlewick.app.core.Session.put(viewOffset, null)
    }

    @Test
    fun a44_forecast_auto_trade() {
        assumeTrue("no Forecast chart", Repo.chart.value?.forecast != null)
        // Auto-trade this chart: its strong calls backtested on this market with the Lab's checks, no AI involved.
        compose.setContent { CandlewickTheme { AiTradeSheet(-1, Repo.state.value, beforeTrading = { it() }, onOpenAuto = {}) {} } }
        settle(1000)
        try {
            assertTrue(waitFor(300_000) { call("aiTrade").let { !it.optBoolean("busy") && (it.has("result") || it.optString("error").isNotEmpty()) } })
            val j = call("aiTrade")
            assertEquals("Forecast", j.optString("chart"))
            assertEquals("", j.optString("error"))
            assertEquals("Forecast strong calls (out after 4 bars)", j.optJSONObject("result")?.optString("name"))
            println("forecast auto-trade: ${j.optJSONObject("result")?.optString("verdict")}")
            settle(3000)
            compose.onAllNodesWithText("Auto-trade the Forecast chart").onFirst().assertExists()
            compose.onAllNodesWithText("treat a good backtest here with care", substring = true).onFirst().assertExists()
            captureScreenRoboImage("screens/41_forecast_auto_trade.png")
        } finally {
            // Back to ordinary candles, with everything shown, for the next run.
            call("setChart", "type" to 0, "showPositions" to true, "showBacktestTrades" to true, "showFills" to true,
                "showAiTrades" to true, "showAiLevels" to true)
            setIndicatorsVisible(true)
        }
    }

    @Test
    fun a45_fibonacci_and_mtf_levels() {
        // The two level indicators on 1h candles (MTF reads 4h and 1D): the nearest zone each side as shaded steps.
        setIndicatorsVisible(false)
        call("setSeries", "cat" to 1, "symbol" to "BTCUSDT", "tf" to 5)
        call("setChart", "type" to 0, "showPositions" to false, "showBacktestTrades" to false, "showFills" to false,
            "showAiTrades" to false, "showAiLevels" to false)
        val added = mutableListOf<Int>()
        try {
            show(Tab.Chart)
            for ((id, label, shot) in listOf(Triple("fibcluster", "Fib clusters 4, 0.25, 3", "57_fib_clusters"),
                                             Triple("mtfsr", "MTF S/R 3, 0.25, 8", "58_mtf_levels"))) {
                for (uid in added) call("removeIndicator", "uid" to uid)
                added.clear()
                val r = call("addIndicator", "id" to id)
                assertTrue(r.toString(), r.optBoolean("ok"))
                val uid = r.optInt("uid")
                added += uid
                runBlocking { Repo.loadSettings() }
                assertTrue(waitUi(60_000) { Repo.chart.value?.let { f -> !f.loading && f.tf == "1h" && f.lines.count { it.uid == uid } == 4 } == true })
                settle(3000)
                val f = Repo.chart.value!!
                val mine = f.lines.filter { it.uid == uid }
                assertEquals(listOf("Resistance top", "Resistance bottom", "Support top", "Support bottom"), mine.map { it.name })
                assertTrue(mine.all { it.draw == 3 && it.overlay && it.label == label })
                // Two shaded zones, each between its own pair of lines.
                val idx = mine.map { f.lines.indexOf(it) }
                assertEquals(listOf(idx[0] to idx[1], idx[2] to idx[3]), f.bands.filter { it.a in idx }.map { it.a to it.b })
                // Support under each close, resistance over it, wherever there is one.
                var sup = 0
                var res = 0
                for (i in 0 until f.n) {
                    val st = f.line(mine[2], i); val rb = f.line(mine[1], i)
                    if (!st.isNaN()) { assertTrue(st < f.c(i)); assertTrue(f.line(mine[3], i) <= st); sup++ }
                    if (!rb.isNaN()) { assertTrue(rb > f.c(i)); assertTrue(f.line(mine[0], i) >= rb); res++ }
                }
                assertTrue("$id: support on $sup and resistance on $res of ${f.n} bars", sup > f.n / 10 && res > f.n / 10)
                println("$id on ${f.n} 1h bars: support on $sup of them, resistance on $res")
                compose.onRoot().captureRoboImage("screens/$shot.png")
            }
            // The Lab backtests the four new strategies with the others.
            call("labStart", "bars" to 3000, "rounds" to 0)
            assertTrue(waitFor(300_000) { call("lab").let { !it.optBoolean("busy") && it.optBoolean("has") } })
            val lab = call("lab").optJSONObject("result")!!
            assertEquals("", lab.optString("error"))
            assertEquals(131, lab.optInt("library"))
            println("lab with the level, pattern, Turtle and Elliott strategies: " + lab.optJSONArray("entries").objects()
                .filter { it.optString("name").startsWith("Fibonacci") || it.optString("name").startsWith("MTF") ||
                    it.optString("name").contains("EMA 200 trend (swing") || it.optString("name").startsWith("Turtle") ||
                    it.optString("name").startsWith("Elliott") }
                .joinToString { "${it.optString("name")}: ${it.optJSONObject("all")}" })
        } finally {
            for (uid in added) call("removeIndicator", "uid" to uid)
            call("setChart", "type" to 0, "showPositions" to true, "showBacktestTrades" to true, "showFills" to true,
                "showAiTrades" to true, "showAiLevels" to true)
            setIndicatorsVisible(true)
            call("setSeries", "cat" to 1, "symbol" to "BTCUSDT", "tf" to 5)
            runBlocking { Repo.loadSettings() }
        }
    }

    @Test
    fun a47_chart_patterns() {
        // Chart patterns on 4h candles: each pattern's swings and the lines it broke out of, named where it broke out.
        // Zoomed out to 200 bars, so several patterns are on screen.
        val view = "view.BTCUSDT|4h|0|0"
        com.candlewick.app.core.Session.put("$view.count", 200f)
        com.candlewick.app.core.Session.put("$view.offset", null)
        setIndicatorsVisible(false)
        call("setSeries", "cat" to 1, "symbol" to "BTCUSDT", "tf" to 7)
        call("setChart", "type" to 0, "showPositions" to false, "showBacktestTrades" to false, "showFills" to false,
            "showAiTrades" to false, "showAiLevels" to false)
        var uid = -1
        try {
            show(Tab.Chart)
            val r = call("addIndicator", "id" to "patterns")
            assertTrue(r.toString(), r.optBoolean("ok"))
            uid = r.optInt("uid")
            runBlocking { Repo.loadSettings() }
            assertTrue(waitUi(60_000) { Repo.chart.value?.let { f -> !f.loading && f.tf == "4h" && f.paths.any { it.uid == uid } } == true })
            settle(3000)
            val f = Repo.chart.value!!
            // Strategies read its lines; the chart draws the patterns instead.
            assertTrue(f.lines.none { it.uid == uid })
            val g = f.paths.single { it.uid == uid }
            assertTrue(g.label, g.label.startsWith("Patterns 5"))
            assertTrue(g.items.all { p -> p.bars.size == p.prices.size && p.bars.all { it in 0 until f.n } })
            val names = listOf("Falling wedge", "Rising wedge", "Ascending triangle", "Descending triangle", "Symmetrical triangle",
                "Double bottom", "Double top", "Inverse head and shoulders", "Head and shoulders", "Bull flag", "Bear flag")
            val named = g.items.filter { it.text.isNotEmpty() }
            assertTrue("${named.size} patterns", named.size >= 5)
            assertTrue(named.all { it.text.removeSuffix(" (waiting)") in names })
            // Each one: its swings dashed, and one named line where it broke out (green up, red down) or waits (blue).
            assertEquals(named.size, g.items.count { it.dashed })
            println("patterns on ${f.n} 4h bars: " + named.groupingBy { it.text }.eachCount())
            compose.onRoot().captureRoboImage("screens/60_chart_patterns.png")
        } finally {
            if (uid >= 0) call("removeIndicator", "uid" to uid)
            com.candlewick.app.core.Session.put("$view.count", null)
            call("setChart", "type" to 0, "showPositions" to true, "showBacktestTrades" to true, "showFills" to true,
                "showAiTrades" to true, "showAiLevels" to true)
            setIndicatorsVisible(true)
            call("setSeries", "cat" to 1, "symbol" to "BTCUSDT", "tf" to 5)
            runBlocking { Repo.loadSettings() }
        }
    }

    @Test
    fun a48_turtle_and_elliott() {
        // Turtle channels and Elliott wave counts on 4h candles: the entry channel (green / red), the exit channel (thin),
        // and each count's waves numbered 1-5 and A-B-C, named at its end.
        val view = "view.BTCUSDT|4h|0|0"
        com.candlewick.app.core.Session.put("$view.count", 200f)
        com.candlewick.app.core.Session.put("$view.offset", null)
        setIndicatorsVisible(false)
        call("setSeries", "cat" to 1, "symbol" to "BTCUSDT", "tf" to 7)
        call("setChart", "type" to 0, "showPositions" to false, "showBacktestTrades" to false, "showFills" to false,
            "showAiTrades" to false, "showAiLevels" to false)
        val added = mutableListOf<Int>()
        try {
            show(Tab.Chart)
            for (id in listOf("turtle", "elliott")) {
                val r = call("addIndicator", "id" to id)
                assertTrue(r.toString(), r.optBoolean("ok"))
                added += r.optInt("uid")
            }
            val (turtle, elliott) = added
            runBlocking { Repo.loadSettings() }
            assertTrue(waitUi(60_000) { Repo.chart.value?.let { f -> !f.loading && f.tf == "4h" && f.paths.any { it.uid == elliott } } == true })
            settle(3000)
            val f = Repo.chart.value!!
            // The Turtle channels are drawn as lines; their signals stay hidden for strategies.
            val tl = f.lines.filter { it.uid == turtle }.map { it.name }
            assertEquals(listOf("Entry high", "Entry low", "Exit high", "Exit low"), tl)
            assertTrue(f.lines.none { it.uid == elliott })
            val g = f.paths.single { it.uid == elliott }
            assertTrue(g.label, g.label.startsWith("Elliott 5"))
            assertTrue(g.items.isNotEmpty())
            assertTrue(g.items.all { p -> p.labels.size == p.bars.size && p.bars.all { it in 0 until f.n } })
            assertTrue(g.items.all { p -> p.labels.drop(1).all { it in listOf("1", "2", "3", "4", "5", "A", "B", "C") } })
            println("Elliott counts on ${f.n} 4h bars: " + g.items.groupingBy { it.text }.eachCount())
            compose.onRoot().captureRoboImage("screens/61_turtle_elliott.png")
        } finally {
            for (uid in added) call("removeIndicator", "uid" to uid)
            com.candlewick.app.core.Session.put("$view.count", null)
            call("setChart", "type" to 0, "showPositions" to true, "showBacktestTrades" to true, "showFills" to true,
                "showAiTrades" to true, "showAiLevels" to true)
            setIndicatorsVisible(true)
            call("setSeries", "cat" to 1, "symbol" to "BTCUSDT", "tf" to 5)
            runBlocking { Repo.loadSettings() }
        }
    }

    @Test
    fun a51_chart_methods() {
        // The seven indicators of the twelve-methods study on 4h candles, one or two at a time: what each draws, and nothing
        // of what it keeps for strategies.
        val view = "view.BTCUSDT|4h|0|0"
        com.candlewick.app.core.Session.put("$view.offset", null)
        setIndicatorsVisible(false)
        call("setSeries", "cat" to 1, "symbol" to "BTCUSDT", "tf" to 7)
        call("setChart", "type" to 0, "showPositions" to false, "showBacktestTrades" to false, "showFills" to false,
            "showAiTrades" to false, "showAiLevels" to false)
        val drawn = mapOf("profile" to listOf("Value area high", "Point of control", "Value area low"), "vsa" to listOf("Pressure"),
            "hilo" to listOf("HiLo"), "pnf" to listOf("Column top", "Column bottom"), "bricks" to listOf("High of 20 bricks", "Low of 20 bricks"),
            "pitchfork" to emptyList(), "structure" to listOf("Swing high", "Swing low"))
        val label = mapOf("profile" to "Profile 0", "vsa" to "VSA 1.5, 10", "hilo" to "HiLo 20", "pnf" to "P&F 0.5", "bricks" to "Renko 1",
            "pitchfork" to "Pitchfork 12, 1", "structure" to "SMC 10")
        val added = mutableMapOf<String, Int>()
        try {
            for ((ids, bars, shot) in listOf(Triple(listOf("structure"), 120f, "63_smart_money"), Triple(listOf("profile", "vsa"), 200f, "64_market_profile"),
                                             Triple(listOf("pitchfork"), 260f, "65_pitchfork"), Triple(listOf("pnf", "hilo"), 160f, "66_point_and_figure"),
                                             Triple(listOf("bricks"), 200f, "67_renko"))) {
                show(Tab.Trade)
                for (uid in added.values) call("removeIndicator", "uid" to uid)
                added.clear()
                com.candlewick.app.core.Session.put("$view.count", bars)
                for (id in ids) {
                    val r = call("addIndicator", "id" to id)
                    assertTrue(r.toString(), r.optBoolean("ok"))
                    added[id] = r.optInt("uid")
                }
                runBlocking { Repo.loadSettings() }
                show(Tab.Chart)  // opens at this many bars
                assertTrue(waitUi(60_000) { Repo.chart.value?.let { f -> !f.loading && f.tf == "4h" &&
                    added.values.all { uid -> f.lines.any { it.uid == uid } || f.paths.any { it.uid == uid } } } == true })
                settle(3000)
                val f = Repo.chart.value!!
                for ((id, uid) in added) {
                    val mine = f.lines.filter { it.uid == uid }
                    assertEquals(id, drawn[id], mine.map { it.name })
                    assertTrue(id, mine.all { it.label == label[id] && it.overlay == (id != "vsa") })
                    val paths = f.paths.filter { it.uid == uid }
                    assertEquals(id, if (id == "pitchfork" || id == "structure") 1 else 0, paths.size)
                    for (g in paths) {
                        assertEquals(label[id], g.label)
                        assertTrue(g.items.size >= 4 && g.items.all { p -> p.bars.size == p.prices.size && p.bars.all { it in 0 until f.n } })
                    }
                    var on = 0
                    for (i in 0 until f.n) {
                        val v = mine.map { f.line(it, i) }
                        if (v.isEmpty() || v.any { it.isNaN() }) continue
                        on++
                        when (id) {
                            "profile" -> assertTrue(v[0] >= v[1] && v[1] >= v[2] && v[0] > v[2])
                            "vsa" -> assertTrue(v[0] in -1.0..1.0)
                            "pnf", "bricks" -> assertTrue(v[0] > v[1])
                        }
                    }
                    if (mine.isNotEmpty()) assertTrue("$id on $on of ${f.n} bars", on > f.n / 2)
                    println("$id on ${f.n} 4h bars: lines on $on of them, " + paths.flatMap { it.items }.groupingBy { it.text }.eachCount())
                }
                if ("structure" in added) {
                    val g = f.paths.single { it.uid == added["structure"] }
                    // A break is level, and named; a change of character is solid, a break of structure dashed.
                    assertTrue(g.items.all { it.text in listOf("BOS", "CHoCH") && it.prices[0] == it.prices[1] && it.dashed == (it.text == "BOS") })
                    assertEquals(setOf("BOS", "CHoCH"), g.items.map { it.text }.toSet())
                }
                compose.onRoot().captureRoboImage("screens/$shot.png")
            }
        } finally {
            for (uid in added.values) call("removeIndicator", "uid" to uid)
            com.candlewick.app.core.Session.put("$view.count", null)
            call("setChart", "type" to 0, "showPositions" to true, "showBacktestTrades" to true, "showFills" to true,
                "showAiTrades" to true, "showAiLevels" to true)
            setIndicatorsVisible(true)
            call("setSeries", "cat" to 1, "symbol" to "BTCUSDT", "tf" to 5)
            runBlocking { Repo.loadSettings() }
        }
    }

    @Test
    fun a46_level_indicator_settings() {
        // The list opens an indicator's whole description, with how it did; an older VPS says why they are missing.
        val version = mutableStateOf("0.16.0")
        compose.setContent {
            CandlewickTheme { IndicatorSheet(Repo.settings.value?.optJSONObject("chart"), remote = true, serverVersion = version.value) {} }
        }
        settle(2000)
        compose.onNode(hasScrollAction()).performScrollToKey("serverNeedsUpdate")
        settle(800)
        compose.onNodeWithTag("serverNeedsUpdate").assertExists()
        compose.onAllNodesWithText(com.candlewick.app.core.ServerVersion.UPDATE_COMMAND, substring = true).onFirst().assertExists()
        val methods = "arket profile, Gann HiLo, volume spread analysis, point and figure, Renko, pitchfork and smart-money structure " +
            "(server 0.21.0) need a newer VPS server; yours runs "
        compose.onAllNodesWithText("Fibonacci clusters and MTF support / resistance (server 0.17.0), chart patterns (server 0.18.0), " +
            "Turtle channels and Elliott waves (server 0.19.0) and m${methods}0.16.0", substring = true).onFirst().assertExists()
        // A 0.17.0 server has the levels but not the patterns.
        version.value = "0.17.0"
        settle(1500)
        compose.onAllNodesWithText("Chart patterns (server 0.18.0), Turtle channels and Elliott waves (server 0.19.0) and m${methods}0.17.0",
            substring = true).onFirst().assertExists()
        version.value = "0.18.0"
        settle(1500)
        compose.onAllNodesWithText("Turtle channels and Elliott waves (server 0.19.0) and m${methods}0.18.0", substring = true)
            .onFirst().assertExists()
        version.value = "0.20.0"
        settle(1500)
        compose.onAllNodesWithText("M${methods}0.20.0", substring = true).onFirst().assertExists()
        version.value = "0.21.0"
        settle(1500)
        assertTrue(compose.onAllNodesWithTag("serverNeedsUpdate").fetchSemanticsNodes().isEmpty())
        compose.onNode(hasScrollAction()).performScrollToKey("deffibcluster")
        settle(1000)
        compose.onNodeWithTag("about_fibcluster").performClick()
        settle(1500)
        compose.onAllNodesWithText("Less").onFirst().assertExists()
        compose.onAllNodesWithText("The levels themselves added nothing", substring = true).onFirst().assertExists()
        captureScreenRoboImage("screens/59_fib_about.png")
    }

    @Test
    fun a36_paper_order_from_the_chart() {
        // On Paper, Buy on the chart opens the ticket; the order fills and the sheet closes, or says why not.
        call("env", "env" to com.candlewick.app.core.TradeEnv.Paper.ordinal)
        runBlocking { Repo.refreshState() }
        assumeTrue("not on paper", Repo.state.value.env == com.candlewick.app.core.TradeEnv.Paper)
        val sym = Repo.state.value.symbol
        val before = Repo.state.value.positions.firstOrNull { it.symbol == sym }?.size ?: 0.0
        com.candlewick.app.core.Session.put("order.usdt", "500")
        com.candlewick.app.core.Session.put("order.useTp", false)
        com.candlewick.app.core.Session.put("order.useSl", true)
        com.candlewick.app.core.Session.put("order.slPct", 2.0)
        show(Tab.Chart)
        compose.waitUntil(30_000) { (Repo.chart.value?.n ?: 0) > 0 }
        settle(1500)
        compose.onAllNodesWithText("Buy / Long").onFirst().performClick()
        settle(1500)
        compose.onAllNodesWithText("Buy / Long 500 USDT").onFirst().performClick()
        // The ticket waits for the fill, then closes.
        compose.waitUntil(20_000) { compose.onAllNodesWithText("Buy / Long 500 USDT").fetchSemanticsNodes().isEmpty() }
        assertTrue(compose.onAllNodesWithText("Not placed", substring = true).fetchSemanticsNodes().isEmpty())
        assertTrue("no paper position after Buy", waitFor(20_000) {
            runBlocking { Repo.refreshState() }
            (Repo.state.value.positions.firstOrNull { it.symbol == sym }?.size ?: 0.0) > before + 1e-12
        })
        settle(1500)
        // A refused order keeps the ticket open and says why: far more than the paper account holds.
        com.candlewick.app.core.Session.put("order.usdt", "100000000")
        settle(3000)
        compose.onAllNodesWithText("Buy / Long").onFirst().performClick()
        compose.waitUntil(10_000) { compose.onAllNodesWithText("Buy / Long 100000000 USDT").fetchSemanticsNodes().isNotEmpty() }
        compose.onAllNodesWithText("Buy / Long 100000000 USDT").onFirst().performClick()
        compose.waitUntil(20_000) { compose.onAllNodesWithText("Not placed", substring = true).fetchSemanticsNodes().isNotEmpty() }
        compose.onAllNodesWithText("insufficient margin", substring = true).onFirst().assertExists()
        captureScreenRoboImage("screens/41_order_refused.png")
        com.candlewick.app.core.Session.put("order.usdt", null)
        com.candlewick.app.core.Session.put("open.order", null)
    }

    @Test
    fun a29_balance_help() {
        // Buy or Sell with no money to trade with: the ticket says why and offers the fix.
        val s = Repo.state.value
        val empty = s.copy(account = s.account.copy(valid = true, equity = 0.0, available = 0.0, wallet = 0.0))
        compose.setContent { CandlewickTheme { com.candlewick.app.ui.trade.OrderSheet(empty, OrderPreset(true)) {} } }
        settle(2000)
        compose.onAllNodesWithText("Your paper account is empty").onFirst().assertExists()
        captureScreenRoboImage("screens/32_balance_help.png")
    }

    /** Full screen in landscape: no tabs, the chart edge to edge with a slim bar; Back leaves it. */
    @Test
    @Config(sdk = [35], qualifiers = "w900dp-h411dp-land-xhdpi")
    fun a24_full_screen_landscape() {
        com.candlewick.app.core.Session.put("chart.full", true)
        com.candlewick.app.core.Session.put("chart.fullLandscape", true)
        call("setChart", "type" to 12)
        runBlocking { Repo.loadSettings() }
        var activity: androidx.activity.ComponentActivity? = null
        try {
            compose.setContent {
                activity = androidx.compose.ui.platform.LocalContext.current as? androidx.activity.ComponentActivity
                CandlewickTheme { AppRoot(initialTab = Tab.Chart) }
            }
            compose.waitUntil(90_000) { Repo.chart.value?.let { it.tide != null && it.n >= 2500 } == true }
            settle(3000)
            assertTrue("tabs are hidden in full screen", compose.onAllNodesWithText("Markets").fetchSemanticsNodes().isEmpty())
            assertEquals(android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE, activity!!.requestedOrientation)
            compose.onRoot().captureRoboImage("screens/26_full_screen_landscape.png")
            compose.runOnUiThread { activity!!.onBackPressedDispatcher.onBackPressed() }
            settle(1500)
            assertTrue("Back leaves full screen", compose.onAllNodesWithText("Markets").fetchSemanticsNodes().isNotEmpty())
            assertEquals(android.content.pm.ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED, activity!!.requestedOrientation)
            assertEquals(false, com.candlewick.app.core.Session.get("chart.full", true))
        } finally {
            com.candlewick.app.core.Session.put("chart.full", false)
        }
    }

    /** Full screen kept upright: the bar folds into two rows. */
    @Test
    fun a25_full_screen_portrait() {
        com.candlewick.app.core.Session.put("chart.full", true)
        com.candlewick.app.core.Session.put("chart.fullLandscape", false)
        try {
            compose.setContent { CandlewickTheme { AppRoot(initialTab = Tab.Chart) } }
            compose.waitUntil(90_000) { Repo.chart.value?.let { it.tide != null && it.n >= 2500 } == true }
            settle(3000)
            compose.onAllNodesWithText("Buy").onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/27_full_screen_portrait.png")
        } finally {
            com.candlewick.app.core.Session.put("chart.full", false)
            com.candlewick.app.core.Session.put("chart.fullLandscape", true)
            call("setChart", "type" to 0)  // back to ordinary candles for the next run
        }
    }

    /**
     * VPS mode against the real server (-PcwServer=<path to candlewick-server>): the pairing code,
     * the key pin, the token, the chart as changes, alerts, and the app's screens drawn from the
     * server's engine instead of its own.
     */
    @Test
    fun a21_vps_mode() {
        val bin = System.getProperty("cwServer").orEmpty()
        assumeTrue("no candlewick-server to test with (-PcwServer=...)", bin.isNotEmpty() && java.io.File(bin).canExecute())
        val data = java.nio.file.Files.createTempDirectory("cw_server").toFile()
        val port = java.net.ServerSocket(0).use { it.localPort }
        val market = System.getenv("CANDLEWICK_BYBIT_REST") ?: "http://127.0.0.1:8099"
        fun server(vararg args: String) = ProcessBuilder(bin, *args).apply {
            environment()["CANDLEWICK_BYBIT_REST"] = market
            environment()["CANDLEWICK_BYBIT_WS"] = market.replaceFirst("http", "ws") + "/v5/public/"
            redirectErrorStream(true)
        }
        val proc = server("run", "--data", data.path, "--port", "$port").redirectOutput(java.io.File(data, "server.out")).start()
        try {
            assertTrue("server did not start", waitFor(20_000) { java.io.File(data, "server.json").length() > 0 })
            val pair = server("pair", "--data", data.path, "--address", "127.0.0.1", "--port", "$port").start()
            val printed = pair.inputStream.bufferedReader().readText()
            pair.waitFor()
            val cfg = VpsConfig.parse(printed)
            assertNotNull("no pairing code in: $printed", cfg)
            cfg!!
            assertEquals("127.0.0.1", cfg.host)

            // Only the paired key and token get in.
            val (good, err) = runBlocking { VpsSetup.check(cfg) }
            assertNotNull(err, good)
            assertEquals(com.candlewick.app.core.ServerVersion.app, good!!.version)  // server and app ship together
            val wrongPin = runBlocking { VpsSetup.check(cfg.copy(pin = "A".repeat(43))) }
            assertEquals(PinnedTrust.MISMATCH, wrongPin.second)
            val wrongToken = runBlocking { VpsSetup.check(cfg.copy(token = "B".repeat(43))) }
            assertTrue(wrongToken.second, wrongToken.second.contains("access token"))

            // The chart as changes rebuilds the server's frames exactly.
            val c = RemoteClient(cfg)
            assertTrue(waitFor(30_000) {
                SyncCodec.parse(c.get("/v1/sync?s=&c=0&chart=1&e=-1&wait=0").body).count > 1000
            })
            var r = SyncCodec.parse(c.get("/v1/sync?s=&c=0&chart=1&e=-1&wait=0").body)
            var frame = SyncCodec.chart(r, null)!!
            var version = r.meta.getLong("chartVersion")
            var deltas = 0
            var compared = 0
            val until = System.currentTimeMillis() + 60_000
            while ((deltas < 4 || compared < 2) && System.currentTimeMillis() < until) {
                r = SyncCodec.parse(c.get("/v1/sync?s=x&c=$version&chart=1&e=-1&wait=10").body)
                if (r.kind == 0) continue
                if (r.kind == 2) {
                    assertEquals(version, r.base)
                    deltas++
                }
                frame = SyncCodec.chart(r, frame)!!
                version = r.meta.getLong("chartVersion")
                val whole = SyncCodec.parse(c.get("/v1/sync?s=x&c=0&chart=1&e=-1&wait=0").body)
                if (whole.meta.getLong("chartVersion") == version) {
                    val w = SyncCodec.chart(whole, null)!!
                    assertEquals(w.size, frame.size)
                    for (i in w.indices) assertEquals("value $i", w[i].toRawBits(), frame[i].toRawBits())
                    compared++
                }
            }
            println("vps: $deltas chart changes, $compared compared with whole frames")
            assertTrue("no chart changes came (deltas=$deltas, compared=$compared)", deltas >= 4 && compared >= 2)

            // Alerts: starting the Auto Trader on the server shows up in the alert feed.
            val seq0 = org.json.JSONObject(String(c.get("/v1/events?since=-1&wait=0").body)).getLong("seq")
            assertTrue(c.post("/v1/call", """{"op":"autoStart"}""", "test-start-1").ok)
            val ev = org.json.JSONObject(String(c.get("/v1/events?since=$seq0&wait=15").body))
            val items = RemoteLink.items(ev)
            assertTrue("no alert in $ev", items.any { it.text.contains("Auto Trader started") })
            assertTrue(ServerSummary.parse(ev.optJSONObject("summary")).autoRunning)
            // The server has the Odds trader of its own.
            val remoteAuto = c.post("/v1/call", """{"op":"settings"}""", "test-settings-1").json().optJSONObject("auto")
            assertEquals(3, remoteAuto?.optInt("watchMaxTrades"))
            val remoteOdds = c.post("/v1/call", """{"op":"oddsStatus"}""", "test-odds-1").json()
            assertEquals(false, remoteOdds.optBoolean("running", true))
            // The same request id runs once: a retry gets the first answer back.
            val stop1 = c.post("/v1/call", """{"op":"autoStop"}""", "test-stop-1").json()
            val stop2 = c.post("/v1/call", """{"op":"autoStop"}""", "test-stop-1").json()
            assertEquals(stop1.toString(), stop2.toString())

            // The Odds trader running on the server: the phone's notification line says so.
            assertTrue(c.post("/v1/call", """{"op":"oddsWatchStart","watchList":"BTCUSDT, ETHUSDT","watchTf":5}""", "test-odds-2")
                .json().optBoolean("ok"))
            val sum = ServerSummary.parse(org.json.JSONObject(String(c.get("/v1/events?since=-1&wait=0").body)).optJSONObject("summary"))
            assertTrue(sum.oddsRunning && sum.trading)
            assertTrue(sum.line(), sum.line().startsWith("Odds trader on PAPER"))
            // A phone's setup is not pushed over a server whose Odds trader trades, unless the phone says so.
            val keep = org.json.JSONObject().put("env", 0).put("since", 1.0).toString()
            val files = org.json.JSONObject().put("data/candlewick/odds_keep_running.json", keep)
            assertEquals(409, c.post("/v1/import", org.json.JSONObject().put("files", files).toString()).status)
            // Replacing it: the server restarts with the phone's files, and the Odds trader carries on there.
            assertTrue(c.post("/v1/import", org.json.JSONObject().put("files", files).put("replace", true).toString(), timeoutSec = 60).ok)
            assertTrue("the server did not come back", waitFor(60_000) {
                runCatching { c.post("/v1/call", """{"op":"oddsStatus"}""", "test-odds-${System.nanoTime()}").json().optBoolean("running") }
                    .getOrDefault(false)
            })
            c.post("/v1/call", """{"op":"oddsStopNow"}""", "test-odds-3")

            // The app itself, drawn from the server.
            Repo.useServerForTest(cfg)
            Repo.foreground = true
            val page = androidx.compose.runtime.mutableIntStateOf(0)
            compose.setContent {
                CandlewickTheme {
                    if (page.intValue == 0) AppRoot(initialTab = Tab.Chart)
                    else SettingsScreen(Repo.state.collectAsState().value) {}
                }
            }
            compose.waitUntil(60_000) { RemoteLink.status.value.connected && (Repo.chart.value?.n ?: 0) > 0 && Repo.state.value.last > 0 }
            settle(3000)
            compose.onRoot().captureRoboImage("screens/21_vps_chart.png")
            page.intValue = 1
            settle(3000)
            compose.onRoot().captureRoboImage("screens/22_vps_settings.png")
        } finally {
            Repo.useServerForTest(null)
            Repo.foreground = false
            proc.destroy()
            proc.waitFor()
            data.deleteRecursively()
        }
    }
}
