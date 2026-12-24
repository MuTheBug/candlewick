package com.candlewick.app.service

import android.Manifest
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.media.AudioAttributes
import android.media.RingtoneManager
import android.os.Build
import androidx.core.app.NotificationCompat
import androidx.core.content.ContextCompat
import com.candlewick.app.MainActivity
import com.candlewick.app.R
import com.candlewick.app.core.Alert
import com.candlewick.app.core.Repo
import com.candlewick.app.core.ServerAlarm
import com.candlewick.app.core.ServerWatch

/**
 * The strategy's trades, problems and daily summaries as notifications,
 * from this phone's engine or from the user's VPS. Each kind has its own
 * channel, so the user can mute daily summaries and keep problems loud.
 * What cannot wait (nobody trades, or looks after the positions) rings like
 * an alarm clock, also when the phone is silent.
 */
object AlertNotifier {
    private const val TRADES = "alerts_trades"
    private const val PROBLEMS = "alerts_problems"
    private const val DAILY = "alerts_daily"
    private const val ALARM = "alerts_alarm"
    private const val GROUP = "candlewick_alerts"
    private const val BASE_ID = 1000
    private const val SERVER_ID = BASE_ID - 2
    private const val TEST_ID = BASE_ID - 3

    fun ensureChannels(context: Context) {
        val nm = context.getSystemService(NotificationManager::class.java) ?: return
        fun add(id: String, name: String, importance: Int, desc: String) {
            if (nm.getNotificationChannel(id) == null)
                nm.createNotificationChannel(NotificationChannel(id, name, importance).apply { description = desc })
        }
        add(TRADES, "Trades", NotificationManager.IMPORTANCE_DEFAULT, "Each time the strategy trades")
        add(PROBLEMS, "Problems", NotificationManager.IMPORTANCE_HIGH, "When trading stops or something needs you")
        add(DAILY, "Daily summary", NotificationManager.IMPORTANCE_LOW, "The strategy's day in one line")
        if (nm.getNotificationChannel(ALARM) == null)
            nm.createNotificationChannel(NotificationChannel(ALARM, "Alarm", NotificationManager.IMPORTANCE_HIGH).apply {
                description = "Rings when nobody trades or looks after the positions"
                setSound(RingtoneManager.getDefaultUri(RingtoneManager.TYPE_ALARM) ?: RingtoneManager.getDefaultUri(RingtoneManager.TYPE_NOTIFICATION),
                    AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_ALARM).setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION).build())
                enableVibration(true)
                vibrationPattern = longArrayOf(0, 800, 400, 800, 400, 800)
                setBypassDnd(true)  // where the user lets it
            })
    }

    private fun alarm(context: Context, id: Int, title: String, text: String, at: Long = System.currentTimeMillis()) {
        if (!allowed(context)) return
        ensureChannels(context)
        context.getSystemService(NotificationManager::class.java)?.notify(id, NotificationCompat.Builder(context, ALARM)
            .setSmallIcon(R.drawable.ic_notification)
            .setContentTitle(title)
            .setContentText(text)
            .setStyle(NotificationCompat.BigTextStyle().bigText(text))
            .setCategory(NotificationCompat.CATEGORY_ALARM)
            .setPriority(NotificationCompat.PRIORITY_MAX)
            .setWhen(at)
            .setShowWhen(true)
            .setContentIntent(open(context))
            .setAutoCancel(true)
            .setColor(0xFFFF6B6B.toInt())
            .build())
    }

    /** The VPS has been silent for [ms] while this phone is online. */
    fun serverSilent(context: Context, ms: Long, why: String) = alarm(context, SERVER_ID, "Your VPS does not answer",
        "No answer for ${duration(ms)}, while this phone is online. Try another network first (mobile data instead of Wi-Fi). If it is down, nobody trades or " +
            "looks after your positions: restart it at your provider. If that takes long, close the positions in the Bybit app.\n$why")

    fun serverBack(context: Context, ms: Long) {
        val nm = context.getSystemService(NotificationManager::class.java) ?: return
        nm.cancel(SERVER_ID)
        if (!allowed(context)) return
        ensureChannels(context)
        nm.notify(SERVER_ID, NotificationCompat.Builder(context, TRADES)
            .setSmallIcon(R.drawable.ic_notification)
            .setContentTitle("Your VPS answers again")
            .setContentText("It did not for ${duration(ms)}.")
            .setContentIntent(open(context))
            .setAutoCancel(true)
            .setColor(0xFF569CFF.toInt())
            .build())
    }

    /** So that you know it when you hear it. False: Android does not let it ring. */
    fun testAlarm(context: Context): Boolean {
        ensureChannels(context)
        alarm(context, TEST_ID, "This is the alarm", "It rings when " + (if (Repo.remote) "your VPS does not answer or " else "") + "the strategy cannot trade.")
        return canRing(context)
    }

    fun canRing(context: Context): Boolean {
        val nm = context.getSystemService(NotificationManager::class.java) ?: return false
        return allowed(context) && nm.areNotificationsEnabled() && (nm.getNotificationChannel(ALARM)?.importance ?: 0) >= NotificationManager.IMPORTANCE_DEFAULT
    }

    fun duration(ms: Long): String {
        val m = ms / 60_000
        return if (m < 60) "$m minutes" else "${m / 60} h ${m % 60} min"
    }

    /** Of [alerts], those that ring: what cannot wait, unless it is long ago or was over soon after. */
    fun ringing(alerts: List<Alert>, now: Double): List<Alert> {
        val over = alerts.lastOrNull { it.text.contains("it works again, after") }?.seq ?: -1
        return alerts.filter { it.loud && it.seq > over && now - it.time < 4 * 3600 }
    }

    private fun allowed(context: Context) = Build.VERSION.SDK_INT < 33 ||
        ContextCompat.checkSelfPermission(context, Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED

    private fun open(context: Context): PendingIntent = PendingIntent.getActivity(context, 2,
        Intent(context, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP), PendingIntent.FLAG_IMMUTABLE)

    /** Shows [alerts] (oldest first); many at once (after a while offline) become one summary. */
    fun show(context: Context, alerts: List<Alert>, fromServer: Boolean) {
        if (alerts.isEmpty() || !allowed(context)) return
        ensureChannels(context)
        // This phone's own engine cannot reach Bybit while the phone is offline: nothing to ring for.
        val loud = ringing(alerts, System.currentTimeMillis() / 1000.0)
            .filter { fromServer || !it.text.contains("network:") || ServerAlarm.online(context) != ServerWatch.Online.No }
        for (a in loud) alarm(context, BASE_ID + (a.seq % 500).toInt(), if (fromServer) "The strategy needs you · VPS" else "The strategy needs you",
            a.text, (a.time * 1000).toLong())
        others(context, alerts - loud.toSet(), fromServer)
    }

    private fun others(context: Context, alerts: List<Alert>, fromServer: Boolean) {
        if (alerts.isEmpty()) return
        val nm = context.getSystemService(NotificationManager::class.java) ?: return
        val where = if (fromServer) "your VPS" else "this phone"
        if (alerts.size > 4) {
            val style = NotificationCompat.InboxStyle()
            alerts.takeLast(6).forEach { style.addLine(it.text) }
            style.setSummaryText("${alerts.size} updates from $where")
            val worst = if (alerts.any { it.kind == 1 }) PROBLEMS else TRADES
            nm.notify(BASE_ID - 1, NotificationCompat.Builder(context, worst)
                .setSmallIcon(R.drawable.ic_notification)
                .setContentTitle("${alerts.size} updates from $where")
                .setContentText(alerts.last().text)
                .setStyle(style)
                .setContentIntent(open(context))
                .setAutoCancel(true)
                .setColor(0xFF569CFF.toInt())
                .build())
            return
        }
        for (a in alerts) {
            val (channel, title) = when (a.kind) {
                0 -> TRADES to "Trade"
                1 -> PROBLEMS to "Needs your attention"
                else -> DAILY to "Daily summary"
            }
            nm.notify(BASE_ID + (a.seq % 500).toInt(), NotificationCompat.Builder(context, channel)
                .setSmallIcon(R.drawable.ic_notification)
                .setContentTitle(if (fromServer) "$title · VPS" else title)
                .setContentText(a.text)
                .setStyle(NotificationCompat.BigTextStyle().bigText(a.text))
                .setWhen((a.time * 1000).toLong())
                .setShowWhen(true)
                .setGroup(GROUP)
                .setContentIntent(open(context))
                .setAutoCancel(true)
                .setColor(if (a.kind == 1) 0xFFFF6B6B.toInt() else 0xFF569CFF.toInt())
                .build())
        }
    }

    // Where the phone is in each alert list, so a restart neither repeats nor misses any.
    fun lastSeen(context: Context, source: String): Long =
        context.getSharedPreferences("alerts", Context.MODE_PRIVATE).getLong(source, -1)

    fun setLastSeen(context: Context, source: String, seq: Long) {
        context.getSharedPreferences("alerts", Context.MODE_PRIVATE).edit().putLong(source, seq).apply()
    }
}
