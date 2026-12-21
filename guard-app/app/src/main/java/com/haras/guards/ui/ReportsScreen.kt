package com.haras.guards.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Share
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.navigation.NavController
import com.haras.guards.data.AttStatus
import com.haras.guards.data.GuardType
import com.haras.guards.data.NoteKind
import com.haras.guards.data.ShiftStatus
import com.haras.guards.data.grade
import com.haras.guards.report.GuardMonth
import com.haras.guards.report.MonthReport
import com.haras.guards.report.Reports
import com.haras.guards.report.printHtml
import com.haras.guards.report.shareText
import com.haras.guards.util.monthTitle
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.time.YearMonth

@Composable
fun ReportsScreen(nav: NavController) {
    var ym by rememberSaveable { mutableStateOf(YearMonth.now()) }
    var report by remember { mutableStateOf<MonthReport?>(null) }
    val ctx = LocalContext.current
    val scope = rememberCoroutineScope()
    LaunchedEffect(ym) {
        report = null
        report = withContext(Dispatchers.IO) { Reports.build(ym, null) }
    }

    AppScaffold("التقارير", nav, Tab.REPORTS) { pad ->
        LazyColumn(
            Modifier.padding(pad).fillMaxSize(),
            contentPadding = PaddingValues(12.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            item { MonthNavigator(ym) { ym = it } }
            val r = report
            if (r == null) {
                item { Box(Modifier.fillMaxWidth().padding(32.dp), contentAlignment = Alignment.Center) { CircularProgressIndicator() } }
                return@LazyColumn
            }
            item {
                Text(
                    "تقرير ${monthTitle(ym)} لجميع الحرس جاهز:",
                    style = MaterialTheme.typography.titleMedium,
                    fontWeight = FontWeight.Bold,
                )
            }
            item {
                Button(onClick = { printHtml(ctx, r.html, r.fileBase) }, modifier = Modifier.fillMaxWidth().height(52.dp)) {
                    Text("حفظ PDF أو طباعة")
                }
            }
            item {
                OutlinedButton(
                    onClick = { shareText(ctx, r.fileBase + ".csv", r.csv, "text/csv", bom = true) },
                    modifier = Modifier.fillMaxWidth().height(52.dp),
                ) {
                    Icon(Icons.Filled.Share, null)
                    Spacer(Modifier.width(8.dp))
                    Text("إرسال كملف Excel")
                }
            }
            item {
                Text(
                    "ملخص كل حارس (اضغط على الاسم لتقريره وحده)",
                    Modifier.padding(top = 8.dp),
                    style = MaterialTheme.typography.titleMedium,
                    fontWeight = FontWeight.Bold,
                )
            }
            if (r.rows.isEmpty()) item { EmptyHint("لا يوجد حرس في هذا الشهر.") }
            items(r.rows, key = { it.g.id }) { row ->
                GuardSummary(row) {
                    scope.launch {
                        val one = withContext(Dispatchers.IO) { Reports.build(ym, row.g.id) }
                        printHtml(ctx, one.html, one.fileBase + "-" + row.g.id)
                    }
                }
            }
        }
    }
}

@Composable
private fun GuardSummary(r: GuardMonth, onClick: () -> Unit) {
    val line = if (r.g.type == GuardType.SHIFT) {
        "حضر ${r.shifts(ShiftStatus.DONE)} من ${r.shifts.size} نوبة · غاب ${r.shifts(ShiftStatus.ABSENT)}" +
            (r.avg?.let { " · ${grade(it)} ($it%)" } ?: "")
    } else {
        "حضر ${r.att(AttStatus.PRESENT, AttStatus.LATE)} يوماً · تأخر ${r.att(AttStatus.LATE)} · غاب ${r.att(AttStatus.ABSENT)}"
    }
    val noteLine = if (r.notes.isEmpty()) null
    else "ملاحظات: ${r.notes.size} (إيجابية ${r.notes(NoteKind.POSITIVE)}، سلبية ${r.notes(NoteKind.NEGATIVE) + r.notes(NoteKind.VIOLATION)})"
    Card(onClick = onClick, modifier = Modifier.fillMaxWidth()) {
        Row(Modifier.padding(12.dp), verticalAlignment = Alignment.CenterVertically) {
            Avatar(r.g.name)
            Spacer(Modifier.width(12.dp))
            Column(Modifier.weight(1f)) {
                Text(r.g.name, fontWeight = FontWeight.Bold)
                Text(line, style = MaterialTheme.typography.bodySmall)
                if (noteLine != null) Text(noteLine, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
            Pill(if (r.g.type == GuardType.SHIFT) "مناوب" else "إداري", if (r.g.type == GuardType.SHIFT) Blue else Green)
        }
    }
}
