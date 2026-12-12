package com.candlewick.app

import android.Manifest
import android.content.pm.PackageManager
import android.graphics.Color
import android.os.Build
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.ui.Modifier
import androidx.core.content.ContextCompat
import com.candlewick.app.core.Background
import com.candlewick.app.core.Repo
import com.candlewick.app.ui.settings.PairRequest
import com.candlewick.app.ui.AppRoot
import com.candlewick.app.ui.theme.CandlewickTheme
import com.candlewick.app.ui.theme.Palette

class MainActivity : ComponentActivity() {
    private var afterPermission: (() -> Unit)? = null
    private val askNotifications = registerForActivityResult(ActivityResultContracts.RequestPermission()) {
        // Trading starts either way; without the permission the status notification is hidden.
        afterPermission?.invoke()
        afterPermission = null
        Background.askToIgnoreBatteryOptimizations(this)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // Debug builds: `adb shell am start -n com.candlewick.app/.MainActivity --es market http://10.0.2.2:8099`
        // reads market data from a local test server (takes effect on the next start).
        if (BuildConfig.DEBUG) intent?.getStringExtra("market")?.let {
            getSharedPreferences("dev", MODE_PRIVATE).edit().putString("market", it.ifBlank { null }).apply()
        }
        takePairingCode(intent)
        // Just paired with a VPS: its alerts arrive as notifications, so ask for them once.
        val prefs = getSharedPreferences("vps_ui", MODE_PRIVATE)
        if (Repo.remote && !prefs.getBoolean("askedBackground", false)) {
            prefs.edit().putBoolean("askedBackground", true).apply()
            prepareBackground {}
        }
        enableEdgeToEdge(
            statusBarStyle = SystemBarStyle.dark(Color.TRANSPARENT),
            navigationBarStyle = SystemBarStyle.dark(Color.TRANSPARENT),
        )
        setContent {
            CandlewickTheme {
                Box(Modifier.fillMaxSize().background(Palette.Bg).safeDrawingPadding()) {
                    AppRoot(beforeTrading = ::prepareBackground)
                }
            }
        }
    }

    override fun onNewIntent(intent: android.content.Intent) {
        super.onNewIntent(intent)
        takePairingCode(intent)
    }

    /** candlewick://pair?... (the VPS's QR code): Settings shows the server and asks before connecting. */
    private fun takePairingCode(intent: android.content.Intent?) {
        val data = intent?.data ?: return
        if (data.scheme == "candlewick" && data.host == "pair") PairRequest.code.value = data.toString()
    }

    override fun onStart() {
        super.onStart()
        Repo.foreground = true
    }

    override fun onStop() {
        Repo.foreground = false
        super.onStop()
    }

    /**
     * Before anything starts trading: the notification that keeps it alive must
     * be allowed (Android 13+), and Android should not restrict the app's battery
     * use, or it may stop trading in the background.
     */
    private fun prepareBackground(start: () -> Unit) {
        if (Build.VERSION.SDK_INT >= 33 &&
            ContextCompat.checkSelfPermission(this, Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
        ) {
            afterPermission = start
            askNotifications.launch(Manifest.permission.POST_NOTIFICATIONS)
        } else {
            start()
            Background.askToIgnoreBatteryOptimizations(this)
        }
    }
}
