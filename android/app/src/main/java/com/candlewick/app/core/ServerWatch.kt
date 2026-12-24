package com.candlewick.app.core

import android.content.Context
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.os.PowerManager
import com.candlewick.app.service.AlertNotifier
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.withContext
import okhttp3.OkHttpClient
import okhttp3.Request
import java.util.concurrent.TimeUnit

/**
 * When the phone has to ring because the VPS does not answer: while it trades there, nobody else would notice, and its
 * positions are on their own. Only what the phone sees while it is online itself counts. What it knows is kept, since Android
 * may stop the app at any time.
 */
class ServerWatch(private val store: Store) {
    /** Times are wall clock milliseconds, 0: it is not so. */
    interface Store {
        var silentSince: Long
        var lastTry: Long
        var tries: Int
        var rangAt: Long
        var trading: Boolean
    }

    /** The phone's own internet: [No] none, [Asleep] Android keeps the app from it while the phone sleeps, [Maybe] Android says there is one,
     *  [Yes] another server answered just now. */
    enum class Online { No, Asleep, Maybe, Yes }

    /** The server answered ([trading]: it trades or holds positions; null: it did not say). For how long it was silent if the phone rang, else 0. */
    fun answered(now: Long, trading: Boolean?): Long {
        val away = if (store.rangAt > 0 && store.silentSince > 0) maxOf(now - store.silentSince, 1L) else 0L
        if (store.silentSince != 0L) store.silentSince = 0
        if (store.tries != 0) store.tries = 0
        if (store.rangAt != 0L) store.rangAt = 0
        if (trading != null && trading != store.trading) store.trading = trading
        return away
    }

    /** It did not answer. True: ring now. */
    fun silent(now: Long, online: Online): Boolean {
        if (!store.trading) return false  // nothing is at stake
        if (online == Online.Asleep) return false  // says nothing about the server
        val rang = store.rangAt > 0
        if (online == Online.No) {  // the phone's own fault: what came before proves nothing
            if (!rang) store.silentSince = 0
            store.tries = 0
            return false
        }
        if (store.silentSince == 0L || now < store.silentSince) {
            store.silentSince = now
            store.tries = 0
        } else if (now - store.lastTry > GAP_MS) {  // nobody knows what happened in between
            if (!rang) store.silentSince = now
            store.tries = 0
        }
        store.lastTry = now
        store.tries += 1
        val long = if (online == Online.Yes) SURE_MS else UNSURE_MS
        if (store.tries < TRIES || now - store.silentSince < long) return false
        if (rang && now >= store.rangAt && now - store.rangAt < AGAIN_MS) return false
        store.rangAt = now
        return true
    }

    companion object {
        const val SURE_MS = 5 * 60_000L     // silent for so long while others answer
        const val UNSURE_MS = 20 * 60_000L  // or while nobody else could be reached, though Android says it is online
        const val AGAIN_MS = 60 * 60_000L   // and again every hour
        const val GAP_MS = 40 * 60_000L     // tries further apart do not belong together
        const val TRIES = 3
    }
}

/** The watch at work: what the service hears goes in, and while the phone sleeps an alarm clock asks the server itself. */
object ServerAlarm {
    private class Prefs(context: Context) : ServerWatch.Store {
        private val p = context.applicationContext.getSharedPreferences("server_watch", Context.MODE_PRIVATE)
        override var silentSince: Long
            get() = p.getLong("silentSince", 0)
            set(v) = p.edit().putLong("silentSince", v).apply()
        override var lastTry: Long
            get() = p.getLong("lastTry", 0)
            set(v) = p.edit().putLong("lastTry", v).apply()
        override var tries: Int
            get() = p.getInt("tries", 0)
            set(v) = p.edit().putInt("tries", v).apply()
        override var rangAt: Long
            get() = p.getLong("rangAt", 0)
            set(v) = p.edit().putLong("rangAt", v).apply()
        override var trading: Boolean
            get() = p.getBoolean("trading", false)
            set(v) = p.edit().putBoolean("trading", v).apply()
    }

    private val lock = Any()

    fun answered(context: Context, trading: Boolean?) = synchronized(lock) {
        val away = ServerWatch(Prefs(context)).answered(System.currentTimeMillis(), trading)
        if (away > 0) AlertNotifier.serverBack(context, away)
    }

    /** It did not answer, [tries] times. [why]: what went wrong, in words. Returns whether the phone is online itself. */
    fun silent(context: Context, why: String, online: ServerWatch.Online = online(context), tries: Int = 1): ServerWatch.Online =
        synchronized(lock) {
            val store = Prefs(context)
            repeat(tries) {
                val now = System.currentTimeMillis()
                if (ServerWatch(store).silent(now, online)) AlertNotifier.serverSilent(context, now - store.silentSince, why)
            }
            online
        }

    /**
     * Asks the server when nothing was heard from it for a while; the service's own connection sleeps when the phone does. Android
     * gives a sleeping phone about ten seconds of internet for it, so whether anyone else answers is asked at the same time.
     */
    suspend fun look(context: Context) = coroutineScope {
        val c = RemoteLink.client ?: return@coroutineScope
        if (System.currentTimeMillis() - RemoteLink.status.value.lastContactMs < QUIET_MS) return@coroutineScope
        val online = async(Dispatchers.IO) { online(context) }
        c.http.connectionPool.evictAll()  // those from before the sleep are dead
        val r = withContext(Dispatchers.IO) { c.get("/v1/hello", 9) }
        if (r.status > 0) answered(context, null)  // it runs, whatever it says
        else silent(context, r.error, online.await(), ServerWatch.TRIES)  // nine seconds of silence are as good as a few short tries
    }

    /** Its silence is being counted: look again soon. */
    fun counting(context: Context) = Prefs(context).let { it.trading && it.silentSince > 0 }

    /** The user took the phone off the server. */
    fun forget(context: Context) = synchronized(lock) {
        context.applicationContext.getSharedPreferences("server_watch", Context.MODE_PRIVATE).edit().clear().commit()
    }

    fun online(context: Context): ServerWatch.Online {
        val cm = context.getSystemService(ConnectivityManager::class.java) ?: return ServerWatch.Online.Maybe
        val caps = cm.getNetworkCapabilities(cm.activeNetwork)
        if (caps == null || !caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED)) {
            // While the phone sleeps, Android shows a working network as none to an app it keeps from it.
            val asleep = context.getSystemService(PowerManager::class.java)?.isDeviceIdleMode == true
            return if (asleep) ServerWatch.Online.Asleep else ServerWatch.Online.No
        }
        // Does anyone else answer? Whatever Bybit says, it says that this phone is online.
        val heard = runCatching {
            http.newCall(Request.Builder().url(probe).build()).execute().use { true }
        }.getOrDefault(false)
        return if (heard) ServerWatch.Online.Yes else ServerWatch.Online.Maybe
    }

    @Volatile internal var probe = "https://api.bybit.com/v5/market/time"
    private val http by lazy { OkHttpClient.Builder().callTimeout(4, TimeUnit.SECONDS).build() }
    private const val QUIET_MS = 4 * 60_000L
}
