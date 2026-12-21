package com.haras.guards.ui

import android.content.Intent
import android.net.Uri
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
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
import androidx.compose.material.icons.filled.Delete
import androidx.compose.material.icons.filled.Edit
import androidx.compose.material.icons.filled.Phone
import androidx.compose.material3.Card
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExtendedFloatingActionButton
import androidx.compose.material3.FilterChip
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.navigation.NavController
import com.haras.guards.dao
import com.haras.guards.data.AttStatus
import com.haras.guards.data.Attendance
import com.haras.guards.data.CRITERIA
import com.haras.guards.data.Guard
import com.haras.guards.data.GuardType
import com.haras.guards.data.Note
import com.haras.guards.data.Rating
import com.haras.guards.data.Shift
import com.haras.guards.data.ShiftStatus
import com.haras.guards.data.grade
import com.haras.guards.io
import com.haras.guards.util.firstDay
import com.haras.guards.util.fmtDate
import com.haras.guards.util.fmtHours
import com.haras.guards.util.fmtRange
import com.haras.guards.util.fmtTime
import com.haras.guards.util.lastDay
import com.haras.guards.util.monthTitle
import com.haras.guards.util.scheduleLabel
import com.haras.guards.util.todayEpoch
import java.time.YearMonth
import kotlin.math.roundToInt

private enum class DetailTab(val label: String) {
    NOTES("الملاحظات"), SHIFTS("النوبات"), RATINGS("التقييمات"), ATTENDANCE("الحضور")
}

@Composable
fun GuardDetailScreen(nav: NavController, id: Long) {
    val db = dao()
    val guard by remember { db.guards().observe(id) }.collectAsState(initial = null)
    val shifts by remember { db.shifts().observeForGuard(id) }.collectAsState(initial = emptyList())
    val ratings by remember { db.ratings().observeForGuard(id) }.collectAsState(initial = emptyList())
    val attendance by remember { db.attendance().observeForGuard(id) }.collectAsState(initial = emptyList())
    val notes by remember { db.notes().observeForGuard(id) }.collectAsState(initial = emptyList())
    val allGuards by remember { db.guards().observeAll() }.collectAsState(initial = emptyList())

    var tabIndex by rememberSaveable { mutableIntStateOf(0) }
    var noteDialog by remember { mutableStateOf<Note?>(null) }
    var newNote by remember { mutableStateOf(false) }
    var shiftDialog by remember { mutableStateOf<Shift?>(null) }
    var newShift by remember { mutableStateOf(false) }
    var rateDay by remember { mutableStateOf<Long?>(null) }
    var attDay by remember { mutableStateOf<Long?>(null) }
    var confirmDelete by remember { mutableStateOf(false) }
    val ctx = LocalContext.current

    val g = guard
    if (g == null) {
        AppScaffold("ملف الحارس", nav) { pad ->
            Box(Modifier.padding(pad).fillMaxSize(), contentAlignment = Alignment.Center) { CircularProgressIndicator() }
        }
        return
    }
    val tabs = if (g.type == GuardType.SHIFT) listOf(DetailTab.NOTES, DetailTab.SHIFTS, DetailTab.RATINGS)
    else listOf(DetailTab.NOTES, DetailTab.ATTENDANCE)
    val tab = tabs[tabIndex.coerceIn(tabs.indices)]

    AppScaffold(
        g.name, nav,
        actions = {
            IconButton(onClick = { nav.navigate("edit/${g.id}") }) { Icon(Icons.Filled.Edit, "تعديل") }
            IconButton(onClick = { confirmDelete = true }) { Icon(Icons.Filled.Delete, "حذف") }
        },
        fab = {
            val (label, action) = when (tab) {
                DetailTab.NOTES -> "ملاحظة" to { newNote = true }
                DetailTab.SHIFTS -> "نوبة" to { newShift = true }
                DetailTab.RATINGS -> "تقييم اليوم" to { rateDay = todayEpoch() }
                DetailTab.ATTENDANCE -> "حضور اليوم" to { attDay = todayEpoch() }
            }
            ExtendedFloatingActionButton(onClick = action, icon = { Icon(Icons.Filled.Add, contentDescription = label) }, text = { Text(label) })
        },
    ) { pad ->
        LazyColumn(
            Modifier.padding(pad).fillMaxSize(),
            contentPadding = PaddingValues(start = 12.dp, end = 12.dp, top = 12.dp, bottom = 88.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            item {
                InfoCard(g) {
                    ctx.startActivity(Intent(Intent.ACTION_DIAL, Uri.parse("tel:${g.phone}")))
                }
            }
            item { MonthSummaryCard(g, shifts, ratings, attendance, notes) }
            item {
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    tabs.forEachIndexed { i, t ->
                        val n = when (t) {
                            DetailTab.NOTES -> notes.size
                            DetailTab.SHIFTS -> shifts.size
                            DetailTab.RATINGS -> ratings.size
                            DetailTab.ATTENDANCE -> attendance.size
                        }
                        FilterChip(tab == t, { tabIndex = i }, { Text("${t.label} ($n)") })
                    }
                }
            }
            when (tab) {
                DetailTab.NOTES -> {
                    if (notes.isEmpty()) item { EmptyHint("لا توجد ملاحظات") }
                    items(notes, key = { "n${it.id}" }) { n -> NoteItem(n) { noteDialog = n } }
                }
                DetailTab.SHIFTS -> {
                    if (shifts.isEmpty()) item { EmptyHint("لا توجد نوبات") }
                    items(shifts, key = { "s${it.id}" }) { s ->
                        ShiftItem(s, ratings.find { it.date == s.date }, onClick = { shiftDialog = s }, onRate = { rateDay = s.date })
                    }
                }
                DetailTab.RATINGS -> {
                    if (ratings.isEmpty()) item { EmptyHint("لا توجد تقييمات") }
                    items(ratings, key = { "r${it.id}" }) { r -> RatingItem(r) { rateDay = r.date } }
                }
                DetailTab.ATTENDANCE -> {
                    if (attendance.isEmpty()) item { EmptyHint("لا يوجد سجل حضور") }
                    items(attendance, key = { "a${it.id}" }) { a -> AttendanceItem(a) { attDay = a.date } }
                }
            }
        }
    }

    if (newNote) NoteDialog(g.id, null, todayEpoch()) { newNote = false }
    noteDialog?.let { n -> NoteDialog(g.id, n, n.date) { noteDialog = null } }
    if (newShift) ShiftDialog(null, allGuards, todayEpoch(), presetGuard = g.id) { newShift = false }
    shiftDialog?.let { s -> ShiftDialog(s, allGuards, s.date) { shiftDialog = null } }
    rateDay?.let { d -> RatingDialog(g, d, ratings.find { it.date == d }) { rateDay = null } }
    attDay?.let { d -> AttendanceDialog(g, d, attendance.find { it.date == d }) { attDay = null } }
    if (confirmDelete) ConfirmDialog(
        "حذف الحارس",
        "سيُحذف ملف ${g.name} مع كل نوباته وتقييماته وملاحظاته وسجل حضوره. لا يمكن التراجع.\nلإبقاء السجل، عدّل الملف واجعله «غير فعّال» بدلاً من الحذف.",
        confirm = "حذف",
        onDismiss = { confirmDelete = false },
    ) {
        io { dao().guards().delete(g) }
        nav.popBackStack()
    }
}

