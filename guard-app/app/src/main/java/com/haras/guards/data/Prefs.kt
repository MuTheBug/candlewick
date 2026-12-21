package com.haras.guards.data

import android.content.Context
import android.content.SharedPreferences
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import org.json.JSONObject

/** App settings, observable by Compose and saved to SharedPreferences. */
object Prefs {
    private lateinit var sp: SharedPreferences

    var orgName by mutableStateOf("")
    var managerName by mutableStateOf("")
    var adminStart by mutableIntStateOf(8 * 60)
    var adminEnd by mutableIntStateOf(16 * 60)
    var graceMin by mutableIntStateOf(10)
    var shiftHours by mutableIntStateOf(8)
    var shiftsPerWeek by mutableIntStateOf(2)

    fun init(ctx: Context) {
        sp = ctx.getSharedPreferences("settings", Context.MODE_PRIVATE)
        orgName = sp.getString("orgName", "") ?: ""
        managerName = sp.getString("managerName", "") ?: ""
        adminStart = sp.getInt("adminStart", 8 * 60)
        adminEnd = sp.getInt("adminEnd", 16 * 60)
        graceMin = sp.getInt("graceMin", 10)
        shiftHours = sp.getInt("shiftHours", 8)
        shiftsPerWeek = sp.getInt("shiftsPerWeek", 2)
    }

    fun save() {
        sp.edit()
            .putString("orgName", orgName)
            .putString("managerName", managerName)
            .putInt("adminStart", adminStart)
            .putInt("adminEnd", adminEnd)
            .putInt("graceMin", graceMin)
            .putInt("shiftHours", shiftHours)
            .putInt("shiftsPerWeek", shiftsPerWeek)
            .apply()
    }

    fun toJson(): JSONObject = JSONObject()
        .put("orgName", orgName)
        .put("managerName", managerName)
        .put("adminStart", adminStart)
        .put("adminEnd", adminEnd)
        .put("graceMin", graceMin)
        .put("shiftHours", shiftHours)
        .put("shiftsPerWeek", shiftsPerWeek)

    fun fromJson(o: JSONObject) {
        orgName = o.optString("orgName", orgName)
        managerName = o.optString("managerName", managerName)
        adminStart = o.optInt("adminStart", adminStart)
        adminEnd = o.optInt("adminEnd", adminEnd)
        graceMin = o.optInt("graceMin", graceMin)
        shiftHours = o.optInt("shiftHours", shiftHours)
        shiftsPerWeek = o.optInt("shiftsPerWeek", shiftsPerWeek)
        save()
    }
}

/** Effective working hours of an admin guard. */
fun Guard.startMin(): Int = if (customHours) workStart else Prefs.adminStart
fun Guard.endMin(): Int = if (customHours) workEnd else Prefs.adminEnd
