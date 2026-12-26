package com.candlewick.app.ui.ai

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.AutoAwesome
import androidx.compose.material.icons.rounded.Cancel
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.HelpOutline
import androidx.compose.material.icons.rounded.SmartToy
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Text
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.SpanStyle
import androidx.compose.ui.text.buildAnnotatedString
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.withStyle
import androidx.compose.ui.unit.dp
import com.candlewick.app.core.AppState
import com.candlewick.app.core.Repo
import com.candlewick.app.core.fixed
import com.candlewick.app.core.guessDecimals
import com.candlewick.app.core.objects
import com.candlewick.app.core.price
import com.candlewick.app.core.strings
import com.candlewick.app.core.time
import com.candlewick.app.ui.components.BigButton
import com.candlewick.app.ui.components.Field
import com.candlewick.app.ui.components.GhostButton
import com.candlewick.app.ui.components.Panel
import com.candlewick.app.ui.components.Pill
import com.candlewick.app.ui.components.SectionTitle
import com.candlewick.app.ui.components.SwitchRow
import com.candlewick.app.ui.theme.Palette
import kotlinx.coroutines.delay
import org.json.JSONObject

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun AiSheet(state: AppState, onOpenSettings: () -> Unit, onAutoTrade: (Int) -> Unit = {}, onClose: () -> Unit) {
    val sheet = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    var question by com.candlewick.app.core.rememberSaved("ai.question", "")
    var withAccount by com.candlewick.app.core.rememberSaved("ai.withAccount", true)
    var list by remember { mutableStateOf<List<JSONObject>>(emptyList()) }
    var error by remember { mutableStateOf("") }
    LaunchedEffect(Unit) {
        while (true) {
            list = Repo.call("analyses").optJSONArray("analyses").objects()
            delay(if (state.aiBusy) 1000 else 2500)
        }
    }
    ModalBottomSheet(onDismissRequest = onClose, sheetState = sheet, containerColor = Palette.Raised, contentColor = Palette.Text) {
        LazyColumn(Modifier.padding(horizontal = 16.dp).imePadding().navigationBarsPadding(), verticalArrangement = Arrangement.spacedBy(10.dp)) {
            item {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Icon(Icons.Rounded.AutoAwesome, null, tint = Palette.Violet)
                    Spacer(Modifier.width(8.dp))
                    Text("Ask ${state.aiName}", style = MaterialTheme.typography.titleLarge)
                }
                Text("${state.symbol} · reads the candles, indicators, order book and recent trades on your chart.",
                    color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
            }
            if (!state.aiHasKey) item {
                Panel {
                    Text("Add your API key first", style = MaterialTheme.typography.titleMedium, color = Palette.Warn)
                    Text("Claude needs an Anthropic API key (platform.claude.com). Other OpenAI-compatible providers work too.",
                        color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
                    Spacer(Modifier.height(8.dp))
                    GhostButton("Open AI settings", { onClose(); onOpenSettings() })
                }
            }
            item {
                Field("Your question (optional)", question, { question = it }, singleLine = false,
                    placeholder = "e.g. Is this a good place to go long?")
                SwitchRow("Include my position and orders", withAccount, { withAccount = it })
                if (state.aiBusy) {
                    Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.padding(vertical = 8.dp)) {
                        CircularProgressIndicator(Modifier.size(22.dp), color = Palette.Violet, strokeWidth = 2.5.dp)
                        Spacer(Modifier.width(12.dp))
                        Text("Thinking... ${state.aiElapsed.toInt()} s", modifier = Modifier.weight(1f))
                        GhostButton("Cancel", { Repo.send("aiCancel") })
                    }
                } else {
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        BigButton("Analyze", {
                            Repo.send("aiAsk", "question" to question, "includeAccount" to withAccount, "strategy" to false) { error = it.optString("error") }
                        }, Modifier.weight(1f), color = Palette.Violet, enabled = state.aiHasKey)
                        BigButton("Suggest strategy", {
                            Repo.send("aiAsk", "question" to question, "includeAccount" to withAccount, "strategy" to true) { error = it.optString("error") }
                        }, Modifier.weight(1.3f), color = Palette.Accent, enabled = state.aiHasKey)
                    }
                }
                if (error.isNotEmpty()) Text(error, color = Palette.Warn, style = MaterialTheme.typography.bodySmall)
            }
            if (list.isNotEmpty()) item { SectionTitle("Answers") }
            items(list, key = { "a" + it.optInt("index") + it.optDouble("time") }) { a -> AnswerCard(a, onAutoTrade) }
            item { Spacer(Modifier.height(24.dp)) }
        }
    }
}

@Composable
private fun AnswerCard(a: JSONObject, onAutoTrade: (Int) -> Unit) {
    val idx = a.optInt("index")
    Panel(padding = 14.dp) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Pill(if (a.optBoolean("isStrategy")) "Strategy" else "Analysis", if (a.optBoolean("isStrategy")) Palette.Accent else Palette.Violet)
            Spacer(Modifier.width(8.dp))
            Text("${a.optString("symbol")} ${a.optString("tf")} · ${a.optDouble("time").time()}", color = Palette.Dim,
                style = MaterialTheme.typography.labelMedium, modifier = Modifier.weight(1f))
            IconButton(onClick = { Repo.send("aiDelete", "index" to idx) }, modifier = Modifier.size(32.dp)) {
                Icon(Icons.Rounded.Delete, "delete", tint = Palette.Faint, modifier = Modifier.size(18.dp))
            }
        }
        if (a.optString("question").isNotEmpty()) Text("“${a.optString("question")}”", color = Palette.Dim, style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(top = 4.dp))
        Spacer(Modifier.height(6.dp))
        when {
            a.optString("error").isNotEmpty() -> Text(a.optString("error"), color = Palette.Down)
            a.has("strategy") -> StrategyView(a.getJSONObject("strategy"), idx, a.optBoolean("shown")) { onAutoTrade(idx) }
            else -> Markdown(a.optString("text"))
        }
    }
}

