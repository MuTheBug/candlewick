package com.candlewick.app.ui.markets

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material.icons.rounded.Star
import androidx.compose.material.icons.rounded.StarBorder
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import com.candlewick.app.core.Repo
import com.candlewick.app.core.Ticker
import com.candlewick.app.core.compact
import com.candlewick.app.core.guessDecimals
import com.candlewick.app.core.objects
import com.candlewick.app.core.pct
import com.candlewick.app.core.price
import com.candlewick.app.core.strings
import com.candlewick.app.ui.components.Chip
import com.candlewick.app.ui.components.EmptyState
import com.candlewick.app.ui.components.Segmented
import com.candlewick.app.ui.theme.Numbers
import com.candlewick.app.ui.theme.Palette
import kotlinx.coroutines.delay

private enum class Sort(val label: String) { Volume("Volume"), Gainers("Gainers"), Losers("Losers"), Name("A-Z") }

/**
 * Every market with search, favourites and sorting. Tapping one opens its chart.
 * Also used as the symbol picker on the chart.
 */
@Composable
fun MarketsScreen(currentSymbol: String, onOpen: (category: Int, symbol: String) -> Unit, title: String = "Markets") {
    var category by com.candlewick.app.core.rememberSaved("markets.category", -1)  // -1 = favourites
    // The search and the scroll position come back too (the picker on the chart keeps its own).
    val key = if (title == "Markets") "markets" else "picker"
    var query by com.candlewick.app.core.rememberSaved("$key.query", "")
    var sort by com.candlewick.app.core.rememberSavedEnum("markets.sort", Sort.Volume)
    var tickers by remember { mutableStateOf<List<Ticker>>(emptyList()) }
    var watch by remember { mutableStateOf<List<String>>(emptyList()) }
    var loaded by remember { mutableStateOf(false) }

    LaunchedEffect(category) {
        while (true) {
            val r = Repo.call("markets", "cat" to if (category < 0) 1 else category)
            tickers = r.optJSONArray("tickers").objects().map {
                Ticker(it.optString("s"), it.optDouble("last", 0.0), it.optDouble("chg", 0.0), it.optDouble("turnover", 0.0),
                    it.optDouble("funding", 0.0))
            }
            watch = r.optJSONArray("watchlist").strings()
            loaded = true
            delay(4000)
        }
    }

    val q = query.trim().uppercase()
    val list = tickers
        .filter { (category >= 0 || it.symbol in watch) && (q.isEmpty() || it.symbol.contains(q)) }
        .let { l ->
            when (sort) {
                Sort.Volume -> l.sortedByDescending { it.turnover }
                Sort.Gainers -> l.sortedByDescending { it.chg }
                Sort.Losers -> l.sortedBy { it.chg }
                Sort.Name -> l.sortedBy { it.symbol }
            }
        }

    Column(Modifier.fillMaxSize().background(Palette.Bg)) {
        Text(title, style = MaterialTheme.typography.titleLarge, modifier = Modifier.padding(start = 16.dp, top = 14.dp, bottom = 10.dp))
        OutlinedTextField(
            value = query, onValueChange = { query = it }, singleLine = true,
            modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp),
            placeholder = { Text("Search, e.g. SOL", color = Palette.Faint) },
            leadingIcon = { Icon(Icons.Rounded.Search, null, tint = Palette.Dim) },
            shape = RoundedCornerShape(14.dp),
            colors = OutlinedTextFieldDefaults.colors(focusedBorderColor = Palette.Accent, unfocusedBorderColor = Palette.Line,
                focusedContainerColor = Palette.Surface, unfocusedContainerColor = Palette.Surface),
        )
        Spacer(Modifier.height(10.dp))
        Segmented(listOf(-1, 1, 0, 2), category, { when (it) { -1 -> "Favorites"; 1 -> "USDT Perps"; 0 -> "Spot"; else -> "Inverse" } },
            { category = it }, Modifier.fillMaxWidth().padding(horizontal = 16.dp))
        Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 10.dp), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            for (s in Sort.entries) Chip(s.label, s == sort, { sort = s })
        }
        Row(Modifier.fillMaxWidth().padding(horizontal = 20.dp, vertical = 4.dp)) {
            Text("Market", color = Palette.Faint, style = MaterialTheme.typography.labelSmall, modifier = Modifier.weight(1.2f))
            Text("Price", color = Palette.Faint, style = MaterialTheme.typography.labelSmall, modifier = Modifier.weight(1f), textAlign = TextAlign.End)
            Text("24h", color = Palette.Faint, style = MaterialTheme.typography.labelSmall, modifier = Modifier.width(84.dp), textAlign = TextAlign.End)
        }
        if (loaded && list.isEmpty()) {
            EmptyState(Icons.Rounded.StarBorder,
                if (category < 0 && q.isEmpty()) "No favorites yet" else "Nothing found",
                if (category < 0 && q.isEmpty()) "Tap the star next to a market to keep it here." else "Try another name, or another market type.")
        }
        LazyColumn(Modifier.weight(1f), state = com.candlewick.app.core.rememberSavedListState("$key.scroll")) {
            items(list, key = { it.symbol }) { t ->
                val fav = t.symbol in watch
                Row(
                    Modifier.fillMaxWidth()
                        .background(if (t.symbol == currentSymbol) Palette.Surface else Palette.Bg)
                        .clickable { onOpen(if (category < 0) 1 else category, t.symbol) }
                        .padding(start = 4.dp, end = 16.dp, top = 6.dp, bottom = 6.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    IconButton(onClick = {
                        Repo.send("watch", "symbol" to t.symbol, "on" to !fav)
                        watch = if (fav) watch - t.symbol else watch + t.symbol
                    }) {
                        Icon(if (fav) Icons.Rounded.Star else Icons.Rounded.StarBorder, "favorite",
                            tint = if (fav) Palette.Warn else Palette.Faint, modifier = Modifier.size(20.dp))
                    }
                    Column(Modifier.weight(1.2f)) {
                        Text(t.symbol, style = MaterialTheme.typography.bodyLarge, fontWeight = FontWeight.SemiBold, maxLines = 1)
                        Text("Vol ${t.turnover.compact()}", color = Palette.Dim, style = MaterialTheme.typography.labelSmall.merge(Numbers))
                    }
                    Text(t.last.price(guessDecimals(t.last)), modifier = Modifier.weight(1f), textAlign = TextAlign.End,
                        style = MaterialTheme.typography.bodyLarge.merge(Numbers))
                    Spacer(Modifier.width(10.dp))
                    Box(Modifier.width(74.dp).clip(RoundedCornerShape(8.dp)).background(Palette.change(t.chg).copy(alpha = 0.16f))
                        .padding(vertical = 6.dp), contentAlignment = Alignment.Center) {
                        Text(t.chg.pct(2), color = Palette.change(t.chg), style = MaterialTheme.typography.labelLarge.merge(Numbers))
                    }
                }
                HorizontalDivider(color = Palette.Line.copy(alpha = 0.4f), modifier = Modifier.padding(start = 52.dp))
            }
        }
    }
}
