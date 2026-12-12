package com.candlewick.app.core

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import okhttp3.Call
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import org.json.JSONArray
import org.json.JSONObject
import java.io.IOException
import java.net.ConnectException
import java.net.SocketTimeoutException
import java.net.UnknownHostException
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.security.MessageDigest
import java.security.cert.Certificate
import java.security.cert.CertificateException
import java.security.cert.X509Certificate
import java.util.Base64
import java.util.UUID
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicLong
import javax.net.ssl.SSLContext
import javax.net.ssl.SSLException
import javax.net.ssl.X509TrustManager

/**
 * HTTPS to the user's own server. Its certificate is self-signed, so instead of
 * certificate authorities the app trusts exactly one key: the one whose SHA-256
 * is the pin in the pairing code. A server with any other key is refused,
 * whatever its name or certificate says.
 */
class RemoteClient(val cfg: VpsConfig) {
    class Reply(val status: Int, val body: ByteArray, val error: String = "") {
        val ok get() = status == 200
        fun json(): JSONObject = runCatching { JSONObject(String(body)) }.getOrElse { JSONObject().put("error", "bad answer from the server") }
    }

    private val trust = PinnedTrust(cfg.pin)
    val http: OkHttpClient = OkHttpClient.Builder()
        .sslSocketFactory(SSLContext.getInstance("TLS").apply { init(null, arrayOf(trust), null) }.socketFactory, trust)
        // The pin is the server's identity, not its name: accept the address the user paired with
        // as long as the key is the pinned one (the trust manager has checked it already).
        .hostnameVerifier { _, session -> runCatching { trust.matches(session.peerCertificates.first()) }.getOrDefault(false) }
        .connectTimeout(15, TimeUnit.SECONDS)
        .readTimeout(75, TimeUnit.SECONDS)  // long polls answer within a minute
        .writeTimeout(30, TimeUnit.SECONDS)
        .retryOnConnectionFailure(true)
        .addNetworkInterceptor { chain ->
            // Counts what came over the network (compressed), for the data-use line in Settings.
            val resp = chain.proceed(chain.request())
            received.addAndGet((resp.header("Content-Length")?.toLongOrNull() ?: 0L) + 250)
            resp
        }
        .build()

    /** Bytes received over the network (compressed as they came, plus headers), for the status line. */
    val received = AtomicLong(0)

    fun newCall(method: String, path: String, json: String? = null, requestId: String? = null, timeoutSec: Long = 30): Call {
        val b = Request.Builder().url(cfg.base + path).header("Authorization", "Bearer " + cfg.token)
        if (requestId != null) b.header("X-Request-Id", requestId)
        if (method == "POST") b.post((json ?: "{}").toRequestBody("application/json".toMediaType())) else b.get()
        val call = http.newCall(b.build())
        call.timeout().timeout(timeoutSec, TimeUnit.SECONDS)
        return call
    }

    fun execute(call: Call): Reply = try {
        call.execute().use { r ->
            val bytes = r.body?.bytes() ?: ByteArray(0)
            if (r.code == 200) Reply(200, bytes) else Reply(r.code, bytes, describeStatus(r.code, bytes))
        }
    } catch (e: IOException) {
        Reply(0, ByteArray(0), if (call.isCanceled()) CANCELED else describe(e))
    }

    fun get(path: String, timeoutSec: Long = 30) = execute(newCall("GET", path, timeoutSec = timeoutSec))
    fun post(path: String, json: String, requestId: String? = null, timeoutSec: Long = 30) =
        execute(newCall("POST", path, json, requestId, timeoutSec))

    private fun describeStatus(code: Int, body: ByteArray): String {
        val msg = runCatching { JSONObject(String(body)).optString("error") }.getOrNull().orEmpty()
        return when (code) {
            401 -> "The server refused this phone's access token. Pair again with the code from `sudo candlewick-pair`."
            429 -> "The server blocks this address for a while after too many wrong tokens."
            409 -> msg.ifEmpty { "The server is busy with something that conflicts" }
            503 -> msg.ifEmpty { "The server is restarting" }
            else -> "The server answered HTTP $code" + if (msg.isNotEmpty()) ": $msg" else ""
        }
    }

