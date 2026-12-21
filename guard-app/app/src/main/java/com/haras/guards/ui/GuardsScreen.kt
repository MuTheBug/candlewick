package com.haras.guards.ui

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.KeyboardArrowDown
import androidx.compose.material.icons.filled.KeyboardArrowUp
import androidx.compose.material.icons.filled.Search
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.ExtendedFloatingActionButton
import androidx.compose.material3.FilterChip
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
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
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.navigation.NavController
import com.haras.guards.dao
import com.haras.guards.data.Guard
import com.haras.guards.data.GuardType
import com.haras.guards.data.Prefs
import com.haras.guards.io
import com.haras.guards.util.ADMIN_DEFAULT_DAYS
import com.haras.guards.util.WEEK_ORDER
import com.haras.guards.util.dayBit
import com.haras.guards.util.dayName
import com.haras.guards.util.fmtTime
import com.haras.guards.util.endSuffix
import com.haras.guards.util.scheduleLabel
import com.haras.guards.util.todayEpoch

@Composable
fun GuardsScreen(nav: NavController) {
    val guards by remember { dao().guards().observeAll() }.collectAsState(initial = null)
    var query by rememberSaveable { mutableStateOf("") }
    var filter by rememberSaveable { mutableStateOf<GuardType?>(null) }
    val all = guards.orEmpty()
    val q = query.trim()
    val list = all.filter {
        (filter == null || it.type == filter) &&
            (q.isEmpty() || it.name.contains(q, ignoreCase = true) || it.employeeNo.contains(q))
    }

    AppScaffold(
        "الحرس", nav, Tab.GUARDS,
        fab = {
            ExtendedFloatingActionButton(
                onClick = { nav.navigate("edit/0") },
                icon = { Icon(Icons.Filled.Add, contentDescription = "إضافة حارس") },
                text = { Text("إضافة حارس") },
            )
        },
    ) { pad ->
        LazyColumn(
            Modifier.padding(pad).fillMaxSize(),
            contentPadding = PaddingValues(start = 12.dp, end = 12.dp, top = 12.dp, bottom = 96.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            if (guards != null && all.isEmpty()) item {
                HintCard("لا يوجد حرس بعد. اضغط «إضافة حارس» في الأسفل لإنشاء ملف أول حارس.")
            }
            if (all.size > 6) item {
                OutlinedTextField(
                    query, { query = it },
                    placeholder = { Text("ابحث بالاسم أو الرقم") },
                    leadingIcon = { Icon(Icons.Filled.Search, null) },
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth(),
                )
            }
            if (all.isNotEmpty()) item {
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    FilterChip(filter == null, { filter = null }, { Text("الكل (${all.size})") })
                    FilterChip(filter == GuardType.ADMIN, { filter = GuardType.ADMIN }, { Text("الإداريون (${all.count { it.type == GuardType.ADMIN }})") })
                    FilterChip(filter == GuardType.SHIFT, { filter = GuardType.SHIFT }, { Text("المناوبون (${all.count { it.type == GuardType.SHIFT }})") })
                }
            }
            items(list, key = { it.id }) { g -> GuardCard(g) { nav.navigate("guard/${g.id}") } }
        }
    }
}

@Composable
private fun GuardCard(g: Guard, onClick: () -> Unit) {
    Card(onClick = onClick, modifier = Modifier.fillMaxWidth().alpha(if (g.active) 1f else 0.55f)) {
        Row(Modifier.padding(12.dp), verticalAlignment = Alignment.CenterVertically) {
            Avatar(g.name)
            Spacer(Modifier.width(12.dp))
            Column(Modifier.weight(1f)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text(g.name, fontWeight = FontWeight.Bold, style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f, fill = false))
                    Spacer(Modifier.width(8.dp))
                    Pill(if (g.type == GuardType.SHIFT) "مناوب" else "إداري", if (g.type == GuardType.SHIFT) Blue else Green)
                }
                Text(g.scheduleLabel(), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                if (!g.active) Text("متوقف عن العمل", style = MaterialTheme.typography.bodySmall, color = Red)
            }
        }
    }
}

