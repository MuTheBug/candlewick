package com.candlewick.app

import android.Manifest
import android.app.Application
import android.app.Notification
import android.app.NotificationManager
import android.content.Context
import android.media.AudioAttributes
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import androidx.test.core.app.ApplicationProvider
import androidx.test.ext.junit.runners.AndroidJUnit4
import com.candlewick.app.core.Alert
import com.candlewick.app.core.ApiKey
import com.candlewick.app.core.RemoteLink
import com.candlewick.app.core.ServerAlarm
import com.candlewick.app.core.ServerSummary
import com.candlewick.app.core.ServerWatch
import com.candlewick.app.core.ServerWatch.Online
import com.candlewick.app.service.AlertNotifier
import com.candlewick.app.ui.strategy.keyAdvice
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowNetworkCapabilities
import java.net.ServerSocket
import kotlin.concurrent.thread

/** When the phone rings: the VPS is silent, or the strategy says that it cannot do its work. */
@RunWith(AndroidJUnit4::class)
@Config(sdk = [35], application = Application::class)
class AlarmTest {
    private class Memory(override var trading: Boolean = true) : ServerWatch.Store {
        override var silentSince = 0L
        override var lastTry = 0L
        override var tries = 0
        override var rangAt = 0L
    }

    private val minute = 60_000L
    private val start = 1_800_000_000_000L

    /** The minutes at which it rings when the server answers none of the tries [from]..[to], one a minute. */
    private fun rings(w: ServerWatch, from: Int, to: Int, online: (Int) -> Online = { Online.Yes }) =
        (from..to).filter { w.silent(start + it * minute, online(it)) }

    @Test
    fun a_silent_server_rings_after_five_minutes_and_every_hour() {
        val m = Memory()
        val w = ServerWatch(m)
        assertEquals(listOf(5, 65, 125), rings(w, 0, 130))
        // Back: it says for how long, once.
        assertEquals(131 * minute, w.answered(start + 131 * minute, true))
        assertEquals(0L, w.answered(start + 132 * minute, true))
        // A short silence is nobody's business.
        assertEquals(emptyList<Int>(), rings(w, 200, 204))
        assertEquals(0L, w.answered(start + 205 * minute, null))
        assertEquals(listOf(215), rings(w, 210, 220))
    }

    @Test
    fun what_it_knows_outlives_the_app() {
        val m = Memory()
        val heard = (0..70).filter { ServerWatch(m).silent(start + it * minute, Online.Yes) }  // Android stops the app every minute
        assertEquals(listOf(5, 65), heard)
        assertEquals(71 * minute, ServerWatch(m).answered(start + 71 * minute, true))
    }

    @Test
    fun the_phones_own_internet_is_no_alarm() {
        // Offline all night; back in the morning, the first tries still fail.
        val w = ServerWatch(Memory())
        assertEquals(emptyList<Int>(), rings(w, 0, 600) { Online.No })
        assertEquals(emptyList<Int>(), rings(w, 601, 604))
        // In and out of a tunnel: counted from the last time it was offline.
        assertEquals(listOf(611), rings(w, 605, 620) { if (it == 605) Online.No else Online.Yes })
        // Nobody answers though Android says it is online: that may be the phone, so it waits longer.
        assertEquals(listOf(20), rings(ServerWatch(Memory()), 0, 60) { Online.Maybe })
        // Rang already, then the phone went offline: it still tells how long it was when it is back.
        val m = Memory()
        val x = ServerWatch(m)
        assertEquals(listOf(5), rings(x, 0, 10))
        assertEquals(emptyList<Int>(), rings(x, 11, 200) { Online.No })
        assertEquals(201 * minute, x.answered(start + 201 * minute, true))
    }

    @Test
    fun while_the_phone_sleeps() {
        // It looks every ten to fifteen minutes; in between Android keeps the app from the internet.
        val w = ServerWatch(Memory())
        fun look(at: Int) = (1..ServerWatch.TRIES).any { w.silent(start + at * minute, Online.Yes) }
        assertFalse(look(0))
        assertEquals(emptyList<Int>(), rings(w, 1, 9) { Online.Asleep })
        assertTrue(look(10))
        assertFalse(look(25))
        // Two failures hours apart say nothing about the time between them.
        val y = ServerWatch(Memory())
        assertFalse(y.silent(start, Online.Yes))
        for (i in 1..3) assertFalse(y.silent(start + 300 * minute + i, Online.Yes))
        assertTrue(y.silent(start + 306 * minute, Online.Yes))
        // The clock was set back.
        val z = ServerWatch(Memory())
        assertEquals(listOf(105), rings(z, 100, 106))
        assertEquals(listOf(5), rings(z, 0, 6))
    }

