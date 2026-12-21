package com.candlewick.app

import android.app.Application
import android.content.Intent
import com.candlewick.app.core.Repo
import com.candlewick.app.service.TradingService
import com.candlewick.app.core.Background
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.filter
import kotlinx.coroutines.flow.map

class App : Application() {
    override fun onCreate() {
        super.onCreate()
        // The restart helper's own process only reopens the app: no engine there.
        if (getProcessName().endsWith(RestartActivity.PROCESS_SUFFIX)) return
        com.candlewick.app.core.Session.init(this)
        val override = if (BuildConfig.DEBUG) getSharedPreferences("dev", MODE_PRIVATE).getString("market", null) else null
        Repo.start(this, override)
        if (Repo.remote) {
            // Everything runs on the user's VPS: a light service keeps waiting for its updates and alerts.
            Background.startService(this)
            return
        }
        // Trading was on when the app last ran: the engine resumes it, the service keeps it alive.
        if (Background.wanted(this)) Background.startService(this)
        // Keep a foreground service while something trades, so Android does not stop it in the background.
        // It ends only when the user stops trading (the engine then forgets to resume it).
        Repo.launch {
            Repo.state.filter { it.ready }.map { it.autoRunning || it.runnerRunning || it.keepRunning || it.oddsRunning || it.oddsKeepRunning || it.gainersRunning || it.gainersKeepRunning ||
                it.echoRunning || it.echoKeepRunning }.distinctUntilChanged()
                .collect { trading ->
                    if (trading) {
                        Background.startService(this@App)
                    } else {
                        stopService(Intent(this@App, TradingService::class.java))
                        Background.cancelKeepAlive(this@App)
                    }
                }
        }
    }
}
