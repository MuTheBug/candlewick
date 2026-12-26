package com.candlewick.app.ui.auto

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.ExpandLess
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material3.Icon
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.candlewick.app.core.AppState
import com.candlewick.app.core.Repo
import com.candlewick.app.core.ServerVersion
import com.candlewick.app.core.fixed
import com.candlewick.app.core.objects
import com.candlewick.app.core.rememberSaved
import com.candlewick.app.core.strings
import com.candlewick.app.core.time
import com.candlewick.app.ui.components.GhostButton
import com.candlewick.app.ui.components.Panel
import com.candlewick.app.ui.components.Pill
import com.candlewick.app.ui.components.SwitchRow
import com.candlewick.app.ui.theme.Palette
import kotlinx.coroutines.delay
import org.json.JSONObject

/** The four risk modes, least risk first. */
val RISK_MODES = listOf("conservative", "balanced", "aggressive", "gambler")

private fun modeColor(key: String): Color = when (key) {
    "conservative" -> Palette.Up
    "balanced" -> Palette.Accent
    "aggressive" -> Palette.Warn
    else -> Palette.Down
}

/** The risk setup's state from the settings: on, and its mode's name ("" when off). */
fun riskSetupOn(settings: JSONObject?): Boolean = settings?.optJSONObject("riskSetup")?.optBoolean("on") == true
fun riskSetupMode(settings: JSONObject?): String = settings?.optJSONObject("riskSetup")?.optString("modeName").orEmpty()

/**
 * Risk setup: one choice of how much risk to take (Conservative, Balanced, Aggressive,
 * Gambler) sets every risk setting of the Auto Trader, the Odds trader and the risk limits
 * for the balance, and sets them again when the balance moves 20%, once a day, and when
 * the mode or the account changes. The AI chooses inside the mode's bounds when it is on;
 * built-in rules otherwise.
 */
