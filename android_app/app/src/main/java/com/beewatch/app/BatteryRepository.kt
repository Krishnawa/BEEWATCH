package com.beewatch.app

import android.content.Context
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import org.json.JSONArray
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * The phone keeps every battery reading it ever got from the watch (the watch
 * itself only remembers the last 24 hours), so the charge / discharge curve
 * can go back weeks. File: app storage, battery.bin, 8 bytes per reading.
 * The latest per-day usage is kept too.
 */
class BatteryRepository(context: Context) {
    private val file = File(context.filesDir, "battery.bin")
    private val prefs = context.getSharedPreferences("battery", Context.MODE_PRIVATE)
    private val _points = MutableStateFlow<List<BatteryPoint>>(emptyList())
    val points: StateFlow<List<BatteryPoint>> = _points
    private val _days = MutableStateFlow<List<PowerDay>>(emptyList())
    val days: StateFlow<List<PowerDay>> = _days

    /** Battery size in mAh, used for the life estimates (set in the app). */
    var capacityMah: Int
        get() = prefs.getInt("capacity", 300)
        set(v) = prefs.edit().putInt("capacity", v).apply()

    init {
        if (file.exists()) {
            val b = ByteBuffer.wrap(file.readBytes()).order(ByteOrder.LITTLE_ENDIAN)
            val list = ArrayList<BatteryPoint>()
            while (b.remaining() >= 8) list.add(BatteryPoint.from(b))
            _points.value = list
        }
        prefs.getString("days", null)?.let { txt ->
            try {
                val a = JSONArray(txt)
                _days.value = List(a.length()) { i ->
                    val o = a.getJSONArray(i)
                    PowerDay(o.getLong(0), o.getLong(1), o.getLong(2), o.getLong(3), o.getLong(4),
                        o.getLong(5), o.getLong(6), o.getLong(7), o.getLong(8), o.getInt(9), o.getInt(10))
                }
            } catch (_: Exception) {}
        }
    }

    @Synchronized
    fun addPoints(new: List<BatteryPoint>): Int {
        val have = _points.value.map { it.utc }.toHashSet()
        val fresh = new.filter { it.utc > 1_600_000_000L && it.utc !in have }.sortedBy { it.utc }
        if (fresh.isEmpty()) return 0
        val merged = (_points.value + fresh).sortedBy { it.utc }
        file.writeBytes(merged.fold(ByteArray(0)) { acc, p -> acc + p.toBytes() })
        _points.value = merged
        return fresh.size
    }

    /** The watch's days replace ours for the same date; older ones stay. */
    @Synchronized
    fun setDays(watchDays: List<PowerDay>) {
        val byDay = (_days.value + watchDays).associateBy { it.day }   // later wins
        val list = byDay.values.sortedByDescending { it.day }.take(60)
        _days.value = list
        val a = JSONArray()
        list.forEach { d ->
            a.put(JSONArray(listOf(d.day, d.screenS, d.briSum, d.awakeS, d.deepS, d.gpsS, d.bleS, d.advS, d.buzzS, d.wakes, d.mode)))
        }
        prefs.edit().putString("days", a.toString()).apply()
    }

    @Synchronized
    fun clear() {
        file.delete()
        _points.value = emptyList()
        prefs.edit().remove("days").apply()
        _days.value = emptyList()
    }
}
