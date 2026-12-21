package com.haras.guards.data

import android.content.Context
import androidx.room.Dao
import androidx.room.Database
import androidx.room.Delete
import androidx.room.Insert
import androidx.room.OnConflictStrategy
import androidx.room.Query
import androidx.room.Room
import androidx.room.RoomDatabase
import androidx.room.TypeConverter
import androidx.room.TypeConverters
import androidx.room.Update
import androidx.room.migration.Migration
import androidx.sqlite.db.SupportSQLiteDatabase
import kotlinx.coroutines.flow.Flow

class Converters {
    @TypeConverter fun fromGuardType(v: GuardType): String = v.name
    @TypeConverter fun toGuardType(v: String): GuardType = GuardType.valueOf(v)
    @TypeConverter fun fromShiftStatus(v: ShiftStatus): String = v.name
    @TypeConverter fun toShiftStatus(v: String): ShiftStatus = ShiftStatus.valueOf(v)
    @TypeConverter fun fromAttStatus(v: AttStatus): String = v.name
    @TypeConverter fun toAttStatus(v: String): AttStatus = AttStatus.valueOf(v)
    @TypeConverter fun fromNoteKind(v: NoteKind): String = v.name
    @TypeConverter fun toNoteKind(v: String): NoteKind = NoteKind.valueOf(v)
}

@Dao
interface GuardDao {
    @Query("SELECT * FROM guards ORDER BY active DESC, name COLLATE NOCASE")
    fun observeAll(): Flow<List<Guard>>

    @Query("SELECT * FROM guards WHERE id = :id")
    fun observe(id: Long): Flow<Guard?>

    @Query("SELECT * FROM guards WHERE id = :id")
    suspend fun get(id: Long): Guard?

    @Query("SELECT * FROM guards ORDER BY name COLLATE NOCASE")
    suspend fun all(): List<Guard>

    @Insert suspend fun insert(g: Guard): Long
    @Insert suspend fun insertAll(list: List<Guard>)
    @Update suspend fun update(g: Guard)
    @Delete suspend fun delete(g: Guard)

    @Query("DELETE FROM guards")
    suspend fun deleteAll()
}

@Dao
interface ShiftDao {
    @Query("SELECT * FROM shifts WHERE date = :date ORDER BY startMin")
    fun observeByDate(date: Long): Flow<List<Shift>>

    @Query("SELECT * FROM shifts WHERE date BETWEEN :from AND :to ORDER BY date, startMin")
    fun observeRange(from: Long, to: Long): Flow<List<Shift>>

    @Query("SELECT * FROM shifts WHERE guardId = :guardId ORDER BY date DESC, startMin DESC")
    fun observeForGuard(guardId: Long): Flow<List<Shift>>

    @Query("SELECT * FROM shifts WHERE date BETWEEN :from AND :to ORDER BY date, startMin")
    suspend fun range(from: Long, to: Long): List<Shift>

    @Query("SELECT * FROM shifts WHERE guardId = :guardId AND date BETWEEN :from AND :to ORDER BY date")
    fun observeForGuard(guardId: Long, from: Long, to: Long): Flow<List<Shift>>

    @Query("SELECT * FROM shifts WHERE guardId = :guardId AND date = :date")
    suspend fun get(guardId: Long, date: Long): Shift?

    @Query("SELECT * FROM shifts")
    suspend fun all(): List<Shift>

    @Insert suspend fun insert(s: Shift): Long
    @Insert suspend fun insertAll(list: List<Shift>)

    /** Adds the shifts a guard does not have yet on those days; existing ones are kept as they are. */
    @Insert(onConflict = OnConflictStrategy.IGNORE) suspend fun insertMissing(list: List<Shift>)
    @Update suspend fun update(s: Shift)
    @Delete suspend fun delete(s: Shift)

    /** Unrecorded shifts from [from] on, e.g. after a guard's weekdays or start time change. */
    @Query("DELETE FROM shifts WHERE guardId = :guardId AND status = 'SCHEDULED' AND date >= :from")
    suspend fun deleteUnrecordedFrom(guardId: Long, from: Long)
}

@Dao
interface AttendanceDao {
    @Query("SELECT * FROM attendance WHERE date = :date")
    fun observeByDate(date: Long): Flow<List<Attendance>>

    @Query("SELECT * FROM attendance WHERE guardId = :guardId ORDER BY date DESC")
    fun observeForGuard(guardId: Long): Flow<List<Attendance>>

