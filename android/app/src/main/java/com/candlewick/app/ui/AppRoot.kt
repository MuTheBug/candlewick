package com.candlewick.app.ui

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.CandlestickChart
import androidx.compose.material.icons.rounded.GraphicEq
import androidx.compose.material.icons.rounded.Percent
import androidx.compose.material.icons.rounded.RocketLaunch
import androidx.compose.material.icons.rounded.Science
import androidx.compose.material.icons.rounded.SmartToy
import androidx.compose.material.icons.rounded.SwapVert
import androidx.compose.material.icons.rounded.TravelExplore
import androidx.compose.material3.Badge
import androidx.compose.material3.BadgedBox
import androidx.compose.material3.Icon
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.NavigationBarItemDefaults
import androidx.compose.material3.Scaffold
import androidx.compose.material3.SnackbarDuration
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Text
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.sp
import androidx.compose.ui.graphics.Color
import com.candlewick.app.core.Repo
import com.candlewick.app.core.ServerVersion
import com.candlewick.app.core.rememberSaved
import com.candlewick.app.core.rememberSavedEnum
import com.candlewick.app.core.rememberSavedIndex
import com.candlewick.app.ui.ai.AiSheet
import com.candlewick.app.ui.ai.AiTradeSheet
import com.candlewick.app.ui.auto.AutoScreen
import com.candlewick.app.ui.auto.EchoScreen
import com.candlewick.app.ui.auto.GainersScreen
import com.candlewick.app.ui.auto.OddsScreen
import com.candlewick.app.ui.chart.ChartScreen
import com.candlewick.app.ui.lab.LabScreen
import com.candlewick.app.ui.markets.MarketsScreen
import com.candlewick.app.ui.settings.SettingsScreen
import com.candlewick.app.ui.theme.Palette
import com.candlewick.app.ui.trade.OrderSheet
import com.candlewick.app.ui.trade.TradeScreen

