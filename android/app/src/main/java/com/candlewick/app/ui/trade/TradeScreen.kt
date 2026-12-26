package com.candlewick.app.ui.trade

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material3.Icon
import androidx.compose.foundation.layout.size
import androidx.compose.material.icons.rounded.Inbox
import androidx.compose.material.icons.rounded.ReceiptLong
import androidx.compose.material.icons.rounded.ShowChart
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import com.candlewick.app.core.AppState
import com.candlewick.app.core.Position
import com.candlewick.app.core.Repo
import com.candlewick.app.core.TradeEnv
import com.candlewick.app.core.fixed
import com.candlewick.app.core.pct
import com.candlewick.app.core.price
import com.candlewick.app.core.qty
import com.candlewick.app.core.signed
import com.candlewick.app.core.time
import com.candlewick.app.ui.components.ConfirmDialog
import com.candlewick.app.ui.components.EmptyState
import com.candlewick.app.ui.components.Field
import com.candlewick.app.ui.components.GhostButton
import com.candlewick.app.ui.components.KeyValue
import com.candlewick.app.ui.components.Panel
import com.candlewick.app.ui.components.Pill
import com.candlewick.app.ui.components.Segmented
import com.candlewick.app.ui.components.Stat
import com.candlewick.app.ui.theme.Numbers
import com.candlewick.app.ui.theme.Palette
import kotlinx.coroutines.delay
import org.json.JSONArray
import kotlin.math.abs

private enum class TradeTab(val label: String) { Positions("Positions"), Orders("Orders"), History("History"), Book("Book") }

