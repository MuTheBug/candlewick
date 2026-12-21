package com.haras.guards.report

import android.content.Context
import android.content.Intent
import androidx.core.content.FileProvider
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
import com.haras.guards.util.firstDay
import com.haras.guards.util.fmtDate
import com.haras.guards.util.fmtDateShort
import com.haras.guards.util.fmtHours
import com.haras.guards.util.fmtRange
import com.haras.guards.util.fmtTime
import com.haras.guards.util.ensureShifts
import com.haras.guards.util.lastDay
import com.haras.guards.util.monthTitle
import com.haras.guards.util.scheduleLabel
import com.haras.guards.util.todayEpoch
import java.io.File
import java.time.YearMonth
import java.util.Locale
import kotlin.math.roundToInt

/** One guard's records for one month. */
class GuardMonth(
    val g: Guard,
    allShifts: List<Shift>,
    val attendance: List<Attendance>,
    val ratings: List<Rating>,
    val notes: List<Note>,
) {
    /** Cancelled shifts (no shift that day after all) are left out of every count. */
    val shifts = allShifts.filter { it.status != ShiftStatus.CANCELLED }
    val hasData get() = shifts.isNotEmpty() || attendance.isNotEmpty() || ratings.isNotEmpty() || notes.isNotEmpty()
    fun shifts(s: ShiftStatus) = shifts.count { it.status == s }
    fun att(vararg s: AttStatus) = attendance.count { it.status in s }
    fun notes(k: NoteKind) = notes.count { it.kind == k }
    val hours: Double get() = shifts.filter { it.status == ShiftStatus.DONE }.sumOf { it.durationMin } / 60.0
    val avg: Int? get() = if (ratings.isEmpty()) null else ratings.map { it.percent() }.average().roundToInt()
    fun criterionAvg(i: Int): Double? = if (ratings.isEmpty()) null else ratings.map { it.scores()[i] }.average()

    /** Total minutes late, counted from the start of the working day. */
    val lateMinutes: Int
        get() = attendance.sumOf { a -> a.arriveMin?.let { (it - g.startMin()).coerceAtLeast(0) } ?: 0 }
}

class MonthReport(val ym: YearMonth, val rows: List<GuardMonth>, val html: String, val csv: String) {
    val fileBase get() = String.format(Locale.US, "guards-report-%d-%02d", ym.year, ym.monthValue)
}

object Reports {

    suspend fun build(ym: YearMonth, guardId: Long?): MonthReport {
        val db = dao()
        val from = ym.firstDay()
        val to = ym.lastDay()
        // Only days up to today count: later shifts have not happened yet.
        val until = minOf(to, todayEpoch())
        ensureShifts(from, until)
        val shifts = db.shifts().range(from, until).groupBy { it.guardId }
        val atts = db.attendance().range(from, to).groupBy { it.guardId }
        val ratings = db.ratings().range(from, to).groupBy { it.guardId }
        val notes = db.notes().range(from, to).groupBy { it.guardId }
        val rows = db.guards().all()
            .filter { guardId == null || it.id == guardId }
            .map { g ->
                GuardMonth(g, shifts[g.id].orEmpty(), atts[g.id].orEmpty(), ratings[g.id].orEmpty(), notes[g.id].orEmpty())
            }
            .filter { guardId != null || it.g.active || it.hasData }
            .sortedWith(compareBy({ it.g.type }, { it.g.name }))
        return MonthReport(ym, rows, html(ym, rows, guardId != null), csv(ym, rows))
    }

    private fun esc(s: String) = s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
        .replace("\"", "&quot;").replace("\n", "<br>")

    private fun pct(p: Int?) = p?.let { "$it%" } ?: "—"
    private fun scoreClass(p: Int?) = when {
        p == null -> ""
        p >= 80 -> "good"
        p >= 60 -> "mid"
        else -> "bad"
    }

