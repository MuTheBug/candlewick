package com.haras.guards.ui

import android.content.Context
import android.print.PrintAttributes
import android.print.PrintManager
import android.webkit.WebView
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.Button
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.navigation.NavController
import com.haras.guards.dao
import com.haras.guards.report.MonthReport
import com.haras.guards.report.Reports
import com.haras.guards.report.shareText
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.time.YearMonth

@Composable
fun ReportsScreen(nav: NavController) {
    val guards by remember { dao().guards().observeAll() }.collectAsState(initial = emptyList())
    var ym by rememberSaveable { mutableStateOf(YearMonth.now()) }
    var guardId by rememberSaveable { mutableStateOf<Long?>(null) }
    var report by remember { mutableStateOf<MonthReport?>(null) }
    var busy by remember { mutableStateOf(false) }
    var webView by remember { mutableStateOf<WebView?>(null) }
    val ctx = LocalContext.current
    val scope = rememberCoroutineScope()

    LaunchedEffect(ym, guardId) { report = null }

    AppScaffold("التقارير الشهرية", nav, Tab.REPORTS) { pad ->
        Column(Modifier.padding(pad).fillMaxSize()) {
            Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                MonthNavigator(ym) { ym = it }
                GuardPicker(guards, guardId, label = "التقرير لـ", allLabel = "جميع الحرس") { guardId = it }
                Button(
                    onClick = {
                        scope.launch {
                            busy = true
                            report = withContext(Dispatchers.IO) { Reports.build(ym, guardId) }
                            busy = false
                        }
                    },
                    enabled = !busy,
                    modifier = Modifier.fillMaxWidth(),
                ) { Text(if (busy) "جارٍ الإنشاء…" else "إنشاء التقرير") }
                val r = report
                if (r != null) Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    OutlinedButton(onClick = { webView?.let { print(ctx, it, r) } }, Modifier.weight(1f)) { Text("PDF / طباعة") }
                    OutlinedButton(
                        onClick = { shareText(ctx, r.fileBase + ".csv", r.csv, "text/csv", bom = true) },
                        Modifier.weight(1f),
                    ) { Text("Excel") }
                    OutlinedButton(
                        onClick = { shareText(ctx, r.fileBase + ".html", r.html, "text/html") },
                        Modifier.weight(1f),
                    ) { Text("مشاركة") }
                }
            }
            HorizontalDivider()
            val r = report
            if (r == null) {
                EmptyHint(
                    "اختر الشهر ثم اضغط «إنشاء التقرير».\n" +
                        "يُحفظ التقرير PDF من زر الطباعة، أو يُشارك كملف Excel.",
                )
            } else {
                AndroidView(
                    factory = { c ->
                        WebView(c).apply {
                            settings.builtInZoomControls = true
                            settings.displayZoomControls = false
                            webView = this
                        }
                    },
                    update = { w ->
                        if (w.tag != r.html) {
                            w.tag = r.html
                            w.loadDataWithBaseURL(null, r.html, "text/html", "utf-8", null)
                        }
                    },
                    modifier = Modifier.fillMaxSize(),
                )
            }
        }
    }
}

private fun print(ctx: Context, webView: WebView, r: MonthReport) {
    val pm = ctx.getSystemService(Context.PRINT_SERVICE) as PrintManager
    pm.print(
        r.fileBase,
        webView.createPrintDocumentAdapter(r.fileBase),
        PrintAttributes.Builder().setMediaSize(PrintAttributes.MediaSize.ISO_A4).build(),
    )
}
