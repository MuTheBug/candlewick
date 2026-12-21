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
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material.icons.filled.Star
import androidx.compose.material3.Card
import androidx.compose.material3.FilledTonalIconButton
import androidx.compose.material3.FilterChip
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.navigation.NavController
import com.haras.guards.dao
import com.haras.guards.data.AttStatus
import com.haras.guards.data.Attendance
import com.haras.guards.data.Guard
import com.haras.guards.data.GuardType
import com.haras.guards.data.Rating
import com.haras.guards.data.Shift
import com.haras.guards.data.ShiftStatus
import com.haras.guards.io
import com.haras.guards.util.fmtRange
import com.haras.guards.util.fmtTime
import com.haras.guards.util.scheduleLabel
import com.haras.guards.util.todayEpoch

@Composable
fun TodayScreen(nav: NavController) {
    val db = dao()
    var day by rememberSaveable { mutableStateOf(todayEpoch()) }
    val guards by remember { db.guards().observeAll() }.collectAsState(initial = emptyList())
    val shifts by remember(day) { db.shifts().observeByDate(day) }.collectAsState(initial = emptyList())
    val ratings by remember(day) { db.ratings().observeByDate(day) }.collectAsState(initial = emptyList())
    val attendance by remember(day) { db.attendance().observeByDate(day) }.collectAsState(initial = emptyList())
    val byId = remember(guards) { guards.associateBy { it.id } }
    val admins = guards.filter { it.active && it.type == GuardType.ADMIN }

    var rate by remember { mutableStateOf<Guard?>(null) }
    var editShift by remember { mutableStateOf<Shift?>(null) }
    var addShift by remember { mutableStateOf(false) }
    var attFor by remember { mutableStateOf<Guard?>(null) }

    AppScaffold(
        "تطبيق الحرس", nav, Tab.TODAY,
        actions = {
            IconButton(onClick = { nav.navigate("settings") }) { Icon(Icons.Filled.Settings, "الإعدادات") }
        },
    ) { pad ->
        LazyColumn(
            Modifier.padding(pad).fillMaxSize(),
            contentPadding = PaddingValues(12.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            item { DayNavigator(day) { day = it } }

            item {
                SectionHeader("المناوبون", "${shifts.size}") {
                    TextButton(onClick = { addShift = true }) { Text("+ نوبة") }
                }
            }
            if (shifts.isEmpty()) item {
                EmptyHint("لا توجد نوبات في هذا اليوم.\nولّد نوبات الشهر من «الجدول» أو أضف نوبة.")
            }
            items(shifts, key = { "s${it.id}" }) { s ->
                val g = byId[s.guardId]
                if (g != null) ShiftCard(
                    g, s, ratings.find { it.guardId == g.id },
                    onStatus = { st -> io { db.shifts().update(s.copy(status = st)) } },
                    onRate = { rate = g },
                    onEdit = { editShift = s },
                    onOpen = { nav.navigate("guard/${g.id}") },
                )
            }

            item {
                SectionHeader("الحرس الإداريون", "${attendance.count { a -> admins.any { it.id == a.guardId } }}/${admins.size}") {
                    if (admins.any { g -> attendance.none { it.guardId == g.id } }) {
                        TextButton(onClick = {
                            val missing = admins.filter { g -> attendance.none { it.guardId == g.id } }
                            io { missing.forEach { db.attendance().put(Attendance(guardId = it.id, date = day, status = AttStatus.PRESENT)) } }
                        }) { Text("حضور الباقين") }
                    }
                }
            }
            if (admins.isEmpty()) item { EmptyHint("لا يوجد حرس إداريون.") }
            items(admins, key = { "a${it.id}" }) { g ->
                val a = attendance.find { it.guardId == g.id }
                AttendanceCard(
                    g, a,
                    onPresent = { io { db.attendance().put(Attendance(guardId = g.id, date = day, status = AttStatus.PRESENT)) } },
                    onClick = { attFor = g },
                )
            }
        }
    }

    rate?.let { g -> RatingDialog(g, day, ratings.find { it.guardId == g.id }) { rate = null } }
    editShift?.let { s -> ShiftDialog(s, guards, day) { editShift = null } }
    if (addShift) ShiftDialog(null, guards, day) { addShift = false }
    attFor?.let { g -> AttendanceDialog(g, day, attendance.find { it.guardId == g.id }) { attFor = null } }
}

@Composable
private fun ShiftCard(
    g: Guard,
    s: Shift,
    rating: Rating?,
    onStatus: (ShiftStatus) -> Unit,
    onRate: () -> Unit,
    onEdit: () -> Unit,
    onOpen: () -> Unit,
) {
    Card(onClick = onEdit, modifier = Modifier.fillMaxWidth()) {
        Column(Modifier.padding(horizontal = 12.dp, vertical = 8.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    TextButton(onClick = onOpen, contentPadding = PaddingValues(0.dp)) {
                        Text(g.name, fontWeight = FontWeight.Bold, style = MaterialTheme.typography.titleMedium)
                    }
                    Text(fmtRange(s.startMin, s.durationMin), style = MaterialTheme.typography.bodySmall)
                }
                if (rating != null) Pill("${rating.percent()}%", scoreColor(rating.percent()))
                Spacer(Modifier.width(4.dp))
                FilledTonalIconButton(onClick = onRate) {
                    Icon(Icons.Filled.Star, contentDescription = "تقييم", tint = if (rating != null) StarColor else MaterialTheme.colorScheme.onSurfaceVariant)
                }
            }
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                listOf(ShiftStatus.DONE, ShiftStatus.ABSENT, ShiftStatus.LEAVE).forEach { st ->
                    FilterChip(
                        selected = s.status == st,
                        onClick = { onStatus(if (s.status == st) ShiftStatus.SCHEDULED else st) },
                        label = { Text(st.label) },
                    )
                }
            }
        }
    }
}

@Composable
private fun AttendanceCard(g: Guard, a: Attendance?, onPresent: () -> Unit, onClick: () -> Unit) {
    Card(onClick = onClick, modifier = Modifier.fillMaxWidth()) {
        Row(Modifier.padding(12.dp), verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text(g.name, fontWeight = FontWeight.Bold, style = MaterialTheme.typography.titleMedium)
                val times = listOfNotNull(
                    a?.arriveMin?.let { "حضر ${fmtTime(it)}" },
                    a?.leaveMin?.let { "انصرف ${fmtTime(it)}" },
                ).joinToString(" · ")
                Text(times.ifEmpty { g.scheduleLabel() }, style = MaterialTheme.typography.bodySmall)
            }
            if (a != null) {
                Pill(a.status.label, attColor(a.status))
            } else {
                Text("غير مسجل", style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                IconButton(onClick = onPresent) { Icon(Icons.Filled.Check, contentDescription = "حاضر", tint = Green) }
            }
        }
    }
}
