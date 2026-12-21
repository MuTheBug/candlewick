package com.haras.guards

import android.app.Application
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import com.haras.guards.data.AppDatabase
import com.haras.guards.data.Prefs
import com.haras.guards.ui.AppNav
import com.haras.guards.ui.GuardTheme
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.launch

class GuardApp : Application() {
    val db: AppDatabase by lazy { AppDatabase.build(this) }

    /** Outlives screens, so a save started just before navigating away still finishes. */
    val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)

    override fun onCreate() {
        super.onCreate()
        instance = this
        Prefs.init(this)
    }

    companion object {
        lateinit var instance: GuardApp
    }
}

fun dao(): AppDatabase = GuardApp.instance.db

/** Runs a database write in the background. */
fun io(block: suspend () -> Unit) {
    GuardApp.instance.scope.launch { block() }
}

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        setContent { GuardTheme { AppNav() } }
    }
}
