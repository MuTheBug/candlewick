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
import com.candlewick.app.core.Repo
import com.candlewick.app.ui.AppRoot
import com.candlewick.app.ui.theme.CandlewickTheme
import com.candlewick.app.ui.theme.Palette

class MainActivity : ComponentActivity() {
    private val askNotifications = registerForActivityResult(ActivityResultContracts.RequestPermission()) {
        // Trading starts either way; without the permission the status notification is hidden.
        Repo.send("autoStart")
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // Debug builds: `adb shell am start -n com.candlewick.app/.MainActivity --es market http://10.0.2.2:8099`
        // reads market data from a local test server (takes effect on the next start).
        if (BuildConfig.DEBUG) intent?.getStringExtra("market")?.let {
            getSharedPreferences("dev", MODE_PRIVATE).edit().putString("market", it.ifBlank { null }).apply()
        }
        enableEdgeToEdge(
            statusBarStyle = SystemBarStyle.dark(Color.TRANSPARENT),
            navigationBarStyle = SystemBarStyle.dark(Color.TRANSPARENT),
        )
        setContent {
            CandlewickTheme {
                Box(Modifier.fillMaxSize().background(Palette.Bg).safeDrawingPadding()) {
                    AppRoot(onStartAuto = ::startAuto)
                }
            }
        }
    }

    private fun startAuto() {
        if (Build.VERSION.SDK_INT >= 33 &&
            ContextCompat.checkSelfPermission(this, Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
        ) {
            askNotifications.launch(Manifest.permission.POST_NOTIFICATIONS)
        } else {
            Repo.send("autoStart")
        }
    }
}