@Composable
fun RiskSetupPanel(state: AppState) {
    val remoteStatus by com.candlewick.app.core.RemoteLink.status.collectAsState()
    val oldServer = Repo.remote && ServerVersion.older(remoteStatus.version, ServerVersion.RISK_SETUP)
    var rs by remember { mutableStateOf<JSONObject?>(null) }
    var showChanges by rememberSaved("risk.changes", false)
    LaunchedEffect(oldServer) {
        while (!oldServer) {
            val r = Repo.call("riskSetup")
            if (!r.has("error")) rs = r
            delay(if (r.optBoolean("busy")) 1000 else 2500)
        }
    }
    fun set(vararg kv: Pair<String, Any>) = Repo.send("setRiskSetup", *kv, reloadSettings = true) { r -> if (!r.has("error")) rs = r }

    Panel {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text("Risk setup", style = MaterialTheme.typography.titleMedium)
                Text("One choice sets every risk setting for your balance", color = Palette.Dim,
                    style = MaterialTheme.typography.bodySmall)
            }
            val on = rs?.optBoolean("on") == true
            if (rs != null) Pill(if (on) rs!!.optString("modeName").uppercase() else "OFF",
                if (on) modeColor(rs!!.optString("mode")) else Palette.Dim, filled = on)
        }
        if (oldServer) {
            Text("Your VPS server is older than this app and has no risk setup yet.", color = Palette.Warn,
                style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
            com.candlewick.app.ui.settings.UpdateServer(remoteStatus.version)
            return@Panel
        }
        val r = rs ?: return@Panel
        val on = r.optBoolean("on")
        val mode = r.optString("mode", "balanced")
        SwitchRow("Decide every risk setting for me", on, { set("on" to it) },
            subtitle = if (on) "Risk per trade, leverage, trades at once, caps and the Odds trader's risk follow the mode and your balance"
                else "Off: you set the risk yourself below")
        val modes = r.optJSONArray("modes").objects()
        Column(verticalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.padding(top = 4.dp)) {
            for (rowModes in modes.chunked(2)) {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    for (m in rowModes) {
                        val key = m.optString("key")
                        val sel = key == mode
                        val c = modeColor(key)
                        Column(Modifier.weight(1f).clip(RoundedCornerShape(12.dp))
                            .background(if (sel) c.copy(alpha = 0.16f) else Palette.Raised)
                            .border(1.dp, if (sel) c else Palette.Line, RoundedCornerShape(12.dp))
                            .clickable { if (!sel) set("mode" to key) }
                            .padding(10.dp)) {
                            Text(m.optString("name"), fontWeight = FontWeight.SemiBold, color = if (sel) c else Palette.Text)
                            Text("${m.optString("risk")}% a trade · up to ${m.optInt("leverage")}x", color = Palette.Dim,
                                style = MaterialTheme.typography.bodySmall)
                        }
                    }
                }
            }
        }
        val blurb = modes.firstOrNull { it.optString("key") == mode }?.optString("blurb").orEmpty()
        Text(blurb, color = if (mode == "gambler") Palette.Down else Palette.Dim, style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(top = 8.dp))
        if (mode == "gambler") Text("Use Gambler only with money you can lose: a few losses in a row can take most of the balance.",
            color = Palette.Down, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
        if (state.aiEnabled) {
            SwitchRow("Let ${r.optString("aiName", state.aiName)} choose inside the mode", r.optBoolean("useAi", true), { set("useAi" to it) },
                subtitle = if (!r.optBoolean("aiReady")) "Add your AI key in Settings; until then built-in rules decide"
                    else "Off: built-in rules fit the mode to your balance")
        } else {
            Text("AI is off (Settings): built-in rules fit the mode to your balance.", color = Palette.Dim,
                style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
        }
        if (!on) return@Panel
        if (r.optBoolean("busy")) {
            Spacer(Modifier.height(8.dp))
            LinearProgressIndicator(Modifier.fillMaxWidth(), color = Palette.Violet)
        }
        val status = r.optString("status")
        if (status.isNotEmpty()) Text(status, color = Palette.Warn, style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(top = 6.dp))
        if (r.optDouble("lastAt", 0.0) > 0) {
            Column(Modifier.padding(top = 10.dp).fillMaxWidth().clip(RoundedCornerShape(12.dp)).background(Palette.Raised).padding(12.dp)) {
                val by = r.optString("lastBy")
                Text("Set ${r.optDouble("lastAt").time("dd MMM HH:mm")} for ${r.optDouble("lastEquity").fixed(2)} USDT" +
                    (r.optString("lastEnv").takeIf { it.isNotEmpty() }?.let { " ($it)" } ?: "") +
                    " by ${if (by == "rules") "the built-in rules" else by}",
                    style = MaterialTheme.typography.bodyMedium, fontWeight = FontWeight.SemiBold)
                Text(r.optString("lastReason"), color = Palette.Dim, style = MaterialTheme.typography.bodySmall,
                    modifier = Modifier.padding(top = 4.dp))
                val changes = r.optJSONArray("lastChanges").strings()
                Row(Modifier.fillMaxWidth().padding(top = 6.dp).clickable { showChanges = !showChanges },
                    verticalAlignment = Alignment.CenterVertically) {
                    Text(if (changes.isEmpty()) "Nothing needed to change" else "${changes.size} settings changed · see all settings",
                        color = Palette.Accent, style = MaterialTheme.typography.bodySmall, modifier = Modifier.weight(1f))
                    Icon(if (showChanges) Icons.Rounded.ExpandLess else Icons.Rounded.ExpandMore, null, tint = Palette.Dim)
                }
                AnimatedVisibility(showChanges) {
                    Column(Modifier.padding(top = 4.dp)) {
                        for (c in changes) Text("• $c", style = MaterialTheme.typography.bodySmall)
                        Spacer(Modifier.height(6.dp))
                        for (f in r.optJSONArray("fields").objects()) Row(Modifier.fillMaxWidth().padding(vertical = 1.dp)) {
                            Text(f.optString("label"), color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.weight(1f))
                            Text(f.optString("value"), style = MaterialTheme.typography.bodySmall, fontWeight = FontWeight.SemiBold)
                            Spacer(Modifier.width(6.dp))
                            Text("${f.optString("lo")}–${f.optString("hi")}", color = Palette.Faint, style = MaterialTheme.typography.bodySmall)
                        }
                    }
                }
            }
        }
        val next = r.optString("next")
        if (next.isNotEmpty()) Text(next + ".", color = Palette.Faint, style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(top = 8.dp))
        GhostButton(if (r.optBoolean("busy")) "Choosing…" else "Set it again now", { set("now" to true) },
            Modifier.fillMaxWidth().padding(top = 8.dp), enabled = !r.optBoolean("busy"))
    }
}

/** In place of risk controls while the risk setup sets them. */
@Composable
fun RiskSetByNote(mode: String, what: String = "These risk settings") {
    Text("$what are set by the risk setup ($mode) for your balance. Turn it off in the Auto tab to set them yourself.",
        color = Palette.Warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(vertical = 6.dp))
}

/** A setting shown, not changed (the risk setup sets it). */
@Composable
fun LockedRow(title: String, value: String) {
    Row(Modifier.fillMaxWidth().padding(vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(title, style = MaterialTheme.typography.bodyLarge, modifier = Modifier.weight(1f))
        Text(value, fontWeight = FontWeight.SemiBold, color = Palette.Dim)
    }
}
