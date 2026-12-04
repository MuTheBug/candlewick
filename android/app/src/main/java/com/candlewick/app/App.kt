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
        com.candlewick.app.core.Session.init(this)
        val override = if (BuildConfig.DEBUG) getSharedPreferences("dev", MODE_PRIVATE).getString("market", null) else null
        Repo.start(this, override)
        // Trading was on when the app last ran: the engine resumes it, the service keeps it alive.
        if (Background.wanted(this)) Background.startService(this)
        // Keep a foreground service while something trades, so Android does not stop it in the background.
        // It ends only when the user stops trading (the engine then forgets to resume it).
        Repo.launch {
            Repo.state.filter { it.ready }.map { it.autoRunning || it.runnerRunning || it.keepRunning }.distinctUntilChanged()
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
