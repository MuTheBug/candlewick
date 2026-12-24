package com.candlewick.app.service

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import com.candlewick.app.core.Background
import com.candlewick.app.core.Repo
import com.candlewick.app.core.ServerAlarm
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch

/**
 * Brings trading back after the phone restarts, the app is updated, or the
 * keep-alive alarm finds the app was stopped. Starting the process already
 * starts the engine, which resumes trading if the user never stopped it;
 * this makes sure the foreground service runs with it.
 */
class KeepAliveReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        val app = context.applicationContext
        if (!Background.wanted(app)) {
            Background.cancelKeepAlive(app)
            return
        }
        Repo.start(app)
        Background.startService(app)
        if (intent.action != WATCH || !Repo.remote) return
        val done = goAsync()  // the phone stays awake until then
        CoroutineScope(Dispatchers.IO).launch {
            runCatching { ServerAlarm.look(app) }
            Background.scheduleWatch(app)
            done.finish()
        }
    }

    companion object {
        const val ACTION = "com.candlewick.app.KEEP_ALIVE"
        const val WATCH = "com.candlewick.app.WATCH_SERVER"
    }
}
