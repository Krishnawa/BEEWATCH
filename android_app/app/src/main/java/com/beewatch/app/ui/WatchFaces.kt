package com.beewatch.app.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameMillis
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.nativeCanvas
import androidx.compose.ui.graphics.toArgb
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.beewatch.app.WatchLink
import java.util.Calendar
import java.util.Locale
import java.util.TimeZone
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.sin

/*
 * The five watch faces, drawn on the phone the same way the watch draws them
 * (main/ui/page_face.c). Used for the small pictures in Settings and for the
 * live "mirror" that shows what is on your wrist right now.
 *
 * All positions below are in WATCH PIXELS (the watch screen is 240 x 240,
 * centre = 0,0, y grows downwards) and are scaled to the size on the phone,
 * so the layouts match the watch one to one.
 */

/** Face names in the watch's order (face_t in settings.h). */
val FACE_NAMES = listOf("Analog", "Digital", "Hybrid", "Chrono", "Info")
val FACE_INFO = listOf(
    "Classic hands, date, battery and weather.",
    "Big digits with seconds, steps, battery and weather.",
    "Hands plus a small digital time.",
    "Premium analog: sub-dials for steps, battery and satellites, date window, temperature, altitude and coordinates.",
    "Premium digital: sweeping seconds ring, coordinates with fix age, tiles for altitude, temperature, satellites and steps.",
)

/** Everything a face shows. */
data class FaceData(
    val batteryPct: Int = 82,
    val charging: Boolean = false,
    val steps: Long = 6420,
    val goal: Int = 8000,
    val gps: Int = 4,                 // 0 off, 1 starting, 2 searching, 3 = 2D, 4 = 3D
    val sats: Int = 9,
    val inView: Int = 14,
    val hasPos: Boolean = true,
    val live: Boolean = true,
    val lat: Double = 12.97163,
    val lon: Double = 77.59456,
    val altM: Int = 920,
    val ageText: String = "",
    val tempC: Int? = 24,
    val tempIsAir: Boolean = true,
    val h24: Boolean = true,
    val weatherText: String = "Clear",
)

private val DAYS = arrayOf("SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT")
private val MONTHS = arrayOf("JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC")
private const val TEXT = 0xFFF5F5F4
private const val MUTED = 0xFF9CA3AF
private const val DIM = 0xFF1C1F26
private const val HONEY = 0xFFFFB300
private const val GREEN = 0xFF22C55E
private const val RED = 0xFFEF4444

/** A face that ticks (redrawn every frame, like the watch in Smooth mode). */
@Composable
fun AnimatedFace(face: Int, accent: Color, data: FaceData, tzMin: Int, modifier: Modifier) {
    var now by remember { mutableLongStateOf(System.currentTimeMillis()) }
    LaunchedEffect(Unit) {
        while (true) withFrameMillis { now = System.currentTimeMillis() }
    }
    WatchFace(face, accent, data, now, tzMin, modifier)
}

/** The face currently on the watch, with the watch's own numbers. */
@Composable
fun LiveWatchMirror(modifier: Modifier) {
    val cfg by WatchLink.config.collectAsStateWithLifecycle()
    val st by WatchLink.status.collectAsStateWithLifecycle()
    val wx by WatchLink.weather.collectAsStateWithLifecycle()
    val points by WatchLink.repo.points.collectAsStateWithLifecycle()
    val s = st
    val accent = ACCENTS.getOrElse(cfg["acc"]) { ACCENTS[0] }.second
    val data = if (s == null) FaceData(gps = 0, hasPos = false, tempC = null) else {
        val last = points.lastOrNull()
        val live = s.gps >= 3
        // Same rule as the watch: phone weather (air) if under 3 h old, else the sensor chip
        val air = wx?.takeIf { System.currentTimeMillis() - it.second < 3 * 3600_000L }
        FaceData(
            batteryPct = s.batteryPct, charging = s.charging, steps = s.steps, goal = cfg["goal"],
            gps = s.gps, sats = s.satsUsed, inView = s.satsInView,
            hasPos = live || last != null, live = live,
            lat = if (live) s.lat else last?.lat ?: 0.0,
            lon = if (live) s.lon else last?.lon ?: 0.0,
            altM = if (live) s.altM.toInt() else last?.altM ?: 0,
            ageText = if (!live && last != null) ago(System.currentTimeMillis() / 1000 - last.utc) else "",
            tempC = air?.first?.tempC ?: s.chipTempC.takeIf { it > -99 },
            tempIsAir = air != null,
            h24 = cfg["h24"] == 1,
            weatherText = air?.first?.text ?: "",
        )
    }
    AnimatedFace(cfg["face"].coerceIn(0, FACE_NAMES.size - 1), accent, data, cfg["tz"], modifier)
}

