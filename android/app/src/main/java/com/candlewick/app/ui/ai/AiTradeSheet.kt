package com.candlewick.app.ui.ai

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.SmartToy
import androidx.compose.material.icons.rounded.WarningAmber
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Text
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableDoubleStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import com.candlewick.app.core.AppState
import com.candlewick.app.core.Repo
import com.candlewick.app.core.TradeEnv
import com.candlewick.app.core.doubles
import com.candlewick.app.core.fixed
import com.candlewick.app.core.strings
import com.candlewick.app.core.time
import com.candlewick.app.ui.components.BigButton
import com.candlewick.app.ui.components.Chip
import com.candlewick.app.ui.components.ConfirmDialog
import com.candlewick.app.ui.components.EnvBadge
import com.candlewick.app.ui.components.GhostButton
import com.candlewick.app.ui.components.Panel
import com.candlewick.app.ui.components.SectionTitle
import com.candlewick.app.ui.lab.Check
import com.candlewick.app.ui.lab.EquityChart
import com.candlewick.app.ui.lab.StatsTable
import com.candlewick.app.ui.theme.Palette
import kotlinx.coroutines.delay
import org.json.JSONObject

private val RISKS = listOf(0.25, 0.5, 1.0, 2.0)

/**
 * An AI strategy -> rules the engine can run -> backtest with the Lab's
 * checks -> traded in the background by the Auto Trader until you stop it.
 * With [index] -1, the open chart's own calls (Forecast, Odds, Compass, Tide or Proof): no AI,
 * just the backtest on this market and the same checks.
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun AiTradeSheet(index: Int, state: AppState, beforeTrading: (() -> Unit) -> Unit, onOpenAuto: () -> Unit, onClose: () -> Unit) {
    val sheet = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    var job by remember { mutableStateOf<JSONObject?>(null) }
    var risk by remember { mutableDoubleStateOf(-1.0) }
    var confirm by remember { mutableStateOf(false) }
    var startError by remember { mutableStateOf("") }
    val fromChart = index < 0
    val prepare: suspend () -> JSONObject = {
        if (fromChart) Repo.call("chartTradePrepare") else Repo.call("aiTradePrepare", "index" to index)
    }
    LaunchedEffect(index) {
        val now = Repo.call("aiTrade")
        // Reuse a finished or running job for this same strategy; otherwise start one (the engine knows the chart's).
        if (fromChart || now.optInt("analysis", -1) != index || (!now.optBoolean("busy") && !now.has("result")))
            prepare().optString("error").let { if (it.isNotEmpty()) startError = it }
        while (true) {
            job = Repo.call("aiTrade")
            delay(if (job?.optBoolean("busy") == true) 600 else 1500)
        }
    }
    val j = job
    val busy = j?.optBoolean("busy") == true
    val result = j?.optJSONObject("result")
    val error = startError.ifEmpty { j?.optString("error").orEmpty() }
    val started = j?.optBoolean("started") == true
    val maxRisk = j?.optDouble("maxRisk", 1.0) ?: 1.0
    if (risk < 0 && result != null) risk = RISKS.lastOrNull { it <= result.optDouble("risk", 0.5) + 1e-9 } ?: RISKS.first()

    ModalBottomSheet(onDismissRequest = onClose, sheetState = sheet, containerColor = Palette.Raised, contentColor = Palette.Text) {
        Column(Modifier.padding(horizontal = 16.dp).verticalScroll(rememberScrollState()).navigationBarsPadding()) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Icon(Icons.Rounded.SmartToy, null, tint = Palette.Up)
                Spacer(Modifier.width(8.dp))
                val chart = j?.optString("chart").orEmpty()
                Text(if (fromChart) (if (chart.isNotEmpty()) "Auto-trade the $chart chart" else "Auto-trade this chart")
                    else "Auto-trade the AI's strategy", style = MaterialTheme.typography.titleLarge, modifier = Modifier.weight(1f))
                EnvBadge(state.env)
            }
            Text("${j?.optString("symbol") ?: ""} · ${j?.optString("tf") ?: ""}", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
            Spacer(Modifier.height(12.dp))

            // ---- the two steps
            Panel(padding = 14.dp) {
                val writing = busy && j?.optString("status").orEmpty().startsWith("asking")
                val bars = "%,d".format(j?.optInt("barsWanted", 3000) ?: 3000)
                if (fromChart) {
                    Step("1", "Backtest its calls on $bars bars of this market with fees, slippage, funding and the luck checks",
                        done = result != null, running = busy)
                } else {
                    Step("1", "${state.aiName} writes the strategy as rules the engine can run", done = result != null || (busy && !writing),
                        running = writing)
                    Step("2", "Backtest on $bars bars with fees, slippage, funding and the luck checks", done = result != null,
                        running = busy && !writing)
                }
                if (busy) {
                    Text(j?.optString("status").orEmpty(), color = Palette.Dim, style = MaterialTheme.typography.bodySmall,
                        modifier = Modifier.padding(top = 6.dp))
                    Spacer(Modifier.height(8.dp))
                    GhostButton("Cancel", { Repo.send("aiTradeCancel") }, Modifier.fillMaxWidth())
                }
            }
            if (error.isNotEmpty() && !busy) {
                Spacer(Modifier.height(10.dp))
                Panel(padding = 14.dp) {
                    Text(error, color = Palette.Down)
                    Spacer(Modifier.height(8.dp))
                    GhostButton("Try again", {
                        startError = ""
                        if (fromChart) Repo.send("chartTradePrepare") { r -> startError = r.optString("error") }
                        else Repo.send("aiTradePrepare", "index" to index) { r -> startError = r.optString("error") }
                    }, Modifier.fillMaxWidth())
                }
            }

            // ---- the result
            if (result != null && !busy) {
                val ok = result.optBoolean("validated")
                Spacer(Modifier.height(12.dp))
                Panel(padding = 14.dp) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Icon(if (ok) Icons.Rounded.CheckCircle else Icons.Rounded.WarningAmber, null, tint = if (ok) Palette.Up else Palette.Warn)
                        Spacer(Modifier.width(8.dp))
                        Text(if (ok) "Passed every check" else "Did not pass every check", style = MaterialTheme.typography.titleMedium,
                            color = if (ok) Palette.Up else Palette.Warn)
                    }
                    Text(result.optString("verdict"), color = Palette.Dim, style = MaterialTheme.typography.bodySmall,
                        modifier = Modifier.padding(top = 4.dp))
                    if (!ok) Text("Its backtest shows no edge that beats luck. You can still trade it, but expect it to lose more often than not.",
                        color = Palette.Faint, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
                }
                SectionTitle("The rules it will trade")
                Text(result.optString("name"), style = MaterialTheme.typography.titleMedium)
                Text(result.optString("rules"), style = MaterialTheme.typography.bodyMedium, modifier = Modifier.padding(top = 4.dp))
                if (j.optString("chart") == "Compass") Text("It holds each call until the trend fades, days to weeks: few trades, " +
                    "mostly small losses and a few big wins. The stop is a wide safety net (8 ATR).", color = Palette.Dim,
                    style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
                if (j.optString("chart") == "Forecast") Text("It trades only the strong forecasts and gets out after 4 " +
                    "bars. Tested on 2024 to 2026 it was right about 51-54% of the time, about +0.05-0.1% a trade on 1h and 4h " +
                    "after fees and a loss on daily bars: treat a good backtest here with care.",
                    color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
                if (j.optString("chart") == "Odds") Text("Each call aims at a target nearer than its stop (0.6 day moves on 1h " +
                    "bars and longer, 0.3 on shorter ones, stop 0.75): on 1h about 3 in 5 come true and one broken call costs about " +
                    "1.4 kept ones, so it needs about 57% right to break even (74% on shorter bars).",
                    color = Palette.Dim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
                val notes = j.optString("notes")
                if (notes.isNotBlank()) {
                    SectionTitle("What the AI had to approximate")
                    Text(notes, color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                }
                SectionTitle("Checks")
                Check("Profitable and steady in development (${result.optInt("foldsPositive")} of 4 periods)", result.optBoolean("passesDev"))
                Check("Edge beats the luck bar (t ${(result.optJSONObject("train") ?: JSONObject()).optDouble("t").fixed(2)} vs " +
                    "${result.optDouble("luck").fixed(2)})", result.optBoolean("beatsLuck"))
                val rs = result.optDouble("robustShare", -1.0)
                Check("Nudged settings stay profitable" + if (rs >= 0) " (${(rs * 100).fixed(0)}%)" else " (not checked)", result.optBoolean("robust"))
                Check("Makes money on the holdout it never saw", result.optBoolean("holdoutOk"))
                SectionTitle("Backtest ${result.optDouble("from").time("dd MMM yy")} – ${result.optDouble("to").time("dd MMM yy")}")
                EquityChart(result.optJSONArray("equity").doubles(), result.optJSONArray("hold").doubles(), result.optDouble("split").toFloat(),
                    Modifier.fillMaxWidth().height(150.dp))
                Spacer(Modifier.height(8.dp))
                StatsTable(result.optJSONObject("train") ?: JSONObject(), result.optJSONObject("test") ?: JSONObject())
                for (w in result.optJSONArray("warnings").strings()) Text("• $w", color = Palette.Warn, style = MaterialTheme.typography.bodySmall)

                SectionTitle("Risk per trade")
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    for (r in RISKS) Chip("${r}%", r == risk, { risk = r }, Modifier.weight(1f),
                        color = if (r > maxRisk) Palette.Faint else Palette.Accent)
                }
                Text("Loss at the stop as a share of your equity (capped at your limit of ${maxRisk.fixed(2)}%). Every order goes through your " +
                    "risk limits.", color = Palette.Faint, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
                Spacer(Modifier.height(14.dp))
                if (started) {
                    Panel(padding = 14.dp) {
                        Text("Trading in the background", style = MaterialTheme.typography.titleMedium, color = Palette.Up)
                        Text((if (Repo.remote) "It runs on your VPS, whatever this phone does," else
                            "It keeps running when you close the app or restart the phone,") +
                            " until you stop it in the Auto tab or the notification.", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                        Spacer(Modifier.height(8.dp))
                        GhostButton("Open the Auto tab", onOpenAuto, Modifier.fillMaxWidth())
                    }
                } else {
                    BigButton("Auto-trade on ${state.env.label}", { confirm = true }, Modifier.fillMaxWidth(),
                        color = if (state.env == TradeEnv.Live) Palette.Down else Palette.Up, icon = Icons.Rounded.SmartToy)
                }
            }
            Spacer(Modifier.height(24.dp))
        }
    }

    if (confirm && result != null) {
        val live = state.env == TradeEnv.Live
        ConfirmDialog(
            "Auto-trade \"${result.optString("name")}\"?",
            "Trades ${j?.optString("symbol")} ${j?.optString("tf")} with these rules on every closed bar, risking ${risk}% per trade, on your " +
                "${state.env.label} account" + (if (live) " (REAL money)" else "") + ". It runs " +
                (if (Repo.remote) "on your VPS, whatever this phone does," else "in the background, also after the app closes or the phone restarts,") +
                " until you stop it." + if (!result.optBoolean("validated")) " It did NOT pass every check." else "",
            if (live) "Start with real money" else "Start", {
                beforeTrading { Repo.send("aiTradeStart", "riskPct" to risk) }
            }, { confirm = false }, color = if (live) Palette.Down else Palette.Up,
        )
    }
}

@Composable
private fun Step(n: String, text: String, done: Boolean, running: Boolean) {
    Row(Modifier.padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
        when {
            done -> Icon(Icons.Rounded.CheckCircle, null, tint = Palette.Up, modifier = Modifier.size(20.dp))
            running -> CircularProgressIndicator(Modifier.size(18.dp), color = Palette.Accent, strokeWidth = 2.dp)
            else -> Text(n, color = Palette.Faint, style = MaterialTheme.typography.labelLarge, modifier = Modifier.width(20.dp))
        }
        Spacer(Modifier.width(10.dp))
        Text(text, style = MaterialTheme.typography.bodyMedium, color = if (done || running) Palette.Text else Palette.Dim)
    }
}