    private fun describe(e: IOException): String {
        var t: Throwable? = e
        while (t != null) {
            if (t.message?.contains(PinnedTrust.MISMATCH) == true) return PinnedTrust.MISMATCH
            t = t.cause
        }
        return when (e) {
            is UnknownHostException -> "Cannot find ${cfg.host}: check the address, or the phone's internet"
            is ConnectException -> "Cannot reach ${cfg.label}: is the server running, and is port ${cfg.port} open in its firewall?"
            is SocketTimeoutException -> "${cfg.label} does not answer (slow or no internet, or a firewall)"
            is SSLException -> "Secure connection to ${cfg.label} failed: ${e.message ?: "TLS error"}"
            else -> (e.message ?: e.javaClass.simpleName).let { if (it.length > 160) it.take(160) + "…" else it }
        }
    }

    companion object {
        const val CANCELED = "canceled"
    }
}

/** Trusts only the server key whose SHA-256 (base64url) is the pairing code's pin. */
class PinnedTrust(private val pin: String) : X509TrustManager {
    fun matches(cert: Certificate): Boolean {
        val got = pinOf(cert.publicKey.encoded)
        return MessageDigest.isEqual(got.toByteArray(), pin.toByteArray())
    }

    override fun checkServerTrusted(chain: Array<out X509Certificate>?, authType: String?) {
        val cert = chain?.firstOrNull() ?: throw CertificateException("no certificate")
        if (!matches(cert)) throw CertificateException(MISMATCH)
    }

    override fun checkClientTrusted(chain: Array<out X509Certificate>?, authType: String?) =
        throw CertificateException("this app does not accept client connections")

    override fun getAcceptedIssuers(): Array<X509Certificate> = emptyArray()

    companion object {
        const val MISMATCH = "This is not your server: its key does not match the pairing code (pair again if you reinstalled it)"
        fun pinOf(spki: ByteArray): String =
            Base64.getUrlEncoder().withoutPadding().encodeToString(MessageDigest.getInstance("SHA-256").digest(spki))
    }
}

/**
 * The server's /v1/sync answer ("CWS2"): what changed in the app's state, and the
 * chart either whole or as changes against the frame the phone already has.
 */
object SyncCodec {
    class Reply(
        val meta: JSONObject,
        val state: String?,
        val header: String?,
        val kind: Int,  // 0 no chart, 1 whole frame, 2 changes
        val base: Long,
        val count: Int,
        val payload: ByteBuffer,
    )

    fun parse(bytes: ByteArray): Reply {
        val b = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
        require(bytes.size >= 4 && String(bytes, 0, 4) == "CWS2") { "not a sync answer" }
        b.position(4)
        fun text(): String? {
            val n = b.int
            require(n >= 0 && n <= b.remaining()) { "truncated sync answer" }
            if (n == 0) return null
            val s = String(bytes, b.position(), n, Charsets.UTF_8)
            b.position(b.position() + n)
            return s
        }
        val meta = JSONObject(text() ?: "{}")
        val state = text()
        val header = text()
        require(b.remaining() >= 13) { "truncated sync answer" }
        val kind = b.get().toInt()
        val base = b.long
        val count = b.int
        require(count >= 0) { "bad chart size" }
        return Reply(meta, state, header, kind, base, count, b.slice().order(ByteOrder.LITTLE_ENDIAN))
    }

    /** The chart data for [r], from [old] when it is a change list; null when it has none. */
    fun chart(r: Reply, old: DoubleArray?): DoubleArray? {
        val b = r.payload
        return when (r.kind) {
            1 -> {
                require(b.remaining() == r.count * 8) { "bad chart frame" }
                DoubleArray(r.count) { b.double }
            }
            2 -> {
                requireNotNull(old) { "changes without the frame they apply to" }
                val out = DoubleArray(r.count)
                var pos = 0
                val ops = b.int
                repeat(ops) {
                    val copy = b.get().toInt() == 0
                    val n = b.int
                    require(n >= 0 && pos + n <= r.count) { "bad chart change" }
                    if (copy) {
                        val at = b.int
                        require(at >= 0 && at + n <= old.size) { "bad chart change" }
                        System.arraycopy(old, at, out, pos, n)
                    } else {
                        for (i in 0 until n) out[pos + i] = b.double
                    }
                    pos += n
                }
                require(pos == r.count && !b.hasRemaining()) { "bad chart change" }
                out
            }
            else -> null
        }
    }
}

