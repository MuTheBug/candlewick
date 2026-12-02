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
    private var started = false
    private var lastChartVersion = -1L

    val available get() = Native.loaded

    fun start(context: Context, marketOverride: String? = null) {
        if (started) return
        started = true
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
        if (!Native.loaded) return@withContext JSONObject().put("error", "engine not loaded")
        val req = json(*args).put("op", op)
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

    suspend fun loadSettings() {
        val s = call("settings")
        if (!s.has("error")) _settings.value = s
    }

    suspend fun refreshState() {
        val r = call("state")
        if (!r.has("error")) _state.value = AppState.parse(r)
    }

    private suspend fun refreshChart() {
        if (!Native.loaded) return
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
