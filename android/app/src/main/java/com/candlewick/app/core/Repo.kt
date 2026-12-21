package com.candlewick.app.core

import android.content.Context
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONObject

/**
 * The UI's single source of truth: polls the engine for state and chart
 * frames, and sends it commands. Everything runs off the main thread.
 *
 * The engine is either this phone's own (the C++ core through JNI) or the one on
 * the user's VPS ([RemoteLink]); the screens cannot tell the difference.
 */
object Repo {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
    private val _state = MutableStateFlow(AppState())
    val state: StateFlow<AppState> = _state.asStateFlow()
    private val _chart = MutableStateFlow<ChartFrame?>(null)
    val chart: StateFlow<ChartFrame?> = _chart.asStateFlow()
    private val _settings = MutableStateFlow<JSONObject?>(null)
    val settings: StateFlow<JSONObject?> = _settings.asStateFlow()

    /** True while a screen needs quick updates (chart, order book). */
    @Volatile var fast = false
    @Volatile var chartVisible = false
        set(v) {
            if (field == v) return
            field = v
            if (remote) RemoteLink.kick(restart = true)  // the poll in flight asks for the wrong thing
        }

    /** True while the app is on screen (a VPS is only polled then). */
    @Volatile var foreground = false
        set(v) {
            if (field == v) return
            field = v
            if (remote) RemoteLink.kick()
        }

    /** The user's VPS when this phone is its screen, else null (the engine runs here). */
    @Volatile var vps: VpsConfig? = null
        private set
    val remote get() = vps != null

    private var started = false
    private var lastChartVersion = -1L

    val available get() = Native.loaded || remote

    fun start(context: Context, marketOverride: String? = null) {
        if (started) return
        started = true
        Vps.load(context)?.let { cfg ->
            // Everything runs on the VPS: the phone's own engine stays off (no trading, no market data here).
            followServer(cfg)
            scope.launch {
                while (isActive && _settings.value == null) {
                    loadSettings()
                    if (_settings.value == null) delay(5_000)
                }
            }
            return
        }
        if (!Native.load()) return
        if (!marketOverride.isNullOrBlank()) runCatching {
            // Debug builds only: market data from a local test server (see MainActivity).
            android.system.Os.setenv("CANDLEWICK_BYBIT_REST", marketOverride, true)
            android.system.Os.setenv("CANDLEWICK_BYBIT_WS", marketOverride.replace("http", "ws") + "/ws/", true)
        }
        Native.init(context.filesDir.absolutePath)
        scope.launch {
            while (isActive) {
                refreshState()
                delay(if (fast) 400 else 1000)
            }
        }
        scope.launch {
            while (isActive) {
                if (chartVisible) refreshChart()
                delay(if (chartVisible) 120 else 500)
            }
        }
        scope.launch { loadSettings() }
    }

    /** For previews and tests without the native engine. */
    fun inject(state: AppState? = null, chart: ChartFrame? = null, settings: JSONObject? = null) {
        state?.let { _state.value = it }
        chart?.let { _chart.value = it }
        settings?.let { _settings.value = it }
    }

    suspend fun call(op: String, vararg args: Pair<String, Any?>): JSONObject = withContext(Dispatchers.IO) {
        val req = json(*args).put("op", op)
        if (remote) return@withContext RemoteLink.call(req)
        if (!Native.loaded) return@withContext JSONObject().put("error", "engine not loaded")
        runCatching { JSONObject(Native.call(req.toString())) }.getOrElse { JSONObject().put("error", it.message) }
    }

    /** Fire and forget; refreshes the state (and settings when asked) afterwards. */
    fun send(op: String, vararg args: Pair<String, Any?>, reloadSettings: Boolean = false, then: ((JSONObject) -> Unit)? = null) {
        scope.launch {
            val r = call(op, *args)
            if (reloadSettings) loadSettings()
            refreshState()
            if (then != null) withContext(Dispatchers.Main) { then(r) }
        }
    }

    /** Stops trading and leaves its positions open. A VPS server older than 0.21.0 stops its old strategies. */
    suspend fun pauseTrading() {
        val r = call("strategyPause")
        if (remote && r.optString("error").startsWith("unknown op"))
            for (op in listOf("autoStop", "runnerStop", "oddsStopNow", "gainersStopNow", "echoPause")) call(op)
        refreshState()
    }

    suspend fun loadSettings() {
        val s = call("settings")
        if (!s.has("error")) _settings.value = s
    }

    suspend fun refreshState() {
        if (remote) {
            RemoteLink.kick()  // the server answers the poll with the new state
            return
        }
        val r = call("state")
        if (!r.has("error")) _state.value = AppState.parse(r)
    }

    private fun followServer(cfg: VpsConfig) {
        vps = cfg
        RemoteLink.start(cfg, scope,
            onState = { if (remote) _state.value = AppState.parse(it) },
            onChart = { if (remote) _chart.value = it })
    }

    /** Tests only: makes this already started app the screen of [cfg]'s server, or (null) its own engine again. */
    fun useServerForTest(cfg: VpsConfig?) {
        RemoteLink.stop()
        if (cfg != null) followServer(cfg) else vps = null
    }

    /** Stops this phone's own engine, saving everything (before the app restarts to use a VPS). */
    fun shutdownLocal() {
        if (Native.loaded && !remote) runCatching { Native.shutdown() }
    }

    private suspend fun refreshChart() {
        if (!Native.loaded || remote) return
        val v = Native.chartVersion()
        if (v == lastChartVersion) return
        val frame = withContext(Dispatchers.IO) {
            runCatching {
                val arr = Native.chartFrame()
                ChartFrame.parse(arr[0] as String, arr[1] as DoubleArray)
            }.getOrNull()
        } ?: return
        lastChartVersion = v
        _chart.value = frame
    }

    fun launch(block: suspend CoroutineScope.() -> Unit) = scope.launch(block = block)
}
