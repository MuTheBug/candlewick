package com.haras.guards.data

import androidx.room.withTransaction
import com.haras.guards.dao
import org.json.JSONArray
import org.json.JSONObject

/** Whole-database export and import as one JSON file. */
object Backup {
    private fun JSONArray.objects() = (0 until length()).map { getJSONObject(it) }
    private fun JSONObject.intOrNull(k: String): Int? = if (has(k) && !isNull(k)) getInt(k) else null

    suspend fun export(): String {
        val db = dao()
        val o = JSONObject()
        o.put("app", "guards")
        o.put("version", 1)
        o.put("exportedAt", System.currentTimeMillis())
        o.put("prefs", Prefs.toJson())
        o.put("guards", JSONArray(db.guards().all().map { g ->
            JSONObject().put("id", g.id).put("name", g.name).put("employeeNo", g.employeeNo)
                .put("rank", g.rank).put("phone", g.phone).put("type", g.type.name)
                .put("customHours", g.customHours).put("workStart", g.workStart)
                .put("workEnd", g.workEnd).put("shiftStart", g.shiftStart)
                .put("shiftDays", g.shiftDays).put("active", g.active).put("info", g.info)
                .put("createdAt", g.createdAt)
        }))
        o.put("shifts", JSONArray(db.shifts().all().map { s ->
            JSONObject().put("id", s.id).put("guardId", s.guardId).put("date", s.date)
                .put("startMin", s.startMin).put("durationMin", s.durationMin)
                .put("status", s.status.name).put("note", s.note)
        }))
        o.put("attendance", JSONArray(db.attendance().all().map { a ->
            JSONObject().put("id", a.id).put("guardId", a.guardId).put("date", a.date)
                .put("status", a.status.name).put("arriveMin", a.arriveMin ?: JSONObject.NULL)
                .put("leaveMin", a.leaveMin ?: JSONObject.NULL).put("note", a.note)
        }))
        o.put("ratings", JSONArray(db.ratings().all().map { r ->
            JSONObject().put("id", r.id).put("guardId", r.guardId).put("date", r.date)
                .put("c1", r.c1).put("c2", r.c2).put("c3", r.c3).put("c4", r.c4).put("c5", r.c5)
                .put("comment", r.comment)
        }))
        o.put("notes", JSONArray(db.notes().all().map { n ->
            JSONObject().put("id", n.id).put("guardId", n.guardId).put("date", n.date)
                .put("kind", n.kind.name).put("text", n.text).put("createdAt", n.createdAt)
        }))
        return o.toString(1)
    }

    /** Replaces all data with the backup. Throws if the file is not a backup of this app. */
    suspend fun import(text: String) {
        val o = JSONObject(text)
        require(o.optString("app") == "guards") { "ليس ملف نسخة احتياطية لتطبيق الحرس" }
        val guards = o.getJSONArray("guards").objects().map {
            Guard(
                id = it.getLong("id"), name = it.getString("name"),
                employeeNo = it.optString("employeeNo"), rank = it.optString("rank"),
                phone = it.optString("phone"), type = GuardType.valueOf(it.getString("type")),
                customHours = it.optBoolean("customHours"), workStart = it.optInt("workStart", 480),
                workEnd = it.optInt("workEnd", 960), shiftStart = it.optInt("shiftStart", 480),
                shiftDays = it.optInt("shiftDays"), active = it.optBoolean("active", true),
                info = it.optString("info"), createdAt = it.optLong("createdAt"),
            )
        }
        val shifts = o.optJSONArray("shifts")?.objects().orEmpty().map {
            Shift(
                id = it.getLong("id"), guardId = it.getLong("guardId"), date = it.getLong("date"),
                startMin = it.getInt("startMin"), durationMin = it.optInt("durationMin", 480),
                status = ShiftStatus.valueOf(it.getString("status")), note = it.optString("note"),
            )
        }
        val attendance = o.optJSONArray("attendance")?.objects().orEmpty().map {
            Attendance(
                id = it.getLong("id"), guardId = it.getLong("guardId"), date = it.getLong("date"),
                status = AttStatus.valueOf(it.getString("status")),
                arriveMin = it.intOrNull("arriveMin"), leaveMin = it.intOrNull("leaveMin"),
                note = it.optString("note"),
            )
        }
        val ratings = o.optJSONArray("ratings")?.objects().orEmpty().map {
            Rating(
                id = it.getLong("id"), guardId = it.getLong("guardId"), date = it.getLong("date"),
                c1 = it.getInt("c1"), c2 = it.getInt("c2"), c3 = it.getInt("c3"),
                c4 = it.getInt("c4"), c5 = it.getInt("c5"), comment = it.optString("comment"),
            )
        }
        val notes = o.optJSONArray("notes")?.objects().orEmpty().map {
            Note(
                id = it.getLong("id"), guardId = it.getLong("guardId"), date = it.getLong("date"),
                kind = NoteKind.valueOf(it.getString("kind")), text = it.getString("text"),
                createdAt = it.optLong("createdAt"),
            )
        }
        val db = dao()
        db.withTransaction {
            db.guards().deleteAll() // cascades to every other table
            db.guards().insertAll(guards)
            db.shifts().insertAll(shifts)
            db.attendance().insertAll(attendance)
            db.ratings().insertAll(ratings)
            db.notes().insertAll(notes)
        }
        o.optJSONObject("prefs")?.let { Prefs.fromJson(it) }
    }
}