/**
 * The phone as the screen of the user's server: keeps the app's state and the
 * chart up to date over one long poll, and sends commands. The poll answers as
 * soon as something changes; on slow internet it is paced to about once a second
 * with the chart open (every three seconds otherwise), and it pauses while the
 * app is not on screen.
 */
object RemoteLink {
    data class Status(
        val connected: Boolean = false,
        val checked: Boolean = false,  // false until the first answer or failure
        val error: String = "",
        val version: String = "",
        val exchange: String = "",
        val lastContactMs: Long = 0,
        val receivedBytes: Long = 0,
    )

    private val _status = MutableStateFlow(Status())
    val status: StateFlow<Status> = _status.asStateFlow()

    @Volatile var client: RemoteClient? = null
        private set
    private val kicks = Channel<Unit>(Channel.CONFLATED)
    @Volatile private var inflight: Call? = null
    @Volatile private var kicked = false

    /** For previews and tests. */
    fun inject(s: Status) {
        _status.value = s
    }

    private var job: Job? = null

    fun start(cfg: VpsConfig, scope: CoroutineScope, onState: (JSONObject) -> Unit, onChart: (ChartFrame) -> Unit) {
        val c = RemoteClient(cfg)
        client = c
        _status.value = Status()
        job = scope.launch(Dispatchers.IO) { syncLoop(c, onState, onChart) }
    }

    fun stop() {
        job?.cancel()
        job = null
        inflight?.cancel()
        client = null
    }

    /**
     * Polls again without the data-saver pause (a command was sent: the server answers the
     * current poll with the new state). [restart] also drops the poll in flight, for when it
     * asks for the wrong thing (the chart was opened or closed).
     */
    fun kick(restart: Boolean = false) {
        kicked = true
        if (restart) inflight?.cancel()
        kicks.trySend(Unit)
    }

    suspend fun call(req: JSONObject): JSONObject = withContext(Dispatchers.IO) {
        val c = client ?: return@withContext JSONObject().put("error", "not connected to the server")
        val id = UUID.randomUUID().toString()  // the same id on every retry: the server runs it once
        var wait = 800L
        var last = ""
        for (attempt in 0 until 4) {
            val r = c.post("/v1/call", req.toString(), id)
            if (r.ok) {
                noteContact(c)
                kick()
                return@withContext r.json()
            }
            last = r.error
            if (r.status in 400..499 && r.status != 408 && r.status != 429) break
            if (attempt < 3) delay(wait)
            wait *= 2
        }
        markOffline(last)
        JSONObject().put("error", last.ifEmpty { "the server cannot be reached" })
    }

    private fun noteContact(c: RemoteClient) {
        _status.value = _status.value.copy(connected = true, checked = true, error = "", lastContactMs = System.currentTimeMillis(),
            receivedBytes = c.received.get())
    }

    private fun markOffline(error: String) {
        if (error == RemoteClient.CANCELED) return
        _status.value = _status.value.copy(connected = false, checked = true, error = error)
    }

    private fun hello(c: RemoteClient): Boolean {
        val r = c.get("/v1/hello", 20)
        if (!r.ok) {
            markOffline(r.error)
            return false
        }
        val j = r.json()
        _status.value = _status.value.copy(version = j.optString("version"), exchange = j.optString("exchange"))
        noteContact(c)
        return true
    }

