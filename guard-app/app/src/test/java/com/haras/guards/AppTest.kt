package com.haras.guards

import android.graphics.Bitmap
import android.graphics.Canvas
import android.view.View
import androidx.activity.ComponentActivity
import androidx.compose.ui.test.junit4.AndroidComposeTestRule
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.ComposeTimeoutException
import androidx.compose.ui.test.onAllNodesWithContentDescription
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.onFirst
import androidx.compose.ui.semantics.SemanticsActions
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performSemanticsAction
import com.haras.guards.data.AttStatus
import com.haras.guards.data.Attendance
import com.haras.guards.data.Backup
import com.haras.guards.data.Guard
import com.haras.guards.data.GuardType
import com.haras.guards.data.Note
import com.haras.guards.data.NoteKind
import com.haras.guards.data.Rating
import com.haras.guards.data.ShiftStatus
import com.haras.guards.report.Reports
import com.haras.guards.ui.AppNav
import com.haras.guards.ui.GuardTheme
import com.haras.guards.util.dayBit
import com.haras.guards.util.firstDay
import com.haras.guards.util.generateMonth
import com.haras.guards.util.lastDay
import com.haras.guards.util.todayEpoch
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import java.io.File
import java.time.DayOfWeek
import java.time.YearMonth

@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [34], qualifiers = "w400dp-h860dp-xhdpi")
class AppTest {
    @get:Rule val compose = createAndroidComposeRule<ComponentActivity>()

    private val ym = YearMonth.now()
    private val today = todayEpoch()

    @Test
    fun generatesTwoWeeklyShiftsAndReportsTheMonth() = runBlocking {
        seed(ym, today)
        val shifts = dao().shifts().range(ym.firstDay(), ym.lastDay())
        // Every shift guard works on two weekdays, so 7-10 shifts each in any month.
        shifts.groupBy { it.guardId }.values.forEach { assertTrue(it.size in 7..10) }
        assertEquals(3, shifts.map { it.guardId }.distinct().size)
        assertEquals("running generation again adds nothing", 0, generateMonth(ym))

        val report = Reports.build(ym, null)
        assertEquals(5, report.rows.size)
        listOf("أحمد علي حسين", "محمد جاسم", "ملخص الحرس المناوبين", "ملخص الحرس الإداريين", "ترك الموقع").forEach {
            assertTrue("report has $it", report.html.contains(it))
        }
        assertTrue(report.csv.lines()[3].startsWith("أحمد علي حسين,1021"))
        File("build/screenshots").mkdirs()
        File("build/screenshots/report.html").writeText(report.html)
        File("build/screenshots/report.csv").writeText("\uFEFF" + report.csv)
    }

    @Test
    fun backupRoundTrip() = runBlocking {
        seed(ym, today)
        val json = Backup.export()
        val before = listOf(dao().guards().all().size, dao().shifts().all().size, dao().ratings().all().size,
            dao().attendance().all().size, dao().notes().all().size)
        dao().guards().delete(dao().guards().all().first())
        Backup.import(json)
        val after = listOf(dao().guards().all().size, dao().shifts().all().size, dao().ratings().all().size,
            dao().attendance().all().size, dao().notes().all().size)
        assertEquals(before, after)
    }

    private fun waitText(text: String, substring: Boolean = true) {
        try {
            compose.waitUntil(10_000) { compose.onAllNodesWithText(text, substring = substring).fetchSemanticsNodes().isNotEmpty() }
        } catch (e: ComposeTimeoutException) {
            throw AssertionError("did not appear: $text", e)
        }
    }


    private fun AndroidComposeTestRule<*, *>.click(text: String, substring: Boolean = false) {
        val node = onAllNodesWithText(text, substring = substring).onFirst()
        if (SemanticsActions.OnClick in node.fetchSemanticsNode().config) node.performSemanticsAction(SemanticsActions.OnClick)
        else node.performClick()
        waitForIdle()
    }

    private fun clickIcon(label: String) {
        compose.onAllNodesWithContentDescription(label).onFirst().performSemanticsAction(SemanticsActions.OnClick)
        compose.waitForIdle()
    }

    private fun back() = clickIcon("رجوع")

    @Test
    fun screens() {
        seed(ym, today)
        compose.setContent { GuardTheme { AppNav() } }
        waitText("حيدر عباس")
        compose.waitForIdle()
        compose.waitForIdle()
        saveWindow(compose.activity, "1-today")

        compose.click("الحرس")
        waitText("سعد كاظم")
        compose.waitForIdle()
        saveWindow(compose.activity, "2-guards")

        compose.click("محمد جاسم")
        waitText("ملخص")
        compose.waitForIdle()
        compose.waitForIdle()
        saveWindow(compose.activity, "3-guard-file")
        compose.click("التقييمات (", substring = true)
        compose.waitForIdle()
        compose.waitForIdle()
        saveWindow(compose.activity, "4-guard-ratings")
        back()
        compose.waitForIdle()

        clickIcon("إضافة حارس")
        compose.waitForIdle()
        compose.click("مناوب (نوبات)")
        compose.waitForIdle()
        compose.waitForIdle()
        saveWindow(compose.activity, "5-new-guard")
        back()
        compose.waitForIdle()

        compose.click("الجدول")
        waitText("توليد نوبات")
        compose.waitForIdle()
        compose.waitForIdle()
        saveWindow(compose.activity, "6-schedule")

        compose.click("التقارير")
        waitText("إنشاء التقرير")
        compose.click("إنشاء التقرير")
        waitText("PDF / طباعة", substring = false)
        compose.waitForIdle()
        compose.waitForIdle()
        saveWindow(compose.activity, "7-reports")
    }
}

