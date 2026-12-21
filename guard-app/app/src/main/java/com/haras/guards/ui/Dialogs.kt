package com.haras.guards.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.FilterChip
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.haras.guards.dao
import com.haras.guards.data.AttStatus
import com.haras.guards.data.Attendance
import com.haras.guards.data.CRITERIA
import com.haras.guards.data.Guard
import com.haras.guards.data.GuardType
import com.haras.guards.data.Note
import com.haras.guards.data.NoteKind
import com.haras.guards.data.Prefs
import com.haras.guards.data.Rating
import com.haras.guards.data.Shift
import com.haras.guards.data.ShiftStatus
import com.haras.guards.data.endMin
import com.haras.guards.data.grade
import com.haras.guards.data.startMin
import com.haras.guards.io
import com.haras.guards.util.fmtDate
import com.haras.guards.util.fmtTime
import com.haras.guards.util.endSuffix

@Composable
private fun DeleteOrCancel(canDelete: Boolean, onDelete: () -> Unit, onDismiss: () -> Unit) {
    Row {
        if (canDelete) TextButton(onClick = { onDelete(); onDismiss() }) {
            Text("حذف", color = MaterialTheme.colorScheme.error)
        }
        TextButton(onClick = onDismiss) { Text("إلغاء") }
    }
}

/** Daily evaluation of a shift guard: five criteria, 1..5 stars each. */
@Composable
fun RatingDialog(guard: Guard, day: Long, existing: Rating?, onDismiss: () -> Unit) {
    val values = remember { mutableStateListOf(*(existing?.scores() ?: List(5) { 5 }).toTypedArray()) }
    var comment by remember { mutableStateOf(existing?.comment ?: "") }
    val complete = values.all { it > 0 }
    val percent = values.sum() * 4
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text("تقييم ${guard.name}") },
        text = {
            Column(Modifier.verticalScroll(rememberScrollState())) {
                Text(fmtDate(day), style = MaterialTheme.typography.bodySmall)
                Text(
                    "خمس نجوم تعني ممتاز. اضغط نجمة أقل في أي بند فيه تقصير.",
                    Modifier.padding(top = 6.dp),
                    style = MaterialTheme.typography.bodyMedium,
                )
                CRITERIA.forEachIndexed { i, c ->
                    Text(c, Modifier.padding(top = 10.dp), fontWeight = FontWeight.SemiBold)
                    StarRow(values[i]) { values[i] = it }
                }
                Text(
                    if (complete) "النتيجة: $percent% — ${grade(percent)}" else "قيّم جميع البنود",
                    Modifier.padding(vertical = 10.dp),
                    fontWeight = FontWeight.Bold,
                    color = if (complete) scoreColor(percent) else MaterialTheme.colorScheme.onSurfaceVariant,
                )
                OutlinedTextField(
                    comment, { comment = it },
                    label = { Text("ملاحظة المقيّم") },
                    modifier = Modifier.fillMaxWidth(),
                )
            }
        },
        confirmButton = {
            TextButton(enabled = complete, onClick = {
                val r = Rating(
                    id = existing?.id ?: 0, guardId = guard.id, date = day,
                    c1 = values[0], c2 = values[1], c3 = values[2], c4 = values[3], c5 = values[4],
                    comment = comment.trim(),
                )
                io { dao().ratings().put(r) }
                onDismiss()
            }) { Text("حفظ") }
        },
        dismissButton = {
            DeleteOrCancel(existing != null, { io { dao().ratings().delete(existing!!) } }, onDismiss)
        },
    )
}

/** A recorded shift, opened from the guard's file: what happened, when it started, a note. */
@Composable
fun ShiftDialog(guard: Guard, shift: Shift, onDismiss: () -> Unit) {
    var start by remember { mutableStateOf(shift.startMin) }
    var status by remember { mutableStateOf(shift.status) }
    var note by remember { mutableStateOf(shift.note) }
    var pickStart by remember { mutableStateOf(false) }

    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text("نوبة ${guard.name}") },
        text = {
            Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Text(fmtDate(shift.date), fontWeight = FontWeight.SemiBold)
                ChoiceRow(
                    listOf(
                        Triple(ShiftStatus.DONE, "حضر", Green),
                        Triple(ShiftStatus.ABSENT, "غاب", Red),
                        Triple(ShiftStatus.LEAVE, "إجازة", Blue),
                    ),
                    status.takeIf { it == ShiftStatus.DONE || it == ShiftStatus.ABSENT || it == ShiftStatus.LEAVE },
                ) { status = it ?: ShiftStatus.SCHEDULED }
                ChoiceRow(
                    listOf(Triple(ShiftStatus.CANCELLED, "ملغاة (لا نوبة له هذا اليوم)", Gray)),
                    status.takeIf { it == ShiftStatus.CANCELLED },
                    small = true,
                ) { status = it ?: ShiftStatus.SCHEDULED }
                PickerField("تبدأ النوبة الساعة", fmtTime(start)) { pickStart = true }
                Text("وتنتهي ${fmtTime(start + shift.durationMin)}" + endSuffix(start + shift.durationMin, " صباح اليوم التالي"))
                OutlinedTextField(note, { note = it }, label = { Text("ملاحظة (اختياري)") }, modifier = Modifier.fillMaxWidth())
            }
        },
        confirmButton = {
            TextButton(onClick = {
                val s = shift.copy(startMin = start, status = status, note = note.trim())
                io {
                    dao().shifts().update(s)
                    if (status != ShiftStatus.DONE) dao().ratings().range(s.date, s.date)
                        .filter { it.guardId == s.guardId }.forEach { dao().ratings().delete(it) }
                }
                onDismiss()
            }) { Text("حفظ") }
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text("إلغاء") } },
    )
    if (pickStart) TimePickDialog(start, { pickStart = false }, title = "متى تبدأ النوبة؟") { start = it }
}

