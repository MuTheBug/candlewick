package com.haras.guards.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Edit
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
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
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.navigation.NavController
import com.haras.guards.dao
import com.haras.guards.data.AttStatus
import com.haras.guards.data.Attendance
import com.haras.guards.data.GRADES
import com.haras.guards.data.Guard
import com.haras.guards.data.GuardType
import com.haras.guards.data.Rating
import com.haras.guards.data.Shift
import com.haras.guards.data.ShiftStatus
import com.haras.guards.data.endMin
import com.haras.guards.data.grade
import com.haras.guards.data.gradeIndex
import com.haras.guards.data.startMin
import com.haras.guards.io
import com.haras.guards.util.ensureShifts
import com.haras.guards.util.fmtRange
import com.haras.guards.util.fmtTime
import com.haras.guards.util.todayEpoch
import com.haras.guards.util.worksOn
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

val GRADE_COLORS = listOf(Green, Color(0xFF1E7A8C), Blue, Amber, Red)

@Composable
fun TodayScreen(nav: NavController) {
    val db = dao()
    var day by rememberSaveable { mutableStateOf(todayEpoch()) }
    LaunchedEffect(day) { withContext(Dispatchers.IO) { ensureShifts(day, day) } }
    val guards by remember { db.guards().observeAll() }.collectAsState(initial = null)
    val shifts by remember(day) { db.shifts().observeByDate(day) }.collectAsState(initial = emptyList())
    val ratings by remember(day) { db.ratings().observeByDate(day) }.collectAsState(initial = emptyList())
    val attendance by remember(day) { db.attendance().observeByDate(day) }.collectAsState(initial = emptyList())
    val notes by remember(day) { db.notes().observeByDate(day) }.collectAsState(initial = emptyList())

    var noteFor by remember { mutableStateOf<Guard?>(null) }
    var detailRateFor by remember { mutableStateOf<Guard?>(null) }
    var startFor by remember { mutableStateOf<Shift?>(null) }
    var cancelShift by remember { mutableStateOf<Pair<Guard, Shift>?>(null) }
    var attDetailFor by remember { mutableStateOf<Guard?>(null) }
    var lateFor by remember { mutableStateOf<Guard?>(null) }
    var addShift by remember { mutableStateOf(false) }

    val all = guards
    val byId = remember(all) { all.orEmpty().associateBy { it.id } }
    val onDuty = shifts.filter { it.status != ShiftStatus.CANCELLED && byId[it.guardId] != null }
    val admins = all.orEmpty().filter { it.type == GuardType.ADMIN && it.worksOn(day) }
    val noDays = all.orEmpty().filter { it.active && it.type == GuardType.SHIFT && it.shiftDays == 0 }
    val offDuty = all.orEmpty().filter { g -> g.active && g.type == GuardType.SHIFT && onDuty.none { it.guardId == g.id } }
    val total = onDuty.size + admins.size
    val done = onDuty.count { it.status != ShiftStatus.SCHEDULED } + admins.count { g -> attendance.any { it.guardId == g.id } }

    AppScaffold("تطبيق الحرس", nav, Tab.TODAY) { pad ->
        LazyColumn(
            Modifier.padding(pad).fillMaxSize(),
            contentPadding = PaddingValues(start = 12.dp, end = 12.dp, top = 12.dp, bottom = 24.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            item { WeekStrip(day) { day = it } }

            if (all != null && all.isEmpty()) {
                item { Welcome { nav.navigate("edit/0") } }
                return@LazyColumn
            }

            if (total > 0) item { Progress(done, total) }

            item { SectionTitle("المناوبون", "${onDuty.size}") }
            if (onDuty.isEmpty()) item { EmptyHint("لا يوجد مناوبون في هذا اليوم.") }
            items(onDuty, key = { "s${it.id}" }) { s ->
                val g = byId.getValue(s.guardId)
                ShiftCard(
                    g, s, ratings.find { it.guardId == g.id }, notes.count { it.guardId == g.id },
                    onStatus = { st ->
                        io {
                            db.shifts().update(s.copy(status = st ?: ShiftStatus.SCHEDULED))
                            if (st != ShiftStatus.DONE) ratings.find { it.guardId == g.id }?.let { db.ratings().delete(it) }
                        }
                    },
                    onGrade = { idx -> quickRate(g, day, ratings.find { it.guardId == g.id }, idx) },
                    onDetailRate = { detailRateFor = g },
                    onNote = { noteFor = g },
                    onOpen = { nav.navigate("guard/${g.id}") },
                    onChangeStart = { startFor = s },
                    onCancel = { cancelShift = g to s },
                )
            }
            if (offDuty.isNotEmpty()) item {
                OutlinedButton(onClick = { addShift = true }, modifier = Modifier.fillMaxWidth()) {
                    Icon(Icons.Filled.Add, null)
                    Spacer(Modifier.width(6.dp))
                    Text("إضافة مناوب لهذا اليوم")
                }
            }
            if (noDays.isNotEmpty()) item {
                HintCard("لم تُحدد أيام النوبة لـ: ${noDays.joinToString("، ") { it.name }}.\nحدّدها حتى تظهر نوباتهم هنا تلقائياً.") {
                    Button(onClick = { nav.navigate("edit/${noDays.first().id}") }) { Text("تحديد أيام ${noDays.first().name}") }
                }
            }

            item { SectionTitle("الإداريون", "${admins.size}") }
            if (admins.isEmpty()) item { EmptyHint("لا يوجد إداريون في دوام هذا اليوم.") }
            items(admins, key = { "a${it.id}" }) { g ->
                val a = attendance.find { it.guardId == g.id }
                AdminCard(
                    g, a, notes.count { it.guardId == g.id },
                    onStatus = { st ->
                        io {
                            if (st == null) a?.let { db.attendance().delete(it) }
                            else db.attendance().put(
                                Attendance(id = a?.id ?: 0, guardId = g.id, date = day, status = st, arriveMin = a?.arriveMin, leaveMin = a?.leaveMin, note = a?.note ?: ""),
                            )
                        }
                        if (st == AttStatus.LATE && a?.arriveMin == null) lateFor = g
                    },
                    onNote = { noteFor = g },
                    onOpen = { nav.navigate("guard/${g.id}") },
                    onTimes = { attDetailFor = g },
                )
            }
        }
    }

    noteFor?.let { g -> NoteDialog(g.id, null, day, guardName = g.name) { noteFor = null } }
    detailRateFor?.let { g -> RatingDialog(g, day, ratings.find { it.guardId == g.id }) { detailRateFor = null } }
    attDetailFor?.let { g -> AttendanceDialog(g, day, attendance.find { it.guardId == g.id }) { attDetailFor = null } }
    startFor?.let { s ->
        TimePickDialog(s.startMin, { startFor = null }, title = "متى تبدأ نوبته اليوم؟") { m ->
            io { db.shifts().update(s.copy(startMin = m)) }
        }
    }
    lateFor?.let { g ->
        TimePickDialog(g.startMin() + 15, { lateFor = null }, title = "متى وصل ${g.name}؟", skipLabel = "تخطٍّ") { m ->
            io {
                db.attendance().put(
                    Attendance(guardId = g.id, date = day, status = AttStatus.LATE, arriveMin = m,
                        note = attendance.find { it.guardId == g.id }?.note ?: ""),
                )
            }
        }
    }
    cancelShift?.let { (g, s) ->
        ConfirmDialog(
            "إلغاء نوبة ${g.name}",
            "لن يُحسب على ${g.name} نوبة في هذا اليوم (مثلاً بسبب تبديل أو عطلة). يمكن إعادتها من ملفه.",
            confirm = "إلغاء النوبة",
            onDismiss = { cancelShift = null },
        ) {
            io {
                db.shifts().update(s.copy(status = ShiftStatus.CANCELLED))
                ratings.find { it.guardId == g.id }?.let { db.ratings().delete(it) }
            }
        }
    }
    if (addShift) AlertDialog(
        onDismissRequest = { addShift = false },
        title = { Text("من سيناوب في هذا اليوم؟") },
        text = {
            Column {
                offDuty.forEach { g ->
                    TextButton(onClick = {
                        addShift = false
                        io {
                            val old = db.shifts().get(g.id, day)
                            if (old != null) db.shifts().update(old.copy(status = ShiftStatus.SCHEDULED))
                            else db.shifts().insert(Shift(guardId = g.id, date = day, startMin = g.shiftStart, durationMin = com.haras.guards.data.Prefs.shiftHours * 60))
                        }
                    }, modifier = Modifier.fillMaxWidth()) {
                        Text("${g.name}  ·  تبدأ ${fmtTime(g.shiftStart)}", Modifier.fillMaxWidth())
                    }
                }
            }
        },
        confirmButton = { TextButton(onClick = { addShift = false }) { Text("إغلاق") } },
    )
}

/** Saves a one-tap grade as every criterion at the same number of stars; null removes the rating. */
private fun quickRate(g: Guard, day: Long, old: Rating?, idx: Int?) = io {
    val db = dao()
    if (idx == null) {
        old?.let { db.ratings().delete(it) }
    } else {
        val v = 5 - idx
        db.ratings().put(Rating(id = old?.id ?: 0, guardId = g.id, date = day, c1 = v, c2 = v, c3 = v, c4 = v, c5 = v, comment = old?.comment ?: ""))
    }
}

@Composable
private fun SectionTitle(title: String, count: String) {
    Row(Modifier.padding(top = 6.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(title, style = MaterialTheme.typography.titleLarge, fontWeight = FontWeight.Bold)
        Text("  $count", style = MaterialTheme.typography.titleMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
    }
}

@Composable
private fun Progress(done: Int, total: Int) {
    Card(colors = CardDefaults.cardColors(containerColor = MaterialTheme.colorScheme.primaryContainer)) {
        Column(Modifier.fillMaxWidth().padding(14.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text(
                if (done == total) "تم تسجيل الجميع ✓" else "سُجّل $done من $total — اضغط حالة كل حارس أدناه",
                fontWeight = FontWeight.SemiBold,
            )
            LinearProgressIndicator(progress = { done.toFloat() / total }, modifier = Modifier.fillMaxWidth())
        }
    }
}

@Composable
private fun Welcome(onAdd: () -> Unit) {
    Card(colors = CardDefaults.cardColors(containerColor = MaterialTheme.colorScheme.primaryContainer)) {
        Column(Modifier.padding(18.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Text("أهلاً بك في تطبيق الحرس", style = MaterialTheme.typography.headlineSmall, fontWeight = FontWeight.Bold)
            listOf(
                "أضف الحرس. لكل حارس اختر: «إداري» بدوام يومي ثابت، أو «مناوب» بنوبات.",
                "للمناوب اختر يومي نوبته وساعة بدايتها، فتظهر نوباته هنا تلقائياً كل أسبوع.",
                "كل يوم: اضغط «حضر» أو «غاب» لكل حارس، وقيّم المناوب بضغطة واحدة.",
                "آخر الشهر: افتح «التقارير» واحفظ التقرير PDF أو أرسله ملف Excel.",
            ).forEachIndexed { i, t ->
                Row {
                    Text("${i + 1}.", fontWeight = FontWeight.Bold, modifier = Modifier.width(24.dp))
                    Text(t)
                }
            }
            Button(onClick = onAdd, modifier = Modifier.fillMaxWidth()) {
                Icon(Icons.Filled.Add, null)
                Spacer(Modifier.width(6.dp))
                Text("أضف أول حارس")
            }
        }
    }
}

@Composable
private fun CardHeader(g: Guard, subtitle: String, menu: List<Pair<String, () -> Unit>>, onOpen: () -> Unit) {
    var open by remember { mutableStateOf(false) }
    Row(verticalAlignment = Alignment.CenterVertically) {
        Row(
            Modifier.weight(1f).padding(vertical = 2.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Box(Modifier) { Avatar(g.name) }
            Spacer(Modifier.width(10.dp))
            Column {
                TextButton(onClick = onOpen, contentPadding = PaddingValues(0.dp)) {
                    Text(g.name, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold)
                }
                Text(subtitle, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
        }
        Box {
            IconButton(onClick = { open = true }) { Icon(Icons.Filled.MoreVert, contentDescription = "خيارات ${g.name}") }
            DropdownMenu(open, { open = false }) {
                menu.forEach { (label, action) ->
                    DropdownMenuItem(text = { Text(label) }, onClick = { open = false; action() })
                }
            }
        }
    }
}

@Composable
private fun NoteLine(count: Int, onNote: () -> Unit) {
    Row(verticalAlignment = Alignment.CenterVertically) {
        TextButton(onClick = onNote, contentPadding = PaddingValues(horizontal = 4.dp)) {
            Icon(Icons.Filled.Edit, null, Modifier.size(18.dp))
            Spacer(Modifier.width(6.dp))
            Text("إضافة ملاحظة")
        }
        if (count > 0) Text("($count مسجلة اليوم)", style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
    }
}

@Composable
private fun ShiftCard(
    g: Guard,
    s: Shift,
    rating: Rating?,
    noteCount: Int,
    onStatus: (ShiftStatus?) -> Unit,
    onGrade: (Int?) -> Unit,
    onDetailRate: () -> Unit,
    onNote: () -> Unit,
    onOpen: () -> Unit,
    onChangeStart: () -> Unit,
    onCancel: () -> Unit,
) {
    Card(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(start = 14.dp, end = 6.dp, top = 8.dp, bottom = 6.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            CardHeader(
                g, "النوبة ${fmtRange(s.startMin, s.durationMin)}",
                listOf("فتح ملف الحارس" to onOpen, "تغيير ساعة بداية النوبة" to onChangeStart, "إلغاء نوبته في هذا اليوم" to onCancel),
                onOpen,
            )
            Column(Modifier.padding(end = 8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                ChoiceRow(
                    listOf(
                        Triple(ShiftStatus.DONE, "حضر", Green),
                        Triple(ShiftStatus.ABSENT, "غاب", Red),
                        Triple(ShiftStatus.LEAVE, "إجازة", Blue),
                    ),
                    s.status.takeIf { it != ShiftStatus.SCHEDULED },
                    onSelect = onStatus,
                )
                if (s.status == ShiftStatus.DONE) {
                    HorizontalDivider()
                    Text("كيف كان أداؤه؟", style = MaterialTheme.typography.labelLarge, fontWeight = FontWeight.Bold)
                    ChoiceRow(
                        GRADES.mapIndexed { i, label -> Triple(i, label, GRADE_COLORS[i]) },
                        rating?.let { gradeIndex(it.percent()) },
                        small = true,
                        onSelect = onGrade,
                    )
                    TextButton(onClick = onDetailRate, contentPadding = PaddingValues(horizontal = 4.dp)) {
                        Text(
                            if (rating == null) "أو قيّمه بالتفصيل (5 بنود)"
                            else "التقييم ${rating.percent()}% — ${grade(rating.percent())} · تعديل بالتفصيل",
                        )
                    }
                }
            }
            NoteLine(noteCount, onNote)
        }
    }
}

@Composable
private fun AdminCard(
    g: Guard,
    a: Attendance?,
    noteCount: Int,
    onStatus: (AttStatus?) -> Unit,
    onNote: () -> Unit,
    onOpen: () -> Unit,
    onTimes: () -> Unit,
) {
    val times = listOfNotNull(a?.arriveMin?.let { "وصل ${fmtTime(it)}" }, a?.leaveMin?.let { "انصرف ${fmtTime(it)}" })
    Card(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(start = 14.dp, end = 6.dp, top = 8.dp, bottom = 6.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            CardHeader(
                g,
                if (times.isEmpty()) "الدوام ${fmtTime(g.startMin())} – ${fmtTime(g.endMin())}" else times.joinToString(" · "),
                listOf("فتح ملف الحارس" to onOpen, "وقت الوصول والانصراف" to onTimes),
                onOpen,
            )
            Box(Modifier.padding(end = 8.dp)) {
                ChoiceRow(
                    listOf(
                        Triple(AttStatus.PRESENT, "حضر", Green),
                        Triple(AttStatus.LATE, "تأخر", Amber),
                        Triple(AttStatus.ABSENT, "غاب", Red),
                        Triple(AttStatus.LEAVE, "إجازة", Blue),
                    ),
                    if (a?.status == AttStatus.SICK) AttStatus.LEAVE else a?.status,
                    onSelect = onStatus,
                )
            }
            NoteLine(noteCount, onNote)
        }
    }
}
