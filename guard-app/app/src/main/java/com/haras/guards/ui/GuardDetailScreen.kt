package com.haras.guards.ui

import android.content.Intent
import android.net.Uri
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.ui.draw.clip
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
import androidx.compose.material.icons.filled.Edit
import androidx.compose.material.icons.filled.Phone
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.navigation.NavController
import com.haras.guards.dao
import com.haras.guards.data.AttStatus
import com.haras.guards.data.Attendance
import com.haras.guards.data.Guard
import com.haras.guards.data.GuardType
import com.haras.guards.data.Note
import com.haras.guards.data.Rating
import com.haras.guards.data.Shift
import com.haras.guards.data.ShiftStatus
import com.haras.guards.data.grade
import com.haras.guards.report.Reports
import com.haras.guards.report.printHtml
import com.haras.guards.util.ensureShifts
import com.haras.guards.util.firstDay
import com.haras.guards.util.fmtDate
import com.haras.guards.util.fmtTime
import com.haras.guards.util.lastDay
import com.haras.guards.util.monthTitle
import com.haras.guards.util.scheduleLabel
import com.haras.guards.util.todayEpoch
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.time.YearMonth
import kotlin.math.roundToInt

/** One line in the guard's monthly timeline. */
private sealed class Entry(val date: Long, val order: Int) {
    class OfShift(val s: Shift, val r: Rating?) : Entry(s.date, 0)
    class OfAttendance(val a: Attendance) : Entry(a.date, 0)
    class OfNote(val n: Note) : Entry(n.date, 1)
}

@Composable
fun GuardDetailScreen(nav: NavController, id: Long) {
    val db = dao()
    var ym by rememberSaveable { mutableStateOf(YearMonth.now()) }
    val from = ym.firstDay()
    val to = minOf(ym.lastDay(), todayEpoch())
    LaunchedEffect(ym) { withContext(Dispatchers.IO) { ensureShifts(from, ym.lastDay()) } }
    val guard by remember { db.guards().observe(id) }.collectAsState(initial = null)
    val shifts by remember(ym) { db.shifts().observeForGuard(id, from, ym.lastDay()) }.collectAsState(initial = emptyList())
    val ratings by remember(ym) { db.ratings().observeForGuard(id, from, ym.lastDay()) }.collectAsState(initial = emptyList())
    val attendance by remember(ym) { db.attendance().observeForGuard(id, from, ym.lastDay()) }.collectAsState(initial = emptyList())
    val notes by remember(ym) { db.notes().observeForGuard(id, from, ym.lastDay()) }.collectAsState(initial = emptyList())

    var newNote by remember { mutableStateOf(false) }
    var editNote by remember { mutableStateOf<Note?>(null) }
    var editShift by remember { mutableStateOf<Shift?>(null) }
    var rateDay by remember { mutableStateOf<Long?>(null) }
    var attDay by remember { mutableStateOf<Long?>(null) }
    val ctx = LocalContext.current
    val scope = rememberCoroutineScope()

    val g = guard
    if (g == null) {
        AppScaffold("ملف الحارس", nav) { pad ->
            Box(Modifier.padding(pad).fillMaxSize(), contentAlignment = Alignment.Center) { CircularProgressIndicator() }
        }
        return
    }

    // Past and present only: shifts still ahead are not part of the record yet.
    val entries = buildList {
        shifts.filter { it.date <= to }.forEach { s -> add(Entry.OfShift(s, ratings.find { it.date == s.date })) }
        attendance.forEach { add(Entry.OfAttendance(it)) }
        notes.forEach { add(Entry.OfNote(it)) }
    }.sortedWith(compareByDescending<Entry> { it.date }.thenBy { it.order })

    AppScaffold(
        g.name, nav,
        actions = {
            TextButton(onClick = { nav.navigate("edit/${g.id}") }) {
                Icon(Icons.Filled.Edit, null, tint = MaterialTheme.colorScheme.onPrimary)
                Spacer(Modifier.width(4.dp))
                Text("تعديل", color = MaterialTheme.colorScheme.onPrimary)
            }
        },
    ) { pad ->
        LazyColumn(
            Modifier.padding(pad).fillMaxSize(),
            contentPadding = PaddingValues(12.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            item {
                InfoCard(g) { ctx.startActivity(Intent(Intent.ACTION_DIAL, Uri.parse("tel:${g.phone}"))) }
            }
            item { MonthNavigator(ym) { ym = it } }
            item { Summary(g, shifts.filter { it.date <= to }, ratings, attendance, notes) }
            item {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Button(onClick = { newNote = true }, modifier = Modifier.weight(1f)) {
                        Icon(Icons.Filled.Edit, null)
                        Spacer(Modifier.width(6.dp))
                        Text("إضافة ملاحظة")
                    }
                    OutlinedButton(
                        onClick = {
                            scope.launch {
                                val r = withContext(Dispatchers.IO) { Reports.build(ym, g.id) }
                                printHtml(ctx, r.html, r.fileBase)
                            }
                        },
                        modifier = Modifier.weight(1f),
                    ) { Text("تقرير الشهر PDF") }
                }
            }
            item {
                Text(
                    "سجل ${monthTitle(ym)}",
                    Modifier.padding(top = 8.dp),
                    style = MaterialTheme.typography.titleMedium,
                    fontWeight = FontWeight.Bold,
                )
            }
            if (entries.isEmpty()) item { EmptyHint("لا شيء مسجل في هذا الشهر بعد.") }
            items(entries, key = {
                when (it) {
                    is Entry.OfShift -> "s${it.s.id}"
                    is Entry.OfAttendance -> "a${it.a.id}"
                    is Entry.OfNote -> "n${it.n.id}"
                }
            }) { e ->
                when (e) {
                    is Entry.OfShift -> EntryRow(
                        e.date,
                        "نوبة: ${e.s.status.label}" + (e.r?.let { " · ${grade(it.percent())} (${it.percent()}%)" } ?: ""),
                        e.s.note,
                        shiftColor(e.s.status),
                        action = if (e.s.status == ShiftStatus.DONE) (if (e.r == null) "قيّم" else "التقييم") else null,
                        onAction = { rateDay = e.date },
                    ) { editShift = e.s }
                    is Entry.OfAttendance -> EntryRow(
                        e.date,
                        "الدوام: ${e.a.status.label}" + (e.a.arriveMin?.let { " · وصل ${fmtTime(it)}" } ?: ""),
                        e.a.note,
                        attColor(e.a.status),
                    ) { attDay = e.date }
                    is Entry.OfNote -> EntryRow(e.date, "ملاحظة ${e.n.kind.label}", e.n.text, noteColor(e.n.kind)) { editNote = e.n }
                }
            }
            item { Spacer(Modifier.padding(24.dp)) }
        }
    }

    if (newNote) NoteDialog(g.id, null, todayEpoch(), guardName = g.name) { newNote = false }
    editNote?.let { n -> NoteDialog(g.id, n, n.date) { editNote = null } }
    editShift?.let { s -> ShiftDialog(g, s) { editShift = null } }
    rateDay?.let { d -> RatingDialog(g, d, ratings.find { it.date == d }) { rateDay = null } }
    attDay?.let { d -> AttendanceDialog(g, d, attendance.find { it.date == d }) { attDay = null } }
}

