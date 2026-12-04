package com.candlewick.app.ui.trade

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import com.candlewick.app.core.AppState
import com.candlewick.app.core.Repo
import com.candlewick.app.core.TradeEnv
import com.candlewick.app.core.fixed
import com.candlewick.app.core.floorToStep
import com.candlewick.app.core.price
import com.candlewick.app.ui.components.BigButton
import com.candlewick.app.ui.components.Chip
import com.candlewick.app.ui.components.ConfirmDialog
import com.candlewick.app.ui.components.EnvBadge
import com.candlewick.app.ui.components.Field
import com.candlewick.app.ui.components.KeyValue
import com.candlewick.app.ui.components.Panel
import com.candlewick.app.ui.components.SectionTitle
import com.candlewick.app.ui.components.Segmented
import com.candlewick.app.ui.components.SwitchRow
import com.candlewick.app.ui.theme.Palette
import kotlin.math.abs
import kotlin.math.max
import kotlin.math.roundToInt

private const val TAKER_FEE = 0.00055

/** How the order ticket opens: the side, and optionally a stop and target (in % of the price) and where they came from. */
data class OrderPreset(val buy: Boolean, val slPct: Double? = null, val tpPct: Double? = null, val note: String? = null)

private fun roundPct(v: Double) = kotlin.math.round(v * 100) / 100

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun OrderSheet(state: AppState, preset: OrderPreset, onOpenSettings: () -> Unit = {}, onClose: () -> Unit) {
    val sheet = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    var buy by remember { mutableStateOf(preset.buy) }
    // The ticket remembers how you like it (amount, leverage, stops), also after the app restarts.
    var limit by com.candlewick.app.core.rememberSaved("order.limit", false)
    var limitPrice by remember { mutableStateOf(if (state.last > 0) state.last.fixed(state.pd) else "") }
    var usdt by com.candlewick.app.core.rememberSaved("order.usdt", "100")
    val maxLev = max(1, minOf(state.maxLev, 50.0).toInt())
    val savedLev = com.candlewick.app.core.rememberSaved("order.lev", 5f)
    var lev by remember { mutableFloatStateOf(savedLev.value.coerceIn(1f, maxLev.toFloat())) }
    LaunchedEffect(lev) { savedLev.value = lev }
    // A signal's stop and target are for this ticket only; your own choices are kept for the next one.
    var useSl by (if (preset.slPct != null) remember { mutableStateOf(true) } else com.candlewick.app.core.rememberSaved("order.useSl", true))
    var slPct by (if (preset.slPct != null) remember { mutableStateOf(roundPct(preset.slPct)) } else com.candlewick.app.core.rememberSaved("order.slPct", 2.0))
    var useTp by (if (preset.tpPct != null) remember { mutableStateOf(true) } else com.candlewick.app.core.rememberSaved("order.useTp", false))
    var tpPct by (if (preset.tpPct != null) remember { mutableStateOf(roundPct(preset.tpPct)) } else com.candlewick.app.core.rememberSaved("order.tpPct", 4.0))
    var reduceOnly by remember { mutableStateOf(false) }
    var confirm by remember { mutableStateOf(false) }

    val color = if (buy) Palette.Up else Palette.Down
    val px = if (limit) limitPrice.toDoubleOrNull() ?: 0.0 else state.last
    val notional = usdt.toDoubleOrNull() ?: 0.0
    val qty = if (px > 0) floorToStep(notional / px, state.qtyStep) else 0.0
    val sl = if (useSl && px > 0) px * (1 + (if (buy) -slPct else slPct) / 100) else 0.0
    val tp = if (useTp && px > 0) px * (1 + (if (buy) tpPct else -tpPct) / 100) else 0.0
    val margin = qty * px / lev
    val fee = qty * px * TAKER_FEE
    val lossAtStop = if (sl > 0) qty * abs(px - sl) + 2 * fee else 0.0
    val gainAtTarget = if (tp > 0) qty * abs(tp - px) - 2 * fee else 0.0
    val avail = state.account.available
    val tooSmall = qty < state.minQty || qty <= 0

    fun submit() {
        Repo.send(
            "order", "symbol" to state.symbol, "side" to (if (buy) "buy" else "sell"), "type" to (if (limit) "limit" else "market"),
            "usdt" to notional, "price" to (if (limit) px else 0.0), "leverage" to lev.roundToInt(),
            "sl" to (if (sl > 0) sl.fixed(state.pd).toDouble() else 0.0), "tp" to (if (tp > 0) tp.fixed(state.pd).toDouble() else 0.0),
            "reduceOnly" to reduceOnly,
        )
        onClose()
    }

    ModalBottomSheet(onDismissRequest = onClose, sheetState = sheet, containerColor = Palette.Raised, contentColor = Palette.Text) {
        Column(Modifier.padding(horizontal = 16.dp).verticalScroll(rememberScrollState()).imePadding().navigationBarsPadding()) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(state.symbol, style = MaterialTheme.typography.titleLarge, modifier = Modifier.weight(1f))
                EnvBadge(state.env)
            }
            Text("Last ${state.last.price(state.pd)}", color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
            preset.note?.let {
                Spacer(Modifier.height(8.dp))
                Panel(padding = 10.dp) { Text(it, color = Palette.Accent, style = MaterialTheme.typography.bodySmall) }
            }
            if (!state.tradable) {
                Spacer(Modifier.height(12.dp))
                Panel { Text("Orders are for USDT perpetuals. ${state.symbol} on this market can only be charted.", color = Palette.Warn) }
                Spacer(Modifier.height(24.dp))
                return@Column
            }
            Spacer(Modifier.height(12.dp))
            Segmented(listOf(true, false), buy, { if (it) "Buy / Long" else "Sell / Short" }, { buy = it }, Modifier.fillMaxWidth(),
                colorOf = { if (it) Palette.Up else Palette.Down })
            Spacer(Modifier.height(10.dp))
            Segmented(listOf(false, true), limit, { if (it) "Limit" else "Market" }, { limit = it }, Modifier.fillMaxWidth())
            if (limit) {
                Spacer(Modifier.height(10.dp))
                Field("Limit price", limitPrice, { limitPrice = it }, number = true, suffix = "USDT")
            }
            SectionTitle("Size")
            Field("Amount", usdt, { usdt = it }, number = true, suffix = "USDT")
            Row(Modifier.fillMaxWidth().padding(top = 8.dp), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                for (p in listOf(10, 25, 50, 100)) Chip("$p%", false, {
                    usdt = (avail * lev * p / 100 * 0.98).fixed(0)
                }, Modifier.weight(1f))
            }
            Text("≈ ${qty.fixed(state.qtyDecimals)} ${state.base}  ·  available ${avail.price(2)} USDT", color = Palette.Dim,
                style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
            // No money to trade with: why, and the fix (reset paper, demo money, Funding to trading, the key).
            BalanceHelp(state, onOpenSettings, Modifier.padding(top = 8.dp))
            SectionTitle("Leverage ${lev.roundToInt()}x")
            Slider(value = lev, onValueChange = { lev = it.roundToInt().toFloat() }, valueRange = 1f..maxLev.toFloat(),
                steps = (maxLev - 2).coerceAtLeast(0),
                colors = SliderDefaults.colors(thumbColor = color, activeTrackColor = color, inactiveTrackColor = Palette.Line,
                    activeTickColor = color.copy(alpha = 0f), inactiveTickColor = Palette.Line.copy(alpha = 0f)))
            SectionTitle("Protect")
            SwitchRow("Stop-loss", useSl, { useSl = it }, subtitle = if (useSl) "at ${sl.price(state.pd)} (−${slPct}%)" else "No stop: risky")
            if (useSl) Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                for (p in listOf(0.5, 1.0, 2.0, 3.0, 5.0)) Chip("$p%", p == slPct, { slPct = p }, color = Palette.Down)
            }
            SwitchRow("Take-profit", useTp, { useTp = it }, subtitle = if (useTp) "at ${tp.price(state.pd)} (+${tpPct}%)" else null)
            if (useTp) Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                for (p in listOf(1.0, 2.0, 4.0, 6.0, 10.0)) Chip("$p%", p == tpPct, { tpPct = p }, color = Palette.Up)
            }
            if (state.positionHere != null) SwitchRow("Reduce only", reduceOnly, { reduceOnly = it }, subtitle = "Only make your position smaller")
            Spacer(Modifier.height(8.dp))
            Panel(padding = 12.dp) {
                KeyValue("Margin", "${margin.price(2)} USDT")
                KeyValue("Fee (taker)", "${fee.price(2)} USDT")
                if (sl > 0) KeyValue("Loss at stop", "−${lossAtStop.price(2)} USDT", Palette.Down)
                if (tp > 0) KeyValue("Gain at target", "+${gainAtTarget.price(2)} USDT", Palette.Up)
            }
            Spacer(Modifier.height(14.dp))
            BigButton(
                (if (buy) "Buy / Long " else "Sell / Short ") + notional.fixed(0) + " USDT",
                { if (state.env == TradeEnv.Live && state.confirmReal) confirm = true else submit() },
                Modifier.fillMaxWidth(), color = color, enabled = !tooSmall,
            )
            if (tooSmall) Text("The size is below the minimum order of ${state.minQty} ${state.base}.", color = Palette.Warn,
                style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(top = 6.dp))
            Spacer(Modifier.height(24.dp))
        }
    }
    if (confirm) {
        ConfirmDialog("Real money order", "${if (buy) "Buy" else "Sell"} ${qty.fixed(state.qtyDecimals)} ${state.base} " +
            "(${notional.fixed(0)} USDT, ${lev.roundToInt()}x) on your LIVE Bybit account?", "Place order", { submit() },
            { confirm = false }, color = Palette.Down)
    }
}