@Composable
fun TradeScreen(state: AppState, onOpenSettings: () -> Unit, onOpenChart: (String) -> Unit = {}) {
    var tab by com.candlewick.app.core.rememberSavedEnum("trade.tab", TradeTab.Positions)
    var askEnv by remember { mutableStateOf<TradeEnv?>(null) }
    var stopsFor by remember { mutableStateOf<Position?>(null) }
    var closeFor by remember { mutableStateOf<Position?>(null) }
    var stopAll by remember { mutableStateOf(false) }
    var resetPaper by remember { mutableStateOf(false) }

    LazyColumn(Modifier.fillMaxSize().background(Palette.Bg), state = com.candlewick.app.core.rememberSavedListState("trade.scroll"),
        contentPadding = androidx.compose.foundation.layout.PaddingValues(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)) {
        item {
            Text("Trade", style = MaterialTheme.typography.titleLarge)
            Spacer(Modifier.height(10.dp))
            Segmented(TradeEnv.entries, state.env, { it.label.removePrefix("Bybit ") }, { e ->
                if (e != state.env) {
                    if (e == TradeEnv.Live) askEnv = e else Repo.send("env", "env" to e.ordinal)
                }
            }, Modifier.fillMaxWidth(), colorOf = { Palette.env(it) })
        }
        if (!state.hasKeys(state.env) && balanceProblem(state)?.fix != BalanceFix.Keys) item {
            Panel(onClick = onOpenSettings) {
                Text("Add your ${state.env.label} API keys", style = MaterialTheme.typography.titleMedium, color = Palette.Warn)
                Text("Settings > Bybit keys. Give them trading permission only, never withdrawals.", color = Palette.Dim,
                    style = MaterialTheme.typography.bodySmall)
            }
        }
        item {
            Panel {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Stat("Equity", state.account.equity.price(2) + " USDT", Modifier.weight(1f), big = true)
                    if (state.env == TradeEnv.Paper) GhostButton("Reset", { resetPaper = true }, color = Palette.Dim)
                }
                Spacer(Modifier.height(12.dp))
                Row {
                    Stat("Available", state.account.available.price(2), Modifier.weight(1f))
                    Stat("Unrealized P&L", state.account.upnl.signed(2), Modifier.weight(1f), color = Palette.change(state.account.upnl))
                    Stat("Wallet", state.account.wallet.price(2), Modifier.weight(1f))
                }
                if (state.account.error.isNotEmpty() && balanceProblem(state) == null) {
                    Spacer(Modifier.height(8.dp))
                    Text(state.account.error, color = Palette.Down, style = MaterialTheme.typography.bodySmall)
                }
            }
        }
        if (balanceProblem(state) != null) item { BalanceHelp(state, onOpenSettings) }
        item {
            Segmented(TradeTab.entries, tab, {
                when (it) {
                    TradeTab.Positions -> "Positions ${state.positions.size}"
                    TradeTab.Orders -> "Orders ${state.orders.size}"
                    else -> it.label
                }
            }, { tab = it }, Modifier.fillMaxWidth())
        }
        when (tab) {
            TradeTab.Positions -> {
                if (state.positions.isEmpty()) item {
                    EmptyState(Icons.Rounded.ShowChart, "No open positions", "Open one from the chart with Buy or Sell.")
                }
                items(state.positions, key = { "p" + it.symbol }) { p ->
                    PositionCard(p, { stopsFor = p }, { closeFor = p }, onChart = { onOpenChart(p.symbol) })
                }
                if (state.positions.isNotEmpty() || state.orders.isNotEmpty()) item {
                    GhostButton("Stop everything: cancel orders and close all positions", { stopAll = true },
                        Modifier.fillMaxWidth(), color = Palette.Down)
                }
            }
            TradeTab.Orders -> {
                if (state.orders.isEmpty()) item { EmptyState(Icons.Rounded.Inbox, "No open orders", "Limit orders waiting to fill show here.") }
                items(state.orders, key = { "o" + it.id }) { o ->
                    Panel(padding = 14.dp) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text(o.symbol, style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
                            Pill(if (o.buy) "BUY" else "SELL", if (o.buy) Palette.Up else Palette.Down)
                            Spacer(Modifier.width(6.dp))
                            Pill(if (o.limit) "Limit" else "Market", Palette.Dim)
                        }
                        Spacer(Modifier.height(6.dp))
                        KeyValue("Price", o.price.price(o.pd))
                        KeyValue("Quantity", "${o.qty} (filled ${o.filled})")
                        if (o.sl > 0 || o.tp > 0) KeyValue("SL / TP", "${if (o.sl > 0) o.sl.price(o.pd) else "-"} / ${if (o.tp > 0) o.tp.price(o.pd) else "-"}")
                        Spacer(Modifier.height(8.dp))
                        GhostButton("Cancel order", { Repo.send("cancel", "symbol" to o.symbol, "id" to o.id) }, Modifier.fillMaxWidth())
                    }
                }
            }
            TradeTab.History -> {
                if (state.fills.isEmpty()) item { EmptyState(Icons.Rounded.ReceiptLong, "No trades yet", "Your fills and realized P&L appear here.") }
                items(state.fills.withIndex().toList(), key = { "f" + it.index }) { (_, f) ->
                    Row(Modifier.fillMaxWidth().padding(vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
                        Column(Modifier.weight(1f)) {
                            Text(f.symbol, style = MaterialTheme.typography.bodyLarge, fontWeight = FontWeight.SemiBold)
                            Text("${f.time.time()}  ·  ${f.note}", color = Palette.Dim, style = MaterialTheme.typography.labelSmall)
                        }
                        Column(horizontalAlignment = Alignment.End) {
                            Text("${if (f.buy) "Buy" else "Sell"} ${f.qty} @ ${f.price.price(com.candlewick.app.core.guessDecimals(f.price))}",
                                style = MaterialTheme.typography.bodyMedium.merge(Numbers), color = if (f.buy) Palette.Up else Palette.Down)
                            if (f.pnl != 0.0) Text("P&L ${f.pnl.signed(2)}", color = Palette.change(f.pnl),
                                style = MaterialTheme.typography.labelMedium.merge(Numbers))
                        }
                    }
                }
            }
            TradeTab.Book -> item { OrderBook(state) }
        }
    }

    askEnv?.let { e ->
        ConfirmDialog("Trade with real money?", "LIVE sends real orders to your Bybit account. Strategies and the Auto Trader stop " +
            "when you switch. Use an API key with trading permission only.", "Switch to LIVE",
            { Repo.send("env", "env" to e.ordinal) }, { askEnv = null }, color = Palette.Down)
    }
    closeFor?.let { p ->
        ConfirmDialog("Close ${p.symbol}?", "Closes the whole ${if (p.isLong) "long" else "short"} position at market " +
            "(P&L now ${p.upnl.signed(2)} USDT).", "Close", { Repo.send("close", "symbol" to p.symbol) }, { closeFor = null }, color = Palette.Down)
    }
    stopsFor?.let { p -> StopsDialog(p) { stopsFor = null } }
    if (stopAll) ConfirmDialog("Stop everything?", "Stops the strategy runner and the Auto Trader, cancels every order and closes " +
        "every position at market.", "Stop all", { Repo.send("stopAll") }, { stopAll = false }, color = Palette.Down)
    if (resetPaper) PaperResetDialog(state.paperBalance) { resetPaper = false }
}

