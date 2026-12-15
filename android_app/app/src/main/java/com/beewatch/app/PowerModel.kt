package com.beewatch.app

import kotlin.math.max

/**
 * Turns "seconds in each state" into milliamp-hours and battery life.
 *
 * The currents are ESTIMATES for this board (ESP32-S3 + GC9A01 + RYS8830 +
 * MPU-6050), from the parts' datasheets; the measured drain from the
 * battery history is shown next to them. Change them here if you measure
 * your own watch with a USB power meter.
 */
object PowerModel {
    const val SCREEN_BASE_MA = 6.0        // display controller + CPU drawing
    const val BACKLIGHT_MA_PER_PCT = 0.30 // 30 mA at 100 % brightness
    const val AWAKE_MA = 2.5              // screen off, CPU napping, sensor on
    const val DEEP_MA = 0.18              // deep sleep + motion sensor cycling
    const val DEEP_NO_MOTION_MA = 0.08    // deep sleep, motion sensor off (Low)
    const val GPS_MA = 11.0               // RYS8830 tracking
    const val BLE_CONN_MA = 1.2           // extra while the phone is connected
    const val BLE_ADV_MA = 0.35           // extra while advertising
    const val BUZZER_MA = 18.0

    data class Part(val name: String, val mah: Double, val color: Long)

    /** mAh per part for one day. */
    fun parts(d: PowerDay): List<Part> {
        fun mah(s: Long, ma: Double) = s / 3600.0 * ma
        val bri = d.avgBrightness.toDouble()
        return listOf(
            Part("Screen", mah(d.screenS, SCREEN_BASE_MA + BACKLIGHT_MA_PER_PCT * bri), 0xFFFFB300),
            Part("GPS", mah(d.gpsS, GPS_MA), 0xFF22C55E),
            Part("Awake, screen off", mah(d.awakeS, AWAKE_MA), 0xFFA78BFA),
            Part("Deep sleep", mah(d.deepS, if (d.mode == 2) DEEP_NO_MOTION_MA else DEEP_MA), 0xFF64748B),
            Part("Bluetooth", mah(d.bleS, BLE_CONN_MA) + mah(d.advS, BLE_ADV_MA), 0xFF38BDF8),
            Part("Buzzer", mah(d.buzzS, BUZZER_MA), 0xFFF472B6),
        ).sortedByDescending { it.mah }
    }

    /** Average current (mA) over the time the day was tracked. */
    fun averageMa(d: PowerDay): Double {
        val t = d.trackedS
        if (t < 600) return 0.0
        return parts(d).sumOf { it.mah } / (t / 3600.0)
    }

    /**
     * Battery life (hours, full to empty) in each power mode, for a day like
     * [typical] (your real screen time and GPS use). Index: 0 Normal,
     * 1 Performance, 2 Low power, the same as the watch's setting.
     */
    fun lifeByMode(typical: PowerDay?, capacityMah: Int): List<Double> {
        val day = 86400.0
        val screen = (typical?.screenS?.toDouble() ?: 1800.0).coerceAtMost(day)
        val bri = (typical?.avgBrightness ?: 60).toDouble()
        val gps = (typical?.gpsS?.toDouble() ?: 600.0)
        val ble = (typical?.bleS?.toDouble() ?: 300.0)
        val rest = max(0.0, day - screen)
        fun life(mahPerDay: Double) = if (mahPerDay > 0) capacityMah / mahPerDay * 24.0 else 0.0
        val scr = { b: Double -> screen / 3600 * (SCREEN_BASE_MA + BACKLIGHT_MA_PER_PCT * b) }

        // Normal: a few minutes awake after each look, the rest deep sleep
        val normalAwake = (typical?.awakeS?.toDouble() ?: (screen * 1.5)).coerceAtMost(rest)
        val normal = scr(bri) + normalAwake / 3600 * AWAKE_MA + (rest - normalAwake) / 3600 * DEEP_MA +
            gps / 3600 * GPS_MA + ble / 3600 * BLE_CONN_MA + 2 * BLE_ADV_MA
        // Performance: never deep sleep, always visible over Bluetooth, GPS sync 4x a day
        val perf = scr(bri) + rest / 3600 * (AWAKE_MA + BLE_ADV_MA) +
            (gps + 3 * 90) / 3600 * GPS_MA + ble / 3600 * BLE_CONN_MA
        // Low: dimmer, no motion sensor, no logging, GPS only every 3 days
        val low = scr(minOf(bri, 40.0)) + rest / 3600 * DEEP_NO_MOTION_MA + 120.0 / 3 / 3600 * GPS_MA +
            ble / 3600 * BLE_CONN_MA
        return listOf(life(normal), life(perf), life(low))
    }

    /**
     * Measured drain (% per hour) from the battery history: the slope of the
     * most recent stretch without charging, at least 2 hours long.
     */
    fun measuredDrain(points: List<BatteryPoint>): Double? {
        if (points.size < 3) return null
        val seg = ArrayList<BatteryPoint>()
        for (p in points.asReversed()) {
            if (p.charging) { if (seg.isNotEmpty()) break else continue }
            seg.add(p)
            if (seg.size > 1 && seg.first().utc - p.utc > 48 * 3600) break
        }
        if (seg.size < 3 || seg.first().utc - seg.last().utc < 2 * 3600) return null
        // least squares slope of percent against hours
        val t0 = seg.last().utc
        val xs = seg.map { (it.utc - t0) / 3600.0 }
        val ys = seg.map { it.percent.toDouble() }
        val mx = xs.average(); val my = ys.average()
        var num = 0.0; var den = 0.0
        for (i in xs.indices) { num += (xs[i] - mx) * (ys[i] - my); den += (xs[i] - mx) * (xs[i] - mx) }
        if (den <= 0) return null
        val slope = -num / den
        return if (slope > 0.01) slope else null
    }
}