@Composable
private fun StrategyView(s: JSONObject, idx: Int, shown: Boolean, onAutoTrade: () -> Unit) {
    Text(s.optString("name"), style = MaterialTheme.typography.titleMedium)
    Text(s.optString("summary"), style = MaterialTheme.typography.bodyMedium, modifier = Modifier.padding(vertical = 4.dp))
    if (s.optString("marketRead").isNotEmpty()) Text(s.optString("marketRead"), color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
    SectionTitle("Rules")
    for ((i, r) in s.optJSONArray("rules").strings().withIndex()) Text("${i + 1}. $r", style = MaterialTheme.typography.bodyMedium,
        modifier = Modifier.padding(vertical = 2.dp))
    val setup = s.optJSONObject("setup")
    if (setup != null && setup.optString("bias") !in listOf("", "none")) {
        SectionTitle("Setup now")
        val pd = guessDecimals(setup.optDouble("entry"))
        Text("${setup.optString("bias").uppercase()} · ${setup.optString("trigger")}", style = MaterialTheme.typography.bodyMedium)
        Text("Entry ${setup.optDouble("entry").price(pd)} · Stop ${setup.optDouble("sl").price(pd)} · Target ${setup.optDouble("tp").price(pd)}",
            color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
    }
    val ex = s.optJSONArray("examples").objects()
    if (ex.isNotEmpty()) {
        SectionTitle("Past examples, checked on real candles: ${s.optInt("wins")} won, ${s.optInt("losses")} lost")
        for ((i, e) in ex.withIndex()) {
            val r = e.optInt("result")
            Row(Modifier.padding(vertical = 3.dp), verticalAlignment = Alignment.Top) {
                Icon(when { r > 0 -> Icons.Rounded.CheckCircle; r < 0 -> Icons.Rounded.Cancel; else -> Icons.Rounded.HelpOutline }, null,
                    tint = when { r > 0 -> Palette.Up; r < 0 -> Palette.Down; else -> Palette.Dim }, modifier = Modifier.size(18.dp))
                Spacer(Modifier.width(8.dp))
                Column {
                    Text("#${i + 1} ${if (e.optBoolean("long")) "Long" else "Short"} ${e.optDouble("entryTime").time()} · ${e.optDouble("r").fixed(1)}R",
                        style = MaterialTheme.typography.bodyMedium)
                    Text(e.optString("check"), color = if (e.optBoolean("matches", true)) Palette.Dim else Palette.Warn,
                        style = MaterialTheme.typography.bodySmall)
                }
            }
        }
    }
    val risks = s.optJSONArray("risks").strings()
    if (risks.isNotEmpty()) {
        SectionTitle("Risks")
        for (r in risks) Text("• $r", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
    }
    Spacer(Modifier.height(10.dp))
    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        GhostButton(if (shown) "Hide from chart" else "Show on chart", { Repo.send("aiShow", "index" to if (shown) -1 else idx) }, Modifier.weight(1f))
        if (s.optJSONArray("indicators")?.length() ?: 0 > 0) GhostButton("Add its indicators", { Repo.send("aiAddIndicators", "index" to idx, reloadSettings = true) },
            Modifier.weight(1f))
    }
    Spacer(Modifier.height(8.dp))
    BigButton("Auto-trade this strategy", onAutoTrade, Modifier.fillMaxWidth(), color = Palette.Up,
        icon = androidx.compose.material.icons.Icons.Rounded.SmartToy)
    Text("Turns it into rules, backtests them with the Lab's checks, then trades them in the background until you stop it.",
        color = Palette.Faint, style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 4.dp))
}

/** Headings, bullets and **bold** from the AI's markdown. */
@Composable
fun Markdown(text: String) {
    Column(verticalArrangement = Arrangement.spacedBy(3.dp)) {
        for (raw in text.lines()) {
            val line = raw.trimEnd()
            when {
                line.isBlank() -> Spacer(Modifier.height(4.dp))
                line.startsWith("#") -> Text(inline(line.trimStart('#').trim()), style = MaterialTheme.typography.titleMedium,
                    modifier = Modifier.padding(top = 6.dp))
                line.trimStart().startsWith("- ") || line.trimStart().startsWith("* ") ->
                    Row { Text("•  ", color = Palette.Violet); Text(inline(line.trimStart().drop(2)), style = MaterialTheme.typography.bodyMedium) }
                else -> Text(inline(line), style = MaterialTheme.typography.bodyMedium)
            }
        }
    }
}

private fun inline(s: String): AnnotatedString = buildAnnotatedString {
    var i = 0
    while (i < s.length) {
        val start = s.indexOf("**", i)
        if (start < 0) { append(s.substring(i)); break }
        val end = s.indexOf("**", start + 2)
        if (end < 0) { append(s.substring(i)); break }
        append(s.substring(i, start))
        withStyle(SpanStyle(fontWeight = FontWeight.Bold)) { append(s.substring(start + 2, end)) }
        i = end + 2
    }
}