    private fun html(ym: YearMonth, rows: List<GuardMonth>, single: Boolean): String {
        val shiftRows = rows.filter { it.g.type == GuardType.SHIFT }
        val adminRows = rows.filter { it.g.type == GuardType.ADMIN }
        val sb = StringBuilder()
        sb.append(
            """<!DOCTYPE html><html lang="ar" dir="rtl"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<style>
@page { size: A4; margin: 12mm; }
* { box-sizing: border-box; }
body { font-family: sans-serif; color: #1b1f24; font-size: 12px; margin: 0; padding: 10px;
  -webkit-print-color-adjust: exact; print-color-adjust: exact; }
h1 { font-size: 18px; margin: 0 0 4px; color: #1F3A5F; }
h2 { font-size: 14px; margin: 16px 0 6px; padding-bottom: 3px; border-bottom: 2px solid #1F3A5F; color: #1F3A5F; }
h3 { font-size: 13px; margin: 10px 0 4px; }
.meta { color: #555; margin-bottom: 8px; line-height: 1.6; }
table { width: 100%; border-collapse: collapse; margin: 4px 0 8px; page-break-inside: auto; }
tr { page-break-inside: avoid; }
th, td { border: 1px solid #c5ccd6; padding: 4px 5px; text-align: right; vertical-align: top; }
th { background: #e6edf5; }
td.n, th.n { text-align: center; white-space: nowrap; }
.kv td:first-child { background: #f3f5f8; width: 28%; font-weight: bold; }
.good { color: #1b7f4b; font-weight: bold; } .mid { color: #b26a00; font-weight: bold; } .bad { color: #b3261e; font-weight: bold; }
.guard { page-break-before: always; }
.sign { display: flex; justify-content: space-between; margin-top: 28px; }
.sign div { width: 45%; border-top: 1px solid #888; padding-top: 4px; text-align: center; color: #444; }
.empty { color: #777; }
</style></head><body>
"""
        )
        sb.append("<h1>تقرير عمل الحرس — ${monthTitle(ym)}</h1><div class=\"meta\">")
        if (Prefs.orgName.isNotBlank()) sb.append("الجهة: ${esc(Prefs.orgName)}<br>")
        sb.append("الفترة: ${fmtDateShort(ym.firstDay())} – ${fmtDateShort(ym.lastDay())}")
        sb.append(" · تاريخ الإصدار: ${fmtDateShort(todayEpoch())}</div>")

        if (rows.isEmpty()) sb.append("<p class=\"empty\">لا توجد بيانات لهذا الشهر.</p>")

        if (shiftRows.isNotEmpty()) {
            sb.append("<h2>ملخص الحرس المناوبين</h2><table><tr><th class=n>#</th><th>الاسم</th><th class=n>النوبات</th>")
            sb.append("<th class=n>حضر</th><th class=n>غاب</th><th class=n>إجازة</th><th class=n>لم تُسجّل</th><th class=n>الساعات</th>")
            sb.append("<th class=n>التقييم</th><th>التقدير</th><th class=n>ملاحظات +/−</th></tr>")
            shiftRows.forEachIndexed { i, r ->
                sb.append("<tr><td class=n>${i + 1}</td><td>${esc(r.g.name)}</td><td class=n>${r.shifts.size}</td>")
                sb.append("<td class=n>${r.shifts(ShiftStatus.DONE)}</td><td class=n>${r.shifts(ShiftStatus.ABSENT)}</td>")
                sb.append("<td class=n>${r.shifts(ShiftStatus.LEAVE)}</td><td class=n>${r.shifts(ShiftStatus.SCHEDULED)}</td>")
                sb.append("<td class=n>${fmtHours(r.hours)}</td><td class=\"n ${scoreClass(r.avg)}\">${pct(r.avg)}</td>")
                sb.append("<td>${r.avg?.let { grade(it) } ?: "—"}</td>")
                sb.append("<td class=n>${r.notes(NoteKind.POSITIVE)} / ${r.notes(NoteKind.NEGATIVE) + r.notes(NoteKind.VIOLATION)}</td></tr>")
            }
            sb.append("</table>")
        }
        if (adminRows.isNotEmpty()) {
            sb.append("<h2>ملخص الحرس الإداريين</h2><table><tr><th class=n>#</th><th>الاسم</th><th>الدوام</th>")
            sb.append("<th class=n>أيام الحضور</th><th class=n>منها تأخير</th><th class=n>دقائق التأخير</th><th class=n>غياب</th>")
            sb.append("<th class=n>إجازة</th><th class=n>مرضية</th><th class=n>ملاحظات +/−</th></tr>")
            adminRows.forEachIndexed { i, r ->
                sb.append("<tr><td class=n>${i + 1}</td><td>${esc(r.g.name)}</td>")
                sb.append("<td class=n>${fmtTime(r.g.startMin())} – ${fmtTime(r.g.endMin())}</td>")
                sb.append("<td class=n>${r.att(AttStatus.PRESENT, AttStatus.LATE)}</td><td class=n>${r.att(AttStatus.LATE)}</td>")
                sb.append("<td class=n>${r.lateMinutes}</td><td class=n>${r.att(AttStatus.ABSENT)}</td>")
                sb.append("<td class=n>${r.att(AttStatus.LEAVE)}</td><td class=n>${r.att(AttStatus.SICK)}</td>")
                sb.append("<td class=n>${r.notes(NoteKind.POSITIVE)} / ${r.notes(NoteKind.NEGATIVE) + r.notes(NoteKind.VIOLATION)}</td></tr>")
            }
            sb.append("</table>")
        }
        if (!single && rows.isNotEmpty()) signatures(sb)

        rows.forEachIndexed { i, r ->
            sb.append(if (single && i == 0) "<div>" else "<div class=\"guard\">")
            guardSection(sb, r)
            if (single) signatures(sb, withGuard = true)
            sb.append("</div>")
        }
        sb.append("</body></html>")
        return sb.toString()
    }

