package com.candlewick.app

import android.app.Application
import android.content.Intent
import androidx.core.content.ContextCompat
import com.candlewick.app.core.Repo
import com.candlewick.app.service.TradingService
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.map

class App : Application() {
    override fun onCreate() {
        super.onCreate()
        val override = if (BuildConfig.DEBUG) getSharedPreferences("dev", MODE_PRIVATE).getString("market", null) else null
        Repo.start(this, override)
        // Keep a foreground service while something trades, so Android does not stop it in the background.
        Repo.launch {
            Repo.state.map { it.autoRunning || it.runnerRunning }.distinctUntilChanged().collect { trading ->
                val intent = Intent(this@App, TradingService::class.java)
                if (trading) runCatching { ContextCompat.startForegroundService(this@App, intent) }
                else stopService(intent)
            }
        }
    }
}