@Composable
private fun PositionCard(p: Position, onStops: () -> Unit, onClose: () -> Unit, onChart: () -> Unit) {
    val c = if (p.isLong) Palette.Up else Palette.Down
    // Tapping the card opens its chart as the trader that holds it trades it.
    Panel(Modifier.testTag("position_${p.symbol}"), padding = 14.dp, onClick = onChart) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(p.symbol, style = MaterialTheme.typography.titleMedium)
            Icon(Icons.Rounded.ShowChart, "Open its chart", tint = Palette.Accent,
                modifier = Modifier.padding(start = 6.dp).size(18.dp))
            Spacer(Modifier.width(8.dp))
            Pill("${if (p.isLong) "LONG" else "SHORT"} ${p.leverage.toInt()}x", c)
            Spacer(Modifier.weight(1f))
            Column(horizontalAlignment = Alignment.End) {
                Text(p.upnl.signed(2), color = Palette.change(p.upnl), style = MaterialTheme.typography.titleLarge.merge(Numbers))
                Text(p.pnlPct.pct(2), color = Palette.change(p.upnl), style = MaterialTheme.typography.labelMedium.merge(Numbers))
            }
        }
        Spacer(Modifier.height(8.dp))
        Row {
            Column(Modifier.weight(1f)) {
                KeyValue("Size", abs(p.size).qty())
                KeyValue("Entry", p.entry.price(p.pd))
                KeyValue("Mark", p.mark.price(p.pd))
            }
            Spacer(Modifier.width(16.dp))
            Column(Modifier.weight(1f)) {
                KeyValue("Stop-loss", if (p.sl > 0) p.sl.price(p.pd) else "none", if (p.sl > 0) Palette.Text else Palette.Warn)
                KeyValue("Take-profit", if (p.tp > 0) p.tp.price(p.pd) else "-")
                KeyValue("Liquidation", if (p.liq > 0) p.liq.price(p.pd) else "-", if (p.liq > 0) Palette.Down else Palette.Dim)
            }
        }
        Spacer(Modifier.height(10.dp))
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            GhostButton("Edit stops", onStops, Modifier.weight(1f))
            GhostButton("Close", onClose, Modifier.weight(1f), color = Palette.Down)
        }
    }
}

@Composable
private fun StopsDialog(p: Position, onClose: () -> Unit) {
    var sl by remember { mutableStateOf(if (p.sl > 0) p.sl.fixed(p.pd) else "") }
    var tp by remember { mutableStateOf(if (p.tp > 0) p.tp.fixed(p.pd) else "") }
    AlertDialog(
        onDismissRequest = onClose,
        containerColor = Palette.Raised,
        title = { Text("Stops for ${p.symbol}") },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Text("Entry ${p.entry.price(p.pd)}, mark ${p.mark.price(p.pd)}", color = Palette.Dim)
                Field("Stop-loss", sl, { sl = it }, number = true, placeholder = "empty = none")
                Field("Take-profit", tp, { tp = it }, number = true, placeholder = "empty = none")
            }
        },
        confirmButton = {
            TextButton(onClick = {
                Repo.send("stops", "symbol" to p.symbol, "sl" to (sl.toDoubleOrNull() ?: 0.0), "tp" to (tp.toDoubleOrNull() ?: 0.0))
                onClose()
            }) { Text("Save", color = Palette.Accent, fontWeight = FontWeight.Bold) }
        },
        dismissButton = { TextButton(onClick = onClose) { Text("Cancel", color = Palette.Dim) } },
    )
}

@Composable
private fun PaperResetDialog(balance: Double, onClose: () -> Unit) {
    var b by remember { mutableStateOf(balance.fixed(0)) }
    AlertDialog(
        onDismissRequest = onClose,
        containerColor = Palette.Raised,
        title = { Text("Reset paper account") },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Text("Clears paper positions, orders and history and starts again with this balance.", color = Palette.Dim)
                Field("Starting balance", b, { b = it }, number = true, suffix = "USDT")
            }
        },
        confirmButton = {
            TextButton(onClick = { Repo.send("paperReset", "balance" to (b.toDoubleOrNull() ?: 10000.0)); onClose() }) {
                Text("Reset", color = Palette.Accent, fontWeight = FontWeight.Bold)
            }
        },
        dismissButton = { TextButton(onClick = onClose) { Text("Cancel", color = Palette.Dim) } },
    )
}