    @Query("SELECT * FROM attendance WHERE guardId = :guardId AND date BETWEEN :from AND :to ORDER BY date")
    fun observeForGuard(guardId: Long, from: Long, to: Long): Flow<List<Attendance>>

    @Query("SELECT * FROM attendance WHERE date BETWEEN :from AND :to ORDER BY date")
    suspend fun range(from: Long, to: Long): List<Attendance>

    @Query("SELECT * FROM attendance")
    suspend fun all(): List<Attendance>

    /** One record per guard per day: a second save for the same day replaces the first. */
    @Insert(onConflict = OnConflictStrategy.REPLACE) suspend fun put(a: Attendance)
    @Insert suspend fun insertAll(list: List<Attendance>)
    @Delete suspend fun delete(a: Attendance)
}

@Dao
interface RatingDao {
    @Query("SELECT * FROM ratings WHERE date = :date")
    fun observeByDate(date: Long): Flow<List<Rating>>

    @Query("SELECT * FROM ratings WHERE date BETWEEN :from AND :to")
    fun observeRange(from: Long, to: Long): Flow<List<Rating>>

    @Query("SELECT * FROM ratings WHERE guardId = :guardId ORDER BY date DESC")
    fun observeForGuard(guardId: Long): Flow<List<Rating>>

    @Query("SELECT * FROM ratings WHERE guardId = :guardId AND date BETWEEN :from AND :to")
    fun observeForGuard(guardId: Long, from: Long, to: Long): Flow<List<Rating>>

    @Query("SELECT * FROM ratings WHERE date BETWEEN :from AND :to ORDER BY date")
    suspend fun range(from: Long, to: Long): List<Rating>

    @Query("SELECT * FROM ratings")
    suspend fun all(): List<Rating>

    /** One evaluation per guard per day. */
    @Insert(onConflict = OnConflictStrategy.REPLACE) suspend fun put(r: Rating)
    @Insert suspend fun insertAll(list: List<Rating>)
    @Delete suspend fun delete(r: Rating)
}

@Dao
interface NoteDao {
    @Query("SELECT * FROM notes WHERE guardId = :guardId ORDER BY date DESC, createdAt DESC")
    fun observeForGuard(guardId: Long): Flow<List<Note>>

    @Query("SELECT * FROM notes WHERE guardId = :guardId AND date BETWEEN :from AND :to ORDER BY date DESC, createdAt DESC")
    fun observeForGuard(guardId: Long, from: Long, to: Long): Flow<List<Note>>

    @Query("SELECT * FROM notes WHERE date = :date")
    fun observeByDate(date: Long): Flow<List<Note>>

    @Query("SELECT * FROM notes WHERE date BETWEEN :from AND :to ORDER BY date, createdAt")
    suspend fun range(from: Long, to: Long): List<Note>

    @Query("SELECT * FROM notes")
    suspend fun all(): List<Note>

    @Insert suspend fun insert(n: Note): Long
    @Insert suspend fun insertAll(list: List<Note>)
    @Update suspend fun update(n: Note)
    @Delete suspend fun delete(n: Note)
}

@Database(
    entities = [Guard::class, Shift::class, Attendance::class, Rating::class, Note::class],
    version = 2,
    exportSchema = false,
)
@TypeConverters(Converters::class)
abstract class AppDatabase : RoomDatabase() {
    abstract fun guards(): GuardDao
    abstract fun shifts(): ShiftDao
    abstract fun attendance(): AttendanceDao
    abstract fun ratings(): RatingDao
    abstract fun notes(): NoteDao

    companion object {
        /** Version 2 allows one shift per guard per day. */
        private val MIGRATION_1_2 = object : Migration(1, 2) {
            override fun migrate(db: SupportSQLiteDatabase) {
                db.execSQL("DELETE FROM shifts WHERE id NOT IN (SELECT MIN(id) FROM shifts GROUP BY guardId, date)")
                db.execSQL("DROP INDEX IF EXISTS index_shifts_guardId")
                db.execSQL("CREATE UNIQUE INDEX IF NOT EXISTS index_shifts_guardId_date ON shifts (guardId, date)")
            }
        }

        val MIGRATIONS = arrayOf(MIGRATION_1_2)

        fun build(ctx: Context): AppDatabase =
            Room.databaseBuilder(ctx, AppDatabase::class.java, "guards.db").addMigrations(*MIGRATIONS).build()
    }
}