/** Attendance of an admin guard for one day. Arriving after start + grace marks them late. */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun AttendanceDialog(guard: Guard, day: Long, existing: Attendance?, onDismiss: () -> Unit) {
    var status by remember { mutableStateOf(existing?.status ?: AttStatus.PRESENT) }
    var arrive by remember { mutableStateOf(existing?.arriveMin) }
    var leave by remember { mutableStateOf(existing?.leaveMin) }
    var note by remember { mutableStateOf(existing?.note ?: "") }
    var pickArrive by remember { mutableStateOf(false) }
    var pickLeave by remember { mutableStateOf(false) }
    val start = guard.startMin()
    val atWork = status == AttStatus.PRESENT || status == AttStatus.LATE

    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text("دوام ${guard.name}") },
        text = {
            Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Text(
                    "${fmtDate(day)}\nالدوام ${fmtTime(start)} – ${fmtTime(guard.endMin())}",
                    style = MaterialTheme.typography.bodySmall,
                )
                FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    AttStatus.entries.forEach { s ->
                        FilterChip(selected = status == s, onClick = { status = s }, label = { Text(s.label) })
                    }
                }
                if (atWork) {
                    PickerField("متى وصل؟", arrive?.let { fmtTime(it) } ?: "اضغط لتحديد الوقت") { pickArrive = true }
                    PickerField("متى انصرف؟", leave?.let { fmtTime(it) } ?: "اضغط لتحديد الوقت") { pickLeave = true }
                    val a = arrive
                    if (a != null && a > start) Text(
                        "تأخير ${a - start} دقيقة",
                        color = if (a > start + Prefs.graceMin) Red else Amber,
                    )
                }
                OutlinedTextField(note, { note = it }, label = { Text("ملاحظة (اختياري)") }, modifier = Modifier.fillMaxWidth())
            }
        },
        confirmButton = {
            TextButton(onClick = {
                val a = Attendance(
                    id = existing?.id ?: 0, guardId = guard.id, date = day, status = status,
                    arriveMin = if (atWork) arrive else null,
                    leaveMin = if (atWork) leave else null,
                    note = note.trim(),
                )
                io { dao().attendance().put(a) }
                onDismiss()
            }) { Text("حفظ") }
        },
        dismissButton = { DeleteOrCancel(existing != null, { io { dao().attendance().delete(existing!!) } }, onDismiss) },
    )
    if (pickArrive) TimePickDialog(arrive ?: start, { pickArrive = false }, title = "متى وصل؟") {
        arrive = it
        if (status == AttStatus.PRESENT && it > start + Prefs.graceMin) status = AttStatus.LATE
        if (status == AttStatus.LATE && it <= start + Prefs.graceMin) status = AttStatus.PRESENT
    }
    if (pickLeave) TimePickDialog(leave ?: guard.endMin(), { pickLeave = false }, title = "متى انصرف؟") { leave = it }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun NoteDialog(guardId: Long, note: Note?, presetDay: Long, guardName: String = "", onDismiss: () -> Unit) {
    var day by remember { mutableStateOf(note?.date ?: presetDay) }
    var kind by remember { mutableStateOf(note?.kind ?: NoteKind.GENERAL) }
    var text by remember { mutableStateOf(note?.text ?: "") }
    var pickDay by remember { mutableStateOf(false) }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(if (note != null) "تعديل ملاحظة" else if (guardName.isNotBlank()) "ملاحظة عن $guardName" else "ملاحظة جديدة") },
        text = {
            Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                OutlinedTextField(
                    text, { text = it },
                    label = { Text("اكتب الملاحظة") },
                    minLines = 3,
                    modifier = Modifier.fillMaxWidth(),
                )
                Text("نوعها", style = MaterialTheme.typography.labelLarge)
                FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    NoteKind.entries.forEach { k ->
                        FilterChip(selected = kind == k, onClick = { kind = k }, label = { Text(k.label) })
                    }
                }
                PickerField("التاريخ", fmtDate(day)) { pickDay = true }
            }
        },
        confirmButton = {
            TextButton(enabled = text.isNotBlank(), onClick = {
                io {
                    if (note == null) dao().notes().insert(Note(guardId = guardId, date = day, kind = kind, text = text.trim()))
                    else dao().notes().update(note.copy(date = day, kind = kind, text = text.trim()))
                }
                onDismiss()
            }) { Text("حفظ") }
        },
        dismissButton = { DeleteOrCancel(note != null, { io { dao().notes().delete(note!!) } }, onDismiss) },
    )
    if (pickDay) DatePickDialog(day, { pickDay = false }) { day = it }
}