    private fun signatures(sb: StringBuilder, withGuard: Boolean = false) {
        val manager = Prefs.managerName.ifBlank { "................" }
        sb.append("<div class=\"sign\"><div>")
        sb.append(if (withGuard) "توقيع الحارس" else "المنظِّم")
        sb.append("</div><div>المسؤول: ${esc(manager)}</div></div>")
    }

    private fun guardSection(sb: StringBuilder, r: GuardMonth) {
        val g = r.g
        sb.append("<h2>${esc(g.name)}</h2><table class=\"kv\">")
        fun kv(k: String, v: String) {
            if (v.isNotBlank()) sb.append("<tr><td>$k</td><td>${esc(v)}</td></tr>")
        }
        kv("الرقم الوظيفي", g.employeeNo)
        kv("الرتبة / الصفة", g.rank)
        kv("طبيعة العمل", g.type.label)
        kv("الدوام", g.scheduleLabel())
        kv("الهاتف", g.phone)
        if (!g.active) kv("الحالة", "غير فعّال")
        sb.append("</table>")

        if (g.type == GuardType.SHIFT) {
            sb.append("<h3>النوبات (${r.shifts.size}) · حضر ${r.shifts(ShiftStatus.DONE)} · ساعات العمل ${fmtHours(r.hours)}</h3>")
            if (r.shifts.isEmpty()) sb.append("<p class=empty>لا نوبات</p>") else {
                sb.append("<table><tr><th>التاريخ</th><th>الوقت</th><th class=n>الحالة</th><th class=n>التقييم</th><th>ملاحظة</th></tr>")
                r.shifts.forEach { s ->
                    val rt = r.ratings.find { it.date == s.date }?.percent()
                    sb.append("<tr><td>${fmtDate(s.date)}</td><td>${fmtRange(s.startMin, s.durationMin)}</td>")
                    sb.append("<td class=n>${s.status.label}</td><td class=\"n ${scoreClass(rt)}\">${pct(rt)}</td><td>${esc(s.note)}</td></tr>")
                }
                sb.append("</table>")
            }
            sb.append("<h3>التقييم اليومي: ${pct(r.avg)}${r.avg?.let { " — " + grade(it) } ?: ""} (${r.ratings.size} يوم)</h3>")
            if (r.ratings.isNotEmpty()) {
                sb.append("<table><tr><th>البند</th><th class=n>المعدل من 5</th></tr>")
                CRITERIA.forEachIndexed { i, c ->
                    sb.append("<tr><td>$c</td><td class=n>${String.format(Locale.US, "%.1f", r.criterionAvg(i) ?: 0.0)}</td></tr>")
                }
                sb.append("</table>")
                val comments = r.ratings.filter { it.comment.isNotBlank() }
                if (comments.isNotEmpty()) {
                    sb.append("<table><tr><th>التاريخ</th><th>ملاحظة المقيّم</th></tr>")
                    comments.forEach { sb.append("<tr><td>${fmtDate(it.date)}</td><td>${esc(it.comment)}</td></tr>") }
                    sb.append("</table>")
                }
            }
        } else {
            sb.append("<h3>الحضور: ${r.att(AttStatus.PRESENT, AttStatus.LATE)} يوم · تأخير ${r.att(AttStatus.LATE)} · غياب ${r.att(AttStatus.ABSENT)}</h3>")
            val notable = r.attendance.filter { it.status != AttStatus.PRESENT || it.note.isNotBlank() || it.arriveMin != null }
            if (notable.isEmpty()) sb.append("<p class=empty>لا غياب ولا تأخير مسجل</p>") else {
                sb.append("<table><tr><th>التاريخ</th><th class=n>الحالة</th><th class=n>الحضور</th><th class=n>الانصراف</th><th>ملاحظة</th></tr>")
                notable.forEach { a ->
                    sb.append("<tr><td>${fmtDate(a.date)}</td><td class=n>${a.status.label}</td>")
                    sb.append("<td class=n>${a.arriveMin?.let { fmtTime(it) } ?: ""}</td><td class=n>${a.leaveMin?.let { fmtTime(it) } ?: ""}</td>")
                    sb.append("<td>${esc(a.note)}</td></tr>")
                }
                sb.append("</table>")
            }
        }

        sb.append("<h3>الملاحظات (${r.notes.size})</h3>")
        if (r.notes.isEmpty()) sb.append("<p class=empty>لا ملاحظات</p>") else {
            sb.append("<table><tr><th style=\"width:24%\">التاريخ</th><th class=n>النوع</th><th>الملاحظة</th></tr>")
            r.notes.forEach { n ->
                sb.append("<tr><td>${fmtDate(n.date)}</td><td class=n>${n.kind.label}</td><td>${esc(n.text)}</td></tr>")
            }
            sb.append("</table>")
        }
    }

