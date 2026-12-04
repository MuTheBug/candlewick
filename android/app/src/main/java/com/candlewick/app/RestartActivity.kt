package com.candlewick.app

import android.app.Activity
import android.content.Intent
import android.os.Bundle
import android.os.Process

/**
 * Opens the app again in a fresh process, after switching between running
 * everything on this phone and on the user's VPS (the engine starts once per
 * process). It runs in a process of its own, so it outlives the old one.
 */
class RestartActivity : Activity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val pid = intent.getIntExtra(EXTRA_PID, -1)
        if (pid > 0 && pid != Process.myPid()) Process.killProcess(pid)
        startActivity(Intent(this, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TASK))
        finish()
        Runtime.getRuntime().exit(0)
    }

    companion object {
        const val EXTRA_PID = "pid"
        const val PROCESS_SUFFIX = ":restart"
    }
}
