package com.candlewick.app

import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.mutableStateOf
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.onFirst
import androidx.compose.ui.test.onRoot
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.click
import androidx.compose.ui.test.onNodeWithText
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

    // Leaves the chart as the app starts it, for the tests that follow.
    private fun resetChart() {
        call("setChart", "type" to 0, "showPositions" to true, "showBacktestTrades" to true, "showFills" to true,
            "showAiTrades" to true, "showAiLevels" to true)
        setIndicatorsVisible(true)
        call("setSeries", "cat" to 1, "symbol" to "BTCUSDT", "tf" to 5)
        runBlocking { Repo.loadSettings() }
    }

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
    fun a10_ask_ai() {
        // The test server also answers as a simulated OpenAI-compatible AI.
        val market = System.getenv("CANDLEWICK_BYBIT_REST") ?: "http://127.0.0.1:8099"
        call("setSettings", "ai" to mapOf("name" to "Claude", "baseUrl" to "$market/v1", "model" to "simulated"))
        call("setAiKey", "key" to "test")
        call("aiAsk", "question" to "Is this a good place to go long?")
        assertTrue(waitFor(60_000) { call("analyses").let { !it.optBoolean("busy") && (it.optJSONArray("analyses")?.length() ?: 0) > 0 } })
        runBlocking { Repo.refreshState(); Repo.loadSettings() }
        compose.setContent { CandlewickTheme { AiSheet(Repo.state.value, onOpenSettings = {}) {} } }
        settle(3000)
        compose.onAllNodesWithText("Suggest strategy").assertCountEquals(0)
        captureScreenRoboImage("screens/10_ask_ai.png")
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
        // What a previous run of the app left behind: the Trade tab with its open orders.
        val saved = com.candlewick.app.core.Session
        saved.put("tab", "Trade")
        saved.put("trade.tab", "Orders")
        val run = androidx.compose.runtime.mutableIntStateOf(0)
        compose.setContent { CandlewickTheme { androidx.compose.runtime.key(run.intValue) { AppRoot() } } }
        settle(2500)
        compose.onAllNodesWithText("Limit orders waiting to fill show here.").onFirst().assertExists()
        compose.onRoot().captureRoboImage("screens/17_remembered.png")
        // Updated from a version whose Lab tab was open: that tab is gone, so the chart opens.
        saved.put("tab", "Lab")
        saved.put("trade.tab", null)
        run.intValue = 1
        settle(2500)
        compose.onAllNodesWithText("Buy / Long").onFirst().assertExists()
        saved.put("tab", null)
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
    fun a20_pulse_done() {
        call("setChart", "type" to 0)  // back to ordinary candles for the next run
        assertTrue(call("settings").getJSONObject("chart").optInt("type") == 0)
    }

    @Test
    fun a13_settings_background() {
        compose.setContent { CandlewickTheme { SettingsScreen(Repo.state.value) {} } }
        settle(2500)
        compose.onNode(hasScrollAction()).performScrollToNode(hasText("Background trading"))
        settle(1500)
        compose.onRoot().captureRoboImage("screens/13_settings_background.png")
        // The alarm, to know it when it rings; and why it cannot, when Android does not let it.
        compose.onNode(hasScrollAction()).performScrollToNode(hasTestTag("hearAlarm"))
        settle(500)
        compose.onNodeWithTag("hearAlarm").performClick()
        settle(1000)
        compose.onAllNodesWithText("Android keeps Candlewick from ringing", substring = true).assertCountEquals(1)
        val app = androidx.test.core.app.ApplicationProvider.getApplicationContext<android.app.Application>()
        org.robolectric.Shadows.shadowOf(app).grantPermissions(android.Manifest.permission.POST_NOTIFICATIONS)
        compose.onNodeWithTag("hearAlarm").performClick()
        settle(1000)
        compose.onAllNodesWithText("Android keeps Candlewick from ringing", substring = true).assertCountEquals(0)
        val nm = app.getSystemService(android.app.NotificationManager::class.java)
        assertEquals(1, org.robolectric.Shadows.shadowOf(nm).allNotifications.count { it.channelId == "alerts_alarm" })
        nm.cancelAll()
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
        resetChart()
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

    /** The line at the top says what is true of the VPS: from 0.6.1 to 0.25.0 one that was online and up to date was called offline. */
    @Test
    fun a30_vps_line_says_how_the_vps_is() {
        val app = com.candlewick.app.core.ServerVersion.app
        fun status(connected: Boolean, version: String = app, error: String = "", checked: Boolean = true) =
            RemoteLink.inject(RemoteLink.Status(connected = connected, checked = checked, version = version, error = error))
        fun says(text: String) {
            settle(300)
            compose.onAllNodesWithText(text, substring = true).assertCountEquals(1)
            for (other in listOf("Connecting to your VPS", "Running on your VPS", "tap to update it", "VPS offline"))
                if (!text.startsWith(other) && other !in text) compose.onAllNodesWithText(other, substring = true).assertCountEquals(0)
        }
        try {
            status(connected = false, checked = false)
            compose.setContent { CandlewickTheme { com.candlewick.app.ui.settings.VpsStrip {} } }
            says("Connecting to your VPS")
            status(connected = true)
            says("Running on your VPS")
            status(connected = true, version = "0.5.0")
            says("Your VPS runs 0.5.0, this app $app: tap to update it")
            status(connected = false, error = "Cannot reach it")
            says("VPS offline: Cannot reach it")
            status(connected = false)
            says("VPS offline: no answer")
        } finally {
            RemoteLink.inject(RemoteLink.Status())
        }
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
        resetChart()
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
    fun a39_trade_opens_its_chart() {
        // A position of your own opens on its chart, with no strategy on it.
        val held = "SUIUSDT"
        try {
            assertTrue(waitFor(40_000) {
                call("order", "symbol" to held, "side" to "sell", "usdt" to 300.0).optBoolean("ok") &&
                    waitFor(3_000) { runBlocking { Repo.refreshState() }; Repo.state.value.positions.any { it.symbol == held } }
            })
            call("setSeries", "cat" to 1, "symbol" to "BTCUSDT", "tf" to 3)
            call("setChart", "type" to 0)
            com.candlewick.app.core.Session.put("trade.tab", null)  // the positions list
            show(Tab.Trade)
            settle(2500)
            compose.onNode(hasScrollAction()).performScrollToKey("p$held")
            settle(1000)
            compose.onNodeWithTag("position_$held").performClick()
            // The tap switches tabs on the main thread: wait with the screen running.
            assertTrue(waitUi(30_000) { Repo.chart.value?.symbol == held })
            settle(3000)
            assertEquals(null, Repo.chart.value?.strategy)
            compose.onRoot().captureRoboImage("screens/43_trade_opens_its_chart.png")
        } finally {
            call("close", "symbol" to held)
            call("setSeries", "cat" to 1, "symbol" to "BTCUSDT", "tf" to 5)
        }
    }

    @Test
    fun a41_strategy() {
        var held = emptyList<String>()
        call("strategySettings", "budget" to 2000.0, "targetVol" to 0.4, "lockShare" to 0.0, "shortGuard" to false, "learned" to true, "hedgeGuard" to true,
            "stopAt" to 0.4, "stakeOut" to true)
        try {
            // Four tabs, one strategy.
            assertEquals(listOf("Markets", "Chart", "Trade", "Strategy"), Tab.entries.map { it.label })
            assertEquals(true, call("strategyPreview", "budget" to 2000.0).optBoolean("ok"))
            assertTrue(waitFor(120_000) { call("strategyStatus").optJSONObject("preview")?.let { it.has("finishedAt") && !it.optBoolean("busy") } == true })
            val pv = call("strategyStatus").getJSONObject("preview")
            val picks = pv.optJSONArray("rows").objects()
            println("strategy preview: universe ${pv.optInt("universe")} eligible ${pv.optInt("eligible")} gross ${pv.optDouble("gross")} " +
                "skipped ${pv.optJSONArray("skipped").strings()} error '${pv.optString("error")}' · " +
                picks.joinToString(" | ") { "${it.optString("symbol")} ${it.optDouble("weight")}" })
            assertEquals("", pv.optString("error"))
            assertTrue(picks.isNotEmpty())
            assertTrue(picks.any { it.optDouble("weight") > 0 } && picks.any { it.optDouble("weight") < 0 })
            assertTrue(pv.optDouble("gross") <= 5.0 + 1e-9)
            show(Tab.Strategy)
            settle(3000)
            compose.onAllNodesWithText("Start the strategy").onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/50_strategy.png")
            compose.onNode(hasScrollAction()).performScrollToKey("previewTitle")
            settle(1500)
            compose.onAllNodesWithText("nothing was traded", substring = true).onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/51_strategy_picks.png")
            // Risk: the level chosen is what it sizes to.
            compose.onNode(hasScrollAction()).performScrollToKey("risk")
            settle(1000)
            compose.onNodeWithTag("riskLow").performClick()
            assertTrue(waitFor(20_000) { call("strategyStatus").getJSONObject("settings").optDouble("targetVol") == 0.2 })
            settle(2500)
            compose.onAllNodesWithText("13.8% a month on average, worst month -0.4%", substring = true).onFirst().assertExists()
            // More than its normal risk is asked first, with what it can cost.
            compose.onNodeWithTag("riskMax").performClick()
            settle(1000)
            assertEquals(0.2, call("strategyStatus").getJSONObject("settings").optDouble("targetVol"), 0.0)
            compose.onAllNodesWithText("up to 10x its money. In the backtest it made 72.1% a month on average, but lost 21% in one day, and at its worst since 2021 " +
                "was 28% below its high. Live can be worse.", substring = true).onFirst().assertExists()
            compose.onNodeWithText("Use Max").performClick()
            assertTrue(waitFor(20_000) { call("strategyStatus").getJSONObject("settings").let { it.optDouble("targetVol") == 0.8 && it.optInt("leverage") == 20 } })
            settle(2500)
            compose.onRoot().captureRoboImage("screens/56_strategy_risk.png")
            // The level above it: more is asked first, the emergency stop included.
            compose.onNodeWithTag("riskExtreme").performClick()
            settle(1000)
            compose.onAllNodesWithText("Half again the risk of Max, still at most 10x its money. In the backtest it made 99.8% a month on average, but lost 21% in one day, " +
                "and at its worst since 2021 was 40% below its high. Live can be worse.").onFirst().assertExists()
            captureScreenRoboImage("screens/72_strategy_extreme.png")
            assertEquals(0.8, call("strategyStatus").getJSONObject("settings").optDouble("targetVol"), 0.0)
            compose.onNodeWithText("Use Extreme").performClick()
            assertTrue(waitFor(20_000) { call("strategyStatus").getJSONObject("settings").let { it.optDouble("targetVol") == 1.2 && it.optInt("leverage") == 20 } })
            settle(2500)
            compose.onAllNodesWithText("99.8% a month on average, worst month -4%, worst day -21%", substring = true).onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/73_strategy_risk_extreme.png")
            // Its own months are the backtest shown; small accounts at this level are named.
            compose.onNode(hasScrollAction()).performScrollToKey("measured")
            settle(1000)
            compose.onAllNodesWithText("Extreme risk, Jan 2025 - Nov 2026, after costs · 99.8% a month on average, 47% in the last six · worst month -4%").onFirst().assertExists()
            compose.onAllNodesWithText("What the backtest showed").onFirst().performClick()
            settle(1500)
            compose.onAllNodesWithText("Deepest fall since 2021").onFirst().assertExists()
            compose.onAllNodesWithText("With Bybit's own order costs").onFirst().assertExists()
            compose.onAllNodesWithText("93% a month · 2026 65%").onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/74_strategy_backtest_extreme.png")
            compose.onAllNodesWithText("What the backtest showed").onFirst().performClick()
            // A server that does not know it is not given it.
            val pair = VpsConfig.parse("candlewick://pair?host=127.0.0.1&port=9&token=${"A".repeat(42)}w&pin=${"b".repeat(42)}Q")!!
            assertTrue(runBlocking { VpsSetup.moveToServer(pair, false, "0.28.0") }.contains("Update it to 0.29.0"))
            // It is the learned engine's alone: without it Max is the most, and it stays there when the engine is back.
            for (on in listOf(false, true)) {
                compose.onNode(hasScrollAction()).performScrollToKey("learned")
                settle(1000)
                compose.onNodeWithTag("learnedSwitch").performClick()
                assertTrue(waitFor(20_000) { call("strategyStatus").getJSONObject("settings").let { it.optBoolean("learned", !on) == on && it.optDouble("targetVol") == 0.8 } })
                compose.onNode(hasScrollAction()).performScrollToKey("risk")
                settle(2500)
                compose.onAllNodesWithTag("riskExtreme").assertCountEquals(if (on) 1 else 0)
                compose.onAllNodesWithText("${if (on) "72.1" else "10.2"}% a month on average", substring = true).onFirst().assertExists()
            }
            compose.onNodeWithTag("riskNormal").performClick()
            assertTrue(waitFor(20_000) { call("strategyStatus").getJSONObject("settings").let { it.optDouble("targetVol") == 0.4 && it.optInt("leverage") == 10 } })

            // The safeguards: both on from the start.
            compose.onNode(hasScrollAction()).performScrollToKey("safety")
            settle(1000)
            compose.onAllNodesWithText("In a crash Bybit may close winning shorts by force", substring = true).onFirst().assertExists()
            compose.onNodeWithTag("hedgeSwitch").performClick()
            assertTrue(waitFor(20_000) { !call("strategyStatus").getJSONObject("settings").optBoolean("hedgeGuard", true) })
            settle(2500)
            compose.onNodeWithTag("hedgeSwitch").performClick()
            assertTrue(waitFor(20_000) { call("strategyStatus").getJSONObject("settings").optBoolean("hedgeGuard") })
            compose.onNodeWithTag("stopOff").performClick()
            assertTrue(waitFor(20_000) { call("strategyStatus").getJSONObject("settings").optDouble("stopAt") == 0.0 })
            settle(2500)
            compose.onAllNodesWithText("Off: it trades on, whatever it loses.").onFirst().assertExists()
            compose.onNodeWithTag("stop50").performClick()
            assertTrue(waitFor(20_000) { call("strategyStatus").getJSONObject("settings").optDouble("stopAt") == 0.5 })
            compose.onNodeWithTag("stop40").performClick()
            assertTrue(waitFor(20_000) { call("strategyStatus").getJSONObject("settings").optDouble("stopAt") == 0.4 })
            settle(2500)
            compose.onRoot().captureRoboImage("screens/65_strategy_safety.png")

            // The learned engine: on from the start, and the short guard is the daily book's. Without the engine the backtest shown is that book's.
            compose.onNode(hasScrollAction()).performScrollToKey("learned")
            settle(1000)
            compose.onAllNodesWithText("28.9% a month on average with it, 5.4% without", substring = true).onFirst().assertExists()
            compose.onAllNodesWithText("It learned from prices up to 22 Dec 2026 and learns on", substring = true).onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/63_strategy_learned.png")
            compose.onAllNodesWithTag("guardSwitch").assertCountEquals(0)
            compose.onNodeWithTag("learnedSwitch").performClick()
            assertTrue(waitFor(20_000) { !call("strategyStatus").getJSONObject("settings").optBoolean("learned", true) })
            compose.onNode(hasScrollAction()).performScrollToKey("risk")
            settle(2500)
            compose.onAllNodesWithText("5.4% a month on average, worst month -22%", substring = true).onFirst().assertExists()
            compose.onNode(hasScrollAction()).performScrollToKey("header")
            settle(1000)
            compose.onAllNodesWithText("Rebalanced once a day at 01:00 UTC", substring = true).onFirst().assertExists()

            // Its short guard: off until it is switched on, and the backtest shown is then the one with it.
            compose.onNode(hasScrollAction()).performScrollToKey("guard")
            settle(1000)
            assertEquals(false, call("strategyStatus").getJSONObject("settings").optBoolean("shortGuard"))
            compose.onNodeWithTag("guardSwitch").performClick()
            assertTrue(waitFor(20_000) { call("strategyStatus").getJSONObject("settings").optBoolean("shortGuard") })
            compose.onAllNodesWithText("worst month -8% instead of -22%", substring = true).onFirst().assertExists()
            compose.onNode(hasScrollAction()).performScrollToKey("risk")
            settle(2500)
            compose.onAllNodesWithText("6.4% a month on average, worst month -8%", substring = true).onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/62_strategy_risk_guard.png")
            compose.onNode(hasScrollAction()).performScrollToKey("measured")
            settle(1000)
            compose.onAllNodesWithText("What the backtest showed").onFirst().performClick()
            settle(1500)
            compose.onAllNodesWithText("Without guard").onFirst().assertExists()
            compose.onAllNodesWithText("With guard").onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/59_strategy_guard.png")
            compose.onAllNodesWithText("What the backtest showed").onFirst().performClick()
            compose.onNode(hasScrollAction()).performScrollToKey("learned")
            settle(1000)
            compose.onNodeWithTag("learnedSwitch").performClick()
            assertTrue(waitFor(20_000) { call("strategyStatus").getJSONObject("settings").optBoolean("learned") })
            compose.onNode(hasScrollAction()).performScrollToKey("header")
            settle(2500)
            compose.onAllNodesWithText("Rebalanced every hour", substring = true).onFirst().assertExists()

            // Started from the screen: asked once, then it rebalances on paper, with limit orders first.
            compose.onNode(hasScrollAction()).performScrollToKey("status")
            settle(1000)
            compose.onNodeWithTag("strategyStart").performClick()
            settle(1000)
            compose.onAllNodesWithText("Start the strategy?").onFirst().assertExists()
            compose.onAllNodesWithText("which have no stops. If its money stays 40% below its high, everything is closed. At Normal risk it lost 11% on its worst day in " +
                "the backtest, and at its worst since 2021 was 15% below its high; it can lose more than that.", substring = true).onFirst().assertExists()
            compose.onAllNodesWithText("now, then every hour", substring = true).onFirst().assertExists()
            captureScreenRoboImage("screens/57_strategy_start.png")
            compose.onAllNodesWithText("Start").onFirst().performClick()
            assertTrue(waitUi(120_000) {
                val o = call("strategyStatus")
                o.optBoolean("running") && (o.optJSONObject("status")?.optDouble("lastRebalance", 0.0) ?: 0.0) > 0 &&
                    o.optJSONArray("holdings").objects().any { it.optDouble("qty") != 0.0 }
            })
            val e = call("strategyStatus")
            val st = e.getJSONObject("status")
            val hs = e.optJSONArray("holdings").objects().filter { it.optDouble("qty") != 0.0 }
            println("strategy: value ${st.optDouble("value")} fees ${st.optDouble("feesPaid")} · " +
                hs.joinToString(" | ") { "${it.optString("symbol")} ${it.optDouble("usdt")} / ${it.optDouble("targetUsdt")}" })
            held = hs.map { it.optString("symbol") }
            assertEquals(2000.0, st.optDouble("value"), 20.0)  // its money, less fees and the spread
            assertTrue(st.optDouble("feesPaid") > 0)
            assertTrue(st.optDouble("nextRebalance").let { it > System.currentTimeMillis() / 1000.0 && it < System.currentTimeMillis() / 1000.0 + 3_665 })
            assertTrue(waitUi(20_000) { runBlocking { Repo.refreshState() }; Repo.state.value.strategyRunning && Repo.state.value.strategyOpen == held.size })
            assertTrue(Repo.state.value.trading)
            compose.onNode(hasScrollAction()).performScrollToKey("header")
            settle(3000)
            compose.onAllNodesWithText("RUNNING").onFirst().assertExists()
            compose.onAllNodesWithText("Stop and close its positions").onFirst().assertExists()
            compose.onAllNodesWithText("This month").onFirst().assertExists()
            compose.onAllNodesWithText("Month by month").onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/52_strategy_running.png")
            // Where the emergency stop acts: 40% below its high, which is its budget still.
            compose.onNode(hasScrollAction()).performScrollToKey("safety")
            settle(2500)
            assertEquals(1200.0, st.optDouble("stopLine"), 1.0)
            compose.onAllNodesWithText("Acts at \$1,2", substring = true).onFirst().assertExists()
            // What its orders cost so far, next to the backtest's.
            compose.onNode(hasScrollAction()).performScrollToKey("costs")
            settle(1000)
            compose.onAllNodesWithText("What its orders cost").onFirst().assertExists()
            compose.onAllNodesWithText("5.4¢").onFirst().assertExists()
            compose.onAllNodesWithText("than the backtest counted. In Bybit's own trades", substring = true).onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/68_strategy_costs.png")
            // The stake goes out once its trading money has doubled.
            compose.onNode(hasScrollAction()).performScrollToKey("stake")
            settle(1000)
            compose.onAllNodesWithText("Goes out at \$4,000; it trades with \$", substring = true).onFirst().assertExists()
            compose.onAllNodesWithText("what you put in is set aside and is never traded again", substring = true).onFirst().assertExists()
            compose.onNodeWithTag("stakeSwitch").performClick()
            assertTrue(waitFor(20_000) { !call("strategyStatus").getJSONObject("settings").optBoolean("stakeOut", true) })
            settle(2500)
            compose.onAllNodesWithText("Off: what you put in stays at risk.").onFirst().assertExists()
            compose.onNodeWithTag("stakeSwitch").performClick()
            assertTrue(waitFor(20_000) { call("strategyStatus").getJSONObject("settings").optBoolean("stakeOut") })
            // Profit lock.
            compose.onNode(hasScrollAction()).performScrollToKey("lock")
            settle(1000)
            compose.onNodeWithTag("lockAll").performClick()
            assertTrue(waitFor(20_000) { call("strategyStatus").optJSONObject("settings")?.optDouble("lockShare") == 1.0 })
            settle(2500)
            compose.onAllNodesWithText("profit above its budget is set aside", substring = true).onFirst().assertExists()
            compose.onAllNodesWithText("Move it to the Funding wallet").assertCountEquals(0)  // not on Paper
            compose.onNode(hasScrollAction()).performScrollToKey("holdings")
            settle(1500)
            compose.onAllNodesWithText(held.first()).onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/53_strategy_positions.png")
            compose.onNode(hasScrollAction()).performScrollToKey("measured")
            settle(1000)
            compose.onAllNodesWithText("What the backtest showed").onFirst().performClick()
            settle(1500)
            compose.onAllNodesWithText("Not a promise", substring = true).onFirst().assertExists()
            compose.onAllNodesWithText("it is the best of some twenty ideas tried", substring = true).onFirst().assertExists()
            compose.onAllNodesWithText("27% a month · 2026 20%").onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/54_strategy_backtest.png")
            compose.onAllNodesWithText("a year", substring = true).assertCountEquals(0)

            // One of its positions opens on daily candles, with what it aims for.
            assertEquals(true, call("openTradeChart", "symbol" to held.first()).optBoolean("ok"))
            show(Tab.Chart)
            assertTrue(waitUi(30_000) { Repo.chart.value?.let { it.symbol == held.first() && it.strategy?.role == "Strategy" } == true })
            settle(4000)
            assertEquals("1D", Repo.chart.value?.tf)
            compose.onAllNodesWithText("STRATEGY").onFirst().assertExists()
            compose.onRoot().captureRoboImage("screens/55_strategy_chart.png")

            // Moving to a VPS and back: it stops here, its files travel, and a failed move resumes it.
            val ex = call("exportSetup")
            val names = ex.getJSONObject("files").keys().asSequence().toList()
            assertTrue(names.toString(), "data/candlewick/flow_keep_running.json" in names && "data/candlewick/flow_state_paper.json" in names)
            assertEquals(false, call("strategyStatus").optBoolean("running"))
            call("resumeTrading", "env" to ex.optInt("env"), "strategy" to true)
            assertEquals(true, call("strategyStatus").optBoolean("running"))

            // The notification's Stop: it stops, and its positions stay open.
            runBlocking { Repo.pauseTrading() }
            assertEquals(false, call("strategyStatus").optBoolean("running"))
            assertTrue(call("exportSetup").getJSONObject("files").keys().asSequence().none { it.endsWith("keep_running.json") })
            assertEquals(held.size, call("strategyStatus").optJSONArray("holdings").objects().count { it.optDouble("qty") != 0.0 })

            // Stop and close: nothing is left.
            assertEquals(true, call("strategyStop").optBoolean("ok"))
            assertTrue(waitFor(60_000) {
                val o = call("strategyStatus")
                !o.optBoolean("running") && o.optJSONArray("holdings").objects().none { it.optDouble("qty") != 0.0 }
            })
            assertTrue(waitFor(20_000) { call("state").optJSONArray("positions").objects().none { it.optString("symbol") in held } })
        } finally {
            call("strategyStop")
            waitFor(60_000) { !call("strategyStatus").optBoolean("running") }
            call("strategySettings", "lockShare" to 0.0, "shortGuard" to false, "learned" to true)
            call("closeTradeChart")
            call("setChart", "type" to 0)
            call("setSeries", "cat" to 1, "symbol" to "BTCUSDT", "tf" to 5)
        }
    }

    @Test
    fun a51_starts_again_after_the_phone_restarts() {
        // The file the engine keeps while the strategy is on is what starts the app again.
        val context = androidx.test.core.app.ApplicationProvider.getApplicationContext<android.content.Context>()
        val dir = java.io.File(context.filesDir, "data/candlewick").apply { mkdirs() }
        dir.listFiles().orEmpty().filter { it.name.endsWith("keep_running.json") }.forEach { it.delete() }
        val background = com.candlewick.app.core.Background
        assertTrue(!background.wanted(context))
        val on = java.io.File(dir, "flow_keep_running.json").apply { writeText("{}") }
        assertTrue(background.wanted(context))
        on.delete()
        assertTrue(!background.wanted(context))
    }

    @Test
    fun a50_left_by_the_old_strategies() {
        // After the update: what the removed strategies left open is listed, and a tap closes it once confirmed.
        val s = Repo.state.value.copy(oldPositions = listOf(com.candlewick.app.core.OldPosition("DOGEUSDT", -250.0, 3.2, false),
            com.candlewick.app.core.OldPosition("LINKUSDT", 120.0, -1.4, true)))
        compose.setContent {
            CandlewickTheme {
                androidx.compose.runtime.CompositionLocalProvider(androidx.compose.material3.LocalContentColor provides
                    com.candlewick.app.ui.theme.Palette.Text) { com.candlewick.app.ui.strategy.StrategyScreen(s) }
            }
        }
        settle(2500)
        compose.onAllNodesWithText("Left by the old strategies").onFirst().assertExists()
        compose.onAllNodesWithText("no stop", substring = true).onFirst().assertExists()
        compose.onRoot().captureRoboImage("screens/58_old_positions.png")
        compose.onNodeWithTag("closeOld").performClick()
        settle(1000)
        compose.onAllNodesWithText("Close these 2 positions?").onFirst().assertExists()
        // An older VPS server's state: its old strategies count as trading.
        val old = org.json.JSONObject("""{"env":1,"echo":{"running":true,"keepRunning":true},"auto":{"running":false}}""")
        assertTrue(com.candlewick.app.core.AppState.parse(old).trading)
        assertEquals("Old strategies on DEMO: update the server", ServerSummary.parse(old).line())
        assertTrue(!com.candlewick.app.core.AppState.parse(org.json.JSONObject("""{"strategy":{"running":false}}""")).trading)
        // The setup does not move to a server that cannot run it.
        val cfg = VpsConfig.parse("candlewick://pair?host=127.0.0.1&port=9&token=${"A".repeat(42)}w&pin=${"b".repeat(42)}Q")!!
        for (version in listOf("0.20.0", "0.21.0", "0.24.0"))
            assertTrue(runBlocking { VpsSetup.moveToServer(cfg, false, version) }.contains("Update it to 0.25.0"))
        assertEquals("Not trading", ServerSummary.parse(org.json.JSONObject("""{"env":0,"comparing":true}""")).line())
    }

    @Test
    fun a53_the_safeguards_acted() {
        // What the tab says while the emergency stop closes everything, after it, and with a server that has no safeguards yet.
        val now = System.currentTimeMillis() / 1000.0
        fun json(running: Boolean, safeguards: Boolean = true, mostVol: Boolean = true, early: Boolean = true) = org.json.JSONObject().put("running", running).put("holdings", org.json.JSONArray())
            .put("settings", org.json.JSONObject().put("budget", 200.0).put("targetVol", 0.8).put("learned", true)
                .apply { if (safeguards) put("hedgeGuard", true).put("stopAt", 0.4) }
                .apply { if (mostVol) put("mostVol", 1.2) }
                .apply { if (early) put("early", true) })
            .put("status", org.json.JSONObject().put("value", 143.2).put("budget", 200.0).put("pnl", -56.8).put("pnlPct", -28.4).put("drawdownPct", 41.3)
                .put("highValue", 244.0).put("closing", running && safeguards).put("phase", if (running) "closing its positions" else "stopped")
                .apply { if (safeguards) {
                    put("hedge", org.json.JSONObject().put("at", now - 5400).put("shorts", true).put("forced", 212.5).put("share", 0.83).put("cut", 240.2).put("times", 1))
                    put("stopLine", if (running) 146.4 else 0.0)
                    put("stopped", org.json.JSONObject().put("at", now - 600).put("value", 145.1).put("high", 244.0))
                } })
        val status = androidx.compose.runtime.mutableStateOf(json(running = true))
        compose.setContent {
            CandlewickTheme {
                androidx.compose.runtime.CompositionLocalProvider(androidx.compose.material3.LocalContentColor provides
                    com.candlewick.app.ui.theme.Palette.Text) {
                    com.candlewick.app.ui.strategy.StrategyScreen(Repo.state.value, status = { status.value })
                }
            }
        }
        settle(2500)
        compose.onAllNodesWithText("CLOSING").onFirst().assertExists()
        compose.onAllNodesWithText("its money was \$145.10, 41% below its high of \$244. It closes everything now.", substring = true).onFirst().assertExists()
        status.value = json(running = false)
        settle(2500)
        compose.onAllNodesWithText("EMERGENCY STOP").onFirst().assertExists()
        compose.onAllNodesWithText("It stays off until you start it", substring = true).onFirst().assertExists()
        compose.onAllNodesWithText("Start the strategy").onFirst().assertExists()
        compose.onRoot().captureRoboImage("screens/66_strategy_emergency_stop.png")
        compose.onNode(hasScrollAction()).performScrollToKey("safety")
        settle(1000)
        compose.onAllNodesWithText("Bybit closed 83% of its shorts, it closed \$240", substring = true).onFirst().assertExists()
        compose.onAllNodesWithText("On, 40% below its high.").onFirst().assertExists()
        compose.onRoot().captureRoboImage("screens/67_strategy_safety_acted.png")
        // What small accounts made at the level it is at.
        compose.onNode(hasScrollAction()).performScrollToKey("status")
        settle(1000)
        compose.onAllNodesWithText("At Max risk \$100 made about 68% a month in the backtest and lost 45% in one day, \$200 made 65%, \$1,000 71%.", substring = true).onFirst().assertExists()
        // More risk with so little: what small accounts went through is said too.
        compose.onNode(hasScrollAction()).performScrollToKey("risk")
        settle(1000)
        compose.onNodeWithTag("riskOldServer").assertDoesNotExist()
        compose.onNodeWithTag("riskExtreme").performClick()
        settle(1000)
        compose.onAllNodesWithText("at its worst since 2021 was 40% below its high. With \$200 it was 43% below its high, more than the emergency stop allows, with \$100 51%. " +
            "Live can be worse.", substring = true).onFirst().assertExists()
        captureScreenRoboImage("screens/75_strategy_extreme_small.png")
        compose.onNodeWithText("Cancel").performClick()
        settle(1000)
        // A server that still trades after the full hour: its own numbers, and what the update brings.
        status.value = json(running = false, early = false)
        settle(2500)
        compose.onAllNodesWithText("58.6% a month on average, worst month -11%", substring = true).onFirst().assertExists()
        compose.onAllNodesWithText("Update your VPS to 0.30.0: it then trades just before each full hour, not after it. At Max that made 72.1% a month on average.").onFirst().assertExists()
        compose.onNodeWithTag("riskExtreme").assertExists()
        compose.onRoot().captureRoboImage("screens/76_strategy_older_server.png")
        compose.onNode(hasScrollAction()).performScrollToKey("measured")
        settle(1000)
        compose.onAllNodesWithText("Max risk with 0.30.0, Jan 2025 - Nov 2026, after costs · 72.1% a month on average", substring = true).onFirst().assertExists()
        // One from before the level above Max.
        status.value = json(running = false, mostVol = false, early = false)
        settle(2500)
        compose.onNode(hasScrollAction()).performScrollToKey("status")
        settle(1000)
        compose.onAllNodesWithText("At Max risk \$100 made about 68% a month in the backtest with 0.30.0 and lost 45% in one day", substring = true).onFirst().assertExists()
        compose.onNode(hasScrollAction()).performScrollToKey("risk")
        settle(1000)
        compose.onAllNodesWithText("It also brings Extreme, above Max.", substring = true).onFirst().assertExists()
        compose.onNodeWithTag("riskExtreme").assertDoesNotExist()
        status.value = json(running = true, safeguards = false, mostVol = false, early = false)
        settle(2500)
        compose.onNode(hasScrollAction()).performScrollToKey("safety")
        settle(1000)
        compose.onAllNodesWithText("need 0.27.0 on your VPS", substring = true).onFirst().assertExists()
        compose.onNodeWithTag("hedgeSwitch").assertDoesNotExist()
        compose.onNode(hasScrollAction()).performScrollToKey("status")
        settle(1000)
        compose.onNodeWithTag("emergencyStopped").assertDoesNotExist()
        compose.onAllNodesWithText("RUNNING").onFirst().assertExists()
    }

    @Test
    fun a54_it_needs_you() {
        // A real account whose key Bybit no longer accepts; its stake is out, but could not be moved.
        val now = System.currentTimeMillis() / 1000.0
        val s = Repo.state.value.copy(env = com.candlewick.app.core.TradeEnv.Live, account = com.candlewick.app.core.Account(true, 412.0, 200.0,
            key = com.candlewick.app.core.ApiKey(known = true, expires = now + 5.5 * 86400, tied = false, trades = true, transfers = false)))
        fun json(trouble: String, stakeOut: Boolean = true) = org.json.JSONObject().put("running", true).put("holdings", org.json.JSONArray())
            .put("settings", org.json.JSONObject().put("budget", 200.0).put("targetVol", 0.8).put("learned", true).put("hedgeGuard", true).put("stopAt", 0.4)
                .apply { if (stakeOut) put("stakeOut", true) })
            .put("status", org.json.JSONObject().put("value", 412.0).put("trading", 212.0).put("budget", 200.0).put("pnl", 212.0).put("pnlPct", 106.0).put("highValue", 415.0)
                .put("phase", "waiting").put("locked", 200.0).put("lockedOut", 0.0)
                .apply { if (stakeOut) {
                    put("trouble", trouble).put("troubleSince", now - 1200)
                    put("stake", 200.0).put("stakeAt", now - 3 * 86400).put("stakeFrom", 200.0)
                    put("costs", org.json.JSONObject().put("value", 24_000.0).put("cost", 21.6).put("waited", 21_600.0).put("days", 30).put("tested", 6e-4))
                } })
        val status = androidx.compose.runtime.mutableStateOf(json("Bybit does not accept its API key (retCode 10003: API key is invalid.): it can neither trade nor " +
            "close anything; its 23 positions stay as they are. Check the key on Bybit, under API, or make a new one and put it into the app's settings"))
        compose.setContent {
            CandlewickTheme {
                androidx.compose.runtime.CompositionLocalProvider(androidx.compose.material3.LocalContentColor provides
                    com.candlewick.app.ui.theme.Palette.Text) {
                    com.candlewick.app.ui.strategy.StrategyScreen(s, status = { status.value })
                }
            }
        }
        settle(2500)
        compose.onAllNodesWithText("It needs you").onFirst().assertExists()
        compose.onAllNodesWithText("NEEDS YOU").onFirst().assertExists()
        compose.onAllNodesWithText("RUNNING").assertCountEquals(0)
        compose.onAllNodesWithText("Bybit does not accept its API key", substring = true).onFirst().assertExists()
        compose.onRoot().captureRoboImage("screens/69_strategy_needs_you.png")
        // Dearer than the backtest: 9 cents instead of 6 for each $100.
        compose.onNode(hasScrollAction()).performScrollToKey("costs")
        settle(1000)
        compose.onAllNodesWithText("9.0¢").onFirst().assertExists()
        compose.onAllNodesWithText("90%").onFirst().assertExists()
        compose.onAllNodesWithText("\$21.60 on \$24,000 traded, fees and worse prices together. That is \$7.20 more than", substring = true).onFirst().assertExists()
        compose.onRoot().captureRoboImage("screens/70_strategy_costs_more.png")
        compose.onNode(hasScrollAction()).performScrollToKey("stake")
        settle(1000)
        compose.onAllNodesWithText("Your \$200 went out on", substring = true).onFirst().assertExists()
        compose.onNodeWithTag("stakeHint").assertExists()
        compose.onAllNodesWithText("It is still in the trading account: move \$200 to Funding", substring = true).onFirst().assertExists()
        compose.onNode(hasScrollAction()).performScrollToKey("key")
        settle(1000)
        compose.onAllNodesWithText("Renew it on Bybit, under API.", substring = true).onFirst().assertExists()
        compose.onRoot().captureRoboImage("screens/71_strategy_stake_key.png")
        // Over; and a server that knows none of it.
        status.value = json("")
        settle(2500)
        compose.onNode(hasScrollAction()).performScrollToKey("header")
        settle(1000)
        compose.onAllNodesWithText("It needs you").assertCountEquals(0)
        compose.onAllNodesWithText("RUNNING").onFirst().assertExists()
        status.value = json("", stakeOut = false)
        settle(2500)
        compose.onNode(hasScrollAction()).performScrollToKey("stake")
        settle(1000)
        compose.onAllNodesWithText("Needs 0.28.0 on your VPS.").onFirst().assertExists()
        compose.onNodeWithTag("stakeSwitch").assertDoesNotExist()
        compose.onNodeWithTag("strategyCosts").assertDoesNotExist()
    }

    @Test
    fun a52_hundreds_of_positions() {
        // The engine holds a few hundred coins at a time: the biggest are shown, the rest when asked for.
        val coins = (0 until 260).map { "COIN${it}USDT" }
        val list = org.json.JSONArray(coins.mapIndexed { i, c -> org.json.JSONObject().put("symbol", c).put("qty", if (i % 2 == 0) 10.0 else -10.0)
            .put("usdt", (if (i % 2 == 0) 1 else -1) * (300.0 - i)).put("targetUsdt", (if (i % 2 == 0) 1 else -1) * (300.0 - i)).put("mark", 2.5).put("upnl", i / 10.0 - 13) })
        val status = org.json.JSONObject().put("running", true).put("holdings", list)
            .put("settings", org.json.JSONObject().put("budget", 5000.0).put("targetVol", 0.4).put("learned", true))
            .put("status", org.json.JSONObject().put("asof", "24 Dec 08:00 UTC").put("value", 5120.0).put("phase", "waiting"))
        compose.setContent {
            CandlewickTheme {
                androidx.compose.runtime.CompositionLocalProvider(androidx.compose.material3.LocalContentColor provides
                    com.candlewick.app.ui.theme.Palette.Text) {
                    com.candlewick.app.ui.strategy.StrategyScreen(Repo.state.value, status = { status })
                }
            }
        }
        settle(2500)
        compose.onAllNodesWithText("RUNNING").onFirst().assertExists()
        compose.onNode(hasScrollAction()).performScrollToKey("holdings")
        settle(1000)
        compose.onAllNodesWithText("COIN0USDT").onFirst().assertExists()
        compose.onNode(hasScrollAction()).performScrollToKey("holdMore")
        settle(500)
        compose.onAllNodesWithText("COIN11USDT").onFirst().assertExists()
        compose.onAllNodesWithText("COIN12USDT").assertCountEquals(0)
        compose.onNodeWithText("Show all 260").performClick()
        settle(1000)
        compose.onNode(hasScrollAction()).performScrollToKey("holdings10")
        settle(1000)
        compose.onAllNodesWithText("COIN259USDT").onFirst().assertExists()
        compose.onRoot().captureRoboImage("screens/64_strategy_all_positions.png")
        compose.onNode(hasScrollAction()).performScrollToKey("holdMore")
        settle(500)
        compose.onNodeWithText("Show the biggest 12").performClick()
        settle(1000)
        compose.onAllNodesWithText("COIN259USDT").assertCountEquals(0)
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
        resetChart()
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
        compose.onAllNodesWithText("Fibonacci clusters and MTF support / resistance (server 0.17.0), chart patterns (server 0.18.0) " +
            "and Turtle channels and Elliott waves (server 0.19.0)", substring = true).onFirst().assertExists()
        // A 0.17.0 server has the levels but not the patterns.
        version.value = "0.17.0"
        settle(1500)
        compose.onAllNodesWithText("Chart patterns (server 0.18.0) and Turtle channels and Elliott waves (server 0.19.0) need a newer " +
            "VPS server; yours runs 0.17.0", substring = true).onFirst().assertExists()
        version.value = "0.18.0"
        settle(1500)
        compose.onAllNodesWithText("Turtle channels and Elliott waves (server 0.19.0) need a newer VPS server; yours runs 0.18.0",
            substring = true).onFirst().assertExists()
        version.value = "0.19.0"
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

            // Alerts: starting the strategy on the server shows up in the alert feed.
            val seq0 = org.json.JSONObject(String(c.get("/v1/events?since=-1&wait=0").body)).getLong("seq")
            assertTrue(c.post("/v1/call", """{"op":"strategyStart","budget":1000}""", "test-start-1").json().optBoolean("ok"))
            val ev = org.json.JSONObject(String(c.get("/v1/events?since=$seq0&wait=15").body))
            assertTrue("no alert in $ev", RemoteLink.items(ev).isNotEmpty())
            assertTrue(waitFor(120_000) {  // it first works out its last 60 days
                val sum = ServerSummary.parse(org.json.JSONObject(String(c.get("/v1/events?since=-1&wait=0").body)).optJSONObject("summary"))
                sum.running && sum.trading && sum.open > 0 && sum.line().startsWith("Strategy on PAPER")
            })
            // The same request id runs once: a retry gets the first answer back.
            val stop1 = c.post("/v1/call", """{"op":"strategyPause"}""", "test-stop-1").json()
            val stop2 = c.post("/v1/call", """{"op":"strategyPause"}""", "test-stop-1").json()
            assertEquals(stop1.toString(), stop2.toString())

            // A phone's setup is not pushed over a server that trades, unless the phone says so.
            assertTrue(c.post("/v1/call", """{"op":"strategyStart"}""", "test-start-2").json().optBoolean("ok"))
            val files = org.json.JSONObject().put("data/candlewick/flow_keep_running.json",
                org.json.JSONObject().put("env", 0).put("since", 1.0).toString())
            assertEquals(409, c.post("/v1/import", org.json.JSONObject().put("files", files).toString()).status)
            // Replacing it: the server restarts with the phone's files, and the strategy carries on there.
            assertTrue(c.post("/v1/import", org.json.JSONObject().put("files", files).put("replace", true).toString(), timeoutSec = 60).ok)
            assertTrue("the server did not come back", waitFor(60_000) {
                runCatching { c.post("/v1/call", """{"op":"strategyStatus"}""", "test-st-${System.nanoTime()}").json().optBoolean("running") }
                    .getOrDefault(false)
            })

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
            compose.onAllNodesWithText("Running on your VPS", substring = true).assertCountEquals(1)
            compose.onAllNodesWithText("VPS offline", substring = true).assertCountEquals(0)
            page.intValue = 1
            settle(3000)
            compose.onRoot().captureRoboImage("screens/22_vps_settings.png")
            // Stopping from the notification reaches the server.
            runBlocking { Repo.pauseTrading() }
            assertEquals(false, call("strategyStatus").optBoolean("running", true))
            // Once the server is gone, the line says so, and why.
            page.intValue = 0
            proc.destroy()
            proc.waitFor()
            compose.waitUntil(60_000) { !RemoteLink.status.value.connected }
            settle(1000)
            compose.onAllNodesWithText("VPS offline: Cannot reach", substring = true).assertCountEquals(1)
            compose.onAllNodesWithText("Running on your VPS", substring = true).assertCountEquals(0)
        } finally {
            Repo.useServerForTest(null)
            Repo.foreground = false
            proc.destroy()
            proc.waitFor()
            data.deleteRecursively()
        }
    }
}
