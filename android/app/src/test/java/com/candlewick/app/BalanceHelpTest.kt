package com.candlewick.app

import androidx.test.ext.junit.runners.AndroidJUnit4
import com.candlewick.app.core.Account
import com.candlewick.app.core.AppState
import com.candlewick.app.core.ChartType
import com.candlewick.app.core.Position
import com.candlewick.app.core.ServerVersion
import com.candlewick.app.core.TradeEnv
import com.candlewick.app.core.qty
import com.candlewick.app.ui.trade.BalanceFix
import com.candlewick.app.ui.trade.balanceProblem
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.annotation.Config

/** "Balance is zero" on Buy or Sell: the app says why, and offers the fix where there is one. */
@RunWith(AndroidJUnit4::class)
@Config(sdk = [35])
class BalanceHelpTest {
    private fun st(env: TradeEnv, a: Account, keys: Boolean = true) =
        AppState(env = env, account = a, keysDemo = keys, keysTestnet = keys, keysLive = keys)

    @Test
    fun money_to_trade_with_needs_no_help() {
        assertNull(balanceProblem(st(TradeEnv.Paper, Account(true, 10000.0, 9000.0, 10000.0))))
        assertNull(balanceProblem(st(TradeEnv.Live, Account(true, 50.0, 40.0, 50.0))))
        assertNull(balanceProblem(st(TradeEnv.Live, Account())))  // still loading
    }

    @Test
    fun each_empty_account_gets_its_fix() {
        val empty = Account(true, 0.0, 0.0, 0.0)
        assertEquals(BalanceFix.ResetPaper, balanceProblem(st(TradeEnv.Paper, empty))?.fix)
        assertEquals(BalanceFix.DemoMoney, balanceProblem(st(TradeEnv.Demo, empty))?.fix)
        assertEquals(BalanceFix.OpenTestnet, balanceProblem(st(TradeEnv.Testnet, empty))?.fix)
        // LIVE: the deposit sits in the Funding wallet.
        val funded = balanceProblem(st(TradeEnv.Live, empty.copy(funding = 250.5)))
        assertEquals(BalanceFix.MoveFunding, funded?.fix)
        assertTrue(funded!!.title.contains("250.50"))
        // LIVE with nothing anywhere: no button, just what to do.
        assertEquals(BalanceFix.None, balanceProblem(st(TradeEnv.Live, empty.copy(funding = 0.0)))?.fix)
    }

    @Test
    fun money_held_back_says_by_what() {
        // Money, none of it free: the engine's reason (here: coins that are not margin).
        val coins = Account(true, 1500.0, 0.0, 1500.0, nonMargin = 1400.0, nonMarginCoins = "BTC, PEPE",
            heldTitle = "Your coins are not used as margin", heldText = "1400.00 USD is in BTC, PEPE, which Bybit does not count as margin.")
        val p = balanceProblem(st(TradeEnv.Live, coins))
        assertEquals("Your coins are not used as margin", p?.title)
        assertTrue(p!!.text.contains("BTC, PEPE"))
        // Without the engine's reason: margin in use only when something is open.
        val held = Account(true, 500.0, 0.2, 480.0)
        assertEquals("Nothing is available to trade", balanceProblem(st(TradeEnv.Live, held))?.title)
        val pos = Position("BTCUSDT", 0.01, 95000.0, 95500.0, 5.0, 5.0, 0.0, 0.0, 0.0, 190.0, 2)
        val busy = balanceProblem(st(TradeEnv.Live, held).copy(positions = listOf(pos)))
        assertEquals("All your margin is in use", busy?.title)
        assertEquals(BalanceFix.None, busy?.fix)
    }