private fun ago(s: Long): String = when {
    s < 120 -> "just now"
    s < 3600 -> "${s / 60} min ago"
    s < 2 * 86400 -> "${s / 3600} h ago"
    else -> "${s / 86400} days ago"
}

/** Draw one face at a given moment. */
@Composable
fun WatchFace(face: Int, accent: Color, d: FaceData, nowMs: Long, tzMin: Int, modifier: Modifier) {
    Canvas(modifier.clip(CircleShape).background(Color(0xFF0B0B0F))) {
        val cal = Calendar.getInstance(TimeZone.getTimeZone("UTC")).apply { timeInMillis = nowMs + tzMin * 60_000L }
        val w = FaceDraw(this, accent)
        when (face) {
            1 -> w.digital(d, cal)
            3 -> w.chrono(d, cal)
            4 -> w.info(d, cal)
            else -> w.analog(d, cal, hybrid = face == 2)
        }
    }
}

/** Drawing helpers working in watch pixels. */
private class FaceDraw(val ds: DrawScope, val accent: Color) {
    val k = ds.size.minDimension / 240f
    val c = ds.center

    fun p(x: Float, y: Float) = Offset(c.x + x * k, c.y + y * k)
    fun col(v: Long) = Color(v)

    fun text(s: String, x: Float, y: Float, sizePx: Float, color: Color, bold: Boolean = false) {
        val paint = android.graphics.Paint().apply {
            this.color = color.toArgb(); textSize = sizePx * k; isAntiAlias = true
            isFakeBoldText = bold; textAlign = android.graphics.Paint.Align.CENTER
        }
        // y is the vertical centre of the text, as with LVGL's LV_ALIGN_CENTER
        val fm = paint.fontMetrics
        val base = c.y + y * k - (fm.ascent + fm.descent) / 2
        ds.drawContext.canvas.nativeCanvas.drawText(s, c.x + x * k, base, paint)
    }

    fun ring(diameter: Float, width: Float, color: Color, startDeg: Float, sweep: Float) {
        val r = diameter / 2 * k - width * k / 2
        ds.drawArc(color, startDeg - 90f, sweep, false, Offset(c.x - r, c.y - r), Size(2 * r, 2 * r),
            style = Stroke(width * k, cap = StrokeCap.Round))
    }

    fun ringAt(x: Float, y: Float, diameter: Float, width: Float, color: Color, sweep: Float) {
        val r = diameter / 2 * k - width * k / 2
        val o = p(x, y)
        ds.drawArc(color, -90f, sweep, false, Offset(o.x - r, o.y - r), Size(2 * r, 2 * r),
            style = Stroke(width * k, cap = StrokeCap.Round))
    }

    fun ticks(diameter: Float, minorLen: Float, majorLen: Float, majorW: Float, minor: Color, major: Color) {
        val r = diameter / 2
        for (i in 0 until 60) {
            val a = Math.toRadians(i * 6.0)
            val isMajor = i % 5 == 0
            val len = if (isMajor) majorLen else minorLen
            val sx = sin(a).toFloat(); val cy = -cos(a).toFloat()
            ds.drawLine(if (isMajor) major else minor, p(sx * r, cy * r), p(sx * (r - len), cy * (r - len)),
                (if (isMajor) majorW else 1f) * k)
        }
    }

