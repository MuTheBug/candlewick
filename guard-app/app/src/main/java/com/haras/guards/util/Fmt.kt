package com.haras.guards.util

import com.haras.guards.dao
import com.haras.guards.data.Guard
import com.haras.guards.data.GuardType
import com.haras.guards.data.Prefs
import com.haras.guards.data.Shift
import com.haras.guards.data.endMin
import com.haras.guards.data.startMin
import java.time.DayOfWeek
import java.time.Instant
import java.time.ZoneId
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

/** 21 كانون الأول */
fun fmtDayMonth(epochDay: Long): String = date(epochDay).let { "${it.dayOfMonth} ${MONTHS[it.monthValue - 1]}" }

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
    "${fmtTime(start)} – ${fmtTime(start + duration)}" + endSuffix(start + duration, " (اليوم التالي)")

/** Text after an end time: midnight, or the next morning. */
fun endSuffix(end: Int, nextDay: String): String = when {
    end % 1440 == 0 && end > 0 -> " (منتصف الليل)"
    end > 1440 -> nextDay
    else -> ""
}

fun monthTitle(ym: YearMonth): String = "${MONTHS[ym.monthValue - 1]} ${ym.year}"

fun YearMonth.firstDay(): Long = atDay(1).toEpochDay()
fun YearMonth.lastDay(): Long = atEndOfMonth().toEpochDay()

fun fmtHours(h: Double): String =
    if (h == Math.floor(h)) h.toLong().toString() else String.format(Locale.US, "%.1f", h)

/** Admin guards default to every day but Friday. */
val ADMIN_DEFAULT_DAYS: Int = WEEK_ORDER.filter { it != DayOfWeek.FRIDAY }.sumOf { dayBit(it) }

/** Whether the guard is due at work that day by their weekly days. */
fun Guard.worksOn(day: Long): Boolean {
    if (!active) return false
    val bit = dayBit(date(day).dayOfWeek)
    return when (type) {
        GuardType.ADMIN -> shiftDays == 0 || shiftDays and bit != 0
        GuardType.SHIFT -> shiftDays and bit != 0
    }
}

/** The day the guard's file was created: no shifts are filled in before it. */
fun Guard.createdDay(): Long =
    Instant.ofEpochMilli(createdAt).atZone(ZoneId.systemDefault()).toLocalDate().toEpochDay()

/** "السبت والثلاثاء", "كل الأيام عدا الجمعة", ... */
fun weekdaysLabel(mask: Int): String {
    val days = WEEK_ORDER.filter { mask and dayBit(it) != 0 }
    return when {
        days.isEmpty() -> "لم تُحدد الأيام"
        days.size == 7 -> "كل الأيام"
        days.size == 6 -> "كل الأيام عدا ${dayName(WEEK_ORDER.first { it !in days })}"
        days.size == 1 -> days[0].let { dayName(it) }
        else -> days.dropLast(1).joinToString("، ") { dayName(it) } + " و" + dayName(days.last())
    }
}

fun Guard.scheduleLabel(): String = when (type) {
    GuardType.ADMIN -> "${weekdaysLabel(if (shiftDays == 0) 127 else shiftDays)} · ${fmtTime(startMin())} – ${fmtTime(endMin())}"
    GuardType.SHIFT -> if (shiftDays == 0) "لم تُحدد أيام النوبة"
    else "${weekdaysLabel(shiftDays)} · ${fmtRange(shiftStart, Prefs.shiftHours * 60)}"
}

/**
 * Makes sure every active shift guard has a shift on each of their weekdays between [from] and [to]
 * (from the day their file was created). Shifts already there, recorded or cancelled, stay as they are.
 */
suspend fun ensureShifts(from: Long, to: Long) {
    val db = dao()
    val guards = db.guards().all().filter { it.type == GuardType.SHIFT && it.active && it.shiftDays != 0 }
    if (guards.isEmpty()) return
    val missing = mutableListOf<Shift>()
    for (day in from..to) {
        for (g in guards) {
            if (day >= g.createdDay() && g.worksOn(day)) {
                missing += Shift(guardId = g.id, date = day, startMin = g.shiftStart, durationMin = Prefs.shiftHours * 60)
            }
        }
    }
    db.shifts().insertMissing(missing)
}
