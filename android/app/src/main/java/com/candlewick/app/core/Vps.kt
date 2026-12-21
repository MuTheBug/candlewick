package com.candlewick.app.core

import android.content.Context
import java.net.URLDecoder

/**
 * The user's own server (candlewick-server on a VPS): where it is, the access
 * token, and the pin of its key. The pairing code the server prints carries all four:
 * candlewick://pair?host=H&port=P&token=T&pin=K
 */
data class VpsConfig(val host: String, val port: Int, val token: String, val pin: String) {
    /** For URLs: IPv6 addresses need brackets. */
    val base: String get() = "https://" + (if (host.contains(':')) "[$host]" else host) + ":" + port
    val label: String get() = (if (host.contains(':')) "[$host]" else host) + if (port == 8443) "" else ":$port"

    companion object {
        /**
         * Reads a pairing code, or null. Copying from a terminal can wrap the code over lines
         * and bring the text around it along, so spaces are dropped and the token and pin are
         * read at their exact length.
         */
        fun parse(code: String): VpsConfig? {
            val text = code.filterNot { it.isWhitespace() }
            val prefix = "candlewick://pair?"
            val start = text.indexOf(prefix)
            if (start < 0) return null
            val q = text.substring(start + prefix.length)
            fun param(name: String, pattern: String) = Regex("(?:^|&)$name=($pattern)").find(q)?.groupValues?.get(1)
            val host = param("host", "[^&]+")?.let { runCatching { URLDecoder.decode(it, "UTF-8") }.getOrNull() }
                ?.removePrefix("[")?.removeSuffix("]") ?: return null
            val port = param("port", "[^&]*")?.let { it.toIntOrNull() ?: return null } ?: 8443
            val token = param("token", "[A-Za-z0-9_-]{43}") ?: return null
            val pin = param("pin", "[A-Za-z0-9_-]{43}") ?: return null
            if (host.isEmpty() || host.length > 253 || !Regex("^[A-Za-z0-9.:_-]+$").matches(host)) return null
            if (port !in 1..65535) return null
            return VpsConfig(host, port, token, pin)
        }

        /** A host name or IP the user typed (for a changed address), or null. */
        fun cleanHost(text: String): String? {
            val h = text.trim().removePrefix("https://").removePrefix("http://").substringBefore('/').let {
                if (it.startsWith("[")) it.removePrefix("[").substringBefore(']') else it
            }
            return h.takeIf { it.isNotEmpty() && it.length <= 253 && Regex("^[A-Za-z0-9.:_-]+$").matches(it) }
        }
    }
}

/**
 * Whether this phone runs the engine itself or is the screen of the user's VPS.
 * Kept in the app's private storage, which is excluded from backups.
 */
object Vps {
    private const val PREFS = "vps"

    fun load(context: Context): VpsConfig? {
        val p = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        if (!p.getBoolean("active", false)) return null
        val host = p.getString("host", null) ?: return null
        val token = p.getString("token", null) ?: return null
        val pin = p.getString("pin", null) ?: return null
        return VpsConfig(host, p.getInt("port", 8443), token, pin)
    }

    fun active(context: Context) = load(context) != null

    fun save(context: Context, cfg: VpsConfig) {
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit()
            .putBoolean("active", true)
            .putString("host", cfg.host)
            .putInt("port", cfg.port)
            .putString("token", cfg.token)
            .putString("pin", cfg.pin)
            .commit()  // the process restarts right after: write it now
    }

    fun clear(context: Context) {
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit().clear().commit()
    }
}
