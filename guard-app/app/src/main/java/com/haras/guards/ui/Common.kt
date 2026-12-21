package com.haras.guards.ui

import androidx.compose.foundation.clickable
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.automirrored.filled.KeyboardArrowLeft
import androidx.compose.material.icons.automirrored.filled.KeyboardArrowRight
import androidx.compose.material.icons.automirrored.filled.List
import androidx.compose.material.icons.filled.ArrowDropDown
import androidx.compose.material.icons.filled.DateRange
import androidx.compose.material.icons.filled.Home
import androidx.compose.material.icons.filled.Person
import androidx.compose.material.icons.filled.Star
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Card
import androidx.compose.material3.DatePicker
import androidx.compose.material3.DatePickerDialog
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Scaffold
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TimePicker
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.TopAppBarDefaults
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.material3.rememberDatePickerState
import androidx.compose.material3.rememberTimePickerState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.Dialog
import androidx.navigation.NavController
import com.haras.guards.data.AttStatus
import com.haras.guards.data.Guard
import com.haras.guards.data.NoteKind
import com.haras.guards.data.ShiftStatus
import com.haras.guards.util.dayName
import com.haras.guards.util.date
import com.haras.guards.util.fmtDateShort
import com.haras.guards.util.monthTitle
import com.haras.guards.util.todayEpoch
import java.time.YearMonth

// ---------- Theme ----------

private val LightColors = lightColorScheme(
    primary = Color(0xFF1F3A5F),
    onPrimary = Color.White,
    primaryContainer = Color(0xFFD7E3F2),
    onPrimaryContainer = Color(0xFF0B1E33),
    secondary = Color(0xFF8A6417),
    onSecondary = Color.White,
    secondaryContainer = Color(0xFFF5E4BE),
    onSecondaryContainer = Color(0xFF2B1E00),
    background = Color(0xFFF5F6F8),
    surface = Color(0xFFF5F6F8),
    surfaceVariant = Color(0xFFE3E7ED),
)

private val DarkColors = darkColorScheme(
    primary = Color(0xFFA8C6EB),
    onPrimary = Color(0xFF0B1E33),
    primaryContainer = Color(0xFF2B4A70),
    onPrimaryContainer = Color(0xFFD7E3F2),
    secondary = Color(0xFFE6C47A),
    onSecondary = Color(0xFF2B1E00),
    background = Color(0xFF121417),
    surface = Color(0xFF121417),
)

@Composable
fun GuardTheme(content: @Composable () -> Unit) {
    MaterialTheme(colorScheme = if (isSystemInDarkTheme()) DarkColors else LightColors) {
        // The whole app is Arabic: lay it out right-to-left whatever the phone's language.
        CompositionLocalProvider(LocalLayoutDirection provides LayoutDirection.Rtl) { content() }
    }
}

val Green = Color(0xFF1B7F4B)
val Red = Color(0xFFB3261E)
val Amber = Color(0xFFB26A00)
val Blue = Color(0xFF2B5DAA)
val Gray = Color(0xFF6B7280)
val StarColor = Color(0xFFF2A900)

fun shiftColor(s: ShiftStatus) = when (s) {
    ShiftStatus.SCHEDULED -> Gray
    ShiftStatus.DONE -> Green
    ShiftStatus.ABSENT -> Red
    ShiftStatus.LEAVE -> Blue
}

fun attColor(s: AttStatus) = when (s) {
    AttStatus.PRESENT -> Green
    AttStatus.LATE -> Amber
    AttStatus.ABSENT -> Red
    AttStatus.LEAVE, AttStatus.SICK -> Blue
}

fun noteColor(k: NoteKind) = when (k) {
    NoteKind.GENERAL -> Gray
    NoteKind.POSITIVE -> Green
    NoteKind.NEGATIVE -> Amber
    NoteKind.VIOLATION -> Red
}

fun scoreColor(p: Int) = when {
    p >= 80 -> Green
    p >= 60 -> Amber
    else -> Red
}

// ---------- Scaffold and tabs ----------

