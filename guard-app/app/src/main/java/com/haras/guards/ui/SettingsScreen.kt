package com.haras.guards.ui

import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedCard
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.navigation.NavController
import com.haras.guards.data.Backup
import com.haras.guards.data.Prefs
import com.haras.guards.util.fmtTime
import com.haras.guards.util.todayEpoch
import com.haras.guards.util.fmtDateShort
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

@Composable
fun SettingsScreen(nav: NavController) {
    val ctx = LocalContext.current
    val scope = rememberCoroutineScope()
    val snack = remember { SnackbarHostState() }
    var pick by remember { mutableStateOf<String?>(null) }
    var pendingImport by remember { mutableStateOf<Uri?>(null) }

    val exporter = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/json")) { uri ->
        if (uri != null) scope.launch {
            val ok = runCatching {
                withContext(Dispatchers.IO) {
                    val json = Backup.export()
                    ctx.contentResolver.openOutputStream(uri)!!.use { it.write(json.toByteArray(Charsets.UTF_8)) }
                }
            }.isSuccess
            snack.showSnackbar(if (ok) "حُفظت النسخة الاحتياطية" else "تعذّر حفظ النسخة الاحتياطية")
        }
    }
    val importer = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        pendingImport = uri
    }

    AppScaffold("الإعدادات", nav, snackbar = snack) { pad ->
        Column(
            Modifier.padding(pad).fillMaxSize().verticalScroll(rememberScrollState()).padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            OutlinedTextField(
                Prefs.orgName, { Prefs.orgName = it; Prefs.save() },
                label = { Text("اسم الجهة / الموقع (يظهر في التقارير)") },
                singleLine = true, modifier = Modifier.fillMaxWidth(),
            )
            OutlinedTextField(
                Prefs.managerName, { Prefs.managerName = it; Prefs.save() },
                label = { Text("اسم المسؤول (للتوقيع)") },
                singleLine = true, modifier = Modifier.fillMaxWidth(),
            )

            OutlinedCard(Modifier.fillMaxWidth()) {
                Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Text("دوام الحرس الإداريين", fontWeight = FontWeight.Bold)
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        PickerField("من", fmtTime(Prefs.adminStart), Modifier.weight(1f)) { pick = "as" }
                        PickerField("إلى", fmtTime(Prefs.adminEnd), Modifier.weight(1f)) { pick = "ae" }
                    }
                    Stepper("سماح التأخير (دقيقة)", Prefs.graceMin, 0..120) { Prefs.graceMin = it; Prefs.save() }
                    Text(
                        "يُطبّق على كل حارس إداري ليست له ساعات خاصة في ملفه.",
                        style = MaterialTheme.typography.bodySmall,
                    )
                }
            }

            OutlinedCard(Modifier.fillMaxWidth()) {
                Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Text("نوبات المناوبين", fontWeight = FontWeight.Bold)
                    Stepper("مدة النوبة بالساعات (N+…)", Prefs.shiftHours, 1..24) { Prefs.shiftHours = it; Prefs.save() }
                    Stepper("عدد النوبات في الأسبوع", Prefs.shiftsPerWeek, 1..7) { Prefs.shiftsPerWeek = it; Prefs.save() }
                    Text(
                        "المدة تُطبّق على النوبات التي تولَّد أو تضاف من الآن. وقت البداية N يُحدد في ملف كل مناوب.",
                        style = MaterialTheme.typography.bodySmall,
                    )
                }
            }

            OutlinedCard(Modifier.fillMaxWidth()) {
                Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Text("النسخ الاحتياطي", fontWeight = FontWeight.Bold)
                    Text(
                        "البيانات محفوظة على هذا الهاتف فقط. احفظ نسخة احتياطية دورياً، وانقلها قبل تغيير الهاتف أو إعادة تثبيت التطبيق.",
                        style = MaterialTheme.typography.bodySmall,
                    )
                    Button(
                        onClick = { exporter.launch("guards-backup-${fmtDateShort(todayEpoch()).replace('/', '-')}.json") },
                        modifier = Modifier.fillMaxWidth(),
                    ) { Text("حفظ نسخة احتياطية") }
                    OutlinedButton(
                        onClick = { importer.launch(arrayOf("application/json", "application/octet-stream", "text/plain", "*/*")) },
                        modifier = Modifier.fillMaxWidth(),
                    ) { Text("استرجاع من نسخة احتياطية") }
                }
            }
            Text("تطبيق الحرس · الإصدار 1.0", style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
    }

    when (pick) {
        "as" -> TimePickDialog(Prefs.adminStart, { pick = null }) { Prefs.adminStart = it; Prefs.save() }
        "ae" -> TimePickDialog(Prefs.adminEnd, { pick = null }) { Prefs.adminEnd = it; Prefs.save() }
    }
    pendingImport?.let { uri ->
        ConfirmDialog(
            "استرجاع النسخة الاحتياطية",
            "ستُستبدل كل البيانات الحالية في التطبيق ببيانات الملف المختار. هل تريد المتابعة؟",
            confirm = "استرجاع",
            onDismiss = { pendingImport = null },
        ) {
            scope.launch {
                val result = runCatching {
                    withContext(Dispatchers.IO) {
                        val text = ctx.contentResolver.openInputStream(uri)!!.use { it.readBytes().toString(Charsets.UTF_8) }
                        Backup.import(text)
                    }
                }
                snack.showSnackbar(
                    if (result.isSuccess) "تم استرجاع البيانات"
                    else "تعذّر الاسترجاع: ${result.exceptionOrNull()?.message ?: "ملف غير صالح"}",
                )
            }
        }
    }
}
