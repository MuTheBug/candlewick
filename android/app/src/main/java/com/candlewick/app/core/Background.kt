package com.candlewick.app.core

import android.annotation.SuppressLint
import android.app.Activity
import android.app.AlarmManager
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.PowerManager
import android.os.SystemClock
import android.provider.Settings
import androidx.core.content.ContextCompat
import com.candlewick.app.service.KeepAliveReceiver
import com.candlewick.app.service.TradingService
import java.io.File

/**
 * Keeps trading alive until the user stops it: Android may kill a background
 * app (low memory, battery savers, a swipe from recents on some phones), so
 * the engine remembers that trading was on (flow_keep_running.json) and these
 * helpers bring the app back: a sticky foreground service, a keep-alive alarm,
 * a restart after reboot or update, and the battery-optimization exemption.
 */
object Background {
    private const val KEEPALIVE_MS = 15 * 60 * 1000L

    /**
     * True while the service must run: trading here that the user has not stopped (the engine writes
     * flow_keep_running.json), or a VPS this phone listens to for updates and alerts.
     */
    fun wanted(context: Context) = Vps.active(context) || KEEP_RUNNING.any { File(context.filesDir, "data/candlewick/$it").exists() }

    /** The strategy is on; or, right after an update, an old one was (the engine then says it was removed). */
    private val KEEP_RUNNING = listOf("flow_keep_running.json", "keep_running.json", "odds_keep_running.json", "gainers_keep_running.json",
        "echo_keep_running.json")

    fun ignoringBatteryOptimizations(context: Context): Boolean =
        (context.getSystemService(Context.POWER_SERVICE) as PowerManager).isIgnoringBatteryOptimizations(context.packageName)

    /** Asks Android (one system dialog) to let the app run without battery restrictions. */
    @SuppressLint("BatteryLife")  // an automated trading app is what this exemption exists for
    fun askToIgnoreBatteryOptimizations(activity: Activity) {
        if (ignoringBatteryOptimizations(activity)) return
        val direct = Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS, Uri.parse("package:" + activity.packageName))
        runCatching { activity.startActivity(direct) }
            .onFailure { runCatching { activity.startActivity(Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS)) } }
    }

    /** Starts (or re-attaches to) the foreground service; safe to call often. */
    fun startService(context: Context) {
        runCatching { ContextCompat.startForegroundService(context, Intent(context, TradingService::class.java)) }
    }

    private fun alarmIntent(context: Context): PendingIntent =
        PendingIntent.getBroadcast(context, 0, Intent(context, KeepAliveReceiver::class.java).setAction(KeepAliveReceiver.ACTION),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT)

    /** A wake-up every 15 minutes that restarts trading if Android stopped the app. */
    fun scheduleKeepAlive(context: Context) {
        val am = context.getSystemService(AlarmManager::class.java) ?: return
        am.setInexactRepeating(AlarmManager.ELAPSED_REALTIME_WAKEUP, SystemClock.elapsedRealtime() + KEEPALIVE_MS, KEEPALIVE_MS,
            alarmIntent(context))
    }

    /**
     * The next look at the VPS. In deep sleep the service's connection to it sleeps too, and a server that is gone wakes nobody:
     * this alarm does, also then. Sooner when the last look found it silent.
     */
    fun scheduleWatch(context: Context) {
        val am = context.getSystemService(AlarmManager::class.java) ?: return
        val wait = if (ServerAlarm.counting(context)) KEEPALIVE_MS / 3 else KEEPALIVE_MS
        am.setAndAllowWhileIdle(AlarmManager.ELAPSED_REALTIME_WAKEUP, SystemClock.elapsedRealtime() + wait,
            PendingIntent.getBroadcast(context, 2, Intent(context, KeepAliveReceiver::class.java).setAction(KeepAliveReceiver.WATCH),
                PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT))
    }

    /** A one-off wake-up soon, used when the app's task is swiped away. */
    fun scheduleSoon(context: Context, delayMs: Long = 5_000) {
        val am = context.getSystemService(AlarmManager::class.java) ?: return
        am.setAndAllowWhileIdle(AlarmManager.ELAPSED_REALTIME_WAKEUP, SystemClock.elapsedRealtime() + delayMs,
            PendingIntent.getBroadcast(context, 1, Intent(context, KeepAliveReceiver::class.java).setAction(KeepAliveReceiver.ACTION),
                PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT))
    }

    fun cancelKeepAlive(context: Context) {
        context.getSystemService(AlarmManager::class.java)?.cancel(alarmIntent(context))
    }
}