    private fun csv(ym: YearMonth, rows: List<GuardMonth>): String {
        val sb = StringBuilder()
        fun line(vararg v: Any?) {
            sb.append(v.joinToString(",") { x ->
                val s = x?.toString() ?: ""
                if (s.any { it == ',' || it == '"' || it == '\n' || it == '\r' }) "\"" + s.replace("\"", "\"\"") + "\"" else s
            }).append("\r\n")
        }
        line("تقرير عمل الحرس", monthTitle(ym), Prefs.orgName)
        line()
        line(
            "الاسم", "الرقم الوظيفي", "الرتبة", "النوع",
            "النوبات", "حضر", "غاب", "إجازة", "ساعات العمل", "معدل التقييم %", "التقدير",
            "أيام الحضور", "تأخير", "دقائق التأخير", "أيام الغياب", "أيام الإجازة", "مرضية",
            "ملاحظات إيجابية", "ملاحظات سلبية", "مخالفات",
        )
        rows.forEach { r ->
            val shift = r.g.type == GuardType.SHIFT
            line(
                r.g.name, r.g.employeeNo, r.g.rank, r.g.type.label,
                if (shift) r.shifts.size else "", if (shift) r.shifts(ShiftStatus.DONE) else "",
                if (shift) r.shifts(ShiftStatus.ABSENT) else "", if (shift) r.shifts(ShiftStatus.LEAVE) else "",
                if (shift) fmtHours(r.hours) else "", r.avg ?: "", r.avg?.let { grade(it) } ?: "",
                if (!shift) r.att(AttStatus.PRESENT, AttStatus.LATE) else "", if (!shift) r.att(AttStatus.LATE) else "",
                if (!shift) r.lateMinutes else "", if (!shift) r.att(AttStatus.ABSENT) else "",
                if (!shift) r.att(AttStatus.LEAVE) else "", if (!shift) r.att(AttStatus.SICK) else "",
                r.notes(NoteKind.POSITIVE), r.notes(NoteKind.NEGATIVE), r.notes(NoteKind.VIOLATION),
            )
        }
        val ratings = rows.flatMap { r -> r.ratings.map { r.g to it } }
        if (ratings.isNotEmpty()) {
            line()
            line("التقييمات اليومية")
            line("الاسم", "التاريخ", *CRITERIA.toTypedArray(), "النتيجة %", "التقدير", "ملاحظة")
            ratings.sortedBy { it.second.date }.forEach { (g, rt) ->
                line(g.name, fmtDateShort(rt.date), *rt.scores().toTypedArray(), rt.percent(), grade(rt.percent()), rt.comment)
            }
        }
        val notes = rows.flatMap { r -> r.notes.map { r.g to it } }
        if (notes.isNotEmpty()) {
            line()
            line("الملاحظات")
            line("الاسم", "التاريخ", "النوع", "الملاحظة")
            notes.sortedBy { it.second.date }.forEach { (g, n) -> line(g.name, fmtDateShort(n.date), n.kind.label, n.text) }
        }
        return sb.toString()
    }
}

