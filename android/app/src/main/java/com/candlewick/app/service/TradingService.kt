package com.candlewick.app.service

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder
import android.os.PowerManager
import androidx.core.app.NotificationCompat
import androidx.core.app.ServiceCompat
import com.candlewick.app.MainActivity
import com.candlewick.app.R
import com.candlewick.app.core.Background
import com.candlewick.app.core.Repo
import com.candlewick.app.core.price
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch

/**
 * Keeps the app alive while it trades: a foreground notification (Android
 * stops background work otherwise), a partial wake lock so bar closes are not
 * missed with the screen off, START_STICKY so Android restarts it if it has
 * to kill it, and a keep-alive alarm as a second line. Only the user ends it:
 * Stop in the notification, in the Auto tab, or "Stop everything".
 */
class TradingService : Service() {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
    private var wakeLock: PowerManager.WakeLock? = null
    private var updating = false

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent?.action == ACTION_STOP) {
            // The user ends trading: the engine forgets to resume it.
            Repo.send("autoStop")
            Repo.send("runnerStop")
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
            scope.launch {
                while (isActive) {
                    val s = Repo.state.value
                    val text = when {
                        s.autoRunning && s.autoPinned > 0 && s.autoPairs > s.autoPinned ->
                            "${s.autoPinned} of your strategies + ${s.autoPairs - s.autoPinned} scanned pairs on ${s.env.short} · equity ${s.autoEquity.price(2)}"
                        s.autoRunning && s.autoPinned > 0 ->
                            "${s.autoPinned} of your strategies on ${s.env.short} · equity ${s.autoEquity.price(2)}"
                        s.autoRunning -> "Auto Trader on ${s.env.short} · ${s.autoPairs} pairs · equity ${s.autoEquity.price(2)}"
                        s.runnerRunning -> "${s.runnerName} on ${s.runnerSymbol} (${s.env.short}) · ${s.runnerStatus}"
                        else -> "Starting..."
                    }
                    getSystemService(NotificationManager::class.java).notify(NOTIFICATION_ID, build(text))
                    delay(15_000)
                }
            }
        }
        return START_STICKY
    }

    override fun onTaskRemoved(rootIntent: Intent?) {
        // Swiped away from recent apps: keep going; if the phone kills the process anyway, come back.
        if (Background.wanted(this)) Background.scheduleSoon(this)
        super.onTaskRemoved(rootIntent)
    }

    override fun onDestroy() {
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
