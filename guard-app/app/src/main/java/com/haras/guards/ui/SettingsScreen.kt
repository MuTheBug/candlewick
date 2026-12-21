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

    AppScaffold("الإعدادات", nav, Tab.SETTINGS, snackbar = snack) { pad ->
        Column(
            Modifier.padding(pad).fillMaxSize().verticalScroll(rememberScrollState()).padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            OutlinedCard(Modifier.fillMaxWidth()) {
                Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    Text("طريقة الاستخدام", fontWeight = FontWeight.Bold)
                    listOf(
                        "«الحرس»: أضف كل حارس مرة واحدة، واختر إداري أو مناوب وأيام عمله.",
                        "«اليوم»: يظهر فيه من عليه دوام أو نوبة. اضغط «حضر» أو «غاب» أو «إجازة»، ثم قيّم المناوب بضغطة.",
                        "للتأخير أو الملاحظات أو تغيير ساعة النوبة استعمل الزر ⋮ في بطاقة الحارس.",
                        "«التقارير»: تقرير كل شهر جاهز للحفظ PDF أو الإرسال Excel.",
                    ).forEach { Text("• $it", style = MaterialTheme.typography.bodyMedium) }
                }
            }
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
                    Text("الدوام المعتاد للإداريين", fontWeight = FontWeight.Bold)
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        PickerField("من", fmtTime(Prefs.adminStart), Modifier.weight(1f)) { pick = "as" }
                        PickerField("إلى", fmtTime(Prefs.adminEnd), Modifier.weight(1f)) { pick = "ae" }
                    }
                    Stepper("دقائق السماح قبل اعتباره متأخراً", Prefs.graceMin, 0..120) { Prefs.graceMin = it; Prefs.save() }
                    Text(
                        "يُقترح عند إضافة حارس إداري جديد، ويمكن تغييره في ملف كل حارس.",
                        style = MaterialTheme.typography.bodySmall,
                    )
                }
            }

            OutlinedCard(Modifier.fillMaxWidth()) {
                Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Text("نوبة المناوبين", fontWeight = FontWeight.Bold)
                    Stepper("مدة النوبة (ساعات)", Prefs.shiftHours, 1..24) { Prefs.shiftHours = it; Prefs.save() }
                    Text(
                        "تُطبّق المدة على النوبات القادمة. ساعة البداية وأيام النوبة تُحدد في ملف كل مناوب.",
                        style = MaterialTheme.typography.bodySmall,
                    )
                }
            }

            OutlinedCard(Modifier.fillMaxWidth()) {
                Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Text("النسخ الاحتياطي", fontWeight = FontWeight.Bold)
                    Text(
                        "البيانات محفوظة على هذا الهاتف فقط. احفظ نسخة احتياطية كل أسبوع (في Drive أو أرسلها لنفسك)، فإذا ضاع الهاتف أو تغيّر تسترجع منها كل شيء.",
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
            Text("تطبيق الحرس · الإصدار 1.1", style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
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