    @Test
    fun nothing_at_stake_no_alarm() {
        val m = Memory(trading = false)
        val w = ServerWatch(m)
        assertEquals(emptyList<Int>(), rings(w, 0, 300))
        w.answered(start, true)
        assertTrue(m.trading)
        assertEquals(listOf(5), rings(w, 0, 10))
        w.answered(start + 11 * minute, null)  // a bare hello does not say: as before
        assertTrue(m.trading)
        // It trades, or positions are open; from the server's summary.
        fun stake(json: String) = ServerSummary.parse(JSONObject(json)).atStake
        assertTrue(stake("""{"env":3,"strategy":{"running":true}}"""))
        assertTrue(stake("""{"env":3,"strategy":{"running":false},"positions":2}"""))
        assertFalse(stake("""{"env":3,"strategy":{"running":false},"positions":0}"""))
        assertEquals("Needs you: it cannot trade", ServerSummary.parse(JSONObject("""{"env":3,"strategy":{"running":true,"trouble":"it cannot trade"}}""")).line())
    }

    private val app get() = ApplicationProvider.getApplicationContext<Application>()
    private val nm get() = app.getSystemService(NotificationManager::class.java)
    private fun shown(): List<Notification> = shadowOf(nm).allNotifications
    private fun text(n: Notification) = n.extras.getCharSequence(Notification.EXTRA_TEXT).toString()

    @Test
    fun what_cannot_wait_rings_like_an_alarm_clock() {
        AlertNotifier.show(app, listOf(Alert(1, now(), 1, "[LIVE] Strategy: no key", true)), fromServer = true)
        assertTrue(shown().isEmpty())  // not allowed to show any
        assertFalse(AlertNotifier.testAlarm(app))
        shadowOf(app).grantPermissions(Manifest.permission.POST_NOTIFICATIONS)

        // Among many others after a while offline: those fold into one, this rings by itself.
        val many = (2L..9L).map { Alert(it, now(), 0, "[LIVE] Strategy rebalanced $it") } + Alert(10, now(), 1, "[LIVE] Strategy: Bybit does not accept its API key", true)
        AlertNotifier.show(app, many, fromServer = true)
        assertEquals(2, shown().size)
        val alarm = shown().single { it.channelId == "alerts_alarm" }
        assertEquals("[LIVE] Strategy: Bybit does not accept its API key", text(alarm))
        assertEquals(Notification.CATEGORY_ALARM, alarm.category)
        assertEquals("alerts_trades", shown().single { it !== alarm }.channelId)
        val channel = nm.getNotificationChannel("alerts_alarm")
        assertEquals(NotificationManager.IMPORTANCE_HIGH, channel.importance)
        assertEquals(AudioAttributes.USAGE_ALARM, channel.audioAttributes.usage)
        assertNotNull(channel.sound)
        assertTrue(channel.shouldVibrate())
        assertTrue(AlertNotifier.canRing(app))
        nm.cancelAll()

        // Old, or over soon after: told, not rung.
        AlertNotifier.show(app, listOf(Alert(11, now() - 5 * 3600, 1, "long ago", true), Alert(12, now(), 1, "[LIVE] Strategy: it cannot trade", true),
            Alert(13, now(), 1, "[LIVE] Strategy: it works again, after 20 min")), fromServer = true)
        assertEquals(3, shown().size)
        assertTrue(shown().none { it.channelId == "alerts_alarm" })
        nm.cancelAll()

        // An older server does not say which cannot wait: as before.
        val old = RemoteLink.items(JSONObject("""{"seq":14,"items":[{"seq":14,"time":1.8e9,"kind":1,"text":"stopped"}]}"""))
        assertFalse(old.single().loud)
        assertTrue(RemoteLink.items(JSONObject("""{"items":[{"seq":15,"time":1.8e9,"kind":1,"text":"stopped","loud":true}]}""")).single().loud)
    }

    @Test
    fun the_phone_itself_offline_is_no_alarm_either() {
        // The strategy runs on this phone, which has no internet: Bybit cannot be reached, and nothing is wrong with the key.
        shadowOf(app).grantPermissions(Manifest.permission.POST_NOTIFICATIONS)
        val a = Alert(1, now(), 1, "[LIVE] Strategy: it cannot read its Bybit account (wallet: network: timeout)", true)
        online(false)
        AlertNotifier.show(app, listOf(a), fromServer = false)
        assertEquals("alerts_problems", shown().single().channelId)
        nm.cancelAll()
        online(true)
        AlertNotifier.show(app, listOf(a), fromServer = false)
        assertEquals("alerts_alarm", shown().single().channelId)
    }