/** Writes [content] to the cache and opens the share sheet. */
fun shareText(ctx: Context, fileName: String, content: String, mime: String, bom: Boolean = false) {
    val dir = File(ctx.cacheDir, "reports").apply { mkdirs() }
    val file = File(dir, fileName)
    // A byte-order mark lets Excel read the Arabic text in a CSV as UTF-8.
    file.writeText((if (bom) "\uFEFF" else "") + content, Charsets.UTF_8)
    val uri = FileProvider.getUriForFile(ctx, ctx.packageName + ".fileprovider", file)
    val send = Intent(Intent.ACTION_SEND)
        .setType(mime)
        .putExtra(Intent.EXTRA_STREAM, uri)
        .putExtra(Intent.EXTRA_SUBJECT, fileName)
        .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
    ctx.startActivity(Intent.createChooser(send, "مشاركة التقرير"))
}

private var printing: android.webkit.WebView? = null

/** Opens Android's print screen for [html], where it can be saved as PDF or sent to a printer. */
fun printHtml(ctx: Context, html: String, name: String) {
    val web = android.webkit.WebView(ctx)
    printing = web // keep it alive until the page has loaded
    web.webViewClient = object : android.webkit.WebViewClient() {
        private var sent = false
        override fun onPageFinished(view: android.webkit.WebView, url: String?) {
            if (sent) return
            sent = true
            val pm = ctx.getSystemService(Context.PRINT_SERVICE) as android.print.PrintManager
            pm.print(
                name,
                view.createPrintDocumentAdapter(name),
                android.print.PrintAttributes.Builder().setMediaSize(android.print.PrintAttributes.MediaSize.ISO_A4).build(),
            )
        }
    }
    web.loadDataWithBaseURL(null, html, "text/html", "utf-8", null)
}