enum class Tab(val label: String) { Markets("Markets"), Chart("Chart"), Trade("Trade"), Lab("Lab"), Auto("Auto"), Odds("Odds"), Gainers("Gainers"), Echo("Echo") }

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun AppRoot(initialTab: Tab? = null, beforeTrading: (start: () -> Unit) -> Unit = { it() }) {
    val state by Repo.state.collectAsState()
    val remoteStatus by com.candlewick.app.core.RemoteLink.status.collectAsState()
    // Where you were: the tab and the sheet that was open come back after the app restarts.
    var tab by (if (initialTab != null) remember { mutableStateOf(initialTab) } else rememberSavedEnum("tab", Tab.Chart))
    var settings by rememberSaved("open.settings", false)
    val orderSaved = rememberSaved("open.order", "")
    var order by remember {
        mutableStateOf(when (orderSaved.value) {
            "buy" -> com.candlewick.app.ui.trade.OrderPreset(true)
            "sell" -> com.candlewick.app.ui.trade.OrderPreset(false)
            else -> null
        })
    }
    LaunchedEffect(order) { orderSaved.value = when (order?.buy) { true -> "buy"; false -> "sell"; null -> "" } }
    var ai by rememberSaved("open.ai", false)
    var aiTrade by rememberSavedIndex("open.aiTrade")  // an AI strategy being turned into auto trading
    var chartTrade by rememberSaved("open.chartTrade", false)  // the open chart's own calls being turned into auto trading
    var symbolPicker by rememberSaved("open.symbols", false)
    // The chart in full screen (no tabs, no system bars); landscape unless you turn the phone back.
    var fullChart by rememberSaved("chart.full", false)
    val full = fullChart && tab == Tab.Chart && !settings
    val snackbar = remember { SnackbarHostState() }
    // A pairing code from the server's QR code or a link: open Settings, which asks before connecting.
    val pairCode by com.candlewick.app.ui.settings.PairRequest.code.collectAsState()
    LaunchedEffect(pairCode) { if (pairCode != null) settings = true }
    var lastNotice by remember { mutableStateOf(state.noticeId) }
    LaunchedEffect(state.noticeId) {
        if (state.noticeId != lastNotice && state.notice.isNotEmpty()) {
            lastNotice = state.noticeId
            snackbar.showSnackbar(state.notice, duration = SnackbarDuration.Short)
        }
    }

    // The chart as the trader that holds it trades it: its timeframe, bars and strategy.
    val openTradeChart: (String) -> Unit = { sym ->
        val old = Repo.remote && ServerVersion.older(remoteStatus.version, ServerVersion.RISK_SETUP)
        if (old) Repo.send("setSeries", "cat" to 1, "symbol" to sym) { tab = Tab.Chart }
        else Repo.send("openTradeChart", "symbol" to sym, reloadSettings = true) { r ->
            if (r.has("error")) Repo.send("setSeries", "cat" to 1, "symbol" to sym)
            tab = Tab.Chart
        }
    }

    Box(Modifier.fillMaxSize()) {
        Scaffold(
            containerColor = Palette.Bg,
            contentWindowInsets = WindowInsets(0),
            snackbarHost = { SnackbarHost(snackbar) },
            topBar = { if (Repo.remote && !full) com.candlewick.app.ui.settings.VpsStrip(onClick = { settings = true }) },
            bottomBar = {
                if (!full) NavigationBar(containerColor = Palette.Surface, tonalElevation = androidx.compose.ui.unit.Dp(0f)) {
                    for (t in Tab.entries) {
                        NavigationBarItem(
                            selected = t == tab,
                            onClick = { tab = t },
                            icon = {
                                val icon = when (t) {
                                    Tab.Markets -> Icons.Rounded.TravelExplore
                                    Tab.Chart -> Icons.Rounded.CandlestickChart
                                    Tab.Trade -> Icons.Rounded.SwapVert
                                    Tab.Lab -> Icons.Rounded.Science
                                    Tab.Auto -> Icons.Rounded.SmartToy
                                    Tab.Odds -> Icons.Rounded.Percent
                                    Tab.Gainers -> Icons.Rounded.RocketLaunch
                                    Tab.Echo -> Icons.Rounded.GraphicEq
                                }
                                val dot = (t == Tab.Auto && state.autoRunning) || (t == Tab.Odds && state.oddsRunning) || (t == Tab.Gainers && state.gainersRunning) ||
                                    (t == Tab.Echo && state.echoRunning) || (t == Tab.Lab && (state.runnerRunning || state.labBusy)) ||
                                    (t == Tab.Trade && state.positions.isNotEmpty())
                                BadgedBox(badge = { if (dot) Badge(containerColor = if (t == Tab.Trade) Palette.Accent else Palette.Up) }) {
                                    Icon(icon, t.label)
                                }
                            },
                            // Eight tabs: a smaller label keeps "Markets" whole on a phone.
                            label = { Text(t.label, maxLines = 1, softWrap = false,
                                style = androidx.compose.material3.MaterialTheme.typography.labelSmall.copy(letterSpacing = 0.sp)) },
                            colors = NavigationBarItemDefaults.colors(
                                selectedIconColor = Palette.Accent, selectedTextColor = Palette.Accent,
                                indicatorColor = Palette.Accent.copy(alpha = 0.14f),
                                unselectedIconColor = Palette.Dim, unselectedTextColor = Palette.Dim,
                            ),
                        )
                    }
                }
            },
        ) { padding ->
            Box(Modifier.fillMaxSize().padding(padding)) {
                when (tab) {
                    Tab.Markets -> MarketsScreen(state.symbol, { cat, sym ->
                        Repo.send("setSeries", "cat" to cat, "symbol" to sym)
                        tab = Tab.Chart
                    })
                    Tab.Chart -> ChartScreen(state, onPickSymbol = { symbolPicker = true }, onOpenSettings = { settings = true },
                        onTrade = { order = it }, onOpenAi = { ai = true }, onOpenPosition = { tab = Tab.Trade },
                        onAutoTrade = { chartTrade = true }, full = full, onFull = { fullChart = it })
                    Tab.Trade -> TradeScreen(state, onOpenSettings = { settings = true }, onOpenChart = openTradeChart)
                    Tab.Lab -> LabScreen(state, onShowChart = { tab = Tab.Chart }, beforeTrading = beforeTrading,
                        onOpenAuto = { tab = Tab.Auto })
                    Tab.Auto -> AutoScreen(state, onStart = { beforeTrading { Repo.send("autoStart") } }, beforeTrading = beforeTrading)
                    Tab.Odds -> OddsScreen(state, beforeTrading = beforeTrading)
                    Tab.Gainers -> GainersScreen(state, beforeTrading = beforeTrading)
                    Tab.Echo -> EchoScreen(state, beforeTrading = beforeTrading, onOpenChart = openTradeChart)
                }
            }
        }
        AnimatedVisibility(settings, enter = slideInHorizontally { it } + fadeIn(), exit = slideOutHorizontally { it } + fadeOut()) {
            SettingsScreen(state, onClose = { settings = false })
        }
    }

    order?.let { preset -> OrderSheet(state, preset, onOpenSettings = { order = null; settings = true }) { order = null } }
    if (ai && state.aiEnabled) AiSheet(state, onOpenSettings = { settings = true }, onAutoTrade = { aiTrade = it; ai = false }) { ai = false }
    aiTrade?.takeIf { state.aiEnabled }?.let { index ->
        AiTradeSheet(index, state, beforeTrading = beforeTrading, onOpenAuto = { aiTrade = null; tab = Tab.Auto }) { aiTrade = null }
    }
    if (chartTrade) AiTradeSheet(-1, state, beforeTrading = beforeTrading, onOpenAuto = { chartTrade = false; tab = Tab.Auto }) {
        chartTrade = false
    }
    if (symbolPicker) {
        val sheet = rememberModalBottomSheetState(skipPartiallyExpanded = true)
        ModalBottomSheet(onDismissRequest = { symbolPicker = false }, sheetState = sheet, containerColor = Palette.Bg,
            dragHandle = null, contentColor = Palette.Text) {
            MarketsScreen(state.symbol, { cat, sym ->
                Repo.send("setSeries", "cat" to cat, "symbol" to sym)
                symbolPicker = false
            }, title = "Choose a market")
        }
    }
}
