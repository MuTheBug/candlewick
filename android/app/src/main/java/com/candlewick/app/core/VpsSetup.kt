package com.candlewick.app.core

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.os.Process
import com.candlewick.app.RestartActivity
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.withContext
import org.json.JSONObject
import java.io.File

/**
 * Pairing with the user's VPS, and moving the setup (settings, API keys,
 * the strategy, trading) between this phone and the server. Whoever hands over
 * stops trading first, so the account is never traded from two places.
 */
object VpsSetup {
    /** What the server says about itself and its trading (from /v1/hello and /v1/events). */
    data class ServerInfo(
        val version: String,
        val exchange: String,
        val trading: Boolean,
        val summary: String,
    )

    suspend fun check(cfg: VpsConfig): Pair<ServerInfo?, String> = withContext(Dispatchers.IO) {
        val c = RemoteClient(cfg)
        val hello = c.get("/v1/hello", 20)
        if (!hello.ok) return@withContext null to hello.error
        val h = hello.json()
        if (h.optString("app") != "candlewick-server") return@withContext null to "${cfg.label} is not a Candlewick server"
        val ev = c.get("/v1/events?since=-1&wait=0", 20)
        val s = ServerSummary.parse(if (ev.ok) ev.json().optJSONObject("summary") else null)
        ServerInfo(h.optString("version"), h.optString("exchange"), s.trading, s.line()) to ""
    }

    /**
     * Sends this phone's setup to the server, which restarts with it. The phone's engine stops
     * trading as it hands over; if the server cannot take it, trading carries on here.
     */
    suspend fun moveToServer(cfg: VpsConfig, replace: Boolean, serverVersion: String = ""): String = withContext(Dispatchers.IO) {
        // An older server does not have the strategy, or would trade an earlier version of it.
        if (ServerVersion.older(serverVersion, ServerVersion.HOURLY))
            return@withContext "The server runs $serverVersion. Update it to ${ServerVersion.HOURLY} or later, then move your setup."
        val vol = Repo.call("strategyStatus").optJSONObject("settings")?.optDouble("targetVol", 0.0) ?: 0.0
        if (vol > 0.801 && ServerVersion.older(serverVersion, ServerVersion.EXTREME))
            return@withContext "The server runs $serverVersion, which does not know the risk Extreme. Update it to ${ServerVersion.EXTREME} or later, then move your setup."
        val export = Repo.call("exportSetup")
        if (export.has("error")) return@withContext "This phone could not pack its setup: ${export.optString("error")}"
        val body = JSONObject().put("files", export.getJSONObject("files")).put("replace", replace)
        val r = RemoteClient(cfg).post("/v1/import", body.toString(), timeoutSec = 120)
        if (r.ok) return@withContext ""
        val error = if (r.status == 409) "The server is trading right now" else r.error
        if (!export.optBoolean("trading")) return@withContext error
        suspend fun tradeHereAgain(): String {
            Repo.call("resumeTrading", "env" to export.optInt("env"), "strategy" to true)
            return "$error. Trading carries on on this phone."
        }
        // The request never left the phone, or the server said no: trading goes on here as before.
        if (r.status != 0 || r.error.startsWith("Cannot reach") || r.error.startsWith("Cannot find")) return@withContext tradeHereAgain()
        // The answer was lost on the way: the server may have taken over (it restarts right after).
        // Whatever happened, the account must not be traded from both places.
        repeat(5) {
            delay(2_500)
            val (info, _) = check(cfg)
            if (info != null) return@withContext if (info.trading) "" else tradeHereAgain()
        }
        "The server did not answer, so trading is paused on this phone. Open Settings > Run on my VPS to try again."
    }

    /** Fetches the server's setup (the server stops trading as it hands over) into this phone's storage. */
    suspend fun moveToPhone(context: Context): String = withContext(Dispatchers.IO) {
        val export = Repo.call("exportSetup")
        if (export.has("error")) return@withContext "The server could not pack its setup: ${export.optString("error")}"
        val files = export.optJSONObject("files") ?: return@withContext "The server sent no setup"
        val root = context.filesDir.canonicalFile
        for (rel in files.keys()) {
            val f = File(root, rel).canonicalFile
            // Only the engine's own files, inside the app's storage.
            if (!f.path.startsWith(root.path + File.separator) || !(rel.startsWith("config/candlewick/") || rel.startsWith("data/candlewick/")))
                continue
            if (rel.startsWith("data/candlewick/compare_")) continue  // the paper comparison of a server before 0.25.0
            f.parentFile?.mkdirs()
            val tmp = File(f.path + ".tmp")
            tmp.writeText(files.getString(rel))
            if (!tmp.renameTo(f)) {
                tmp.delete()
                return@withContext "Could not save ${f.name} on this phone"
            }
        }
        // What was not trading on the server does not start here either.
        val keep = "data/candlewick/flow_keep_running.json"
        if (!files.has(keep)) File(root, keep).delete()
        ""
    }

    /** From now on everything runs on [cfg]; the app restarts so this phone's engine stays off. */
    fun useServer(activity: Activity, cfg: VpsConfig) {
        Repo.shutdownLocal()
        ServerAlarm.forget(activity)
        Vps.save(activity, cfg)
        restart(activity)
    }

    /** Back to running everything on this phone; the app restarts so the engine starts here. */
    fun usePhone(activity: Activity) {
        Vps.clear(activity)
        ServerAlarm.forget(activity)
        restart(activity)
    }

    /**
     * Starts the app again in a fresh process: the engine is built to start once
     * per process. A tiny activity in a separate process opens the app again.
     */
    fun restart(activity: Activity) {
        activity.startActivity(
            Intent(activity, RestartActivity::class.java)
                .putExtra(RestartActivity.EXTRA_PID, Process.myPid())
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK),
        )
        activity.finishAffinity()
        Runtime.getRuntime().exit(0)
    }
}
