package com.candlewick.app.service

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Intent
import android.content.pm.ServiceInfo
import android.net.ConnectivityManager
import android.net.Network
import android.os.Build
import android.os.IBinder
import android.os.PowerManager
import androidx.core.app.NotificationCompat
import androidx.core.app.ServiceCompat
import com.candlewick.app.MainActivity
import com.candlewick.app.R
import com.candlewick.app.core.Background
import com.candlewick.app.core.RemoteLink
import com.candlewick.app.core.Repo
import com.candlewick.app.core.ServerSummary
import com.candlewick.app.core.price
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeoutOrNull

/**
 * Keeps the app alive while it trades: a foreground notification (Android
 * stops background work otherwise), a partial wake lock so bar closes are not
 * missed with the screen off, START_STICKY so Android restarts it if it has
 * to kill it, and a keep-alive alarm as a second line. Only the user ends it:
 * Stop in the notification, in the Auto tab, or "Stop everything".
 *
 * When everything runs on the user's VPS, the service instead holds one light
 * connection to the server (no wake lock: the phone only waits) and turns the
 * server's trades and problems into notifications, whatever the app is doing.
 */
class TradingService : Service() {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
    private var wakeLock: PowerManager.WakeLock? = null
    private var updating = false
    private val wake = Channel<Unit>(Channel.CONFLATED)
    private var netCallback: ConnectivityManager.NetworkCallback? = null
    @Volatile private var remoteText = "Connecting to your VPS..."

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (Repo.remote) return startRemote(intent)
        if (intent?.action == ACTION_STOP) {
            // The user ends trading: the engine forgets to resume it (the Odds, Gainers and Echo traders too).
            // The Echo trader pauses: its positions stay open until you start it again or close them.
            Repo.send("autoStop")
            Repo.send("runnerStop")
            Repo.send("oddsStopNow")
            Repo.send("gainersStopNow")
            Repo.send("echoPause")
            Background.cancelKeepAlive(this)
            ServiceCompat.stopForeground(this, ServiceCompat.STOP_FOREGROUND_REMOVE)
            stopSelf()
            return START_NOT_STICKY
        }
        createChannel()
        val type = if (Build.VERSION.SDK_INT >= 34) ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE else 0
        runCatching { ServiceCompat.startForeground(this, NOTIFICATION_ID, build("Starting..."), type) }
            .onFailure {
                // Android refused a background start; the keep-alive alarm tries again.
                Background.scheduleSoon(this, 60_000)
                stopSelf()
                return START_NOT_STICKY
            }
        // Started by Android after it stopped the app: the engine resumes trading as it starts.
        Repo.start(applicationContext)
        Background.scheduleKeepAlive(this)
        if (wakeLock == null) {
            wakeLock = (getSystemService(POWER_SERVICE) as PowerManager)
                .newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "candlewick:trading").apply { setReferenceCounted(false); acquire() }
        }
        if (!updating) {
            updating = true
            scope.launch { followLocalAlerts() }
            scope.launch {
                while (isActive) {
                    val s = Repo.state.value
                    val odds = if (s.oddsRunning) "Odds trader · ${s.oddsOpen} open" else ""
                    val gainers = if (s.gainersRunning) "Gainers trader · ${s.gainersOpen} open" else ""
                    val base = when {
                        s.gainersRunning && !s.oddsRunning && !s.autoRunning && !s.runnerRunning ->
                            "Gainers trader on ${s.env.short} · ${s.gainersOpen} trade${if (s.gainersOpen == 1) "" else "s"} open" +
                                if (s.gainersTaking) "" else " · no new trades"
                        s.gainersRunning && s.oddsRunning && !s.autoRunning && !s.runnerRunning ->
                            "Odds trader · ${s.oddsOpen} open · $gainers (${s.env.short})"
                        s.autoRunning && gainers.isNotEmpty() ->
                            "Auto Trader on ${s.env.short} · ${s.autoPairs} pairs" + (if (odds.isNotEmpty()) " · $odds" else "") + " · $gainers"
                        s.oddsRunning && !s.autoRunning && !s.runnerRunning ->
                            "Odds trader on ${s.env.short} · ${s.oddsOpen} trade${if (s.oddsOpen == 1) "" else "s"} open" +
                                if (s.oddsTaking) "" else " · no new trades"
                        s.autoRunning && odds.isNotEmpty() -> "Auto Trader on ${s.env.short} · ${s.autoPairs} pairs · $odds"
                        s.autoRunning && s.autoPinned > 0 && s.autoPairs > s.autoPinned ->
                            "${s.autoPinned} of your strategies + ${s.autoPairs - s.autoPinned} scanned pairs on ${s.env.short} · equity ${s.autoEquity.price(2)}"
                        s.autoRunning && s.autoPinned > 0 ->
                            "${s.autoPinned} of your strategies on ${s.env.short} · equity ${s.autoEquity.price(2)}"
                        s.autoRunning -> "Auto Trader on ${s.env.short} · ${s.autoPairs} pairs · equity ${s.autoEquity.price(2)}"
                        s.runnerRunning -> "${s.runnerName} on ${s.runnerSymbol} (${s.env.short}) · ${s.runnerStatus}"
                        else -> ""
                    }
                    // The Echo trader alone, or beside the others.
                    val text = when {
                        s.echoRunning && base.isEmpty() -> "Echo trader on ${s.env.short} · ${s.echoOpen} position${if (s.echoOpen == 1) "" else "s"}" +
                            if (s.echoValue > 0) " · its money ${s.echoValue.price(2)}" else ""
                        s.echoRunning -> "$base · Echo trader ${s.echoOpen} open"
                        base.isEmpty() -> "Starting..."
                        else -> base
                    }
                    getSystemService(NotificationManager::class.java).notify(NOTIFICATION_ID, build(text))
                    delay(15_000)
                }
            }
        }
        return START_STICKY
    }

    /** VPS mode: keep listening to the server until the user unpairs. */
    private fun startRemote(intent: Intent?): Int {
        createChannel()
        val type = if (Build.VERSION.SDK_INT >= 34) ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE else 0
        runCatching { ServiceCompat.startForeground(this, NOTIFICATION_ID, buildRemote(), type) }
            .onFailure {
                Background.scheduleSoon(this, 60_000)
                stopSelf()
                return START_NOT_STICKY
            }
        Background.scheduleKeepAlive(this)
        if (intent?.action == ACTION_STOP) {
            // Stop trading on the server (the Odds, Gainers and Echo traders too); the phone keeps listening for its updates.
            Repo.send("autoStop")
            Repo.send("runnerStop")
            Repo.send("oddsStopNow")
            Repo.send("gainersStopNow")
            Repo.send("echoPause")
            remoteText = "Stopping trading on your VPS..."
            refreshRemote()
        }
        if (!updating) {
            updating = true
            AlertNotifier.ensureChannels(this)
            watchNetwork()
            scope.launch(Dispatchers.IO) { followServer() }
        }
        return START_STICKY
    }

    /** Long-polls the server's alerts: each answer comes when something happens, or after 45 s. */
    private suspend fun followServer() {
        var since = AlertNotifier.lastSeen(this, "vps")
        var backoff = 2_000L
        while (scope.isActive) {
            val (j, err) = RemoteLink.events(since, 45)
            if (j == null) {
                remoteText = "Offline: $err. Retrying; your VPS keeps trading meanwhile."
                refreshRemote()
                withTimeoutOrNull(backoff) { wake.receive() }
                backoff = (backoff * 2).coerceAtMost(60_000)
                continue
            }
            backoff = 2_000L
            val seq = j.optLong("seq", since)
            val fresh = RemoteLink.items(j).filter { it.seq > since }.sortedBy { it.seq }
            if (since >= 0) AlertNotifier.show(this, fresh, fromServer = true)
            since = if (seq < since) seq else maxOf(seq, fresh.lastOrNull()?.seq ?: since)
            AlertNotifier.setLastSeen(this, "vps", since)
            val summary = ServerSummary.parse(j.optJSONObject("summary"))
            summaryTrading = summary.trading
            remoteText = summary.line() + if (summary.marketError.isNotEmpty()) "\nMarket data: ${summary.marketError}" else ""
            refreshRemote()
        }
    }

    @Volatile private var summaryTrading = false

    private fun refreshRemote() {
        getSystemService(NotificationManager::class.java).notify(NOTIFICATION_ID, buildRemote())
    }

    private fun buildRemote(): Notification {
        val open = PendingIntent.getActivity(this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE)
        val b = NotificationCompat.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.ic_notification)
            .setContentTitle("Candlewick on your VPS")
            .setContentText(remoteText)
            .setStyle(NotificationCompat.BigTextStyle().bigText(remoteText + "\nThe server keeps running even if this phone is off."))
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setForegroundServiceBehavior(NotificationCompat.FOREGROUND_SERVICE_IMMEDIATE)
            .setContentIntent(open)
            .setColor(0xFF569CFF.toInt())
        if (summaryTrading) {
            val stop = PendingIntent.getService(this, 1, Intent(this, TradingService::class.java).setAction(ACTION_STOP),
                PendingIntent.FLAG_IMMUTABLE)
            b.addAction(0, "Stop trading on the VPS", stop)
        }
        return b.build()
    }

    /** When the network comes back, ask the server at once instead of waiting out the retry pause. */
    private fun watchNetwork() {
        val cm = getSystemService(ConnectivityManager::class.java) ?: return
        val cb = object : ConnectivityManager.NetworkCallback() {
            override fun onAvailable(network: Network) {
                wake.trySend(Unit)
                RemoteLink.kick()
            }
        }
        runCatching { cm.registerDefaultNetworkCallback(cb) }.onSuccess { netCallback = cb }
    }

    /** This phone's own engine: its trades and problems as notifications too. */
    private suspend fun followLocalAlerts() {
        var since = AlertNotifier.lastSeen(this, "local")
        while (scope.isActive) {
            val j = Repo.call("alerts", "since" to maxOf(since, 0L))
            if (!j.has("error")) {
                val seq = j.optLong("seq", since)
                val fresh = RemoteLink.items(j).filter { it.seq > since }.sortedBy { it.seq }
                if (since >= 0) AlertNotifier.show(this, fresh, fromServer = false)
                since = if (seq < since) seq else maxOf(seq, fresh.lastOrNull()?.seq ?: since)
                AlertNotifier.setLastSeen(this, "local", since)
            }
            delay(5_000)
        }
    }

    override fun onTaskRemoved(rootIntent: Intent?) {
        // Swiped away from recent apps: keep going; if the phone kills the process anyway, come back.
        if (Background.wanted(this)) Background.scheduleSoon(this)
        super.onTaskRemoved(rootIntent)
    }

    override fun onDestroy() {
        netCallback?.let { cb -> runCatching { getSystemService(ConnectivityManager::class.java)?.unregisterNetworkCallback(cb) } }
        netCallback = null
        scope.cancel()
        wakeLock?.let { if (it.isHeld) it.release() }
        wakeLock = null
        if (Background.wanted(this)) Background.scheduleSoon(this)  // destroyed without the user stopping trading
        super.onDestroy()
    }

    private fun build(text: String): Notification {
        val open = PendingIntent.getActivity(this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE)
        val stop = PendingIntent.getService(this, 1, Intent(this, TradingService::class.java).setAction(ACTION_STOP), PendingIntent.FLAG_IMMUTABLE)
        return NotificationCompat.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.ic_notification)
            .setContentTitle("Candlewick is trading")
            .setContentText(text)
            .setStyle(NotificationCompat.BigTextStyle().bigText(text + "\nRuns until you press Stop."))
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setForegroundServiceBehavior(NotificationCompat.FOREGROUND_SERVICE_IMMEDIATE)
            .setContentIntent(open)
            .addAction(0, "Stop trading", stop)
            .setColor(0xFF569CFF.toInt())
            .build()
    }

    private fun createChannel() {
        val nm = getSystemService(NotificationManager::class.java)
        if (nm.getNotificationChannel(CHANNEL) == null) {
            nm.createNotificationChannel(NotificationChannel(CHANNEL, "Trading", NotificationManager.IMPORTANCE_LOW).apply {
                description = "Shown while Candlewick trades in the background"
            })
        }
    }

    companion object {
        private const val CHANNEL = "trading"
        private const val NOTIFICATION_ID = 7
        const val ACTION_STOP = "com.candlewick.app.STOP"
    }
}
