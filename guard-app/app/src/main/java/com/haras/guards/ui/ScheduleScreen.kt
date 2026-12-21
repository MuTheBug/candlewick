package com.haras.guards.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.FloatingActionButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.navigation.NavController
import com.haras.guards.dao
import com.haras.guards.data.Guard
import com.haras.guards.data.GuardType
import com.haras.guards.data.Rating
import com.haras.guards.data.Shift
import com.haras.guards.util.firstDay
import com.haras.guards.util.fmtDate
import com.haras.guards.util.fmtRange
import com.haras.guards.util.generateMonth
import com.haras.guards.util.lastDay
import com.haras.guards.util.monthTitle
import com.haras.guards.util.todayEpoch
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.time.YearMonth

@Composable
fun ScheduleScreen(nav: NavController) {
    val db = dao()
    var ym by rememberSaveable { mutableStateOf(YearMonth.now()) }
    val guards by remember { db.guards().observeAll() }.collectAsState(initial = emptyList())
    val shifts by remember(ym) { db.shifts().observeRange(ym.firstDay(), ym.lastDay()) }.collectAsState(initial = emptyList())
    val ratings by remember(ym) { db.ratings().observeRange(ym.firstDay(), ym.lastDay()) }.collectAsState(initial = emptyList())
    var only by rememberSaveable { mutableStateOf<Long?>(null) }
    var edit by remember { mutableStateOf<Shift?>(null) }
    var add by remember { mutableStateOf(false) }
    var confirmGen by remember { mutableStateOf(false) }
    var confirmClear by remember { mutableStateOf(false) }
    var menu by remember { mutableStateOf(false) }
    val snack = remember { SnackbarHostState() }
    val scope = rememberCoroutineScope()
    val byId = remember(guards) { guards.associateBy { it.id } }
    val shiftGuards = guards.filter { it.type == GuardType.SHIFT }
    val shown = shifts.filter { only == null || it.guardId == only }
    val today = todayEpoch()

    AppScaffold(
        "جدول النوبات", nav, Tab.SCHEDULE,
        actions = {
            IconButton(onClick = { menu = true }) { Icon(Icons.Filled.MoreVert, "المزيد") }
            DropdownMenu(menu, { menu = false }) {
                DropdownMenuItem(
                    text = { Text("حذف النوبات المجدولة غير المؤكدة لهذا الشهر") },
                    onClick = { menu = false; confirmClear = true },
                )
            }
        },
        fab = { FloatingActionButton(onClick = { add = true }) { Icon(Icons.Filled.Add, "إضافة نوبة") } },
        snackbar = snack,
    ) { pad ->
        LazyColumn(
            Modifier.padding(pad).fillMaxSize(),
            contentPadding = PaddingValues(start = 12.dp, end = 12.dp, top = 12.dp, bottom = 88.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            item { MonthNavigator(ym) { ym = it } }
            item {
                Button(onClick = { confirmGen = true }, modifier = Modifier.fillMaxWidth()) {
                    Icon(Icons.Filled.Refresh, null)
                    Spacer(Modifier.width(8.dp))
                    Text("توليد نوبات ${monthTitle(ym)} من أيام كل مناوب")
                }
            }
            item {
                GuardPicker(shiftGuards, only, label = "عرض", allLabel = "كل المناوبين (${shifts.size} نوبة)") { only = it }
            }
            if (shown.isEmpty()) item {
                EmptyHint(
                    if (shiftGuards.isEmpty()) "أضف حرساً من نوع «مناوب» وحدّد أيام نوباتهم، ثم ولّد نوبات الشهر."
                    else "لا توجد نوبات في هذا الشهر.",
                )
            }
            shown.groupBy { it.date }.forEach { (day, list) ->
                item(key = "d$day") {
                    Text(
                        fmtDate(day) + if (day == today) " · اليوم" else "",
                        Modifier.padding(top = 8.dp),
                        fontWeight = FontWeight.Bold,
                        color = if (day == today) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurface,
                    )
                }
                items(list, key = { "s${it.id}" }) { s ->
                    ScheduleRow(s, byId[s.guardId], ratings.find { it.guardId == s.guardId && it.date == s.date }) { edit = s }
                }
            }
        }
    }

    edit?.let { s -> ShiftDialog(s, guards, s.date) { edit = null } }
    if (add) ShiftDialog(null, guards, if (YearMonth.now() == ym) today else ym.firstDay(), presetGuard = only) { add = false }
    if (confirmGen) ConfirmDialog(
        "توليد نوبات ${monthTitle(ym)}",
        "ستُضاف نوبة لكل حارس مناوب فعّال في أيامه الأسبوعية المحددة في ملفه، تبدأ من وقته N وتنتهي N+ساعات النوبة. الأيام التي فيها نوبة له مسبقاً لا تتكرر.",
        confirm = "توليد",
        onDismiss = { confirmGen = false },
    ) {
        scope.launch {
            val n = withContext(Dispatchers.IO) { generateMonth(ym) }
            snack.showSnackbar(if (n > 0) "أضيفت $n نوبة" else "لا نوبات جديدة. تأكد من تحديد أيام النوبات في ملف كل مناوب.")
        }
    }
    if (confirmClear) ConfirmDialog(
        "حذف النوبات المجدولة",
        "تُحذف نوبات ${monthTitle(ym)} التي ما زالت «مجدولة» فقط. النوبات المنجزة والغياب والإجازات تبقى.",
        confirm = "حذف",
        onDismiss = { confirmClear = false },
    ) {
        scope.launch {
            val n = withContext(Dispatchers.IO) { db.shifts().deleteScheduled(ym.firstDay(), ym.lastDay()) }
            snack.showSnackbar("حُذفت $n نوبة")
        }
    }
}

@Composable
private fun ScheduleRow(s: Shift, g: Guard?, r: Rating?, onClick: () -> Unit) {
    Card(
        onClick = onClick,
        modifier = Modifier.fillMaxWidth(),
        colors = CardDefaults.cardColors(containerColor = MaterialTheme.colorScheme.surfaceVariant.copy(alpha = 0.6f)),
    ) {
        Row(Modifier.padding(horizontal = 12.dp, vertical = 10.dp), verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text(g?.name ?: "—", fontWeight = FontWeight.SemiBold)
                Text(fmtRange(s.startMin, s.durationMin), style = MaterialTheme.typography.bodySmall)
            }
            if (r != null) {
                Pill("${r.percent()}%", scoreColor(r.percent()))
                Spacer(Modifier.width(4.dp))
            }
            Pill(s.status.label, shiftColor(s.status))
        }
    }
}