    @Test
    fun an_older_vps_server_is_named_first() {
        // A 0.5.0 server reads isolated-margin accounts as "all margin in use": update it, do not trust the number.
        val held = st(TradeEnv.Live, Account(true, 500.0, 0.0, 500.0))
        val old = balanceProblem(held, remote = true, serverVersion = "0.5.0")
        assertEquals(BalanceFix.UpdateVps, old?.fix)
        assertTrue(old!!.text.contains("0.5.0"))
        assertEquals("Nothing is available to trade", balanceProblem(held, remote = true, serverVersion = "0.6.1")?.title)
        // The paper account lives on the server too, but its balance is its own.
        assertEquals(BalanceFix.ResetPaper,
            balanceProblem(st(TradeEnv.Paper, Account(true, 0.0, 0.0, 0.0)), remote = true, serverVersion = "0.5.0")?.fix)
        // Versions compare number by number.
        assertTrue(ServerVersion.less("0.5.0", "0.6.1"))
        assertTrue(ServerVersion.less("0.9.9", "0.10.0"))
        assertTrue(!ServerVersion.less("0.6.1", "0.6.1"))
        assertTrue(!ServerVersion.older("", "0.6.1"))  // unknown is not older
        assertTrue(!ServerVersion.hasChart("0.5.0", ChartType.Compass))
        assertTrue(ServerVersion.hasChart("0.6.0", ChartType.Compass))
        assertTrue(ServerVersion.hasChart("0.5.0", ChartType.Tide))
        assertTrue(!ServerVersion.hasChart("0.6.1", ChartType.Odds))
        assertTrue(ServerVersion.hasChart("0.7.0", ChartType.Odds))
        // The Forecast chart came with 0.15.0: an older VPS shows "update VPS" on its tile.
        assertEquals("0.15.0", ServerVersion.since(com.candlewick.app.core.ChartType.Forecast))
        assertTrue(ServerVersion.older("0.14.0", ServerVersion.since(com.candlewick.app.core.ChartType.Forecast)!!))
        assertTrue(!ServerVersion.older("0.15.0", ServerVersion.FORECAST))
        // The strategy came with 0.21.0, and the older strategies left with it.
        assertTrue(ServerVersion.older("0.20.0", ServerVersion.STRATEGY))
        assertTrue(!ServerVersion.older("0.21.0", ServerVersion.STRATEGY))
        assertTrue(ServerVersion.older("0.26.0", ServerVersion.SAFEGUARDS))
        assertTrue(!ServerVersion.older("0.27.0", ServerVersion.SAFEGUARDS))
        assertTrue(ServerVersion.older("0.27.0", ServerVersion.STAKE))
        assertTrue(!ServerVersion.older(ServerVersion.app, ServerVersion.STAKE))  // this version has it
    }

    @Test
    fun sizes_and_the_status_line_read_cleanly() {
        assertEquals("15.6", (15.6 + 1e-15).qty())
        assertEquals("748", 748.0.qty())
        assertEquals("0.001", 0.001.qty())
        // The VPS status line: the strategy with its money, one position, and starting.
        val on = com.candlewick.app.core.ServerSummary(running = true, open = 8, value = 212.5)
        assertTrue(on.trading)
        assertEquals("Strategy on PAPER · 8 positions · its money 212.50", on.line())
        assertTrue(com.candlewick.app.core.ServerSummary(running = true, open = 1).line().endsWith("1 position"))
        assertTrue(com.candlewick.app.core.ServerSummary(keepRunning = true).trading)
        assertEquals("Not trading", com.candlewick.app.core.ServerSummary().line())
    }

    @Test
    fun keys_and_bybit_errors_are_explained() {
        assertEquals(BalanceFix.Keys, balanceProblem(st(TradeEnv.Demo, Account(), keys = false))?.fix)
        val ip = balanceProblem(st(TradeEnv.Live, Account(error = "wallet: retCode 10010: Unmatched IP, please check your API key's bound IP addresses.")), remote = true)
        assertEquals(BalanceFix.Keys, ip?.fix)
        assertTrue(ip!!.text.contains("VPS"))
        assertTrue(ip.detail.startsWith("retCode 10010"))
        val ended = balanceProblem(st(TradeEnv.Live, Account(error = "wallet: retCode 33004: Your api key has expired.")), remote = true)
        assertEquals(BalanceFix.Keys, ended?.fix)
        assertTrue(ended!!.text.contains("after three months") && ended.text.contains("tied to your VPS's address"))
        val wrongEnv = balanceProblem(st(TradeEnv.Demo, Account(error = "wallet: retCode 10003: API key is invalid.")))
        assertTrue(wrongEnv!!.text.contains("Demo keys are made inside Demo trading"))
        val blocked = balanceProblem(st(TradeEnv.Live, Account(error = "wallet: HTTP 403: unexpected response (access denied - Bybit blocks some regions/IPs)")))
        assertEquals(BalanceFix.None, blocked?.fix)
        assertTrue(blocked!!.text.contains("blocks some countries"))
    }
}