@Composable
private fun OrderBook(state: AppState) {
    var bids by remember { mutableStateOf(JSONArray()) }
    var asks by remember { mutableStateOf(JSONArray()) }
    var trades by remember { mutableStateOf(JSONArray()) }
    DisposableEffect(Unit) {
        Repo.fast = true
        onDispose { Repo.fast = false }
    }
    LaunchedEffect(state.symbol) {
        while (true) {
            val r = Repo.call("book")
            bids = r.optJSONArray("bids") ?: JSONArray()
            asks = r.optJSONArray("asks") ?: JSONArray()
            trades = r.optJSONArray("trades") ?: JSONArray()
            delay(800)
        }
    }
    Panel(padding = 12.dp) {
        Text("${state.symbol} order book", style = MaterialTheme.typography.titleMedium)
        Spacer(Modifier.height(8.dp))
        var maxSize = 0.0
        for (i in 0 until minOf(12, bids.length())) maxSize = maxOf(maxSize, bids.getJSONArray(i).optDouble(1))
        for (i in 0 until minOf(12, asks.length())) maxSize = maxOf(maxSize, asks.getJSONArray(i).optDouble(1))
        for (i in minOf(12, asks.length()) - 1 downTo 0) BookRow(asks.getJSONArray(i), maxSize, Palette.Down, state.pd)
        Text(state.last.price(state.pd), style = MaterialTheme.typography.titleLarge.merge(Numbers), color = Palette.change(state.chg),
            modifier = Modifier.fillMaxWidth().padding(vertical = 6.dp), textAlign = TextAlign.Center)
        for (i in 0 until minOf(12, bids.length())) BookRow(bids.getJSONArray(i), maxSize, Palette.Up, state.pd)
        if (bids.length() == 0 && asks.length() == 0) Text("Waiting for the live book...", color = Palette.Dim)
    }
    Spacer(Modifier.height(12.dp))
    Panel(padding = 12.dp) {
        Text("Recent trades", style = MaterialTheme.typography.titleMedium)
        Spacer(Modifier.height(6.dp))
        for (i in 0 until minOf(20, trades.length())) {
            val t = trades.getJSONArray(i)
            val buy = t.optBoolean(3)
            Row(Modifier.fillMaxWidth().padding(vertical = 2.dp)) {
                Text(t.optDouble(1).price(state.pd), color = if (buy) Palette.Up else Palette.Down,
                    style = MaterialTheme.typography.bodySmall.merge(Numbers), modifier = Modifier.weight(1f))
                Text(t.optDouble(2).toString(), style = MaterialTheme.typography.bodySmall.merge(Numbers), modifier = Modifier.weight(1f),
                    textAlign = TextAlign.End)
                Text(t.optDouble(0).time("HH:mm:ss"), color = Palette.Dim, style = MaterialTheme.typography.bodySmall,
                    modifier = Modifier.weight(1f), textAlign = TextAlign.End)
            }
        }
    }
}

@Composable
private fun BookRow(level: JSONArray, maxSize: Double, color: androidx.compose.ui.graphics.Color, pd: Int) {
    val size = level.optDouble(1)
    Box(Modifier.fillMaxWidth().height(22.dp)) {
        val share = if (maxSize > 0) (size / maxSize).toFloat().coerceIn(0f, 1f) else 0f
        Row(Modifier.matchParentSize()) {
            Spacer(Modifier.weight(1.0001f - share))
            if (share > 0) Box(Modifier.weight(share).fillMaxHeight().background(color.copy(alpha = 0.12f)))
        }
        Row(Modifier.matchParentSize().padding(horizontal = 4.dp), verticalAlignment = Alignment.CenterVertically) {
            Text(level.optDouble(0).price(pd), color = color, style = MaterialTheme.typography.bodySmall.merge(Numbers), modifier = Modifier.weight(1f))
            Text(size.toString(), style = MaterialTheme.typography.bodySmall.merge(Numbers))
        }
    }
}
