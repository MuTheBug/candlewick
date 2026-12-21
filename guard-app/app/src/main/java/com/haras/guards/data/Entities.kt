package com.haras.guards.data

import androidx.room.Entity
import androidx.room.ForeignKey
import androidx.room.Index
import androidx.room.PrimaryKey

enum class GuardType(val label: String) { ADMIN("إداري"), SHIFT("مناوب") }

enum class ShiftStatus(val label: String) {
    SCHEDULED("مجدولة"), DONE("منجزة"), ABSENT("غياب"), LEAVE("إجازة")
}

enum class AttStatus(val label: String) {
    PRESENT("حاضر"), LATE("متأخر"), ABSENT("غائب"), LEAVE("إجازة"), SICK("مرضية")
}

enum class NoteKind(val label: String) {
    GENERAL("عامة"), POSITIVE("إيجابية"), NEGATIVE("سلبية"), VIOLATION("مخالفة")
}

/** Daily evaluation criteria for shift guards, each scored 1..5. */
val CRITERIA = listOf(
    "الالتزام بموعد النوبة",
    "اليقظة والانتباه",
    "الهندام والمظهر",
    "الالتزام بالتعليمات",
    "الاستلام والتسليم والسجل",
)

/**
 * A guard's file. Times are minutes from midnight; dates elsewhere are epoch days.
 * Admin guards work [workStart]..[workEnd] when [customHours], else the app default.
 * Shift guards start at [shiftStart] (N) and work the app's shift length (N+8 by default)
 * on the weekdays set in [shiftDays] (bit (dayOfWeek.value - 1)).
 */
@Entity(tableName = "guards")
data class Guard(
    @PrimaryKey(autoGenerate = true) val id: Long = 0,
    val name: String,
    val employeeNo: String = "",
    val rank: String = "",
    val phone: String = "",
    val type: GuardType = GuardType.ADMIN,
    val customHours: Boolean = false,
    val workStart: Int = 8 * 60,
    val workEnd: Int = 16 * 60,
    val shiftStart: Int = 8 * 60,
    val shiftDays: Int = 0,
    val active: Boolean = true,
    val info: String = "",
    val createdAt: Long = System.currentTimeMillis(),
)

@Entity(
    tableName = "shifts",
    foreignKeys = [ForeignKey(
        entity = Guard::class, parentColumns = ["id"], childColumns = ["guardId"],
        onDelete = ForeignKey.CASCADE,
    )],
    indices = [Index("guardId"), Index("date")],
)
data class Shift(
    @PrimaryKey(autoGenerate = true) val id: Long = 0,
    val guardId: Long,
    val date: Long,
    val startMin: Int,
    val durationMin: Int = 8 * 60,
    val status: ShiftStatus = ShiftStatus.SCHEDULED,
    val note: String = "",
)

@Entity(
    tableName = "attendance",
    foreignKeys = [ForeignKey(
        entity = Guard::class, parentColumns = ["id"], childColumns = ["guardId"],
        onDelete = ForeignKey.CASCADE,
    )],
    indices = [Index(value = ["guardId", "date"], unique = true), Index("date")],
)
data class Attendance(
    @PrimaryKey(autoGenerate = true) val id: Long = 0,
    val guardId: Long,
    val date: Long,
    val status: AttStatus,
    val arriveMin: Int? = null,
    val leaveMin: Int? = null,
    val note: String = "",
)

@Entity(
    tableName = "ratings",
    foreignKeys = [ForeignKey(
        entity = Guard::class, parentColumns = ["id"], childColumns = ["guardId"],
        onDelete = ForeignKey.CASCADE,
    )],
    indices = [Index(value = ["guardId", "date"], unique = true), Index("date")],
)
data class Rating(
    @PrimaryKey(autoGenerate = true) val id: Long = 0,
    val guardId: Long,
    val date: Long,
    val c1: Int,
    val c2: Int,
    val c3: Int,
    val c4: Int,
    val c5: Int,
    val comment: String = "",
) {
    fun scores() = listOf(c1, c2, c3, c4, c5)

    /** 0..100: five criteria of at most 5 points each. */
    fun percent() = scores().sum() * 4
}

@Entity(
    tableName = "notes",
    foreignKeys = [ForeignKey(
        entity = Guard::class, parentColumns = ["id"], childColumns = ["guardId"],
        onDelete = ForeignKey.CASCADE,
    )],
    indices = [Index("guardId"), Index("date")],
)
data class Note(
    @PrimaryKey(autoGenerate = true) val id: Long = 0,
    val guardId: Long,
    val date: Long,
    val kind: NoteKind = NoteKind.GENERAL,
    val text: String,
    val createdAt: Long = System.currentTimeMillis(),
)

fun grade(percent: Int): String = when {
    percent >= 90 -> "ممتاز"
    percent >= 80 -> "جيد جداً"
    percent >= 70 -> "جيد"
    percent >= 60 -> "مقبول"
    else -> "ضعيف"
}
