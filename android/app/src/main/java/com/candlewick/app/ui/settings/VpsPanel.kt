package com.candlewick.app.ui.settings

import android.app.Activity
import android.content.ClipboardManager
import android.content.Context
import android.content.ContextWrapper
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.candlewick.app.core.AppState
import com.candlewick.app.core.RemoteLink
import com.candlewick.app.core.ServerVersion
import com.candlewick.app.core.Repo
import com.candlewick.app.core.VpsConfig
import com.candlewick.app.core.VpsSetup
import com.candlewick.app.ui.components.BigButton
import com.candlewick.app.ui.components.Field
import com.candlewick.app.ui.components.GhostButton
import com.candlewick.app.ui.components.KeyValue
import com.candlewick.app.ui.components.Panel
import com.candlewick.app.ui.components.Pill
import com.candlewick.app.ui.components.SwitchRow
import com.candlewick.app.ui.theme.Palette
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.launch

/** A pairing code that arrived from outside (the server's QR code, a link): Settings opens with it. */
object PairRequest {
    val code = MutableStateFlow<String?>(null)
}

private tailrec fun Context.activity(): Activity? = when (this) {
    is Activity -> this
    is ContextWrapper -> baseContext.activity()
    else -> null
}

/** Settings > Run on my VPS: pair with the user's server, or see and manage the pairing. */
@Composable
fun VpsPanel(state: AppState) {
    val vps = Repo.vps
    if (vps != null) Connected(vps) else Pairing(state)
}