    fun hand(deg: Float, len: Float, tail: Float, width: Float, color: Color) {
        val a = Math.toRadians(deg.toDouble())
        val sx = sin(a).toFloat(); val cy = -cos(a).toFloat()
        ds.drawLine(color, p(-sx * tail, -cy * tail), p(sx * len, cy * len), width * k, cap = StrokeCap.Round)
    }

    fun box(x: Float, y: Float, w: Float, h: Float, color: Color, radius: Float, border: Color? = null) {
        val tl = p(x - w / 2, y - h / 2)
        ds.drawRoundRect(color, tl, Size(w * k, h * k), CornerRadius(radius * k))
        if (border != null) ds.drawRoundRect(border, tl, Size(w * k, h * k), CornerRadius(radius * k), style = Stroke(1f * k))
    }

    fun angles(cal: Calendar): Triple<Float, Float, Float> {
        val sec = cal.get(Calendar.SECOND) + cal.get(Calendar.MILLISECOND) / 1000f
        val min = cal.get(Calendar.MINUTE) + sec / 60f
        val hr = cal.get(Calendar.HOUR) + min / 60f
        return Triple(hr * 30f, min * 6f, sec * 6f)
    }

    fun hhmm(cal: Calendar, h24: Boolean): String {
        val h = cal.get(Calendar.HOUR_OF_DAY)
        val hh = if (h24) h else if (h % 12 == 0) 12 else h % 12
        return "%02d:%02d".format(Locale.US, hh, cal.get(Calendar.MINUTE))
    }

    fun coords(d: FaceData, decimals: Int) = "%.${decimals}f%s %.${decimals}f%s".format(
        Locale.US, abs(d.lat), if (d.lat >= 0) "N" else "S", abs(d.lon), if (d.lon >= 0) "E" else "W")

    fun stepsShort(n: Long) = when {
        n >= 10000 -> "${n / 1000}k"
        n >= 1000 -> "${n / 1000}.${n % 1000 / 100}k"
        else -> "$n"
    }

    fun gpsColor(d: FaceData) = when {
        d.gps >= 3 -> col(GREEN)
        d.gps == 0 -> col(MUTED)
        else -> col(HONEY)
    }

    // ---- ANALOG / HYBRID ---------------------------------------------------
    fun analog(d: FaceData, cal: Calendar, hybrid: Boolean) {
        ring(238f, 5f, col(DIM), 0f, 360f)
        ring(238f, 5f, accent, 0f, 360f * (d.steps.toFloat() / d.goal.coerceAtLeast(1)).coerceAtMost(1f))
        ticks(214f, 4f, 11f, 3f, col(0xFF4B5563), col(TEXT))
        text("12", 0f, -78f, 20f, col(TEXT)); text("3", 80f, 0f, 20f, col(MUTED))
        text("6", 0f, 80f, 20f, col(MUTED)); text("9", -80f, 0f, 20f, col(MUTED))
        text("${DAYS[cal.get(Calendar.DAY_OF_WEEK) - 1]} ${cal.get(Calendar.DAY_OF_MONTH)}", 0f, -46f, 14f, accent)
        text("${d.batteryPct}%", -44f, 2f, 12f, col(MUTED))
        text(if (d.tempIsAir && d.tempC != null) "${d.tempC}°" else if (d.gps >= 3) "GPS" else "", 44f, 2f, 12f, col(MUTED))
        if (hybrid) {
            box(0f, 46f, 60f, 22f, col(0xFF1F2937), 6f)
            text(hhmm(cal, d.h24), 0f, 46f, 16f, col(TEXT))
        } else {
            text("${d.steps} steps", 0f, 46f, 14f, col(TEXT))
        }
        val (h, m, s) = angles(cal)
        hand(h, 52f, 10f, 7f, col(TEXT))
        hand(m, 82f, 12f, 5f, col(0xFFD1D5DB))
        hand(s, 92f, 18f, 2f, accent)
        ds.drawCircle(col(TEXT), 6f * k, c)
        ds.drawCircle(accent, 3f * k, c)
    }

