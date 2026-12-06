package com.candlewick.app.ui.settings

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import com.candlewick.app.BuildConfig
import com.candlewick.app.core.AppState
import com.candlewick.app.core.Repo
import com.candlewick.app.core.TradeEnv
import com.candlewick.app.core.fixed
import com.candlewick.app.ui.components.BigButton
import com.candlewick.app.ui.components.Chip
import com.candlewick.app.ui.components.Field
import com.candlewick.app.ui.components.GhostButton
import com.candlewick.app.ui.components.Panel
import com.candlewick.app.ui.components.SectionTitle
import com.candlewick.app.ui.components.Segmented
import com.candlewick.app.ui.components.Stepper
import com.candlewick.app.ui.components.SwitchRow
import com.candlewick.app.ui.theme.Palette
import org.json.JSONObject

private data class Preset(val label: String, val name: String, val url: String, val model: String)

private val PRESETS = listOf(
    Preset("Claude", "Claude", "https://api.anthropic.com/v1", "claude-opus-5-5"),
    Preset("Qwen Token Plan", "Qwen", "https://token-plan.ap-southeast-1.maas.aliyuncs.com/compatible-mode/v1", "qwen4-max"),
    Preset("Qwen pay-as-you-go", "Qwen", "https://dashscope-intl.aliyuncs.com/compatible-mode/v1", "qwen4-max"),
    Preset("DeepSeek", "DeepSeek", "https://api.deepseek.com/v1", "deepseek-chat"),
    Preset("OpenRouter", "OpenRouter", "https://openrouter.ai/api/v1", ""),
)
private val CLAUDE_MODELS = listOf("claude-opus-5-5" to "Opus 5.5", "claude-sonnet-5-5" to "Sonnet 5.5", "claude-haiku-5-5" to "Haiku 5.5")
private val EFFORTS = listOf("low", "medium", "high", "xhigh", "max")

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun SettingsScreen(state: AppState, onClose: () -> Unit) {
    BackHandler(onBack = onClose)
    val settings by Repo.settings.collectAsState()
    val s = settings ?: JSONObject()
    val ai = s.optJSONObject("ai") ?: JSONObject()
    val limits = s.optJSONObject("limits") ?: JSONObject()
    val alerts = s.optJSONObject("alerts") ?: JSONObject()
    fun setAi(vararg kv: Pair<String, Any>) = Repo.send("setSettings", "ai" to kv.toMap(), reloadSettings = true)
    fun setLimit(k: String, v: Any) = Repo.send("setSettings", "limits" to mapOf(k to v), reloadSettings = true)

    var keyEnv by remember { mutableStateOf(TradeEnv.Demo) }
    var apiKey by remember { mutableStateOf("") }
    var apiSecret by remember { mutableStateOf("") }
    var keepKeys by remember { mutableStateOf(true) }
    var keyMsg by remember { mutableStateOf("") }
    var aiKey by remember { mutableStateOf("") }
    var baseUrl by remember(ai.optString("baseUrl")) { mutableStateOf(ai.optString("baseUrl")) }
    var model by remember(ai.optString("model")) { mutableStateOf(ai.optString("model")) }
    var name by remember(ai.optString("name")) { mutableStateOf(ai.optString("name")) }
    var tgToken by remember { mutableStateOf("") }
    var tgChat by remember(alerts.optString("chatId")) { mutableStateOf(alerts.optString("chatId")) }
    val isClaude = ai.optBoolean("isClaude")

    // Drawn above the app's scaffold, so it brings its own background and text color.
    androidx.compose.material3.Surface(Modifier.fillMaxSize(), color = Palette.Bg, contentColor = Palette.Text) {
    Column(Modifier.fillMaxSize().background(Palette.Bg)) {
        Row(Modifier.fillMaxWidth().padding(horizontal = 4.dp, vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = onClose) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, "back") }
            Text("Settings", style = MaterialTheme.typography.titleLarge)
        }
        LazyColumn(Modifier.fillMaxSize().imePadding(), state = com.candlewick.app.core.rememberSavedListState("settings.scroll"),
            contentPadding = PaddingValues(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            // ---- The user's own server
            item { VpsPanel(state) }
            // ---- Bybit
            item {
                Panel {
                    Text("Bybit API keys", style = MaterialTheme.typography.titleMedium)
                    Text("Create keys at bybit.com > API (Demo Trading or testnet.bybit.com for those). Give them Contract " +
                        "Orders/Positions permission only, never withdrawals.", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                    Spacer(Modifier.height(10.dp))
                    Segmented(listOf(TradeEnv.Demo, TradeEnv.Testnet, TradeEnv.Live), keyEnv, {
                        it.label.removePrefix("Bybit ") + if (state.hasKeys(it)) " ✓" else ""
                    }, { keyEnv = it; keyMsg = "" }, Modifier.fillMaxWidth(), colorOf = { Palette.env(it) })
                    Spacer(Modifier.height(10.dp))
                    Field("API key", apiKey, { apiKey = it })
                    Spacer(Modifier.height(8.dp))
                    Field("API secret", apiSecret, { apiSecret = it }, secret = true)
                    if (Repo.remote) SwitchRow("Remember on the server", keepKeys, { keepKeys = it },
                        subtitle = "Kept in the server's data folder, readable only by its service")
                    else SwitchRow("Remember on this phone", keepKeys, { keepKeys = it },
                        subtitle = "Kept in the app's private storage, excluded from backups")
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        BigButton("Save", {
                            Repo.send("setKeys", "env" to keyEnv.ordinal, "key" to apiKey, "secret" to apiSecret, "remember" to keepKeys) {
                                keyMsg = it.optString("error").ifEmpty { "Saved" }
                                if (!it.has("error")) { apiKey = ""; apiSecret = "" }
                            }
                        }, Modifier.weight(1f), enabled = apiKey.isNotBlank() && apiSecret.isNotBlank())
                        GhostButton("Test", { Repo.send("testKeys", "env" to keyEnv.ordinal) }, Modifier.weight(1f).height(52.dp),
                            enabled = state.hasKeys(keyEnv))
                    }
                    if (state.hasKeys(keyEnv)) GhostButton("Forget ${keyEnv.label} keys", {
                        Repo.send("setKeys", "env" to keyEnv.ordinal, "forget" to true)
                    }, Modifier.padding(top = 8.dp), color = Palette.Down)
                    val msg = keyMsg.ifEmpty { state.keyTest }
                    if (msg.isNotEmpty()) Text(msg, color = if (msg.startsWith("OK") || msg == "Saved") Palette.Up else Palette.Warn,
                        style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
                    Text("Your account must be a Unified Trading Account in one-way position mode (Bybit's default).",
                        color = Palette.Faint, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
                }
            }
            // ---- AI
            item {
                Panel {
                    Text("AI", style = MaterialTheme.typography.titleMedium)
                    Text("Reads the chart for Ask, designs strategies in the Lab and reviews the Auto Trader's scans.",
                        color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                    val aiOn = s.optBoolean("aiEnabled", true)
                    SwitchRow("Use AI", aiOn, { Repo.send("setSettings", "aiEnabled" to it, reloadSettings = true) },
                        subtitle = if (aiOn) "Ask AI, AI ideas in the Lab and the Auto Trader's AI modes"
                            else "OFF: no AI anywhere. The Auto Trader trades by its rules; the Odds trader never uses AI.")
                    if (aiOn) {
                    SectionTitle("Provider")
                    FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        for (p in PRESETS) Chip(p.label, baseUrl == p.url, {
                            baseUrl = p.url; model = p.model; name = p.name
                            setAi("name" to p.name, "baseUrl" to p.url, "model" to p.model)
                        }, color = if (p.name == "Claude") Palette.Violet else Palette.Accent)
                    }
                    Spacer(Modifier.height(10.dp))
                    if (isClaude) {
                        Text("Model", color = Palette.Dim, style = MaterialTheme.typography.labelMedium)
                        Spacer(Modifier.height(6.dp))
                        Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                            for ((id, label) in CLAUDE_MODELS) Chip(label, model == id, { model = id; setAi("model" to id) }, color = Palette.Violet)
                        }
                        Spacer(Modifier.height(10.dp))
                        Text("Effort", color = Palette.Dim, style = MaterialTheme.typography.labelMedium)
                        Spacer(Modifier.height(6.dp))
                        Segmented(EFFORTS, ai.optString("effort", "high").ifEmpty { "high" }, { it }, { setAi("effort" to it) }, Modifier.fillMaxWidth(),
                            colorOf = { Palette.Violet })
                        Text("Higher effort thinks longer and costs more per answer.", color = Palette.Faint,
                            style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
                    } else {
                        Field("Name", name, { name = it; setAi("name" to it) })
                        Spacer(Modifier.height(8.dp))
                        Field("Base URL", baseUrl, { baseUrl = it; setAi("baseUrl" to it) })
                        Spacer(Modifier.height(8.dp))
                        Field("Model", model, { model = it; setAi("model" to it) })
                    }
                    SectionTitle("API key")
                    Text(if (ai.optBoolean("hasKey")) "Key saved: ${ai.optString("keyHint")}" else "No key yet." +
                        if (isClaude) " Create one at platform.claude.com." else "",
                        color = if (ai.optBoolean("hasKey")) Palette.Up else Palette.Warn, style = MaterialTheme.typography.bodySmall)
                    Spacer(Modifier.height(6.dp))
                    Field("Paste API key", aiKey, { aiKey = it }, secret = true)
                    Spacer(Modifier.height(8.dp))
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        BigButton("Save key", { Repo.send("setAiKey", "key" to aiKey, reloadSettings = true) { aiKey = "" } }, Modifier.weight(1f),
                            enabled = aiKey.isNotBlank(), color = Palette.Violet)
                        GhostButton("Test", { Repo.send("testAi") }, Modifier.weight(1f).height(52.dp), enabled = ai.optBoolean("hasKey"))
                    }
                    if (state.aiTest.isNotEmpty()) Text(state.aiTest, color = if (state.aiTest.startsWith("OK")) Palette.Up else Palette.Warn,
                        style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
                    Stepper("Candles sent with a question", ai.optInt("candles", 150) / 10, 3..50, { setAi("candles" to it * 10) },
                        format = { "${it * 10}" })
                    }
                }
            }
            // ---- risk limits
            item {
                Panel {
                    Text("Risk limits", style = MaterialTheme.typography.titleMedium)
                    Text("Every order from a Strategy Lab strategy or the AI goes through these.", color = Palette.Dim,
                        style = MaterialTheme.typography.bodySmall)
                    val riskPct = limits.optDouble("maxRiskPerTradePct", 1.0)
                    if (com.candlewick.app.ui.auto.riskSetupOn(s)) {
                        com.candlewick.app.ui.auto.RiskSetByNote(com.candlewick.app.ui.auto.riskSetupMode(s), "Position, leverage, loss and trade limits")
                        val pct = com.candlewick.app.ui.components.pctStep(riskPct)
                        com.candlewick.app.ui.auto.LockedRow("Max position", "${limits.optDouble("maxPositionUsdt", 500.0).toInt()} $")
                        com.candlewick.app.ui.auto.LockedRow("Max leverage", "${limits.optInt("maxLeverage", 3)}x")
                        com.candlewick.app.ui.auto.LockedRow("Max loss per trade", pct)
                        com.candlewick.app.ui.auto.LockedRow("Trades per day", limits.optInt("maxTradesPerDay", 6).toString())
                        com.candlewick.app.ui.auto.LockedRow("Daily loss limit",
                            com.candlewick.app.ui.components.pctStep(limits.optDouble("maxDailyLossPct", 3.0)))
                    } else {
                    Stepper("Max position", (limits.optDouble("maxPositionUsdt", 500.0) / 50).toInt(), 1..400,
                        { setLimit("maxPositionUsdt", it * 50.0) }, format = { "${it * 50} $" })
                    Stepper("Max leverage", limits.optInt("maxLeverage", 3), 1..100, { setLimit("maxLeverage", it) }, format = { "${it}x" })
                    com.candlewick.app.ui.components.PctStepper("Max loss per trade", riskPct, com.candlewick.app.ui.components.RISK_STEPS,
                        { setLimit("maxRiskPerTradePct", it) }, subtitle = "% of equity")
                    if (riskPct > 5) com.candlewick.app.ui.components.RiskWarning(riskPct)
                    Stepper("Trades per day", limits.optInt("maxTradesPerDay", 6), 1..200, { setLimit("maxTradesPerDay", it) })
                    com.candlewick.app.ui.components.PctStepper("Daily loss limit", limits.optDouble("maxDailyLossPct", 3.0),
                        com.candlewick.app.ui.components.CAP_STEPS, { setLimit("maxDailyLossPct", it) },
                        subtitle = "The Auto Trader's caps switch turns this off for it")
                    }
                    SwitchRow("Stop-loss required", limits.optBoolean("requireStopLoss", true), { setLimit("requireStopLoss", it) })
                    SwitchRow("Allow shorts", limits.optBoolean("allowShorts", true), { setLimit("allowShorts", it) })
                    SwitchRow("Confirm real-money orders", s.optBoolean("confirmReal", true),
                        { Repo.send("setSettings", "confirmReal" to it, reloadSettings = true) })
                }
            }
            // ---- alerts
            item {
                Panel {
                    Text("Telegram alerts", style = MaterialTheme.typography.titleMedium)
                    Text("Entries, exits, pauses and a daily summary from the Auto Trader. Make a bot with @BotFather and get your chat id from @userinfobot.",
                        color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                    Spacer(Modifier.height(10.dp))
                    Field(if (alerts.optBoolean("hasToken")) "Bot token (saved)" else "Bot token", tgToken, { tgToken = it }, secret = true)
                    Spacer(Modifier.height(8.dp))
                    Field("Chat id", tgChat, { tgChat = it }, number = true)
                    Spacer(Modifier.height(8.dp))
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        BigButton("Save", {
                            val args = mutableListOf<Pair<String, Any?>>("chatId" to tgChat)
                            if (tgToken.isNotBlank()) args += "token" to tgToken
                            Repo.send("setTelegram", *args.toTypedArray(), reloadSettings = true) { tgToken = "" }
                        }, Modifier.weight(1f))
                        GhostButton("Send test", { Repo.send("testTelegram") }, Modifier.weight(1f).height(52.dp))
                    }
                    if (state.alertTest.isNotEmpty()) Text(state.alertTest, color = Palette.Dim, style = MaterialTheme.typography.bodySmall,
                        modifier = Modifier.padding(top = 8.dp))
                }
            }
            // ---- background
            item {
                val context = androidx.compose.ui.platform.LocalContext.current
                var unrestricted by remember { mutableStateOf(com.candlewick.app.core.Background.ignoringBatteryOptimizations(context)) }
                val lifecycle = androidx.lifecycle.compose.LocalLifecycleOwner.current
                androidx.compose.runtime.DisposableEffect(lifecycle) {
                    // Re-check when coming back from Android's settings.
                    val obs = androidx.lifecycle.LifecycleEventObserver { _, e ->
                        if (e == androidx.lifecycle.Lifecycle.Event.ON_RESUME)
                            unrestricted = com.candlewick.app.core.Background.ignoringBatteryOptimizations(context)
                    }
                    lifecycle.lifecycle.addObserver(obs)
                    onDispose { lifecycle.lifecycle.removeObserver(obs) }
                }
                Panel {
                    if (Repo.remote) {
                        Text("Alerts from your VPS", style = MaterialTheme.typography.titleMedium)
                        Text("Trading runs on your server. This phone keeps one light connection to it and shows its trades and " +
                            "problems as notifications, also when the app is closed.", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                    } else {
                        Text("Background trading", style = MaterialTheme.typography.titleMedium)
                        Text("Trading keeps running when you close the app, and starts again by itself after the phone restarts or " +
                            "Android stops the app, until you press Stop.", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                    }
                    Spacer(Modifier.height(10.dp))
                    Text(if (unrestricted) "Battery restrictions: off" else if (Repo.remote) "Battery restrictions: on (alerts may arrive late)"
                        else "Battery restrictions: on (Android may pause trading)",
                        color = if (unrestricted) Palette.Up else Palette.Warn, style = MaterialTheme.typography.bodyMedium)
                    if (!unrestricted) {
                        Spacer(Modifier.height(8.dp))
                        BigButton("Allow running in the background", {
                            (context as? android.app.Activity)?.let { com.candlewick.app.core.Background.askToIgnoreBatteryOptimizations(it) }
                        }, Modifier.fillMaxWidth())
                    }
                    Text("Some phones (Xiaomi, Huawei, Oppo, Vivo, Samsung with battery saver) also need Candlewick allowed to " +
                        "\"Autostart\" or set to \"Unrestricted\" in their own battery settings.", color = Palette.Faint,
                        style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
                }
            }
            // ---- about
            item {
                Panel {
                    Text("About", style = MaterialTheme.typography.titleMedium)
                    Text("Candlewick ${BuildConfig.VERSION_NAME} for Android. The same trading engine as the desktop app.",
                        color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                    Spacer(Modifier.height(8.dp))
                    Text("Crypto futures are leveraged and volatile, and no backtest or AI can predict markets. Start on Paper, " +
                        "then Bybit Demo. Only risk money you can afford to lose. No warranty.", color = Palette.Warn,
                        style = MaterialTheme.typography.bodySmall)
                }
            }
        }
    }
    }
}
