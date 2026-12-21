package com.haras.guards.util

import com.haras.guards.dao
import com.haras.guards.data.Guard
import com.haras.guards.data.GuardType
import com.haras.guards.data.Prefs
import com.haras.guards.data.Shift
import com.haras.guards.data.endMin
import com.haras.guards.data.startMin
import java.time.DayOfWeek
import java.time.LocalDate
import java.time.YearMonth
import java.util.Locale

val MONTHS = listOf(
    "كانون الثاني", "شباط", "آذار", "نيسان", "أيار", "حزيران",
    "تموز", "آب", "أيلول", "تشرين الأول", "تشرين الثاني", "كانون الأول",
)

/** Week as shown in the app, starting on Saturday. */
val WEEK_ORDER = listOf(
    DayOfWeek.SATURDAY, DayOfWeek.SUNDAY, DayOfWeek.MONDAY, DayOfWeek.TUESDAY,
    DayOfWeek.WEDNESDAY, DayOfWeek.THURSDAY, DayOfWeek.FRIDAY,
)

fun dayName(d: DayOfWeek): String = when (d) {
    DayOfWeek.SATURDAY -> "السبت"
    DayOfWeek.SUNDAY -> "الأحد"
    DayOfWeek.MONDAY -> "الاثنين"
    DayOfWeek.TUESDAY -> "الثلاثاء"
    DayOfWeek.WEDNESDAY -> "الأربعاء"
    DayOfWeek.THURSDAY -> "الخميس"
    DayOfWeek.FRIDAY -> "الجمعة"
}

fun dayBit(d: DayOfWeek): Int = 1 shl (d.value - 1)

fun daysLabel(mask: Int): String =
    WEEK_ORDER.filter { mask and dayBit(it) != 0 }.joinToString("، ") { dayName(it) }

fun todayEpoch(): Long = LocalDate.now().toEpochDay()

fun date(epochDay: Long): LocalDate = LocalDate.ofEpochDay(epochDay)

/** 21/12/2026 */
fun fmtDateShort(epochDay: Long): String {
    val d = date(epochDay)
    return "${d.dayOfMonth}/${d.monthValue}/${d.year}"
}

/** الاثنين 21/12/2026 */
fun fmtDate(epochDay: Long): String = "${dayName(date(epochDay).dayOfWeek)} ${fmtDateShort(epochDay)}"

/** 8:00 ص */
fun fmtTime(minutes: Int): String {
    val m = ((minutes % 1440) + 1440) % 1440
    val h = m / 60
    val h12 = if (h % 12 == 0) 12 else h % 12
    return String.format(Locale.US, "%d:%02d %s", h12, m % 60, if (h < 12) "ص" else "م")
}

/** 8:00 م – 4:00 ص (اليوم التالي) */
fun fmtRange(start: Int, duration: Int): String =
    "${fmtTime(start)} – ${fmtTime(start + duration)}" + if (start + duration > 1440) " (اليوم التالي)" else ""

fun monthTitle(ym: YearMonth): String = "${MONTHS[ym.monthValue - 1]} ${ym.year}"

fun YearMonth.firstDay(): Long = atDay(1).toEpochDay()
fun YearMonth.lastDay(): Long = atEndOfMonth().toEpochDay()

fun fmtHours(h: Double): String =
    if (h == Math.floor(h)) h.toLong().toString() else String.format(Locale.US, "%.1f", h)

fun Guard.scheduleLabel(): String = when (type) {
    GuardType.ADMIN -> "الدوام ${fmtTime(startMin())} – ${fmtTime(endMin())}"
    GuardType.SHIFT -> "النوبة ${fmtRange(shiftStart, Prefs.shiftHours * 60)}" +
        if (shiftDays != 0) " · ${daysLabel(shiftDays)}" else " · لم تحدد الأيام"
}

/**
 * Creates the month's shifts for every active shift guard on the weekdays in their file,
 * skipping days that already have a shift for that guard. Returns how many were added.
 */
suspend fun generateMonth(ym: YearMonth): Int {
    val db = dao()
    val guards = db.guards().all().filter { it.active && it.type == GuardType.SHIFT && it.shiftDays != 0 }
    val existing = db.shifts().range(ym.firstDay(), ym.lastDay()).map { it.guardId to it.date }.toSet()
    val added = mutableListOf<Shift>()
    for (day in ym.firstDay()..ym.lastDay()) {
        val bit = dayBit(date(day).dayOfWeek)
        for (g in guards) {
            if (g.shiftDays and bit != 0 && (g.id to day) !in existing) {
                added += Shift(guardId = g.id, date = day, startMin = g.shiftStart, durationMin = Prefs.shiftHours * 60)
            }
        }
    }
    db.shifts().insertAll(added)
    return added.size
}