    // ---- DIGITAL -----------------------------------------------------------
    fun digital(d: FaceData, cal: Calendar) {
        ring(238f, 5f, col(DIM), 0f, 360f)
        ring(238f, 5f, accent, 0f, 360f * (d.steps.toFloat() / d.goal.coerceAtLeast(1)).coerceAtMost(1f))
        text("${DAYS[cal.get(Calendar.DAY_OF_WEEK) - 1]} ${cal.get(Calendar.DAY_OF_MONTH)} ${MONTHS[cal.get(Calendar.MONTH)]}",
            0f, -62f, 16f, col(MUTED))
        text(hhmm(cal, d.h24), -8f, -12f, 64f, col(TEXT), bold = true)
        text("%02d".format(cal.get(Calendar.SECOND)), 86f, -2f, 24f, accent)
        text("${d.steps}", -46f, 44f, 14f, col(TEXT))
        text("${d.batteryPct}%", 46f, 44f, 14f, col(TEXT))
        if (d.tempIsAir && d.tempC != null) text("${d.tempC}°  ${d.weatherText}", 0f, 70f, 14f, col(MUTED))
    }

    // ---- CHRONO (premium analog) ------------------------------------------
    fun subdial(x: Float, y: Float, size: Float, color: Color, fraction: Float, value: String, valueColor: Color, caption: String) {
        val o = p(x, y)
        ds.drawCircle(col(0xFF0E1016), size / 2 * k, o)
        ds.drawCircle(col(0xFF2A2E37), size / 2 * k, o, style = Stroke(1f * k))
        ringAt(x, y, size - 4f, 3f, col(DIM), 360f)
        if (fraction > 0f) ringAt(x, y, size - 4f, 3f, color, 360f * fraction.coerceIn(0f, 1f))
        text(value, x, y - 4f, 14f, valueColor)
        text(caption, x, y + 11f, 10f, col(MUTED))
    }

    fun chrono(d: FaceData, cal: Calendar) {
        val r = 118f * k
        ds.drawCircle(Brush.verticalGradient(listOf(col(0xFF1B1E26), col(0xFF07080B)), c.y - r, c.y + r), r, c)
        ds.drawCircle(col(0xFF3A3F4B), r, c, style = Stroke(2f * k))
        ticks(224f, 5f, 13f, 4f, col(0xFF4B5563), col(0xFFE5E7EB))
        box(-4f, -105f, 3f, 14f, accent, 1f); box(4f, -105f, 3f, 14f, accent, 1f)

        box(0f, -66f, 66f, 20f, col(0xFF0A0B0F), 4f, col(0xFF4B5563))
        text("${DAYS[cal.get(Calendar.DAY_OF_WEEK) - 1]} ${cal.get(Calendar.DAY_OF_MONTH)}", 0f, -66f, 12f, col(TEXT))
        val t = d.tempC?.let { "$it° ${if (d.tempIsAir) "air" else "watch"}" } ?: ""
        text(if (d.hasPos) "$t  ·  ${d.altM} m" else t, 0f, -44f, 12f, col(MUTED))

        val stepsFrac = d.steps.toFloat() / d.goal.coerceAtLeast(1)
        subdial(-54f, 6f, 50f, accent, stepsFrac, stepsShort(d.steps), col(TEXT), "STEPS")
        val batCol = if (d.charging) col(GREEN) else if (d.batteryPct < 15) col(RED) else col(MUTED)
        subdial(54f, 6f, 50f, batCol, d.batteryPct / 100f, "${d.batteryPct}%", col(TEXT), "BATT")
        val g = gpsColor(d)
        subdial(0f, 58f, 50f, g, if (d.gps == 0) 0f else d.sats.coerceAtMost(12) / 12f,
            if (d.gps == 0) "off" else "${d.sats}", g,
            if (d.gps >= 3) (if (d.gps == 4) "3D FIX" else "2D FIX") else "SAT")

        text(if (d.hasPos) coords(d, 4) else "no position yet", 0f, 92f, 12f,
            if (!d.hasPos) col(0xFF4B5563) else if (d.live) col(GREEN) else col(MUTED))

        val (h, m, s) = angles(cal)
        hand(h, 56f, 12f, 7f, col(0xFFF5F5F4))
        hand(m, 88f, 14f, 5f, col(0xFFD1D5DB))
        hand(s, 100f, 22f, 2f, accent)
        ds.drawCircle(col(0xFFE5E7EB), 7f * k, c)
        ds.drawCircle(accent, 3f * k, c)
    }