@Composable
private fun InfoCard(g: Guard, onCall: () -> Unit) {
    Card(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Avatar(g.name, size = 52)
                Spacer(Modifier.width(12.dp))
                Column(Modifier.weight(1f)) {
                    Text(g.name, style = MaterialTheme.typography.titleLarge, fontWeight = FontWeight.Bold)
                    Text(
                        listOf(if (g.type == GuardType.SHIFT) "مناوب" else "إداري", g.rank, g.employeeNo.takeIf { it.isNotBlank() }?.let { "رقم $it" } ?: "")
                            .filter { it.isNotBlank() }.joinToString(" · "),
                        style = MaterialTheme.typography.bodyMedium,
                    )
                }
                if (g.phone.isNotBlank()) IconButton(onClick = onCall) { Icon(Icons.Filled.Phone, "اتصال بـ ${g.name}", tint = Green) }
            }
            HorizontalDivider()
            Text(g.scheduleLabel())
            if (!g.active) Text("متوقف عن العمل", color = Red, fontWeight = FontWeight.Bold)
            if (g.info.isNotBlank()) Text(g.info, style = MaterialTheme.typography.bodySmall)
        }
    }
}

@Composable
private fun Summary(g: Guard, shifts: List<Shift>, ratings: List<Rating>, attendance: List<Attendance>, notes: List<Note>) {
    val lines = mutableListOf<String>()
    if (g.type == GuardType.SHIFT) {
        val counted = shifts.filter { it.status != ShiftStatus.CANCELLED }
        lines += "حضر ${counted.count { it.status == ShiftStatus.DONE }} من ${counted.size} نوبة" +
            " · غاب ${counted.count { it.status == ShiftStatus.ABSENT }}" +
            " · إجازة ${counted.count { it.status == ShiftStatus.LEAVE }}"
        val unrecorded = counted.count { it.status == ShiftStatus.SCHEDULED }
        if (unrecorded > 0) lines += "$unrecorded نوبة لم تُسجّل بعد"
        lines += if (ratings.isEmpty()) "لا تقييم بعد"
        else ratings.map { it.percent() }.average().roundToInt().let { "التقييم: ${grade(it)} ($it%)" }
    } else {
        lines += "حضر ${attendance.count { it.status == AttStatus.PRESENT || it.status == AttStatus.LATE }} يوماً" +
            " · تأخر ${attendance.count { it.status == AttStatus.LATE }}" +
            " · غاب ${attendance.count { it.status == AttStatus.ABSENT }}" +
            " · إجازة ${attendance.count { it.status == AttStatus.LEAVE || it.status == AttStatus.SICK }}"
    }
    val good = notes.count { it.kind == com.haras.guards.data.NoteKind.POSITIVE }
    val bad = notes.count { it.kind == com.haras.guards.data.NoteKind.NEGATIVE || it.kind == com.haras.guards.data.NoteKind.VIOLATION }
    lines += "الملاحظات: ${notes.size}" + if (notes.isNotEmpty()) " (إيجابية $good، سلبية $bad)" else ""
    Card(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
            lines.forEach { Text(it) }
        }
    }
}

@Composable
private fun EntryRow(
    day: Long,
    title: String,
    text: String,
    color: Color,
    action: String? = null,
    onAction: () -> Unit = {},
    onClick: () -> Unit,
) {
    Card(onClick = onClick, modifier = Modifier.fillMaxWidth()) {
        Row(Modifier.padding(start = 12.dp, end = 4.dp, top = 10.dp, bottom = 10.dp), verticalAlignment = Alignment.CenterVertically) {
            Box(Modifier.width(5.dp).height(40.dp).clip(RoundedCornerShape(3.dp)).background(color))
            Spacer(Modifier.width(10.dp))
            Column(Modifier.weight(1f)) {
                Text(fmtDate(day), style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                Text(title, fontWeight = FontWeight.SemiBold, color = color)
                if (text.isNotBlank()) Text(text, style = MaterialTheme.typography.bodyMedium)
            }
            if (action != null) TextButton(onClick = onAction) { Text(action) }
        }
    }
}