    private suspend fun syncLoop(c: RemoteClient, onState: (JSONObject) -> Unit, onChart: (ChartFrame) -> Unit) = coroutineScope {
        var stateHash = ""
        var chartVersion = 0L
        var frame: DoubleArray? = null
        var backoff = 1000L
        var greeted = false
        var lastHello = 0L
        while (isActive) {
            if (!Repo.foreground) {
                // Nothing on screen: no polling (the service listens for alerts on its own).
                withTimeoutOrNull(60_000) { kicks.receive() }
                continue
            }
            if (!greeted || System.currentTimeMillis() - lastHello > 120_000) {
                lastHello = System.currentTimeMillis()
                greeted = hello(c)
                if (!greeted) {
                    withTimeoutOrNull(backoff) { kicks.receive() }
                    backoff = (backoff * 2).coerceAtMost(30_000)
                    continue
                }
            }
            val wantChart = Repo.chartVisible
            val started = System.currentTimeMillis()
            kicked = false
            val call = c.newCall("GET", "/v1/sync?s=$stateHash&c=$chartVersion&chart=${if (wantChart) 1 else 0}&e=-1&wait=25",
                timeoutSec = 60)
            inflight = call
            val r = c.execute(call)
            inflight = null
            if (!r.ok) {
                if (r.error == RemoteClient.CANCELED) continue  // kicked: ask again right away
                markOffline(r.error)
                greeted = false
                withTimeoutOrNull(backoff) { kicks.receive() }
                backoff = (backoff * 2).coerceAtMost(30_000)
                continue
            }
            backoff = 1000L
            try {
                val reply = SyncCodec.parse(r.body)
                if (reply.state != null) {
                    stateHash = reply.meta.optString("stateHash")
                    onState(JSONObject(reply.state))
                }
                if (reply.kind != 0) {
                    if (reply.kind == 2 && reply.base != chartVersion) throw IllegalStateException("changes for another frame")
                    val data = SyncCodec.chart(reply, frame)
                    val header = reply.header
                    if (data != null && header != null) {
                        frame = data
                        chartVersion = reply.meta.optLong("chartVersion")
                        onChart(ChartFrame.parse(header, data))
                    }
                }
                noteContact(c)
            } catch (e: Exception) {
                // Out of step: start again from whole frames.
                stateHash = ""
                chartVersion = 0
                frame = null
            }
            // Data saver: a change that comes right after another waits a moment.
            val gap = if (wantChart) 1000L else 3000L
            val left = gap - (System.currentTimeMillis() - started)
            if (left > 0 && !kicked) withTimeoutOrNull(left) { kicks.receive() }
        }
    }

    /** One long poll for alerts (the service runs this all the time). */
    fun events(since: Long, waitSec: Int): Pair<JSONObject?, String> {
        val c = client ?: return null to "not connected"
        val r = c.get("/v1/events?since=$since&wait=$waitSec", waitSec + 30L)
        if (!r.ok) {
            markOffline(r.error)
            return null to r.error
        }
        noteContact(c)
        return r.json() to ""
    }

    /** Items of an /v1/events answer, or of the engine's `alerts` op. */
    fun items(j: JSONObject?): List<Alert> {
        val arr: JSONArray = j?.optJSONArray("items") ?: return emptyList()
        return (0 until arr.length()).mapNotNull { i ->
            arr.optJSONObject(i)?.let { Alert(it.optLong("seq"), it.optDouble("time"), it.optInt("kind"), it.optString("text")) }
        }
    }
}

/** An Auto Trader alert: 0 a trade, 1 a problem, 2 the daily summary. */
data class Alert(val seq: Long, val time: Double, val kind: Int, val text: String)