/** Two admin guards and three shift guards, each shift guard on two weekdays. */
internal fun seed(ym: YearMonth, today: Long): List<Long> = runBlocking {
    val db = dao()
    val a1 = db.guards().insert(Guard(name = "أحمد علي حسين", employeeNo = "1021", rank = "حارس أول", type = GuardType.ADMIN))
    val a2 = db.guards().insert(
        Guard(name = "سعد كاظم", employeeNo = "1022", type = GuardType.ADMIN, customHours = true, workStart = 9 * 60, workEnd = 15 * 60),
    )
    val s1 = db.guards().insert(
        Guard(
            name = "محمد جاسم", employeeNo = "2031", rank = "حارس", type = GuardType.SHIFT, shiftStart = 20 * 60,
            shiftDays = dayBit(DayOfWeek.SATURDAY) or dayBit(DayOfWeek.TUESDAY), phone = "07700000000",
        ),
    )
    val s2 = db.guards().insert(
        Guard(name = "علي حسن", employeeNo = "2032", type = GuardType.SHIFT, shiftStart = 8 * 60,
            shiftDays = dayBit(DayOfWeek.SUNDAY) or dayBit(DayOfWeek.WEDNESDAY)),
    )
    val s3 = db.guards().insert(
        Guard(name = "حيدر عباس", employeeNo = "2033", type = GuardType.SHIFT, shiftStart = 16 * 60,
            shiftDays = dayBit(today.let { java.time.LocalDate.ofEpochDay(it).dayOfWeek }) or dayBit(DayOfWeek.THURSDAY)),
    )
    generateMonth(ym)
    db.shifts().range(ym.firstDay(), today - 1).forEachIndexed { i, s ->
        db.shifts().update(s.copy(status = if (i % 7 == 3) ShiftStatus.ABSENT else ShiftStatus.DONE))
        if (i % 7 != 3) db.ratings().put(
            Rating(guardId = s.guardId, date = s.date, c1 = 5, c2 = 4 + i % 2, c3 = 4, c4 = 5 - i % 3, c5 = 4,
                comment = if (i == 0) "استلم النوبة مبكراً" else ""),
        )
    }
    for (d in ym.firstDay() until today) {
        db.attendance().put(Attendance(guardId = a1, date = d, status = if (d % 9 == 0L) AttStatus.LATE else AttStatus.PRESENT,
            arriveMin = if (d % 9 == 0L) 8 * 60 + 25 else null))
        db.attendance().put(Attendance(guardId = a2, date = d, status = if (d % 11 == 0L) AttStatus.ABSENT else AttStatus.PRESENT))
    }
    db.attendance().put(Attendance(guardId = a1, date = today, status = AttStatus.PRESENT, arriveMin = 7 * 60 + 55))
    db.notes().insert(Note(guardId = s1, date = today - 2, kind = NoteKind.POSITIVE, text = "أبلغ عن باب مخزن مفتوح وأغلقه"))
    db.notes().insert(Note(guardId = s1, date = today - 1, kind = NoteKind.VIOLATION, text = "ترك الموقع 20 دقيقة دون إذن"))
    db.notes().insert(Note(guardId = a1, date = today, kind = NoteKind.GENERAL, text = "طلب إجازة الأسبوع القادم"))
    listOf(a1, a2, s1, s2, s3)
}

/** Draws the top window (the activity, or a dialog over it) to a PNG in build/screenshots. */
fun saveWindow(activity: android.app.Activity, name: String, dialog: Boolean = false) {
    val global = Class.forName("android.view.WindowManagerGlobal")
    val instance = global.getMethod("getInstance").invoke(null)
    @Suppress("UNCHECKED_CAST")
    val views = global.getDeclaredField("mViews").apply { isAccessible = true }.get(instance) as List<View>
    val root = if (dialog) views.last() else activity.window.decorView
    val bmp = Bitmap.createBitmap(root.width, root.height, Bitmap.Config.ARGB_8888)
    if (dialog) Canvas(bmp).drawColor(0xFF7A7F87.toInt())
    root.draw(Canvas(bmp))
    File("build/screenshots").mkdirs()
    File("build/screenshots/$name.png").outputStream().use { bmp.compress(Bitmap.CompressFormat.PNG, 100, it) }
}