@Composable
private fun InfoCard(g: Guard, onCall: () -> Unit) {
    Card(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Avatar(g.name)
                Spacer(Modifier.width(12.dp))
                Column(Modifier.weight(1f)) {
                    Text(g.name, style = MaterialTheme.typography.titleLarge, fontWeight = FontWeight.Bold)
                    if (g.rank.isNotBlank()) Text(g.rank, style = MaterialTheme.typography.bodyMedium)
                }
                Pill(g.type.label, if (g.type == GuardType.SHIFT) Blue else Green)
            }
            HorizontalDivider(Modifier.padding(vertical = 6.dp))
            if (g.employeeNo.isNotBlank()) Text("الرقم الوظيفي: ${g.employeeNo}")
            Text(g.scheduleLabel())
            if (g.phone.isNotBlank()) Row(verticalAlignment = Alignment.CenterVertically) {
                Text("الهاتف: ${g.phone}", Modifier.weight(1f))
                IconButton(onClick = onCall) { Icon(Icons.Filled.Phone, "اتصال", tint = Green) }
            }
            if (!g.active) Pill("غير فعّال", Gray)
            if (g.info.isNotBlank()) Text(g.info, style = MaterialTheme.typography.bodySmall)
        }
    }
}

@Composable
private fun MonthSummaryCard(
    g: Guard,
    shifts: List<Shift>,
    ratings: List<Rating>,
    attendance: List<Attendance>,
    notes: List<Note>,
) {
    val ym = YearMonth.now()
    val range = ym.firstDay()..ym.lastDay()
    val stats = mutableListOf<Pair<String, String>>()
    if (g.type == GuardType.SHIFT) {
        val ms = shifts.filter { it.date in range }
        val mr = ratings.filter { it.date in range }
        stats += "النوبات" to "${ms.size}"
        stats += "منجزة" to "${ms.count { it.status == ShiftStatus.DONE }}"
        stats += "غياب" to "${ms.count { it.status == ShiftStatus.ABSENT }}"
        stats += "الساعات" to fmtHours(ms.filter { it.status == ShiftStatus.DONE }.sumOf { it.durationMin } / 60.0)
        stats += "التقييم" to (if (mr.isEmpty()) "—" else "${mr.map { it.percent() }.average().roundToInt()}%")
    } else {
        val ma = attendance.filter { it.date in range }
        stats += "حضور" to "${ma.count { it.status == AttStatus.PRESENT || it.status == AttStatus.LATE }}"
        stats += "تأخير" to "${ma.count { it.status == AttStatus.LATE }}"
        stats += "غياب" to "${ma.count { it.status == AttStatus.ABSENT }}"
        stats += "إجازة" to "${ma.count { it.status == AttStatus.LEAVE || it.status == AttStatus.SICK }}"
    }
    stats += "ملاحظات" to "${notes.count { it.date in range }}"
    Card(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(12.dp)) {
            Text("ملخص ${monthTitle(ym)}", fontWeight = FontWeight.Bold)
            Row(Modifier.fillMaxWidth().padding(top = 8.dp)) {
                stats.forEach { (k, v) ->
                    Column(Modifier.weight(1f), horizontalAlignment = Alignment.CenterHorizontally) {
                        Text(v, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold)
                        Text(k, style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                    }
                }
            }
        }
    }
}