/** The one-line status the server sends with its alerts (for the ongoing notification). */
data class ServerSummary(
    val env: TradeEnv = TradeEnv.Paper,
    val autoRunning: Boolean = false,
    val autoPairs: Int = 0,
    val autoPinned: Int = 0,
    val runnerRunning: Boolean = false,
    val runnerName: String = "",
    val runnerSymbol: String = "",
    val keepRunning: Boolean = false,
    val equity: Double = 0.0,
    val positions: Int = 0,
    val marketError: String = "",
    // The Odds trader (server 0.9.1 and later say so).
    val oddsRunning: Boolean = false,
    val oddsKeepRunning: Boolean = false,
    val oddsOpen: Int = 0,
    val oddsTaking: Boolean = true,
    // The Gainers trader (server 0.12.0 and later).
    val gainersRunning: Boolean = false,
    val gainersKeepRunning: Boolean = false,
    val gainersOpen: Int = 0,
    val gainersTaking: Boolean = true,
    // The Echo trader (server 0.14.0 and later).
    val echoRunning: Boolean = false,
    val echoKeepRunning: Boolean = false,
    val echoOpen: Int = 0,
    val echoValue: Double = 0.0,
    // The risk setup (server 0.10.0 and later): on, and its mode's name.
    val riskOn: Boolean = false,
    val riskMode: String = "",
) {
    val trading get() = autoRunning || runnerRunning || keepRunning || oddsRunning || oddsKeepRunning || gainersRunning || gainersKeepRunning ||
        echoRunning || echoKeepRunning

    fun line(): String {
        val what = when {
            autoRunning && autoPinned > 0 ->
                "$autoPinned of your strategies" + (if (autoPairs > autoPinned) " + ${autoPairs - autoPinned} scanned pairs" else "") + " on ${env.short}"
            autoRunning -> "Auto Trader on ${env.short} · $autoPairs pairs"
            runnerRunning -> "$runnerName on $runnerSymbol (${env.short})"
            keepRunning -> "Trading on ${env.short} (starting)"
            oddsRunning -> "Odds trader on ${env.short} · $oddsOpen trade${if (oddsOpen == 1) "" else "s"} open" +
                if (oddsTaking) "" else " · no new trades"
            oddsKeepRunning -> "Odds trader on ${env.short} (starting)"
            gainersRunning -> "Gainers trader on ${env.short} · $gainersOpen trade${if (gainersOpen == 1) "" else "s"} open" +
                if (gainersTaking) "" else " · no new trades"
            gainersKeepRunning -> "Gainers trader on ${env.short} (starting)"
            echoRunning -> "Echo trader on ${env.short} · $echoOpen position${if (echoOpen == 1) "" else "s"}" +
                if (echoValue > 0) " · its money ${echoValue.price(2)}" else ""
            echoKeepRunning -> "Echo trader on ${env.short} (starting)"
            else -> "Not trading"
        }
        // The Odds and Gainers traders beside the Auto Trader, a strategy or each other.
        val odds = if (oddsRunning && (autoRunning || runnerRunning)) " · Odds trader $oddsOpen open" else ""
        val gainers = if (gainersRunning && (autoRunning || runnerRunning || keepRunning || oddsRunning || oddsKeepRunning))
            " · Gainers trader $gainersOpen open" else ""
        val echo = if (echoRunning && (autoRunning || runnerRunning || keepRunning || oddsRunning || oddsKeepRunning || gainersRunning ||
                gainersKeepRunning)) " · Echo trader $echoOpen open" else ""
        return what + odds + gainers + echo + (if (trading && equity > 0) " · equity ${equity.price(2)}" else "") +
            (if (positions > 0) " · $positions open" else "") +
            (if (riskOn && riskMode.isNotEmpty()) " · risk: $riskMode" else "")
    }

    companion object {
        fun parse(s: JSONObject?): ServerSummary {
            if (s == null) return ServerSummary()
            val auto = s.optJSONObject("auto") ?: JSONObject()
            val runner = s.optJSONObject("runner") ?: JSONObject()
            val odds = s.optJSONObject("odds") ?: JSONObject()
            val gainers = s.optJSONObject("gainers") ?: JSONObject()
            val echo = s.optJSONObject("echo") ?: JSONObject()
            val risk = s.optJSONObject("riskSetup") ?: JSONObject()
            return ServerSummary(
                env = TradeEnv.of(s.optInt("env")),
                autoRunning = auto.optBoolean("running"),
                autoPairs = auto.optInt("pairs"),
                autoPinned = auto.optInt("pinned"),
                runnerRunning = runner.optBoolean("running"),
                runnerName = runner.optString("name"),
                runnerSymbol = runner.optString("symbol"),
                keepRunning = s.optBoolean("keepRunning"),
                equity = s.optDouble("equity", 0.0),
                positions = s.optInt("positions"),
                marketError = s.optString("marketError"),
                oddsRunning = odds.optBoolean("running"),
                oddsKeepRunning = odds.optBoolean("keepRunning"),
                oddsOpen = odds.optInt("open"),
                oddsTaking = odds.optBoolean("taking", true),
                gainersRunning = gainers.optBoolean("running"),
                gainersKeepRunning = gainers.optBoolean("keepRunning"),
                gainersOpen = gainers.optInt("open"),
                gainersTaking = gainers.optBoolean("taking", true),
                echoRunning = echo.optBoolean("running"),
                echoKeepRunning = echo.optBoolean("keepRunning"),
                echoOpen = echo.optInt("open"),
                echoValue = echo.optDouble("value", 0.0),
                riskOn = risk.optBoolean("on"),
                riskMode = risk.optString("mode"),
            )
        }
    }
}