    // ---- INFO (premium digital) -------------------------------------------
    fun info(d: FaceData, cal: Calendar) {
        val sec = cal.get(Calendar.SECOND) + cal.get(Calendar.MILLISECOND) / 1000f
        ring(236f, 4f, col(DIM), 0f, 360f)
        ring(236f, 4f, accent, 0f, 6f * sec)

        val hr = cal.get(Calendar.HOUR_OF_DAY)
        text("${DAYS[cal.get(Calendar.DAY_OF_WEEK) - 1]} ${cal.get(Calendar.DAY_OF_MONTH)} ${MONTHS[cal.get(Calendar.MONTH)]}  ·  " +
            "${if (d.charging) "⚡" else ""}${d.batteryPct}%", 0f, -82f, 12f, col(MUTED))
        text(hhmm(cal, d.h24), -12f, -44f, 48f, col(TEXT), bold = true)
        text("%02d".format(cal.get(Calendar.SECOND)), 80f, -34f, 20f, accent)
        if (!d.h24) text(if (hr < 12) "AM" else "PM", 80f, -56f, 12f, col(MUTED))

        text(if (d.hasPos) coords(d, 5) else "no position yet", 0f, -6f, 14f,
            if (!d.hasPos) col(0xFF4B5563) else if (d.live) col(GREEN) else col(TEXT))
        val (age, ageCol) = when {
            d.live -> "GPS ${if (d.gps == 4) "3D" else "2D"}" to col(GREEN)
            d.hasPos -> "last fix ${d.ageText}" to col(MUTED)
            d.gps == 0 -> "GPS off" to col(MUTED)
            else -> "searching..." to col(HONEY)
        }
        text(age, 0f, 11f, 12f, ageCol)

        val tiles = listOf(
            Triple("ALT", if (d.hasPos) "${d.altM} m" else "--", col(TEXT)),
            Triple(if (d.tempIsAir) "AIR" else "WATCH", d.tempC?.let { "$it°C" } ?: "--", col(TEXT)),
            Triple("SAT", if (d.gps == 0) "off" else "${d.sats}/${d.inView}", gpsColor(d)),
            Triple("STEPS", if (d.steps >= 10000) "${d.steps / 1000}.${d.steps % 1000 / 100}k" else "${d.steps}",
                if (d.steps >= d.goal) col(GREEN) else col(TEXT)),
        )
        tiles.forEachIndexed { i, (cap, v, vc) ->
            val x = if (i % 2 == 1) 35f else -35f
            val y = if (i / 2 == 1) 68f else 35f
            box(x, y, 66f, 31f, col(0xFF14161C), 8f)
            text(cap, x, y - 8f, 10f, col(MUTED))
            text(v, x, y + 6f, 14f, vc)
        }
    }
}
