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
    val values = remember { mutableStateListOf(*(existing?.scores() ?: List(5) { 0 }).toTypedArray()) }
    var comment by remember { mutableStateOf(existing?.comment ?: "") }
    val complete = values.all { it > 0 }
    val percent = values.sum() * 4
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text("تقييم ${guard.name}") },
        text = {
            Column(Modifier.verticalScroll(rememberScrollState())) {
                Text(fmtDate(day), style = MaterialTheme.typography.bodySmall)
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

/** Add or edit one shift. The shift ends N + hours after it starts. */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun ShiftDialog(
    shift: Shift?,
    guards: List<Guard>,
    presetDay: Long,
    presetGuard: Long? = null,
    onDismiss: () -> Unit,
) {
    val choices = guards.filter { it.type == GuardType.SHIFT && (it.active || it.id == shift?.guardId) }
    var guardId by remember { mutableStateOf(shift?.guardId ?: presetGuard ?: choices.firstOrNull()?.id) }
    var day by remember { mutableStateOf(shift?.date ?: presetDay) }
    var start by remember {
        mutableStateOf(shift?.startMin ?: choices.find { it.id == guardId }?.shiftStart ?: (8 * 60))
    }
    var hours by remember { mutableStateOf((shift?.durationMin ?: (Prefs.shiftHours * 60)) / 60) }
    var status by remember { mutableStateOf(shift?.status ?: ShiftStatus.SCHEDULED) }
    var note by remember { mutableStateOf(shift?.note ?: "") }
    var pickDay by remember { mutableStateOf(false) }
    var pickStart by remember { mutableStateOf(false) }

    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(if (shift == null) "إضافة نوبة" else "تعديل نوبة") },
        text = {
            Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                if (choices.isEmpty()) {
                    Text("لا يوجد حرس مناوبون. أضف حارساً من نوع «مناوب» أولاً.", color = MaterialTheme.colorScheme.error)
                } else {
                    GuardPicker(choices, guardId) { id ->
                        guardId = id
                        if (shift == null) choices.find { it.id == id }?.let { start = it.shiftStart }
                    }
                }
                PickerField("التاريخ", fmtDate(day)) { pickDay = true }
                PickerField("بداية النوبة (N)", fmtTime(start)) { pickStart = true }
                Stepper("مدة النوبة (ساعة)", hours, 1..24) { hours = it }
                Text(
                    "تنتهي (N+$hours): ${fmtTime(start + hours * 60)}" +
                        if (start + hours * 60 > 1440) " في اليوم التالي" else "",
                    style = MaterialTheme.typography.bodyMedium,
                )
                Text("الحالة", style = MaterialTheme.typography.labelMedium)
                FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    ShiftStatus.entries.forEach { s ->
                        FilterChip(selected = status == s, onClick = { status = s }, label = { Text(s.label) })
                    }
                }
                OutlinedTextField(note, { note = it }, label = { Text("ملاحظة") }, modifier = Modifier.fillMaxWidth())
            }
        },
        confirmButton = {
            TextButton(enabled = guardId != null, onClick = {
                val s = Shift(
                    id = shift?.id ?: 0, guardId = guardId!!, date = day, startMin = start,
                    durationMin = hours * 60, status = status, note = note.trim(),
                )
                io { if (s.id == 0L) dao().shifts().insert(s) else dao().shifts().update(s) }
                onDismiss()
            }) { Text("حفظ") }
        },
        dismissButton = { DeleteOrCancel(shift != null, { io { dao().shifts().delete(shift!!) } }, onDismiss) },
    )
    if (pickDay) DatePickDialog(day, { pickDay = false }) { day = it }
    if (pickStart) TimePickDialog(start, { pickStart = false }) { start = it }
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
        title = { Text("حضور ${guard.name}") },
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
                    PickerField("وقت الحضور", arrive?.let { fmtTime(it) } ?: "غير محدد") { pickArrive = true }
                    PickerField("وقت الانصراف", leave?.let { fmtTime(it) } ?: "غير محدد") { pickLeave = true }
                    val a = arrive
                    if (a != null && a > start) Text(
                        "تأخير ${a - start} دقيقة",
                        color = if (a > start + Prefs.graceMin) Red else Amber,
                    )
                }
                OutlinedTextField(note, { note = it }, label = { Text("ملاحظة") }, modifier = Modifier.fillMaxWidth())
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
    if (pickArrive) TimePickDialog(arrive ?: start, { pickArrive = false }) {
        arrive = it
        if (status == AttStatus.PRESENT && it > start + Prefs.graceMin) status = AttStatus.LATE
        if (status == AttStatus.LATE && it <= start + Prefs.graceMin) status = AttStatus.PRESENT
    }
    if (pickLeave) TimePickDialog(leave ?: guard.endMin(), { pickLeave = false }) { leave = it }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun NoteDialog(guardId: Long, note: Note?, presetDay: Long, onDismiss: () -> Unit) {
    var day by remember { mutableStateOf(note?.date ?: presetDay) }
    var kind by remember { mutableStateOf(note?.kind ?: NoteKind.GENERAL) }
    var text by remember { mutableStateOf(note?.text ?: "") }
    var pickDay by remember { mutableStateOf(false) }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(if (note == null) "ملاحظة جديدة" else "تعديل ملاحظة") },
        text = {
            Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                PickerField("التاريخ", fmtDate(day)) { pickDay = true }
                FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    NoteKind.entries.forEach { k ->
                        FilterChip(selected = kind == k, onClick = { kind = k }, label = { Text(k.label) })
                    }
                }
                OutlinedTextField(
                    text, { text = it },
                    label = { Text("نص الملاحظة") },
                    minLines = 3,
                    modifier = Modifier.fillMaxWidth(),
                )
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
