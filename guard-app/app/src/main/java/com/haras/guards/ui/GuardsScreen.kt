package com.haras.guards.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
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
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Search
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.ExtendedFloatingActionButton
import androidx.compose.material3.FilterChip
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedCard
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.SegmentedButton
import androidx.compose.material3.SegmentedButtonDefaults
import androidx.compose.material3.SingleChoiceSegmentedButtonRow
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
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.navigation.NavController
import com.haras.guards.dao
import com.haras.guards.data.Guard
import com.haras.guards.data.GuardType
import com.haras.guards.data.Prefs
import com.haras.guards.io
import com.haras.guards.util.WEEK_ORDER
import com.haras.guards.util.dayBit
import com.haras.guards.util.dayName
import com.haras.guards.util.fmtTime
import com.haras.guards.util.scheduleLabel

@Composable
fun GuardsScreen(nav: NavController) {
    val guards by remember { dao().guards().observeAll() }.collectAsState(initial = emptyList())
    var query by rememberSaveable { mutableStateOf("") }
    var filter by rememberSaveable { mutableStateOf<GuardType?>(null) }
    val q = query.trim()
    val list = guards.filter {
        (filter == null || it.type == filter) &&
            (q.isEmpty() || it.name.contains(q, ignoreCase = true) || it.employeeNo.contains(q) || it.rank.contains(q))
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
        Column(Modifier.padding(pad).fillMaxSize()) {
            OutlinedTextField(
                query, { query = it },
                placeholder = { Text("بحث بالاسم أو الرقم الوظيفي") },
                leadingIcon = { Icon(Icons.Filled.Search, null) },
                singleLine = true,
                modifier = Modifier.fillMaxWidth().padding(start = 12.dp, end = 12.dp, top = 12.dp),
            )
            Row(Modifier.padding(horizontal = 12.dp), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                FilterChip(filter == null, { filter = null }, { Text("الكل (${guards.size})") })
                GuardType.entries.forEach { t ->
                    FilterChip(filter == t, { filter = t }, { Text("${t.label} (${guards.count { it.type == t }})") })
                }
            }
            LazyColumn(
                Modifier.fillMaxSize(),
                contentPadding = PaddingValues(start = 12.dp, end = 12.dp, bottom = 88.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                if (list.isEmpty()) item {
                    EmptyHint(if (guards.isEmpty()) "لا يوجد حرس بعد.\nاضغط «إضافة حارس» لإنشاء ملف أول حارس." else "لا نتائج")
                }
                items(list, key = { it.id }) { g -> GuardCard(g) { nav.navigate("guard/${g.id}") } }
            }
        }
    }
}

@Composable
fun Avatar(name: String) {
    Box(
        Modifier.size(44.dp).clip(CircleShape).background(MaterialTheme.colorScheme.primaryContainer),
        contentAlignment = Alignment.Center,
    ) {
        Text(
            name.trim().take(1),
            color = MaterialTheme.colorScheme.onPrimaryContainer,
            fontWeight = FontWeight.Bold,
            style = MaterialTheme.typography.titleMedium,
        )
    }
}

@Composable
private fun GuardCard(g: Guard, onClick: () -> Unit) {
    Card(onClick = onClick, modifier = Modifier.fillMaxWidth().alpha(if (g.active) 1f else 0.55f)) {
        Row(Modifier.padding(12.dp), verticalAlignment = Alignment.CenterVertically) {
            Avatar(g.name)
            Spacer(Modifier.width(12.dp))
            Column(Modifier.weight(1f)) {
                Text(g.name, fontWeight = FontWeight.Bold, style = MaterialTheme.typography.titleMedium)
                val sub = listOf(g.rank, g.employeeNo.takeIf { it.isNotBlank() }?.let { "رقم $it" } ?: "")
                    .filter { it.isNotBlank() }.joinToString(" · ")
                if (sub.isNotEmpty()) Text(sub, style = MaterialTheme.typography.bodySmall)
                Text(g.scheduleLabel(), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
            Column(horizontalAlignment = Alignment.End) {
                Pill(g.type.label, if (g.type == GuardType.SHIFT) Blue else Green)
                if (!g.active) {
                    Spacer(Modifier.height(4.dp))
                    Pill("غير فعّال", Gray)
                }
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class, ExperimentalLayoutApi::class)
@Composable
fun GuardEditScreen(nav: NavController, id: Long) {
    var loaded by remember { mutableStateOf(id == 0L) }
    var g by remember { mutableStateOf(Guard(name = "", type = GuardType.ADMIN)) }
    var pickWhich by remember { mutableStateOf<String?>(null) }
    LaunchedEffect(id) {
        if (id != 0L) {
            dao().guards().get(id)?.let { g = it }
            loaded = true
        }
    }
    val canSave = loaded && g.name.isNotBlank()
    val save = {
        if (canSave) {
            val clean = g.copy(name = g.name.trim(), employeeNo = g.employeeNo.trim(), rank = g.rank.trim(), phone = g.phone.trim())
            io { if (clean.id == 0L) dao().guards().insert(clean) else dao().guards().update(clean) }
            nav.popBackStack()
        }
    }

    AppScaffold(
        if (id == 0L) "حارس جديد" else "تعديل ملف الحارس", nav,
        actions = { TextButton(onClick = save, enabled = canSave) { Text("حفظ", color = MaterialTheme.colorScheme.onPrimary) } },
    ) { pad ->
        if (loaded) Column(
            Modifier.padding(pad).fillMaxSize().verticalScroll(rememberScrollState()).padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            OutlinedTextField(g.name, { g = g.copy(name = it) }, label = { Text("الاسم الكامل *") }, singleLine = true, modifier = Modifier.fillMaxWidth())
            OutlinedTextField(g.employeeNo, { g = g.copy(employeeNo = it) }, label = { Text("الرقم الوظيفي") }, singleLine = true, modifier = Modifier.fillMaxWidth())
            OutlinedTextField(g.rank, { g = g.copy(rank = it) }, label = { Text("الرتبة / الصفة") }, singleLine = true, modifier = Modifier.fillMaxWidth())
            OutlinedTextField(
                g.phone, { g = g.copy(phone = it) },
                label = { Text("رقم الهاتف") },
                singleLine = true,
                keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Phone),
                modifier = Modifier.fillMaxWidth(),
            )

            Text("طبيعة العمل", fontWeight = FontWeight.Bold)
            SingleChoiceSegmentedButtonRow(Modifier.fillMaxWidth()) {
                GuardType.entries.forEachIndexed { i, t ->
                    SegmentedButton(
                        selected = g.type == t,
                        onClick = { g = g.copy(type = t) },
                        shape = SegmentedButtonDefaults.itemShape(i, GuardType.entries.size),
                    ) { Text(if (t == GuardType.ADMIN) "إداري (دوام ثابت)" else "مناوب (نوبات)") }
                }
            }

            OutlinedCard(Modifier.fillMaxWidth()) {
                Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    if (g.type == GuardType.ADMIN) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text("ساعات دوام خاصة بهذا الحارس", Modifier.weight(1f))
                            Switch(g.customHours, { g = g.copy(customHours = it) })
                        }
                        if (g.customHours) {
                            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                PickerField("من", fmtTime(g.workStart), Modifier.weight(1f)) { pickWhich = "ws" }
                                PickerField("إلى", fmtTime(g.workEnd), Modifier.weight(1f)) { pickWhich = "we" }
                            }
                        } else {
                            Text(
                                "الدوام الافتراضي ${fmtTime(Prefs.adminStart)} – ${fmtTime(Prefs.adminEnd)} (يتغير من الإعدادات)",
                                style = MaterialTheme.typography.bodySmall,
                            )
                        }
                    } else {
                        PickerField("بداية النوبة (N)", fmtTime(g.shiftStart)) { pickWhich = "ss" }
                        Text(
                            "تنتهي N+${Prefs.shiftHours}: ${fmtTime(g.shiftStart + Prefs.shiftHours * 60)}" +
                                if (g.shiftStart + Prefs.shiftHours * 60 > 1440) " في اليوم التالي" else "",
                            style = MaterialTheme.typography.bodySmall,
                        )
                        val count = Integer.bitCount(g.shiftDays)
                        Text("أيام النوبات في الأسبوع ($count من ${Prefs.shiftsPerWeek})", fontWeight = FontWeight.SemiBold)
                        FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                            WEEK_ORDER.forEach { d ->
                                val on = g.shiftDays and dayBit(d) != 0
                                FilterChip(on, { g = g.copy(shiftDays = g.shiftDays xor dayBit(d)) }, { Text(dayName(d)) })
                            }
                        }
                        if (count != Prefs.shiftsPerWeek) Text(
                            "المعتاد ${Prefs.shiftsPerWeek} نوبة أسبوعياً",
                            color = Amber,
                            style = MaterialTheme.typography.bodySmall,
                        )
                    }
                }
            }

            Row(verticalAlignment = Alignment.CenterVertically) {
                Text("فعّال (على رأس العمل)", Modifier.weight(1f))
                Switch(g.active, { g = g.copy(active = it) })
            }
            OutlinedTextField(
                g.info, { g = g.copy(info = it) },
                label = { Text("معلومات إضافية (تاريخ التعيين، العنوان، ...)") },
                minLines = 3,
                modifier = Modifier.fillMaxWidth(),
            )
            Button(onClick = save, enabled = canSave, modifier = Modifier.fillMaxWidth()) { Text("حفظ") }
        }
    }

    when (pickWhich) {
        "ws" -> TimePickDialog(g.workStart, { pickWhich = null }) { g = g.copy(workStart = it) }
        "we" -> TimePickDialog(g.workEnd, { pickWhich = null }) { g = g.copy(workEnd = it) }
        "ss" -> TimePickDialog(g.shiftStart, { pickWhich = null }) { g = g.copy(shiftStart = it) }
    }
}