@Composable
private fun NoteItem(n: Note, onClick: () -> Unit) {
    Card(onClick = onClick, modifier = Modifier.fillMaxWidth()) {
        Column(Modifier.padding(12.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(fmtDate(n.date), Modifier.weight(1f), style = MaterialTheme.typography.labelLarge)
                Pill(n.kind.label, noteColor(n.kind))
            }
            Text(n.text, Modifier.padding(top = 6.dp))
        }
    }
}

@Composable
private fun ShiftItem(s: Shift, r: Rating?, onClick: () -> Unit, onRate: () -> Unit) {
    Card(onClick = onClick, modifier = Modifier.fillMaxWidth()) {
        Row(Modifier.padding(12.dp), verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text(fmtDate(s.date), fontWeight = FontWeight.SemiBold)
                Text(fmtRange(s.startMin, s.durationMin), style = MaterialTheme.typography.bodySmall)
                if (s.note.isNotBlank()) Text(s.note, style = MaterialTheme.typography.bodySmall)
            }
            Column(horizontalAlignment = Alignment.End) {
                Pill(s.status.label, shiftColor(s.status))
                if (r != null) Pill("${r.percent()}%", scoreColor(r.percent()), Modifier.padding(top = 4.dp))
                else TextButton(onClick = onRate) { Text("تقييم") }
            }
        }
    }
}

@Composable
private fun RatingItem(r: Rating, onClick: () -> Unit) {
    Card(onClick = onClick, modifier = Modifier.fillMaxWidth()) {
        Column(Modifier.padding(12.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(fmtDate(r.date), Modifier.weight(1f), fontWeight = FontWeight.SemiBold)
                Pill("${r.percent()}% · ${grade(r.percent())}", scoreColor(r.percent()))
            }
            CRITERIA.forEachIndexed { i, c ->
                Row(Modifier.fillMaxWidth().padding(top = 2.dp)) {
                    Text(c, Modifier.weight(1f), style = MaterialTheme.typography.bodySmall)
                    Text("★".repeat(r.scores()[i]) + "☆".repeat(5 - r.scores()[i]), color = StarColor, style = MaterialTheme.typography.bodySmall)
                }
            }
            if (r.comment.isNotBlank()) Text(r.comment, Modifier.padding(top = 6.dp), style = MaterialTheme.typography.bodySmall)
        }
    }
}

@Composable
private fun AttendanceItem(a: Attendance, onClick: () -> Unit) {
    Card(onClick = onClick, modifier = Modifier.fillMaxWidth()) {
        Row(Modifier.padding(12.dp), verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text(fmtDate(a.date), fontWeight = FontWeight.SemiBold)
                val t = listOfNotNull(a.arriveMin?.let { "حضور ${fmtTime(it)}" }, a.leaveMin?.let { "انصراف ${fmtTime(it)}" })
                if (t.isNotEmpty()) Text(t.joinToString(" · "), style = MaterialTheme.typography.bodySmall)
                if (a.note.isNotBlank()) Text(a.note, style = MaterialTheme.typography.bodySmall)
            }
            Pill(a.status.label, attColor(a.status))
        }
    }
}

