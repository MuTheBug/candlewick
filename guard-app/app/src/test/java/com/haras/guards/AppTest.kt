package com.haras.guards

import android.app.Activity
import android.database.sqlite.SQLiteDatabase
import android.graphics.Bitmap
import android.graphics.Canvas
import android.view.View
import androidx.activity.ComponentActivity
import androidx.compose.ui.semantics.SemanticsActions
import androidx.compose.ui.test.ComposeTimeoutException
import androidx.compose.ui.test.junit4.AndroidComposeTestRule
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.onAllNodesWithContentDescription
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.onFirst
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performSemanticsAction
import androidx.test.core.app.ApplicationProvider
import com.haras.guards.data.AppDatabase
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
import com.haras.guards.util.ensureShifts
import com.haras.guards.util.firstDay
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
import java.time.LocalDate
import java.time.YearMonth
import java.time.ZoneId

@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [34], qualifiers = "w400dp-h860dp-xhdpi")
class AppTest {
    @get:Rule val compose = createAndroidComposeRule<ComponentActivity>()

    private val ym = YearMonth.now()
    private val today = todayEpoch()

    @Test
    fun fillsInTwoWeeklyShiftsAndReportsTheMonth() = runBlocking {
        seed(ym, today)
        val shifts = dao().shifts().range(ym.firstDay(), ym.lastDay())
        // Every shift guard works on two weekdays, so 7-10 shifts each in any month.
        shifts.groupBy { it.guardId }.values.forEach { assertTrue(it.size in 7..10) }
        assertEquals(3, shifts.map { it.guardId }.distinct().size)
        ensureShifts(ym.firstDay(), ym.lastDay())
        assertEquals("filling in again adds nothing", shifts.size, dao().shifts().range(ym.firstDay(), ym.lastDay()).size)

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
    fun cancelledShiftIsNotFilledInAgainNorCounted() = runBlocking {
        val (_, _, s1) = seed(ym, today)
        val first = dao().shifts().range(ym.firstDay(), ym.lastDay()).first { it.guardId == s1 }
        dao().shifts().update(first.copy(status = ShiftStatus.CANCELLED))
        ensureShifts(ym.firstDay(), ym.lastDay())
        assertEquals(ShiftStatus.CANCELLED, dao().shifts().get(s1, first.date)!!.status)
        val row = Reports.build(ym, s1).rows.single()
        assertTrue(row.shifts.none { it.status == ShiftStatus.CANCELLED })
    }

    @Test
    fun backupRoundTrip() = runBlocking {
        seed(ym, today)
        val json = Backup.export()
        val before = counts()
        dao().guards().delete(dao().guards().all().first())
        Backup.import(json)
        assertEquals(before, counts())
    }

    private suspend fun counts() = listOf(
        dao().guards().all().size, dao().shifts().all().size, dao().ratings().all().size,
        dao().attendance().all().size, dao().notes().all().size,
    )

    /** A phone with version 1 installed keeps its data when this version opens the database. */
    @Test
    fun upgradesVersion1Database() = runBlocking {
        val ctx = ApplicationProvider.getApplicationContext<android.content.Context>()
        val file = ctx.getDatabasePath("v1-test.db").apply { parentFile?.mkdirs() }
        SQLiteDatabase.openOrCreateDatabase(file, null).use { db ->
            V1_SCHEMA.forEach { db.execSQL(it) }
            db.execSQL("INSERT INTO guards VALUES (1,'حارس قديم','','','','SHIFT',0,480,960,480,${dayBit(DayOfWeek.SUNDAY)},1,'',0)")
            db.execSQL("INSERT INTO shifts VALUES (1,1,20000,480,480,'DONE','')")
            db.execSQL("INSERT INTO shifts VALUES (2,1,20000,480,480,'SCHEDULED','')") // a duplicate v1 allowed
            db.execSQL("INSERT INTO shifts VALUES (3,1,20001,480,480,'ABSENT','')")
            db.execSQL("INSERT INTO notes VALUES (1,1,20000,'POSITIVE','ممتاز',0)")
            db.version = 1
        }
        val room = androidx.room.Room.databaseBuilder(ctx, AppDatabase::class.java, "v1-test.db")
            .addMigrations(*AppDatabase.MIGRATIONS).build()
        assertEquals("حارس قديم", room.guards().all().single().name)
        assertEquals(listOf(1L, 3L), room.shifts().all().map { it.id }.sorted())
        assertEquals(1, room.notes().all().size)
        room.close()
    }

    private fun waitText(text: String, substring: Boolean = true) {
        try {
            compose.waitUntil(10_000) { compose.onAllNodesWithText(text, substring = substring).fetchSemanticsNodes().isNotEmpty() }
        } catch (e: ComposeTimeoutException) {
            throw AssertionError("did not appear: $text", e)
        }
    }

    private fun click(text: String, substring: Boolean = false) {
        val node = compose.onAllNodesWithText(text, substring = substring).onFirst()
        if (SemanticsActions.OnClick in node.fetchSemanticsNode().config) node.performSemanticsAction(SemanticsActions.OnClick)
        else node.performClick()
        compose.waitForIdle()
    }

    private fun clickIcon(label: String) {
        compose.onAllNodesWithContentDescription(label).onFirst().performSemanticsAction(SemanticsActions.OnClick)
        compose.waitForIdle()
    }

    private fun shot(name: String) {
        compose.waitForIdle()
        saveWindow(compose.activity, name)
    }

    @Test
    fun welcomeOnFirstStart() {
        compose.setContent { GuardTheme { AppNav() } }
        waitText("أهلاً بك")
        shot("0-welcome")
        click("أضف أول حارس")
        waitText("نوع العمل")
        click("مناوب")
        click("السبت")
        click("الثلاثاء")
        shot("5-new-guard")
    }

    @Test
    fun screens() {
        seed(ym, today)
        compose.setContent { GuardTheme { AppNav() } }
        waitText("حيدر عباس")
        shot("1-today")

        // Mark Haidar present and grade him with one tap.
        click("حضر")
        waitText("كيف كان أداؤه؟")
        click("جيد جداً")
        waitText("التقييم 80%")
        shot("1b-today-rated")

        click("الحرس")
        waitText("سعد كاظم")
        shot("2-guards")

        click("محمد جاسم")
        waitText("سجل ", substring = true)
        shot("3-guard-file")
        clickIcon("رجوع")

        click("التقارير")
        waitText("حفظ PDF أو طباعة", substring = false)
        shot("6-reports")

        click("الإعدادات")
        waitText("طريقة الاستخدام")
        shot("7-settings")
    }
}

/** Two admin guards and three shift guards, each shift guard on two weekdays, all hired at the month's start. */
internal fun seed(ym: YearMonth, today: Long): List<Long> = runBlocking {
    val db = dao()
    val hired = ym.atDay(1).atStartOfDay(ZoneId.systemDefault()).toInstant().toEpochMilli()
    val a1 = db.guards().insert(Guard(name = "أحمد علي حسين", employeeNo = "1021", rank = "حارس أول", type = GuardType.ADMIN, createdAt = hired))
    val a2 = db.guards().insert(
        Guard(name = "سعد كاظم", employeeNo = "1022", type = GuardType.ADMIN, customHours = true, workStart = 9 * 60, workEnd = 15 * 60, createdAt = hired),
    )
    val s1 = db.guards().insert(
        Guard(
            name = "محمد جاسم", employeeNo = "2031", rank = "حارس", type = GuardType.SHIFT, shiftStart = 20 * 60,
            shiftDays = dayBit(DayOfWeek.SATURDAY) or dayBit(DayOfWeek.TUESDAY), phone = "07700000000", createdAt = hired,
        ),
    )
    val s2 = db.guards().insert(
        Guard(name = "علي حسن", employeeNo = "2032", type = GuardType.SHIFT, shiftStart = 8 * 60,
            shiftDays = dayBit(DayOfWeek.SUNDAY) or dayBit(DayOfWeek.WEDNESDAY), createdAt = hired),
    )
    val s3 = db.guards().insert(
        Guard(name = "حيدر عباس", employeeNo = "2033", type = GuardType.SHIFT, shiftStart = 16 * 60,
            shiftDays = dayBit(LocalDate.ofEpochDay(today).dayOfWeek) or dayBit(DayOfWeek.THURSDAY), createdAt = hired),
    )
    ensureShifts(ym.firstDay(), ym.lastDay())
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

/** The tables as version 1 of the app created them. */
private val V1_SCHEMA = listOf(
    "CREATE TABLE IF NOT EXISTS `guards` (`id` INTEGER PRIMARY KEY AUTOINCREMENT NOT NULL, `name` TEXT NOT NULL, `employeeNo` TEXT NOT NULL, `rank` TEXT NOT NULL, `phone` TEXT NOT NULL, `type` TEXT NOT NULL, `customHours` INTEGER NOT NULL, `workStart` INTEGER NOT NULL, `workEnd` INTEGER NOT NULL, `shiftStart` INTEGER NOT NULL, `shiftDays` INTEGER NOT NULL, `active` INTEGER NOT NULL, `info` TEXT NOT NULL, `createdAt` INTEGER NOT NULL)",
    "CREATE TABLE IF NOT EXISTS `shifts` (`id` INTEGER PRIMARY KEY AUTOINCREMENT NOT NULL, `guardId` INTEGER NOT NULL, `date` INTEGER NOT NULL, `startMin` INTEGER NOT NULL, `durationMin` INTEGER NOT NULL, `status` TEXT NOT NULL, `note` TEXT NOT NULL, FOREIGN KEY(`guardId`) REFERENCES `guards`(`id`) ON UPDATE NO ACTION ON DELETE CASCADE )",
    "CREATE INDEX IF NOT EXISTS `index_shifts_guardId` ON `shifts` (`guardId`)",
    "CREATE INDEX IF NOT EXISTS `index_shifts_date` ON `shifts` (`date`)",
    "CREATE TABLE IF NOT EXISTS `attendance` (`id` INTEGER PRIMARY KEY AUTOINCREMENT NOT NULL, `guardId` INTEGER NOT NULL, `date` INTEGER NOT NULL, `status` TEXT NOT NULL, `arriveMin` INTEGER, `leaveMin` INTEGER, `note` TEXT NOT NULL, FOREIGN KEY(`guardId`) REFERENCES `guards`(`id`) ON UPDATE NO ACTION ON DELETE CASCADE )",
    "CREATE UNIQUE INDEX IF NOT EXISTS `index_attendance_guardId_date` ON `attendance` (`guardId`, `date`)",
    "CREATE INDEX IF NOT EXISTS `index_attendance_date` ON `attendance` (`date`)",
    "CREATE TABLE IF NOT EXISTS `ratings` (`id` INTEGER PRIMARY KEY AUTOINCREMENT NOT NULL, `guardId` INTEGER NOT NULL, `date` INTEGER NOT NULL, `c1` INTEGER NOT NULL, `c2` INTEGER NOT NULL, `c3` INTEGER NOT NULL, `c4` INTEGER NOT NULL, `c5` INTEGER NOT NULL, `comment` TEXT NOT NULL, FOREIGN KEY(`guardId`) REFERENCES `guards`(`id`) ON UPDATE NO ACTION ON DELETE CASCADE )",
    "CREATE UNIQUE INDEX IF NOT EXISTS `index_ratings_guardId_date` ON `ratings` (`guardId`, `date`)",
    "CREATE INDEX IF NOT EXISTS `index_ratings_date` ON `ratings` (`date`)",
    "CREATE TABLE IF NOT EXISTS `notes` (`id` INTEGER PRIMARY KEY AUTOINCREMENT NOT NULL, `guardId` INTEGER NOT NULL, `date` INTEGER NOT NULL, `kind` TEXT NOT NULL, `text` TEXT NOT NULL, `createdAt` INTEGER NOT NULL, FOREIGN KEY(`guardId`) REFERENCES `guards`(`id`) ON UPDATE NO ACTION ON DELETE CASCADE )",
    "CREATE INDEX IF NOT EXISTS `index_notes_guardId` ON `notes` (`guardId`)",
    "CREATE INDEX IF NOT EXISTS `index_notes_date` ON `notes` (`date`)",
    "CREATE TABLE IF NOT EXISTS room_master_table (id INTEGER PRIMARY KEY,identity_hash TEXT)",
    "INSERT OR REPLACE INTO room_master_table (id,identity_hash) VALUES(42, 'version-1')",
)

/** Draws the top window (the activity, or a dialog over it) to a PNG in build/screenshots. */
fun saveWindow(activity: Activity, name: String, dialog: Boolean = false) {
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
