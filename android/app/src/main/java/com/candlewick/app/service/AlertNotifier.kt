package com.candlewick.app.service

import android.Manifest
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import androidx.core.app.NotificationCompat
import androidx.core.content.ContextCompat
import com.candlewick.app.MainActivity
import com.candlewick.app.R
import com.candlewick.app.core.Alert

/**
 * The Auto Trader's trades, problems and daily summaries as notifications,
 * from this phone's engine or from the user's VPS. Each kind has its own
 * channel, so the user can mute daily summaries and keep problems loud.
 */
object AlertNotifier {
    private const val TRADES = "alerts_trades"
    private const val PROBLEMS = "alerts_problems"
    private const val DAILY = "alerts_daily"
    private const val GROUP = "candlewick_alerts"
    private const val BASE_ID = 1000

    fun ensureChannels(context: Context) {
        val nm = context.getSystemService(NotificationManager::class.java) ?: return
        fun add(id: String, name: String, importance: Int, desc: String) {
            if (nm.getNotificationChannel(id) == null)
                nm.createNotificationChannel(NotificationChannel(id, name, importance).apply { description = desc })
        }
        add(TRADES, "Trades", NotificationManager.IMPORTANCE_DEFAULT, "Each trade the Auto Trader opens or closes")
        add(PROBLEMS, "Problems", NotificationManager.IMPORTANCE_HIGH, "When trading stops or something needs you")
        add(DAILY, "Daily summary", NotificationManager.IMPORTANCE_LOW, "The Auto Trader's day in one line")
    }

    private fun allowed(context: Context) = Build.VERSION.SDK_INT < 33 ||
        ContextCompat.checkSelfPermission(context, Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED

    private fun open(context: Context): PendingIntent = PendingIntent.getActivity(context, 2,
        Intent(context, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP), PendingIntent.FLAG_IMMUTABLE)

    /** Shows [alerts] (oldest first); many at once (after a while offline) become one summary. */
    fun show(context: Context, alerts: List<Alert>, fromServer: Boolean) {
        if (alerts.isEmpty() || !allowed(context)) return
        ensureChannels(context)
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
