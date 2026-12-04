package com.candlewick.app

import androidx.test.ext.junit.runners.AndroidJUnit4
import com.candlewick.app.core.Account
import com.candlewick.app.core.AppState
import com.candlewick.app.core.TradeEnv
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
        // Money, but all of it holding positions.
        val busy = balanceProblem(st(TradeEnv.Live, Account(true, 500.0, 0.2, 480.0)))
        assertEquals(BalanceFix.None, busy?.fix)
        assertTrue(busy!!.title.contains("margin"))
    }

    @Test
    fun keys_and_bybit_errors_are_explained() {
        assertEquals(BalanceFix.Keys, balanceProblem(st(TradeEnv.Demo, Account(), keys = false))?.fix)
        val ip = balanceProblem(st(TradeEnv.Live, Account(error = "wallet: retCode 10010: Unmatched IP, please check your API key's bound IP addresses.")), remote = true)
        assertEquals(BalanceFix.Keys, ip?.fix)
        assertTrue(ip!!.text.contains("VPS"))
        assertTrue(ip.detail.startsWith("retCode 10010"))
        val wrongEnv = balanceProblem(st(TradeEnv.Demo, Account(error = "wallet: retCode 10003: API key is invalid.")))
        assertTrue(wrongEnv!!.text.contains("Demo keys are made inside Demo trading"))
        val blocked = balanceProblem(st(TradeEnv.Live, Account(error = "wallet: HTTP 403: unexpected response (access denied - Bybit blocks some regions/IPs)")))
        assertEquals(BalanceFix.None, blocked?.fix)
        assertTrue(blocked!!.text.contains("blocks some countries"))
    }
}