enum class Tab(val route: String, val label: String, val icon: ImageVector) {
    TODAY("today", "اليوم", Icons.Filled.Home),
    GUARDS("guards", "الحرس", Icons.Filled.Person),
    SCHEDULE("schedule", "الجدول", Icons.Filled.DateRange),
    REPORTS("reports", "التقارير", Icons.AutoMirrored.Filled.List),
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun AppScaffold(
    title: String,
    nav: NavController,
    tab: Tab? = null,
    actions: @Composable RowScope.() -> Unit = {},
    fab: @Composable () -> Unit = {},
    snackbar: SnackbarHostState? = null,
    content: @Composable (PaddingValues) -> Unit,
) {
    Scaffold(
        topBar = {
            TopAppBar(
                title = { Text(title, maxLines = 1, overflow = TextOverflow.Ellipsis) },
                navigationIcon = {
                    if (tab == null) IconButton(onClick = { nav.popBackStack() }) {
                        Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "رجوع")
                    }
                },
                actions = actions,
                colors = TopAppBarDefaults.topAppBarColors(
                    containerColor = MaterialTheme.colorScheme.primary,
                    titleContentColor = MaterialTheme.colorScheme.onPrimary,
                    navigationIconContentColor = MaterialTheme.colorScheme.onPrimary,
                    actionIconContentColor = MaterialTheme.colorScheme.onPrimary,
                ),
            )
        },
        bottomBar = { if (tab != null) BottomTabs(nav, tab) },
        floatingActionButton = fab,
        snackbarHost = { if (snackbar != null) SnackbarHost(snackbar) },
        content = content,
    )
}

@Composable
private fun BottomTabs(nav: NavController, current: Tab) {
    NavigationBar {
        Tab.entries.forEach { t ->
            NavigationBarItem(
                selected = t == current,
                onClick = {
                    if (t != current) nav.navigate(t.route) {
                        popUpTo(Tab.TODAY.route) { saveState = true }
                        launchSingleTop = true
                        restoreState = true
                    }
                },
                icon = { Icon(t.icon, contentDescription = null) },
                label = { Text(t.label) },
            )
        }
    }
}

// ---------- Small building blocks ----------

@Composable
fun Pill(text: String, color: Color, modifier: Modifier = Modifier) {
    Surface(color = color.copy(alpha = 0.14f), contentColor = color, shape = RoundedCornerShape(50), modifier = modifier) {
        Text(
            text,
            Modifier.padding(horizontal = 10.dp, vertical = 3.dp),
            style = MaterialTheme.typography.labelMedium,
            fontWeight = FontWeight.SemiBold,
            maxLines = 1,
        )
    }
}