@Composable
private fun Pairing(state: AppState) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val pending by PairRequest.code.collectAsState()
    var code by remember { mutableStateOf("") }
    var busy by remember { mutableStateOf(false) }
    var msg by remember { mutableStateOf("") }
    var found by remember { mutableStateOf<Pair<VpsConfig, VpsSetup.ServerInfo>?>(null) }

    fun connect(text: String) {
        val cfg = VpsConfig.parse(text)
        if (cfg == null) {
            msg = "That is not a pairing code. On the server, run: sudo candlewick-pair"
            return
        }
        busy = true
        msg = "Checking ${cfg.label}..."
        scope.launch {
            val (info, err) = VpsSetup.check(cfg)
            busy = false
            if (info == null) msg = err else {
                msg = ""
                found = cfg to info
            }
        }
    }
    LaunchedEffect(pending) {
        pending?.let {
            code = it
            PairRequest.code.value = null
            connect(it)
        }
    }

    Panel {
        Text("Run on my VPS", style = MaterialTheme.typography.titleMedium)
        Text("Your own Linux server runs everything all the time: market data, the Auto Trader, the Lab and the AI. " +
            "This phone becomes its screen. Closing the app or losing signal interrupts nothing, and slow internet is fine. " +
            "Set up the server with one script (see server/README.md in the Candlewick source), then paste the code it shows.",
            color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
        Spacer(Modifier.height(10.dp))
        Field("Pairing code", code, { code = it; msg = "" }, placeholder = "candlewick://pair?host=...", singleLine = false)
        Spacer(Modifier.height(8.dp))
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
            BigButton(if (busy) "Checking..." else "Connect", { connect(code) }, Modifier.weight(1f), enabled = !busy && code.isNotBlank())
            GhostButton("Paste", {
                val clip = context.getSystemService(ClipboardManager::class.java)?.primaryClip
                val text = clip?.takeIf { it.itemCount > 0 }?.getItemAt(0)?.coerceToText(context)?.toString().orEmpty()
                if (text.isNotBlank()) {
                    code = text
                    msg = ""
                }
            }, Modifier.height(52.dp))
        }
        if (msg.isNotEmpty()) Text(msg, color = if (busy) Palette.Dim else Palette.Warn, style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(top = 8.dp))
    }

    found?.let { (cfg, info) ->
        val tradingHere = state.autoRunning || state.runnerRunning || state.keepRunning || state.oddsRunning || state.oddsKeepRunning ||
            state.gainersRunning || state.gainersKeepRunning || state.echoRunning || state.echoKeepRunning
        val oddsHere = state.oddsRunning || state.oddsKeepRunning
        val oddsMoves = !com.candlewick.app.core.ServerVersion.older(info.version, com.candlewick.app.core.ServerVersion.MOVE_ODDS)
        val gainersHere = state.gainersRunning || state.gainersKeepRunning
        val gainersMoves = !com.candlewick.app.core.ServerVersion.older(info.version, com.candlewick.app.core.ServerVersion.GAINERS)
        val echoHere = state.echoRunning || state.echoKeepRunning
        val echoMoves = !com.candlewick.app.core.ServerVersion.older(info.version, com.candlewick.app.core.ServerVersion.ECHO)
        var move by remember { mutableStateOf(true) }
        var working by remember { mutableStateOf(false) }
        AlertDialog(
            onDismissRequest = { if (!working) found = null },
            containerColor = Palette.Raised,
            title = { Text("Run everything on your VPS?") },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    KeyValue("Server", cfg.label)
                    KeyValue("Version", info.version.ifEmpty { "?" })
                    KeyValue("Bybit from the server", if (info.exchange == "ok") "reachable" else info.exchange.ifEmpty { "checking" },
                        valueColor = if (info.exchange == "ok") Palette.Up else Palette.Warn)
                    if (info.trading) KeyValue("The server is", info.summary.ifEmpty { "trading" }, valueColor = Palette.Warn)
                    Text("Only connect to a server you set up yourself.", color = Palette.Warn, style = MaterialTheme.typography.bodySmall)
                    SwitchRow("Move this phone's setup there", move, { move = it },
                        subtitle = "Settings, API keys, strategies and Lab results" +
                            (if (tradingHere) ". Trading moves too: this phone stops and the server carries on." else ".") +
                            (if (oddsHere && !oddsMoves) " The Odds trader stops here: this server is older than " +
                                "${com.candlewick.app.core.ServerVersion.MOVE_ODDS}, so start it there after updating the server." else "") +
                            (if (gainersHere && !gainersMoves) " The Gainers trader stops here: this server is older than " +
                                "${com.candlewick.app.core.ServerVersion.GAINERS} and has none; update the server, then start it there." else "") +
                            (if (echoHere && !echoMoves) " The Echo trader stops here and its positions stay open: this server is older than " +
                                "${com.candlewick.app.core.ServerVersion.ECHO} and has none. Close them on the Echo tab first, or update the server " +
                                "before you move." else "") +
                            (if (info.trading) " The server's own setup is replaced and its trading stops." else ""))
                    if (!move) Text(
                        (if (tradingHere) "This phone stops trading, so your account is not traded from two places. " else "") +
                            "The server keeps its own setup" + (if (info.trading) " and its trading." else "."),
                        color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                    Text("The app restarts to switch.", color = Palette.Faint, style = MaterialTheme.typography.bodySmall)
                    if (working) Row(verticalAlignment = Alignment.CenterVertically) {
                        CircularProgressIndicator(Modifier.size(18.dp), strokeWidth = 2.dp, color = Palette.Accent)
                        Spacer(Modifier.width(8.dp))
                        Text(if (move) "Moving your setup..." else "Switching...", color = Palette.Dim)
                    }
                }
            },
            confirmButton = {
                Box(Modifier.clip(RoundedCornerShape(12.dp)).background(if (working) Palette.Line else Palette.Accent)
                    .clickable(enabled = !working) {
                        working = true
                        scope.launch {
                            if (move) {
                                val err = VpsSetup.moveToServer(cfg, replace = info.trading, serverVersion = info.version)
                                if (err.isNotEmpty()) {
                                    working = false
                                    found = null
                                    msg = err
                                    return@launch
                                }
                            } else if (tradingHere) {
                                Repo.call("autoStop")
                                Repo.call("runnerStop")
                                Repo.call("oddsStopNow")
                                Repo.call("gainersStopNow")
                                Repo.call("echoPause")
                            }
                            context.activity()?.let { VpsSetup.useServer(it, cfg) }
                        }
                    }
                    .padding(horizontal = 18.dp, vertical = 10.dp)) {
                    Text("Connect", color = Color(0xFF07090D), fontWeight = FontWeight.Bold)
                }
            },
            dismissButton = { TextButton(onClick = { found = null }, enabled = !working) { Text("Cancel", color = Palette.Dim) } },
        )
    }
}