    @Test
    fun the_watch_at_work() {
        shadowOf(app).grantPermissions(Manifest.permission.POST_NOTIFICATIONS)
        // Somebody else who answers, on this computer.
        val other = ServerSocket(0)
        val t = thread(isDaemon = true) {
            while (true) runCatching { other.accept() }.getOrNull()?.use { s ->
                s.getInputStream().read(ByteArray(4096))
                s.getOutputStream().write("HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n".toByteArray())
            } ?: break
        }
        val was = ServerAlarm.probe
        try {
            ServerAlarm.probe = "http://127.0.0.1:${other.localPort}/"
            online(false)
            assertEquals(Online.No, ServerAlarm.online(app))
            online(true)
            assertEquals(Online.Yes, ServerAlarm.online(app))  // whatever it says
            ServerAlarm.answered(app, true)
            // Silent for a minute only.
            assertEquals(Online.Yes, ServerAlarm.silent(app, "Cannot reach 1.2.3.4", tries = 3))
            assertTrue(ServerAlarm.counting(app))
            assertTrue(shown().isEmpty())
            // It was silent at the last look, six minutes ago, too.
            val prefs = app.getSharedPreferences("server_watch", Context.MODE_PRIVATE)
            prefs.edit().putLong("silentSince", System.currentTimeMillis() - 6 * minute).commit()
            ServerAlarm.silent(app, "Cannot reach 1.2.3.4")
            val n = shown().single()
            assertEquals("alerts_alarm", n.channelId)
            assertTrue(text(n), text(n).startsWith("No answer for 6 minutes, while this phone is online.") && text(n).endsWith("Cannot reach 1.2.3.4"))
            ServerAlarm.answered(app, true)
            assertEquals("It did not for 6 minutes.", text(shown().single()))
            assertEquals("alerts_trades", shown().single().channelId)
            assertFalse(ServerAlarm.counting(app))
            ServerAlarm.forget(app)
            assertFalse(prefs.getBoolean("trading", false))
            other.close()
            t.join(5000)
            assertEquals(Online.Maybe, ServerAlarm.online(app))
        } finally {
            ServerAlarm.probe = was
            other.close()
        }
        assertEquals("59 minutes", AlertNotifier.duration(59 * minute + 59_000))
        assertEquals("2 h 5 min", AlertNotifier.duration(125 * minute))
    }

    @Test
    fun what_to_do_about_the_key() {
        val t = 1_800_000_000.0  // 15 January 2027
        val day = 86400.0
        assertNull(keyAdvice(ApiKey(), "1.2.3.4", t))  // Bybit has not said yet, or the server is older
        assertNull(keyAdvice(ApiKey(known = true, tied = true, trades = true), "1.2.3.4", t))
        val free = keyAdvice(ApiKey(known = true, expires = t + 60 * day, trades = true), "1.2.3.4", t)!!
        assertFalse(free.soon)
        assertEquals("It works from anywhere and ends on 16 Mar 2027. On Bybit, under API, tie it to your VPS's IP address, 1.2.3.4: " +
            "then nobody else can use it, and it does not end.", free.text)
        assertTrue(keyAdvice(ApiKey(known = true), "my.server.org", t)!!.text.contains("tie it to your VPS's IP address: then"))
        assertNull(keyAdvice(ApiKey(known = true, expires = t + 60 * day), null, t))  // a phone's address changes: nothing to tie it to
        val soon = keyAdvice(ApiKey(known = true, expires = t + 9 * day), null, t)!!
        assertTrue(soon.soon)
        assertEquals("It ends on 24 Jan 2027: without it the strategy can neither trade nor close anything. Renew it on Bybit, under API.", soon.text)
        assertTrue(keyAdvice(ApiKey(known = true, expires = t - day), "1.2.3.4", t)!!.text.startsWith("It has ended"))
        val s = com.candlewick.app.core.AppState.parse(JSONObject("""{"env":3,"account":{"valid":true,"equity":200,
            "key":{"known":true,"expires":1801000000,"tied":true,"trades":true,"transfers":false}}}"""))
        assertEquals(ApiKey(true, 1801000000.0, true, true, false), s.account.key)
        assertFalse(com.candlewick.app.core.AppState.parse(JSONObject("""{"env":3,"account":{"valid":true}}""")).account.key.known)
    }

    private fun now() = System.currentTimeMillis() / 1000.0

    private fun online(yes: Boolean) {
        val cm = app.getSystemService(ConnectivityManager::class.java)
        val caps = ShadowNetworkCapabilities.newInstance()
        if (yes) shadowOf(caps).addCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED)
        shadowOf(cm).setNetworkCapabilities(cm.activeNetwork, caps)
    }
}