@Composable
fun SectionHeader(title: String, count: String? = null, action: @Composable () -> Unit = {}) {
    Row(Modifier.fillMaxWidth().padding(top = 8.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(title, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold)
        if (count != null) Text(
            "  ($count)",
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        Row(Modifier.weight(1f), horizontalArrangement = Arrangement.End) { action() }
    }
}

@Composable
fun EmptyHint(text: String, modifier: Modifier = Modifier) {
    Text(
        text,
        modifier.fillMaxWidth().padding(24.dp),
        textAlign = TextAlign.Center,
        color = MaterialTheme.colorScheme.onSurfaceVariant,
    )
}

@Composable
fun StarRow(value: Int, onChange: (Int) -> Unit) {
    Row {
        for (i in 1..5) {
            Icon(
                Icons.Filled.Star,
                contentDescription = "$i",
                tint = if (i <= value) StarColor else MaterialTheme.colorScheme.outlineVariant,
                modifier = Modifier.size(38.dp).clickable { onChange(i) }.padding(3.dp),
            )
        }
    }
}

/** A labelled button that opens a picker. */
@Composable
fun PickerField(label: String, value: String, modifier: Modifier = Modifier, onClick: () -> Unit) {
    Column(modifier) {
        Text(label, style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
        OutlinedButton(onClick = onClick, modifier = Modifier.fillMaxWidth()) {
            Text(value, Modifier.weight(1f), textAlign = TextAlign.Start, maxLines = 1, overflow = TextOverflow.Ellipsis)
            Icon(Icons.Filled.ArrowDropDown, contentDescription = null)
        }
    }
}

@Composable
fun Stepper(label: String, value: Int, range: IntRange, onChange: (Int) -> Unit) {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Text(label, Modifier.weight(1f))
        IconButton(onClick = { if (value > range.first) onChange(value - 1) }) { Text("−", fontSize = 24.sp) }
        Text("$value", fontWeight = FontWeight.Bold, fontSize = 18.sp)
        IconButton(onClick = { if (value < range.last) onChange(value + 1) }) { Text("+", fontSize = 24.sp) }
    }
}

/** Drop-down to choose a guard; [allLabel] adds an "everyone" entry that selects null. */
@Composable
fun GuardPicker(
    guards: List<Guard>,
    selected: Long?,
    label: String = "الحارس",
    allLabel: String? = null,
    modifier: Modifier = Modifier,
    onSelect: (Long?) -> Unit,
) {
    var open by remember { mutableStateOf(false) }
    val current = guards.find { it.id == selected }?.name ?: allLabel ?: "اختر حارساً"
    Column(modifier) {
        PickerField(label, current) { open = true }
        DropdownMenu(expanded = open, onDismissRequest = { open = false }) {
            if (allLabel != null) DropdownMenuItem(text = { Text(allLabel) }, onClick = { onSelect(null); open = false })
            guards.forEach { g ->
                DropdownMenuItem(text = { Text(g.name) }, onClick = { onSelect(g.id); open = false })
            }
        }
    }
}

@Composable
fun ConfirmDialog(title: String, text: String, confirm: String = "تأكيد", onDismiss: () -> Unit, onConfirm: () -> Unit) {
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(title) },
        text = { Text(text) },
        confirmButton = { TextButton(onClick = { onConfirm(); onDismiss() }) { Text(confirm) } },
        dismissButton = { TextButton(onClick = onDismiss) { Text("إلغاء") } },
    )
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun DatePickDialog(initial: Long, onDismiss: () -> Unit, onPick: (Long) -> Unit) {
    val state = rememberDatePickerState(initialSelectedDateMillis = initial * 86_400_000L)
    DatePickerDialog(
        onDismissRequest = onDismiss,
        confirmButton = {
            TextButton(onClick = {
                state.selectedDateMillis?.let { onPick(Math.floorDiv(it, 86_400_000L)) }
                onDismiss()
            }) { Text("تم") }
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text("إلغاء") } },
    ) { DatePicker(state = state) }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun TimePickDialog(initial: Int, onDismiss: () -> Unit, onPick: (Int) -> Unit) {
    val m = ((initial % 1440) + 1440) % 1440
    val state = rememberTimePickerState(initialHour = m / 60, initialMinute = m % 60, is24Hour = false)
    Dialog(onDismissRequest = onDismiss) {
        Surface(shape = MaterialTheme.shapes.extraLarge, tonalElevation = 6.dp) {
            Column(Modifier.padding(20.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                Text(
                    "اختر الوقت",
                    style = MaterialTheme.typography.labelLarge,
                    modifier = Modifier.fillMaxWidth().padding(bottom = 16.dp),
                )
                // Hours then minutes, left to right, as on any clock.
                CompositionLocalProvider(LocalLayoutDirection provides LayoutDirection.Ltr) {
                    TimePicker(state = state)
                }
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                    TextButton(onClick = onDismiss) { Text("إلغاء") }
                    TextButton(onClick = { onPick(state.hour * 60 + state.minute); onDismiss() }) { Text("تم") }
                }
            }
        }
    }
}

@Composable
fun DayNavigator(day: Long, onChange: (Long) -> Unit) {
    var pick by remember { mutableStateOf(false) }
    val today = todayEpoch()
    Card(Modifier.fillMaxWidth()) {
        Row(Modifier.fillMaxWidth().padding(4.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = { onChange(day - 1) }) {
                Icon(Icons.AutoMirrored.Filled.KeyboardArrowLeft, contentDescription = "اليوم السابق")
            }
            Column(Modifier.weight(1f).clickable { pick = true }, horizontalAlignment = Alignment.CenterHorizontally) {
                Text(dayName(date(day).dayOfWeek), style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold)
                Text(
                    fmtDateShort(day) + when (day - today) {
                        0L -> " · اليوم"
                        -1L -> " · أمس"
                        1L -> " · غداً"
                        else -> ""
                    },
                    style = MaterialTheme.typography.bodyMedium,
                )
            }
            if (day != today) TextButton(onClick = { onChange(today) }) { Text("اليوم") }
            IconButton(onClick = { onChange(day + 1) }) {
                Icon(Icons.AutoMirrored.Filled.KeyboardArrowRight, contentDescription = "اليوم التالي")
            }
        }
    }
    if (pick) DatePickDialog(day, { pick = false }, onChange)
}

@Composable
fun MonthNavigator(ym: YearMonth, onChange: (YearMonth) -> Unit) {
    Card(Modifier.fillMaxWidth()) {
        Row(Modifier.fillMaxWidth().padding(4.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = { onChange(ym.minusMonths(1)) }) {
                Icon(Icons.AutoMirrored.Filled.KeyboardArrowLeft, contentDescription = "الشهر السابق")
            }
            Column(Modifier.weight(1f), horizontalAlignment = Alignment.CenterHorizontally) {
                Text(monthTitle(ym), style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold)
                Text("الشهر ${ym.monthValue}", style = MaterialTheme.typography.bodySmall)
            }
            if (ym != YearMonth.now()) TextButton(onClick = { onChange(YearMonth.now()) }) { Text("الحالي") }
            IconButton(onClick = { onChange(ym.plusMonths(1)) }) {
                Icon(Icons.AutoMirrored.Filled.KeyboardArrowRight, contentDescription = "الشهر التالي")
            }
        }
    }
}