@Composable
private fun Connected(vps: VpsConfig) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val st by RemoteLink.status.collectAsState()
    var now by remember { mutableLongStateOf(System.currentTimeMillis()) }
    LaunchedEffect(Unit) {
        while (true) {
            now = System.currentTimeMillis()
            delay(1_000)
        }
    }
    var editing by remember { mutableStateOf(false) }
    var host by remember { mutableStateOf(vps.host) }
    var port by remember { mutableStateOf(vps.port.toString()) }
    var leaving by remember { mutableStateOf(false) }
    var msg by remember { mutableStateOf("") }

    Panel {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text("Run on my VPS", style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
            val (c, t) = when {
                !st.checked -> Palette.Dim to "connecting"
                st.connected -> Palette.Up to "online"
                else -> Palette.Warn to "offline"
            }
            Pill(t, c)
        }
        Text("Everything runs on your server; this phone is its screen and remote control. It keeps running when " +
            "this phone is off, and the phone catches up when it is back.", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
        Spacer(Modifier.height(8.dp))
        KeyValue("Server", vps.label)
        if (st.version.isNotEmpty()) KeyValue("Version", st.version,
            valueColor = if (ServerVersion.older(st.version)) Palette.Warn else Palette.Text)
        if (ServerVersion.older(st.version)) UpdateServer(st.version)
        if (st.exchange.isNotEmpty()) KeyValue("Bybit from the server", if (st.exchange == "ok") "reachable" else st.exchange,
            valueColor = if (st.exchange == "ok") Palette.Up else Palette.Warn)
        if (st.lastContactMs > 0) KeyValue("Last answer", ago(now - st.lastContactMs))
        KeyValue("Data used since the app started", bytes(st.receivedBytes))
        if (!st.connected && st.error.isNotEmpty()) Text(st.error, color = Palette.Warn, style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(top = 4.dp))
        Spacer(Modifier.height(10.dp))
        if (editing) {
            Text("The server's address changed? Its key and token stay the same.", color = Palette.Dim,
                style = MaterialTheme.typography.bodySmall)
            Spacer(Modifier.height(6.dp))
            Field("Address (IP or name)", host, { host = it })
            Spacer(Modifier.height(6.dp))
            Field("Port", port, { port = it.filter(Char::isDigit).take(5) }, number = true)
            Spacer(Modifier.height(8.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                val h = VpsConfig.cleanHost(host)
                val p = port.toIntOrNull()
                BigButton("Save and reconnect", {
                    if (h != null && p != null) context.activity()?.let { VpsSetup.useServer(it, vps.copy(host = h, port = p)) }
                }, Modifier.weight(1f), enabled = h != null && p != null && p in 1..65535)
                GhostButton("Cancel", { editing = false }, Modifier.height(52.dp))
            }
        } else {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                GhostButton("Change address", { editing = true }, Modifier.weight(1f))
                GhostButton("Run on this phone", { leaving = true }, Modifier.weight(1f), color = Palette.Warn)
            }
        }
        if (msg.isNotEmpty()) Text(msg, color = Palette.Warn, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 8.dp))
    }

    if (leaving) {
        var bring by remember { mutableStateOf(true) }
        var working by remember { mutableStateOf(false) }
        AlertDialog(
            onDismissRequest = { if (!working) leaving = false },
            containerColor = Palette.Raised,
            title = { Text("Run everything on this phone?") },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    SwitchRow("Bring the server's setup and trading here", bring, { bring = it },
                        subtitle = "The server stops trading and this phone carries on. It trades only while Android lets the app run.")
                    if (!bring) Text("The server keeps its setup, and keeps trading if it is. Stop its trading first if you want it to stop.",
                        color = Palette.Warn, style = MaterialTheme.typography.bodySmall)
                    Text("The app restarts to switch. You can pair again any time with the same code.", color = Palette.Faint,
                        style = MaterialTheme.typography.bodySmall)
                    if (working) Row(verticalAlignment = Alignment.CenterVertically) {
                        CircularProgressIndicator(Modifier.size(18.dp), strokeWidth = 2.dp, color = Palette.Accent)
                        Spacer(Modifier.width(8.dp))
                        Text("Bringing your setup back...", color = Palette.Dim)
                    }
                }
            },
            confirmButton = {
                Box(Modifier.clip(RoundedCornerShape(12.dp)).background(if (working) Palette.Line else Palette.Warn)
                    .clickable(enabled = !working) {
                        working = true
                        scope.launch {
                            if (bring) {
                                val err = VpsSetup.moveToPhone(context)
                                if (err.isNotEmpty()) {
                                    working = false
                                    leaving = false
                                    msg = err
                                    return@launch
                                }
                            }
                            context.activity()?.let { VpsSetup.usePhone(it) }
                        }
                    }
                    .padding(horizontal = 18.dp, vertical = 10.dp)) {
                    Text("Run here", color = Color(0xFF07090D), fontWeight = FontWeight.Bold)
                }
            },
            dismissButton = { TextButton(onClick = { leaving = false }, enabled = !working) { Text("Cancel", color = Palette.Dim) } },
        )
    }
}

