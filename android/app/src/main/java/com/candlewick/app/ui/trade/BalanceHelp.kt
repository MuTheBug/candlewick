package com.candlewick.app.ui.trade

import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalUriHandler
import androidx.compose.ui.unit.dp
import com.candlewick.app.core.AppState
import com.candlewick.app.core.Repo
import com.candlewick.app.core.TradeEnv
import com.candlewick.app.core.price
import com.candlewick.app.ui.components.GhostButton
import com.candlewick.app.ui.components.Panel
import com.candlewick.app.ui.theme.Palette

/** What fixes an empty balance: nothing in the app, the keys, or a button that does it. */
enum class BalanceFix { None, Keys, ResetPaper, DemoMoney, MoveFunding, OpenTestnet }

data class BalanceProblem(val title: String, val text: String, val fix: BalanceFix = BalanceFix.None, val fixLabel: String = "",
                          val detail: String = "")

/**
 * Why there is no money to trade with, or null when there is. [remote]: the app runs on a VPS
 * (its IP address, not the phone's, is the one Bybit sees).
 */
fun balanceProblem(s: AppState, remote: Boolean = false): BalanceProblem? {
    val a = s.account
    val env = s.env
    val name = when (env) {
        TradeEnv.Paper -> "paper"
        TradeEnv.Demo -> "Bybit Demo"
        TradeEnv.Testnet -> "Bybit Testnet"
        TradeEnv.Live -> "Bybit LIVE"
    }
    if (env != TradeEnv.Paper && (!s.hasKeys(env) || a.error.contains("key/secret not set")))
        return BalanceProblem("No $name API key yet", "Without a key there is no balance to trade with. LIVE, Demo and " +
            "Testnet each need their own key: Settings, Bybit keys.", BalanceFix.Keys, "Add a key")
    if (!a.valid && a.error.isNotEmpty()) return accountError(a.error, name, remote)
    if (!a.valid || a.available >= 1.0) return null
    if (a.equity >= 1.0)
        return BalanceProblem("All your margin is in use", "Open positions and orders hold all of it. Close or cancel " +
            "something, or use a smaller amount.")
    return when (env) {
        TradeEnv.Paper -> BalanceProblem("Your paper account is empty", "Start it again with fresh paper money.",
            BalanceFix.ResetPaper, "Reset to ${s.paperBalance.price(0)} USDT")
        TradeEnv.Demo -> BalanceProblem("Your Bybit Demo account has no USDT", "Bybit gives demo money for free.",
            BalanceFix.DemoMoney, "Add 100,000 demo USDT")
        TradeEnv.Testnet -> BalanceProblem("Your Bybit Testnet account has no USDT", "Testnet money is free: on " +
            "testnet.bybit.com, open Assets and request test coins.", BalanceFix.OpenTestnet, "Open testnet.bybit.com")
        TradeEnv.Live -> if (a.funding >= 0.01)
            BalanceProblem("Your ${a.funding.price(2)} USDT is in the Funding wallet", "Bybit puts deposits in Funding, " +
                "but only the Unified Trading account can trade.", BalanceFix.MoveFunding, "Move ${a.funding.price(2)} USDT to trading")
        else BalanceProblem("Your Bybit trading account has no USDT", "Deposit USDT on Bybit, or move it to the Unified " +
            "Trading account in the Bybit app: Assets, Transfer.")
    }
}

private fun accountError(e: String, name: String, remote: Boolean): BalanceProblem {
    val where = if (remote) "your VPS" else "this phone"
    fun has(vararg k: String) = k.any { e.contains(it, ignoreCase = true) }
    val (text, fix) = when {
        has("retCode 10003", "API key is invalid") -> "The key is not a $name key. LIVE, Demo and Testnet keys are " +
            "separate (Demo keys are made inside Demo trading)." to BalanceFix.Keys
        has("retCode 10004", "error sign") -> "The secret does not match the key. Paste both again." to BalanceFix.Keys
        has("retCode 10005", "permission denied") -> "The key may not read the account. Give it Read-Write for " +
            "Unified Trading (Orders and Positions)." to BalanceFix.Keys
        has("retCode 10010", "unmatched ip") -> "The key only works from certain IP addresses, and $where is not one. " +
            "In Bybit, API, edit the key: add the address of $where or remove the IP limit." to BalanceFix.Keys
        has("retCode 10002", "timestamp", "recv_window") -> "The clock on $where is wrong. Turn on automatic date " +
            "and time." to BalanceFix.None
        has("HTTP 403", "access denied") -> "Bybit refused the connection from $where. It blocks some countries and " +
            "data centres." to BalanceFix.None
        has("network:") -> "No connection to Bybit from $where." to BalanceFix.None
        else -> "Bybit did not send the balance." to BalanceFix.None
    }
    return BalanceProblem("The $name balance could not be read", text, fix, if (fix == BalanceFix.Keys) "Check the key" else "",
        e.removePrefix("wallet: "))
}

/** The problem in a panel, with its fix. Shows nothing when the balance is fine. */
@Composable
fun BalanceHelp(state: AppState, onOpenSettings: () -> Unit, modifier: Modifier = Modifier) {
    val p = balanceProblem(state, Repo.remote) ?: return
    val uri = LocalUriHandler.current
    Panel(modifier.fillMaxWidth(), padding = 12.dp) {
        Text(p.title, color = Palette.Warn, style = MaterialTheme.typography.titleSmall)
        Text(p.text, color = Palette.Dim, style = MaterialTheme.typography.bodySmall)
        if (p.detail.isNotEmpty()) Text("Bybit: ${p.detail}", color = Palette.Dim.copy(alpha = 0.7f),
            style = MaterialTheme.typography.labelSmall)
        if (p.fix != BalanceFix.None) {
            Spacer(Modifier.height(8.dp))
            GhostButton(p.fixLabel, {
                when (p.fix) {
                    BalanceFix.Keys -> onOpenSettings()
                    BalanceFix.ResetPaper -> Repo.send("paperReset", "balance" to state.paperBalance.coerceAtLeast(10.0))
                    BalanceFix.DemoMoney -> Repo.send("demoFunds", "usdt" to 100000.0)
                    BalanceFix.MoveFunding -> Repo.send("fundTransfer")
                    BalanceFix.OpenTestnet -> runCatching { uri.openUri("https://testnet.bybit.com") }
                    BalanceFix.None -> {}
                }
            }, Modifier.fillMaxWidth(), color = Palette.Accent)
        }
    }
}
