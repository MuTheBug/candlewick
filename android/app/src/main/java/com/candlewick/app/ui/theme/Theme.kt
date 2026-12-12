package com.candlewick.app.ui.theme

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp
import com.candlewick.app.core.TradeEnv

// One palette for the whole app, matching the desktop terminal.
object Palette {
    val Bg = Color(0xFF0A0D12)
    val Surface = Color(0xFF11151C)
    val Raised = Color(0xFF171C25)
    val Line = Color(0xFF222935)
    val Text = Color(0xFFE6E9EF)
    val Dim = Color(0xFF8A93A3)
    val Faint = Color(0xFF5D6675)
    val Up = Color(0xFF26C281)
    val Down = Color(0xFFF05252)
    val Accent = Color(0xFF569CFF)
    val Warn = Color(0xFFFFB547)
    val Violet = Color(0xFFB79CFF)   // AI
    val ChartBg = Color(0xFF0D1015)
    val Grid = Color(0xFF181D26)

    fun env(e: TradeEnv) = when (e) {
        TradeEnv.Paper -> Accent
        TradeEnv.Demo -> Color(0xFF4DD0E1)
        TradeEnv.Testnet -> Color(0xFFFFB74D)
        TradeEnv.Live -> Down
    }

    fun change(v: Double) = when {
        v > 0 -> Up
        v < 0 -> Down
        else -> Dim
    }
}

private val scheme = darkColorScheme(
    primary = Palette.Accent,
    onPrimary = Color(0xFF06101F),
    secondary = Palette.Up,
    onSecondary = Color(0xFF04140D),
    tertiary = Palette.Violet,
    background = Palette.Bg,
    onBackground = Palette.Text,
    surface = Palette.Surface,
    onSurface = Palette.Text,
    surfaceVariant = Palette.Raised,
    onSurfaceVariant = Palette.Dim,
    surfaceContainer = Palette.Surface,
    surfaceContainerHigh = Palette.Raised,
    surfaceContainerHighest = Color(0xFF1E2430),
    surfaceContainerLow = Palette.Surface,
    surfaceContainerLowest = Palette.Bg,
    outline = Palette.Line,
    outlineVariant = Palette.Line,
    error = Palette.Down,
    onError = Color.White,
    secondaryContainer = Color(0xFF1B2A44),
    onSecondaryContainer = Palette.Text,
)

/** Prices and amounts line up in columns. */
val Numbers = TextStyle(fontFeatureSettings = "tnum")

private val typography = Typography().let { t ->
    t.copy(
        headlineLarge = t.headlineLarge.copy(fontWeight = FontWeight.SemiBold, fontFeatureSettings = "tnum"),
        headlineMedium = t.headlineMedium.copy(fontWeight = FontWeight.SemiBold, fontFeatureSettings = "tnum"),
        headlineSmall = t.headlineSmall.copy(fontWeight = FontWeight.SemiBold, fontFeatureSettings = "tnum"),
        titleLarge = t.titleLarge.copy(fontWeight = FontWeight.SemiBold, fontSize = 20.sp),
        titleMedium = t.titleMedium.copy(fontWeight = FontWeight.SemiBold),
        labelLarge = t.labelLarge.copy(fontWeight = FontWeight.SemiBold),
    )
}

@Composable
fun CandlewickTheme(content: @Composable () -> Unit) {
    MaterialTheme(colorScheme = scheme, typography = typography, content = content)
}