/** A thin line at the top of the app while it is the screen of the user's VPS. */
@Composable
fun VpsStrip(onClick: () -> Unit) {
    val st by RemoteLink.status.collectAsState()
    val label = Repo.vps?.label.orEmpty()
    val (color, text) = when {
        !st.checked -> Palette.Dim to "Connecting to your VPS $label..."
        st.connected && ServerVersion.older(st.version) ->
            Palette.Warn to "Your VPS runs ${st.version}, this app ${ServerVersion.app}: tap to update it"
        else -> Palette.Warn to "VPS offline: ${st.error.ifEmpty { "no answer" }} · retrying"
    }
    Row(Modifier.fillMaxWidth().background(Palette.Surface).clickable(onClick = onClick).padding(horizontal = 14.dp, vertical = 5.dp),
        verticalAlignment = Alignment.CenterVertically) {
        Box(Modifier.size(7.dp).clip(CircleShape).background(color))
        Spacer(Modifier.width(7.dp))
        Text(text, color = if (st.connected && color == Palette.Up) Palette.Dim else color, style = MaterialTheme.typography.labelMedium,
            maxLines = 1, overflow = TextOverflow.Ellipsis)
    }
}

/** The VPS runs an older server than this app: what that means and the command that updates it. */
@Composable
fun UpdateServer(version: String) {
    val context = LocalContext.current
    var copied by remember { mutableStateOf(false) }
    Column(Modifier.padding(top = 8.dp).fillMaxWidth().clip(RoundedCornerShape(12.dp)).background(Palette.Warn.copy(alpha = 0.1f))
        .padding(12.dp)) {
        Text("Update the server on your VPS", color = Palette.Warn, style = MaterialTheme.typography.titleSmall)
        Text("It runs Candlewick $version and this app is ${ServerVersion.app}. Until you update it, newer charts " +
            "(such as Compass) and some balance checks do not work. Log in to the VPS and run:",
            color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
        Text(ServerVersion.UPDATE_COMMAND, color = Palette.Text, style = MaterialTheme.typography.bodySmall,
            fontFamily = androidx.compose.ui.text.font.FontFamily.Monospace,
            modifier = Modifier.padding(vertical = 6.dp).fillMaxWidth().clip(RoundedCornerShape(8.dp))
                .background(Palette.Bg).padding(8.dp))
        Text("Trading pauses for the few minutes it builds; open positions keep their stops on Bybit.",
            color = Palette.Faint, style = MaterialTheme.typography.labelSmall)
        Spacer(Modifier.height(6.dp))
        GhostButton(if (copied) "Copied" else "Copy the command", {
            context.getSystemService(ClipboardManager::class.java)
                ?.setPrimaryClip(android.content.ClipData.newPlainText("update", ServerVersion.UPDATE_COMMAND))
            copied = true
        }, Modifier.fillMaxWidth())
    }
}

private fun ago(ms: Long): String {
    val s = (ms / 1000).coerceAtLeast(0)
    return when {
        s < 2 -> "just now"
        s < 60 -> "$s s ago"
        s < 3600 -> "${s / 60} min ago"
        else -> "${s / 3600} h ago"
    }
}

private fun bytes(n: Long): String = when {
    n < 1024 -> "$n B"
    n < 1024 * 1024 -> "%.1f KB".format(n / 1024.0)
    else -> "%.2f MB".format(n / (1024.0 * 1024.0))
}