/** A big selectable card with a title and one line explaining it. */
@Composable
private fun BigChoice(title: String, explain: String, on: Boolean, modifier: Modifier, onClick: () -> Unit) {
    Surface(
        onClick = onClick,
        shape = RoundedCornerShape(16.dp),
        color = if (on) MaterialTheme.colorScheme.primaryContainer else Color.Transparent,
        border = BorderStroke(if (on) 2.dp else 1.dp, if (on) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.outline),
        modifier = modifier.heightIn(min = 96.dp),
    ) {
        Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
            Text((if (on) "✓ " else "") + title, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold)
            Text(explain, style = MaterialTheme.typography.bodySmall)
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun DaysPicker(mask: Int, onChange: (Int) -> Unit) {
    FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        WEEK_ORDER.forEach { d ->
            FilterChip(mask and dayBit(d) != 0, { onChange(mask xor dayBit(d)) }, { Text(dayName(d)) })
        }
    }
}

@Composable
fun GuardEditScreen(nav: NavController, id: Long) {
    var loaded by remember { mutableStateOf(id == 0L) }
    var original by remember { mutableStateOf<Guard?>(null) }
    var g by remember {
        mutableStateOf(
            Guard(name = "", type = GuardType.SHIFT, workStart = Prefs.adminStart, workEnd = Prefs.adminEnd, shiftStart = 8 * 60),
        )
    }
    var typeChosen by remember { mutableStateOf(id != 0L) }
    var more by remember { mutableStateOf(false) }
    var pick by remember { mutableStateOf<String?>(null) }
    var confirmDelete by remember { mutableStateOf(false) }
    var tried by remember { mutableStateOf(false) }
    LaunchedEffect(id) {
        if (id != 0L) {
            dao().guards().get(id)?.let { found ->
                // Version 1 saved admin guards with no weekdays, meaning every day.
                g = if (found.type == GuardType.ADMIN && found.shiftDays == 0) found.copy(shiftDays = 127) else found
                original = found
                if (found.customHours.not()) g = g.copy(workStart = Prefs.adminStart, workEnd = Prefs.adminEnd)
                more = found.employeeNo.isNotBlank() || found.rank.isNotBlank() || found.phone.isNotBlank() || found.info.isNotBlank() || !found.active
            }
            loaded = true
        }
    }
    val days = Integer.bitCount(g.shiftDays)
    val problem = when {
        g.name.isBlank() -> "اكتب اسم الحارس"
        !typeChosen -> "اختر نوع العمل: إداري أو مناوب"
        days == 0 -> if (g.type == GuardType.SHIFT) "اختر أيام النوبة" else "اختر أيام الدوام"
        else -> null
    }
    val save = save@{
        tried = true
        if (problem != null) return@save
        val clean = g.copy(
            name = g.name.trim(), employeeNo = g.employeeNo.trim(), rank = g.rank.trim(), phone = g.phone.trim(),
            customHours = g.workStart != Prefs.adminStart || g.workEnd != Prefs.adminEnd,
        )
        val before = original
        io {
            val db = dao()
            if (clean.id == 0L) db.guards().insert(clean)
            else {
                db.guards().update(clean)
                // Unrecorded shifts from today on follow the new weekdays and start time.
                if (before != null && (before.type != clean.type || before.shiftDays != clean.shiftDays ||
                        before.shiftStart != clean.shiftStart || before.active != clean.active)
                ) db.shifts().deleteUnrecordedFrom(clean.id, todayEpoch())
            }
        }
        nav.popBackStack()
    }

    AppScaffold(if (id == 0L) "حارس جديد" else "تعديل ${g.name}", nav) { pad ->
        if (loaded) Column(
            Modifier.padding(pad).fillMaxSize().verticalScroll(rememberScrollState()).padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp),
        ) {
            OutlinedTextField(
                g.name, { g = g.copy(name = it) },
                label = { Text("اسم الحارس") },
                singleLine = true,
                isError = tried && g.name.isBlank(),
                modifier = Modifier.fillMaxWidth(),
            )

            Text("نوع العمل", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold)
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                BigChoice(
                    "مناوب", "يعمل بنوبات، عادة نوبتين في الأسبوع، ${Prefs.shiftHours} ساعات لكل نوبة",
                    typeChosen && g.type == GuardType.SHIFT, Modifier.weight(1f),
                ) {
                    typeChosen = true
                    if (g.type != GuardType.SHIFT) g = g.copy(type = GuardType.SHIFT, shiftDays = 0)
                }
                BigChoice(
                    "إداري", "دوام يومي ثابت من ${fmtTime(Prefs.adminStart)} إلى ${fmtTime(Prefs.adminEnd)}",
                    typeChosen && g.type == GuardType.ADMIN, Modifier.weight(1f),
                ) {
                    typeChosen = true
                    if (g.type != GuardType.ADMIN) g = g.copy(type = GuardType.ADMIN, shiftDays = ADMIN_DEFAULT_DAYS)
                }
            }

            if (typeChosen && g.type == GuardType.SHIFT) {
                Text("في أي أيام يناوب؟ (عادة يومان)", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold)
                DaysPicker(g.shiftDays) { g = g.copy(shiftDays = it) }
                PickerField("تبدأ النوبة الساعة", fmtTime(g.shiftStart)) { pick = "ss" }
                val end = g.shiftStart + Prefs.shiftHours * 60
                Text(
                    "وتنتهي الساعة ${fmtTime(end)}" + endSuffix(end, " صباح اليوم التالي") +
                        " (بعد ${Prefs.shiftHours} ساعات)",
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
            if (typeChosen && g.type == GuardType.ADMIN) {
                Text("أيام الدوام", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold)
                DaysPicker(g.shiftDays) { g = g.copy(shiftDays = it) }
                Text("ساعات الدوام", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold)
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    PickerField("من", fmtTime(g.workStart), Modifier.weight(1f)) { pick = "ws" }
                    PickerField("إلى", fmtTime(g.workEnd), Modifier.weight(1f)) { pick = "we" }
                }
            }

            TextButton(onClick = { more = !more }) {
                Text("معلومات إضافية (اختياري)")
                Icon(if (more) Icons.Filled.KeyboardArrowUp else Icons.Filled.KeyboardArrowDown, null)
            }
            if (more) {
                OutlinedTextField(g.employeeNo, { g = g.copy(employeeNo = it) }, label = { Text("الرقم الوظيفي") }, singleLine = true, modifier = Modifier.fillMaxWidth())
                OutlinedTextField(g.rank, { g = g.copy(rank = it) }, label = { Text("الرتبة أو الصفة") }, singleLine = true, modifier = Modifier.fillMaxWidth())
                OutlinedTextField(
                    g.phone, { g = g.copy(phone = it) },
                    label = { Text("رقم الهاتف") },
                    singleLine = true,
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Phone),
                    modifier = Modifier.fillMaxWidth(),
                )
                OutlinedTextField(
                    g.info, { g = g.copy(info = it) },
                    label = { Text("ملاحظات عامة (تاريخ التعيين، العنوان…)") },
                    minLines = 2,
                    modifier = Modifier.fillMaxWidth(),
                )
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text("على رأس العمل")
                        Text("أطفئه إذا ترك العمل، فيبقى ملفه وتقاريره دون أن يظهر في اليوم", style = MaterialTheme.typography.bodySmall)
                    }
                    Switch(g.active, { g = g.copy(active = it) })
                }
            }

            if (tried && problem != null) Text(problem, color = MaterialTheme.colorScheme.error, fontWeight = FontWeight.Bold)
            Button(onClick = { save() }, modifier = Modifier.fillMaxWidth().height(52.dp)) { Text("حفظ") }
            if (id != 0L) TextButton(onClick = { confirmDelete = true }, modifier = Modifier.align(Alignment.CenterHorizontally)) {
                Text("حذف الحارس نهائياً", color = MaterialTheme.colorScheme.error)
            }
        }
    }

    when (pick) {
        "ws" -> TimePickDialog(g.workStart, { pick = null }, title = "يبدأ الدوام الساعة") { g = g.copy(workStart = it) }
        "we" -> TimePickDialog(g.workEnd, { pick = null }, title = "ينتهي الدوام الساعة") { g = g.copy(workEnd = it) }
        "ss" -> TimePickDialog(g.shiftStart, { pick = null }, title = "تبدأ النوبة الساعة") { g = g.copy(shiftStart = it) }
    }
    if (confirmDelete) ConfirmDialog(
        "حذف ${g.name}",
        "سيُحذف ملفه مع كل نوباته وتقييماته وملاحظاته وحضوره، ولا يمكن التراجع.\nإذا ترك العمل فالأفضل إطفاء «على رأس العمل» بدلاً من الحذف.",
        confirm = "حذف نهائياً",
        onDismiss = { confirmDelete = false },
    ) {
        original?.let { o -> io { dao().guards().delete(o) } }
        nav.navigate(Tab.GUARDS.route) { popUpTo(Tab.TODAY.route) }
    }
}
