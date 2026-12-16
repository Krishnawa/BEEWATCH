package com.beewatch.app.ui

import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.rotate
import androidx.compose.ui.graphics.nativeCanvas
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.beewatch.app.Satellite
import com.beewatch.app.SignalHistory
import com.beewatch.app.WatchLink
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.max
import kotlin.math.sin
import kotlin.math.sqrt

/** One colour per satellite system. */
val SYSTEM_COLORS = listOf(
    Color(0xFF38BDF8), // GPS
    Color(0xFFF472B6), // GLONASS
    Color(0xFFA78BFA), // Galileo
    Color(0xFFFB923C), // BeiDou
    Color(0xFF2DD4BF), // QZSS
    Color(0xFF9CA3AF), // SBAS
)

private data class V3(val x: Double, val y: Double, val z: Double) {
    operator fun plus(o: V3) = V3(x + o.x, y + o.y, z + o.z)
    operator fun times(k: Double) = V3(x * k, y * k, z * k)
    fun dot(o: V3) = x * o.x + y * o.y + z * o.z
}

private fun ecef(latDeg: Double, lonDeg: Double): V3 {
    val la = Math.toRadians(latDeg)
    val lo = Math.toRadians(lonDeg)
    return V3(cos(la) * cos(lo), cos(la) * sin(lo), sin(la))
}

/** The globe camera: turns the world so (viewLat, viewLon) faces us. */
private class Camera(viewLatDeg: Double, viewLonDeg: Double) {
    private val cl = cos(Math.toRadians(viewLonDeg))
    private val sl = sin(Math.toRadians(viewLonDeg))
    private val cp = cos(Math.toRadians(viewLatDeg))
    private val sp = sin(Math.toRadians(viewLatDeg))

    /** x = towards the viewer (depth), y = right, z = up */
    fun view(v: V3): V3 {
        val x1 = v.x * cl + v.y * sl
        val y1 = -v.x * sl + v.y * cl
        return V3(x1 * cp + v.z * sp, y1, -x1 * sp + v.z * cp)
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun SkyScreen() {
    val st by WatchLink.status.collectAsStateWithLifecycle()
    val sky by WatchLink.sky.collectAsStateWithLifecycle()
    val cfg by WatchLink.config.collectAsStateWithLifecycle()
    val state by WatchLink.state.collectAsStateWithLifecycle()
    val connected = state == WatchLink.State.CONNECTED
    var live by remember { mutableStateOf(true) }
    var highlight by remember { mutableStateOf<Int?>(null) }

    // Keep the watch's GPS on while this page is open (like the GPS page on the watch).
    DisposableEffect(connected, live) {
        if (connected && live) WatchLink.launch { WatchLink.gpsLive(true) }
        onDispose { if (connected) WatchLink.launch { WatchLink.gpsLive(false) } }
    }

    val anim = rememberInfiniteTransition(label = "sky")
    val spin by anim.animateFloat(0f, 1f, infiniteRepeatable(tween(40000, easing = LinearEasing)), label = "spin")
    val flow by anim.animateFloat(0f, 1f, infiniteRepeatable(tween(900, easing = LinearEasing)), label = "flow")
    val pulse by anim.animateFloat(0f, 1f, infiniteRepeatable(tween(1800, easing = LinearEasing), RepeatMode.Restart), label = "pulse")

    val s = st
    val fix = s != null && s.hasFix
    val preview = sky.isEmpty()
    val sats = if (preview) previewSats((spin * 40).toDouble()) else sky
    val lat = if (fix) s!!.lat else 12.9716
    val lon = if (fix) s!!.lon else 77.5946
    val good = if (fix) Good else if (s != null && s.gps >= 1) Honey else Muted

    Column(
        Modifier.verticalScroll(rememberScrollState()).padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text("Satellites", fontSize = 26.sp, fontWeight = FontWeight.Bold)
                Text(
                    when {
                        !connected -> "Watch not connected - showing a preview"
                        preview -> "Waiting for the watch's GPS..."
                        else -> "${sats.count { it.used }} used of ${sats.size} in view" + if (s?.simulated == true) "  (GPS demo)" else ""
                    },
                    color = Muted, fontSize = 13.sp,
                )
            }
            Text(
                s?.gpsText?.uppercase() ?: "OFFLINE", color = Color.Black, fontWeight = FontWeight.Bold, fontSize = 12.sp,
                modifier = Modifier.background(good, RoundedCornerShape(10.dp)).padding(horizontal = 10.dp, vertical = 4.dp),
            )
        }

        // ---- the globe
        Box(
            Modifier.fillMaxWidth().aspectRatio(1f)
                .background(Brush.radialGradient(listOf(Color(0xFF0B1730), Color(0xFF05070C))), RoundedCornerShape(28.dp)),
        ) {
            Canvas(Modifier.fillMaxWidth().aspectRatio(1f)) {
                drawGlobe(lat, lon, sats, spin, flow, pulse, fix)
            }
            if (preview) {
                Text(
                    "PREVIEW", color = Honey.copy(alpha = 0.8f), fontSize = 11.sp, fontWeight = FontWeight.Bold,
                    modifier = Modifier.align(Alignment.TopEnd).padding(14.dp),
                )
            }
            // legend
            Row(Modifier.align(Alignment.BottomCenter).padding(10.dp), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                Satellite.SYSTEMS.forEachIndexed { i, name ->
                    if (sats.any { it.system == i }) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Box(Modifier.size(8.dp).background(SYSTEM_COLORS[i], RoundedCornerShape(50)))
                            Text(" $name", fontSize = 10.sp, color = Muted)
                        }
                    }
                }
            }
        }

        // ---- live numbers
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            Gauge("SPEED", if (fix) "%.0f".format(s!!.speedKmh) else "--", "km/h", Modifier.weight(1f), good)
            Gauge("ALTITUDE", if (fix) "%.0f".format(s!!.altM) else "--", "m", Modifier.weight(1f), good)
        }
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            Card(Modifier.weight(1f), shape = RoundedCornerShape(22.dp), colors = CardDefaults.cardColors(containerColor = CardBg)) {
                Column(Modifier.padding(14.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                    Text("HEADING", color = Muted, fontSize = 11.sp, letterSpacing = 2.sp)
                    Compass(if (fix) s!!.courseDeg.toFloat() else 0f, fix && s!!.speedKmh >= 3, Modifier.size(110.dp))
                }
            }
            Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Gauge("SATELLITES", "${s?.satsUsed ?: 0}/${s?.satsInView ?: 0}", "used / seen", Modifier.fillMaxWidth(), good)
                Gauge(
                    "ACCURACY (HDOP)", if (fix) "%.1f".format(s!!.hdop) else "--",
                    if (fix) hdopRating(s!!.hdop).first + " - lower is better" else "lower is better",
                    Modifier.fillMaxWidth(), if (fix) hdopRating(s!!.hdop).second else good,
                )
            }
        }
        Card(shape = RoundedCornerShape(22.dp), colors = CardDefaults.cardColors(containerColor = if (fix) Color(0xFF0B2A17) else CardBg)) {
            Column(Modifier.padding(16.dp).fillMaxWidth()) {
                Text("COORDINATES", color = Muted, fontSize = 11.sp, letterSpacing = 2.sp)
                Text(
                    if (fix) "%.6f° %s\n%.6f° %s".format(abs(s!!.lat), if (s.lat >= 0) "N" else "S", abs(s.lon), if (s.lon >= 0) "E" else "W")
                    else "no fix yet",
                    fontFamily = FontFamily.Monospace, fontSize = 20.sp, color = if (fix) Good else Muted,
                    modifier = Modifier.padding(top = 4.dp),
                )
            }
        }

        // ---- signal strength per satellite, now
        Card(shape = RoundedCornerShape(22.dp), colors = CardDefaults.cardColors(containerColor = CardBg)) {
            Column(Modifier.padding(14.dp)) {
                Text("Signal strength now", fontWeight = FontWeight.SemiBold)
                Text(
                    "C/N0 in dB-Hz, strongest first. Filled dot = used for the position, ring = only tracked." +
                        if (preview) "  (preview)" else "",
                    color = Muted, fontSize = 12.sp,
                )
                SatelliteList(sats.sortedWith(compareByDescending<Satellite> { it.snr }.thenBy { it.system }.thenBy { it.number }))
            }
        }

        // ---- signal strength over time (antenna comparison)
        SignalTrendCard(highlight, { highlight = if (highlight == it) null else it }, connected)

        // ---- how to read the numbers
        ReadingGuide()

        FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            FilterChip(
                selected = live, enabled = connected, onClick = { live = !live },
                label = { Text("Live GPS on watch") },
                colors = FilterChipDefaults.filterChipColors(selectedContainerColor = Good, selectedLabelColor = Color.Black),
            )
            FilterChip(
                selected = cfg["sim"] == 1, enabled = connected,
                onClick = { WatchLink.launch { WatchLink.gpsDemo(cfg["sim"] != 1) } },
                label = { Text("GPS demo (indoors)") },
                colors = FilterChipDefaults.filterChipColors(selectedContainerColor = Honey, selectedLabelColor = Color.Black),
            )
        }
        Text(
            "Live GPS uses the watch battery faster; it switches off when you leave this page. " +
                "GPS demo makes the watch invent a ride so you can try every screen without a sky view.",
            color = Muted, fontSize = 12.sp,
        )
    }
}

@Composable
private fun Gauge(title: String, value: String, unit: String, modifier: Modifier, color: Color) {
    Card(modifier, shape = RoundedCornerShape(22.dp), colors = CardDefaults.cardColors(containerColor = CardBg)) {
        Column(Modifier.padding(14.dp)) {
            Text(title, color = Muted, fontSize = 11.sp, letterSpacing = 2.sp)
            Text(value, fontSize = 30.sp, fontWeight = FontWeight.Bold, color = if (value == "--") Muted else Color.White)
            Text(unit, color = color, fontSize = 11.sp)
        }
    }
}

/** A compass rose that turns so the heading is at the top. */
@Composable
private fun Compass(heading: Float, moving: Boolean, modifier: Modifier) {
    Box(modifier, contentAlignment = Alignment.Center) {
        Canvas(Modifier.size(110.dp)) {
            val r = size.minDimension / 2
            drawCircle(Color(0xFF0F172A), r)
            drawCircle(Color(0xFF1E293B), r, style = Stroke(2f))
            rotate(-heading) {
                for (d in 0 until 360 step 15) {
                    val a = Math.toRadians(d.toDouble())
                    val len = if (d % 90 == 0) 12f else if (d % 45 == 0) 8f else 4f
                    val o = Offset(center.x + (r - 2) * sin(a).toFloat(), center.y - (r - 2) * cos(a).toFloat())
                    val i = Offset(center.x + (r - 2 - len) * sin(a).toFloat(), center.y - (r - 2 - len) * cos(a).toFloat())
                    drawLine(if (d == 0) Bad else Color(0xFF64748B), i, o, strokeWidth = if (d % 90 == 0) 3f else 1.5f)
                }
                // north arrow
                val n = Path().apply {
                    moveTo(center.x, center.y - r * 0.62f)
                    lineTo(center.x - r * 0.12f, center.y)
                    lineTo(center.x + r * 0.12f, center.y)
                    close()
                }
                drawPath(n, Bad)
                val sth = Path().apply {
                    moveTo(center.x, center.y + r * 0.62f)
                    lineTo(center.x - r * 0.12f, center.y)
                    lineTo(center.x + r * 0.12f, center.y)
                    close()
                }
                drawPath(sth, Color(0xFF475569))
            }
            // our direction marker at the top
            val m = Path().apply {
                moveTo(center.x, 2f)
                lineTo(center.x - 7f, 16f)
                lineTo(center.x + 7f, 16f)
                close()
            }
            drawPath(m, if (moving) Honey else Muted)
        }
        Text(
            "%03d°".format(((heading.toInt() % 360) + 360) % 360), fontWeight = FontWeight.Bold,
            color = if (moving) Honey else Muted, fontSize = 14.sp,
            modifier = Modifier.background(Color(0xCC0F172A), RoundedCornerShape(6.dp)).padding(horizontal = 4.dp),
        )
    }
}

// ---------------------------------------------------------------- reading the numbers

private val Fine = Color(0xFF86EFAC)

/** Signal strength band (C/N0, dB-Hz): above 40 strong, 30-40 fine, 25-30 marginal, below 25 weak. */
fun snrBand(dbHz: Int): Pair<String, Color> = when {
    dbHz <= 0 -> "not heard" to Muted
    dbHz > 40 -> "strong" to Good
    dbHz >= 30 -> "fine" to Fine
    dbHz >= 25 -> "marginal" to Honey
    else -> "weak" to Bad
}

/** HDOP: under 1 excellent, 1-2 good, 2-5 moderate, above 5 poor. */
fun hdopRating(h: Double): Pair<String, Color> = when {
    h <= 0.0 -> "--" to Muted
    h < 1.0 -> "excellent" to Good
    h <= 2.0 -> "good" to Fine
    h <= 5.0 -> "moderate" to Honey
    else -> "poor" to Bad
}

private const val CN0_MAX = 55f

private fun textPaint(size: Float, color: Int, align: android.graphics.Paint.Align = android.graphics.Paint.Align.LEFT) =
    android.graphics.Paint().apply {
        this.color = color; textSize = size; textAlign = align; isAntiAlias = true
    }

/** One row per satellite: "GPS 7", raw ID if different, a bar to 55 dB-Hz, the value. */
@Composable
private fun SatelliteList(sats: List<Satellite>) {
    Column(Modifier.padding(top = 10.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
        if (sats.isEmpty()) Text("No satellites yet", color = Muted, fontSize = 13.sp)
        for (s in sats) {
            val col = SYSTEM_COLORS.getOrElse(s.system) { Muted }
            val (band, bandCol) = snrBand(s.snr)
            Row(verticalAlignment = Alignment.CenterVertically) {
                Box(
                    Modifier.size(10.dp).then(
                        if (s.used) Modifier.background(col, RoundedCornerShape(50))
                        else Modifier.border(1.5.dp, col, RoundedCornerShape(50)),
                    ),
                )
                Text(" ${s.label}", fontSize = 13.sp, fontWeight = FontWeight.SemiBold, modifier = Modifier.width(100.dp))
                Text(s.rawIdNote, fontSize = 10.sp, color = Muted, modifier = Modifier.width(44.dp))
                Box(Modifier.weight(1f).height(10.dp).background(Color(0xFF262A35), RoundedCornerShape(5.dp))) {
                    val f = (s.snr.coerceIn(0, CN0_MAX.toInt()) / CN0_MAX)
                    if (f > 0f) {
                        Box(
                            Modifier.fillMaxWidth(f).height(10.dp)
                                .background(col.copy(alpha = if (s.used) 1f else 0.45f), RoundedCornerShape(5.dp)),
                        )
                    }
                }
                Column(Modifier.width(74.dp), horizontalAlignment = Alignment.End) {
                    Text(
                        if (s.snr > 0) "${s.snr} dB-Hz" else "--", fontSize = 12.sp,
                        fontFamily = FontFamily.Monospace, color = bandCol,
                    )
                    Text(band, fontSize = 9.sp, color = bandCol.copy(alpha = 0.8f))
                }
            }
        }
    }
}

/** C/N0 of every satellite over time, plus the average of the 4 strongest (white line). */
@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun SignalTrendCard(highlight: Int?, onPick: (Int) -> Unit, connected: Boolean) {
    val samples by SignalHistory.samples.collectAsStateWithLifecycle()
    var windowMin by remember { mutableStateOf(5) }
    val now = samples.lastOrNull()?.t ?: System.currentTimeMillis()
    val from = now - windowMin * 60_000L
    val inWin = samples.filter { it.t >= from }
    val last = samples.lastOrNull()
    val winTop4 = inWin.filter { it.top4 > 0f }.map { it.top4 }.let { if (it.isEmpty()) 0.0 else it.average() }

    Card(shape = RoundedCornerShape(22.dp), colors = CardDefaults.cardColors(containerColor = CardBg)) {
        Column(Modifier.padding(14.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text("Signal over time", fontWeight = FontWeight.SemiBold)
                    Text("For comparing antennas: same place, same time window", color = Muted, fontSize = 12.sp)
                }
                TextButton(onClick = { SignalHistory.clear() }, enabled = samples.isNotEmpty()) { Text("Clear") }
            }
            if (last != null) {
                Text(
                    "Strongest 4 now: %.1f dB-Hz   ·   %d-min average: %.1f dB-Hz".format(last.top4, windowMin, winTop4),
                    fontSize = 13.sp, fontFamily = FontFamily.Monospace, color = snrBand(last.top4.toInt()).second,
                    modifier = Modifier.padding(top = 6.dp),
                )
                Text("${last.heard} heard, ${last.used} used", color = Muted, fontSize = 12.sp)
            }

            Canvas(Modifier.fillMaxWidth().height(230.dp).padding(top = 8.dp)) {
                val left = 58f
                val bottom = 30f
                val w = size.width - left - 8f
                val h = size.height - bottom - 6f
                val top = 6f
                fun y(v: Float) = top + (1f - v.coerceIn(0f, CN0_MAX) / CN0_MAX) * h
                fun x(t: Long) = left + w * ((t - from).toFloat() / (windowMin * 60_000f))

                // quality bands
                drawRect(Good.copy(alpha = 0.10f), Offset(left, y(CN0_MAX)), Size(w, y(40f) - y(CN0_MAX)))
                drawRect(Fine.copy(alpha = 0.05f), Offset(left, y(40f)), Size(w, y(30f) - y(40f)))
                drawRect(Bad.copy(alpha = 0.08f), Offset(left, y(25f)), Size(w, y(0f) - y(25f)))
                // grid + y labels
                val lab = textPaint(20f, android.graphics.Color.GRAY, android.graphics.Paint.Align.RIGHT)
                for (v in 0..50 step 10) {
                    drawLine(Color(0x22FFFFFF), Offset(left, y(v.toFloat())), Offset(left + w, y(v.toFloat())), 1f)
                    drawContext.canvas.nativeCanvas.drawText("$v", left - 8f, y(v.toFloat()) + 7f, lab)
                }
                for (v in listOf(25f, 30f, 40f)) {
                    drawLine(
                        snrBand(v.toInt() + 1).second.copy(alpha = 0.5f), Offset(left, y(v)), Offset(left + w, y(v)), 1.2f,
                        pathEffect = PathEffect.dashPathEffect(floatArrayOf(6f, 6f)),
                    )
                }
                drawContext.canvas.nativeCanvas.save()
                drawContext.canvas.nativeCanvas.rotate(-90f, 14f, top + h / 2)
                drawContext.canvas.nativeCanvas.drawText(
                    "dB-Hz", 14f, top + h / 2 + 6f, textPaint(19f, android.graphics.Color.GRAY, android.graphics.Paint.Align.CENTER),
                )
                drawContext.canvas.nativeCanvas.restore()
                // x labels
                val xl = textPaint(19f, android.graphics.Color.GRAY, android.graphics.Paint.Align.CENTER)
                drawContext.canvas.nativeCanvas.drawText("-$windowMin min", left + 30f, size.height - 4f, xl)
                drawContext.canvas.nativeCanvas.drawText(
                    if (windowMin % 2 == 0) "-${windowMin / 2} min" else "-%.1f min".format(windowMin / 2f),
                    left + w / 2, size.height - 4f, xl,
                )
                drawContext.canvas.nativeCanvas.drawText("now", left + w - 20f, size.height - 4f, xl)

                if (inWin.size < 2) {
                    drawContext.canvas.nativeCanvas.drawText(
                        if (connected) "Collecting... keep this page open" else "Connect the watch to record signals",
                        left + w / 2, top + h / 2, textPaint(24f, android.graphics.Color.LTGRAY, android.graphics.Paint.Align.CENTER),
                    )
                    return@Canvas
                }

                fun line(values: (SignalHistory.Sample) -> Float?, col: Color, width: Float) {
                    val p = Path()
                    var prevT = Long.MIN_VALUE
                    var open = false
                    for (smp in inWin) {
                        val v = values(smp)
                        if (v == null || v <= 0f) { open = false; continue }
                        if (open && smp.t - prevT > 15_000L) open = false   // gap in the data
                        if (open) p.lineTo(x(smp.t), y(v)) else p.moveTo(x(smp.t), y(v))
                        open = true
                        prevT = smp.t
                    }
                    drawPath(p, col, style = Stroke(width, cap = StrokeCap.Round))
                }

                val keys = inWin.flatMap { it.snr.keys }.toSet()
                for (k in keys) {
                    if (k == highlight) continue
                    val c = SYSTEM_COLORS.getOrElse(k shr 8) { Muted }
                    line({ it.snr[k]?.toFloat() }, c.copy(alpha = if (highlight == null) 0.55f else 0.12f), 2f)
                }
                if (highlight != null && highlight in keys) {
                    line({ it.snr[highlight]?.toFloat() }, SYSTEM_COLORS.getOrElse(highlight shr 8) { Muted }, 4f)
                }
                line({ it.top4 }, Color.White.copy(alpha = if (highlight == null) 1f else 0.5f), 3.5f)
            }

            // key: white line + one chip per satellite heard in this window (tap to pick it out)
            Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.padding(top = 4.dp)) {
                Box(Modifier.width(18.dp).height(3.dp).background(Color.White))
                Text("  average of the 4 strongest", fontSize = 11.sp, color = Muted)
                Spacer(Modifier.width(12.dp))
                Satellite.SYSTEMS.forEachIndexed { i, name ->
                    if (inWin.any { smp -> smp.snr.keys.any { it shr 8 == i } }) {
                        Box(Modifier.size(8.dp).background(SYSTEM_COLORS[i], RoundedCornerShape(50)))
                        Text(" $name  ", fontSize = 10.sp, color = Muted)
                    }
                }
            }
            // No samples in the window (page just opened, no watch data yet, or after Clear):
            // there is nothing to list, so this must not assume a last sample exists.
            val lastSnr = inWin.lastOrNull()?.snr ?: emptyMap()
            val chipKeys = inWin.flatMap { it.snr.keys }.toSet().sortedByDescending { lastSnr[it] ?: 0 }
            if (chipKeys.isNotEmpty()) {
                Text("Tap a satellite to highlight it:", color = Muted, fontSize = 11.sp, modifier = Modifier.padding(top = 6.dp))
                FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    for (k in chipKeys) {
                        val sat = SignalHistory.seen[k] ?: continue
                        val col = SYSTEM_COLORS.getOrElse(sat.system) { Muted }
                        val v = lastSnr[k]
                        Text(
                            "${sat.label}  ${v ?: "--"}",
                            fontSize = 11.sp, fontFamily = FontFamily.Monospace,
                            color = if (highlight == k) Color.Black else col,
                            modifier = Modifier
                                .background(if (highlight == k) col else Color(0xFF1F2330), RoundedCornerShape(8.dp))
                                .clickable { onPick(k) }
                                .padding(horizontal = 8.dp, vertical = 4.dp),
                        )
                    }
                }
            }
            FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.padding(top = 6.dp)) {
                for (m in listOf(2, 5, 10, 30)) {
                    FilterChip(
                        selected = windowMin == m, onClick = { windowMin = m },
                        label = { Text("$m min") },
                        colors = FilterChipDefaults.filterChipColors(selectedContainerColor = Honey, selectedLabelColor = Color.Black),
                    )
                }
            }
        }
    }
}

/** The legend for the numbers on this page. */
@Composable
private fun ReadingGuide() {
    @Composable
    fun line(col: Color, range: String, meaning: String) {
        Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.padding(vertical = 2.dp)) {
            Box(Modifier.size(10.dp).background(col, RoundedCornerShape(3.dp)))
            Text("  $range", fontFamily = FontFamily.Monospace, fontSize = 13.sp, modifier = Modifier.width(150.dp))
            Text(meaning, fontSize = 13.sp, color = col)
        }
    }
    Card(shape = RoundedCornerShape(22.dp), colors = CardDefaults.cardColors(containerColor = CardBg)) {
        Column(Modifier.padding(14.dp).fillMaxWidth()) {
            Text("How to read the numbers", fontWeight = FontWeight.SemiBold)
            Text(
                "Signal strength (C/N0, dB-Hz): higher is better",
                color = Muted, fontSize = 12.sp, modifier = Modifier.padding(top = 8.dp, bottom = 2.dp),
            )
            line(Good, "above 40", "strong")
            line(Fine, "30 to 40", "fine")
            line(Honey, "25 to 30", "marginal")
            line(Bad, "below 25", "weak")
            Text(
                "Accuracy (HDOP): lower is better",
                color = Muted, fontSize = 12.sp, modifier = Modifier.padding(top = 10.dp, bottom = 2.dp),
            )
            line(Good, "under 1", "excellent")
            line(Fine, "1 to 2", "good")
            line(Honey, "2 to 5", "moderate")
            line(Bad, "above 5", "poor")
            Text(
                "Satellite names: the number after the name is the satellite's own number in its system " +
                    "(GLONASS slot, QZSS 1-10, SBAS PRN). When the GPS module sends a different ID, it is shown in grey next to it.",
                color = Muted, fontSize = 11.sp, modifier = Modifier.padding(top = 10.dp),
            )
        }
    }
}

/** Draws the Earth, the observer, the satellites and the signal lines. */
private fun DrawScope.drawGlobe(
    lat: Double, lon: Double, sats: List<Satellite>,
    spin: Float, flow: Float, pulse: Float, fix: Boolean,
) {
    val c = center
    val R = size.minDimension * 0.26f
    val orbit = 1.62
    // the camera swings gently around the observer
    val cam = Camera(lat * 0.65 + 12.0, lon + 32.0 * sin(spin * 2 * PI))

    fun project(v: V3): Pair<Offset, Double> {
        val p = cam.view(v)
        return Offset(c.x + (p.y * R).toFloat(), c.y - (p.z * R).toFloat()) to p.x
    }

    // stars
    val rnd = java.util.Random(7)
    repeat(90) { i ->
        val x = rnd.nextFloat() * size.width
        val y = rnd.nextFloat() * size.height
        val tw = 0.35f + 0.65f * abs(sin(spin * 40 + i * 1.7f))
        drawCircle(Color.White.copy(alpha = 0.55f * tw), if (i % 9 == 0) 2.2f else 1.2f, Offset(x, y))
    }

    // atmosphere glow + ocean
    drawCircle(Brush.radialGradient(listOf(Color(0x5538BDF8), Color(0x0038BDF8)), c, R * 1.35f), R * 1.35f, c)
    drawCircle(
        Brush.radialGradient(listOf(Color(0xFF1D4ED8), Color(0xFF0B2559), Color(0xFF030B1F)), Offset(c.x - R * 0.35f, c.y - R * 0.35f), R * 1.5f),
        R, c,
    )

    // graticule (latitude / longitude lines), front side only
    val grid = Color(0xFF7DD3FC)
    for (la in -60..60 step 30) {
        var prev: Pair<Offset, Double>? = null
        for (lo in 0..360 step 6) {
            val cur = project(ecef(la.toDouble(), lo.toDouble()))
            if (prev != null && prev.second > 0 && cur.second > 0) {
                drawLine(grid.copy(alpha = (0.10 + 0.25 * cur.second).toFloat()), prev.first, cur.first, 1.2f)
            }
            prev = cur
        }
    }
    for (lo in 0 until 360 step 30) {
        var prev: Pair<Offset, Double>? = null
        for (la in -90..90 step 6) {
            val cur = project(ecef(la.toDouble(), lo.toDouble()))
            if (prev != null && prev.second > 0 && cur.second > 0) {
                drawLine(grid.copy(alpha = (0.10 + 0.25 * cur.second).toFloat()), prev.first, cur.first, 1.2f)
            }
            prev = cur
        }
    }
    // rim light
    drawCircle(Color(0x887DD3FC), R, c, style = Stroke(2f))

    // decorative orbit rings (three tilted circles at satellite height)
    for (k in 0 until 3) {
        val tilt = Math.toRadians(55.0)
        val raan = Math.toRadians(k * 120.0 + spin * 360.0 * 0.05)
        val path = Path()
        var first = true
        for (step in 0..96) {
            val u = step / 96.0 * 2 * PI
            val x0 = cos(u)
            val y0 = sin(u) * cos(tilt)
            val z0 = sin(u) * sin(tilt)
            val v = V3(x0 * cos(raan) - y0 * sin(raan), x0 * sin(raan) + y0 * cos(raan), z0) * orbit
            val (o, _) = project(v)
            if (first) path.moveTo(o.x, o.y) else path.lineTo(o.x, o.y)
            first = false
        }
        drawPath(path, Color(0x22A5F3FC), style = Stroke(1.2f))
    }

    // observer frame (east, north, up)
    val O = ecef(lat, lon)
    val la = Math.toRadians(lat)
    val lo = Math.toRadians(lon)
    val E = V3(-sin(lo), cos(lo), 0.0)
    val N = V3(-sin(la) * cos(lo), -sin(la) * sin(lo), cos(la))
    val (obs, obsDepth) = project(O)

    data class Placed(val s: Satellite, val at: Offset, val depth: Double, val hidden: Boolean)
    val placed = sats.map { s ->
        val el = Math.toRadians(s.elevation.toDouble())
        val az = Math.toRadians(s.azimuth.toDouble())
        val d = E * (cos(el) * sin(az)) + N * (cos(el) * cos(az)) + O * sin(el)
        val od = O.dot(d)
        val k = -od + sqrt(od * od + orbit * orbit - 1.0)
        val (p, depth) = project(O + d * k)
        val dist = sqrt(((p.x - c.x) * (p.x - c.x) + (p.y - c.y) * (p.y - c.y)).toDouble())
        Placed(s, p, depth, depth < 0 && dist < R)   // behind the Earth
    }

    // signal lines: animated dashes flowing from the satellites down to you
    for (pl in placed) {
        if (!pl.s.used || pl.hidden) continue
        val col = SYSTEM_COLORS.getOrElse(pl.s.system) { Muted }
        drawLine(col.copy(alpha = 0.18f), pl.at, obs, strokeWidth = 5f)
        drawLine(
            col.copy(alpha = 0.9f), pl.at, obs, strokeWidth = 2f, cap = StrokeCap.Round,
            pathEffect = PathEffect.dashPathEffect(floatArrayOf(10f, 14f), -flow * 24f),
        )
    }

    // satellites
    for (pl in placed) {
        val col = SYSTEM_COLORS.getOrElse(pl.s.system) { Muted }
        val a = if (pl.hidden) 0.25f else if (pl.s.used) 1f else 0.55f
        if (pl.s.used && !pl.hidden) drawCircle(col.copy(alpha = 0.25f), 13f, pl.at)
        // body + solar panels
        drawLine(col.copy(alpha = a * 0.8f), Offset(pl.at.x - 11f, pl.at.y), Offset(pl.at.x + 11f, pl.at.y), strokeWidth = 4f)
        drawCircle(col.copy(alpha = a), 4.5f, pl.at)
        drawCircle(Color.White.copy(alpha = a * 0.9f), 1.8f, pl.at)
        if (!pl.hidden) {
            drawContext.canvas.nativeCanvas.drawText(
                pl.s.label, pl.at.x, pl.at.y - 12f,
                android.graphics.Paint().apply {
                    color = android.graphics.Color.argb((a * 200).toInt(), 230, 230, 230)
                    textSize = 19f
                    textAlign = android.graphics.Paint.Align.CENTER
                    isAntiAlias = true
                },
            )
        }
    }

    // you (pulsing beacon)
    if (obsDepth > 0) {
        val col = if (fix) Good else Honey
        drawCircle(col.copy(alpha = (1f - pulse) * 0.6f), 6f + pulse * 26f, obs, style = Stroke(3f))
        drawCircle(col, 6f, obs)
        drawCircle(Color.White, 2.5f, obs)
    }
}

/** Pretend satellites for the preview (no watch / no data yet). */
private fun previewSats(t: Double): List<Satellite> = List(14) { i ->
    val ph = i * 0.9 + t * 0.02 * (1 + i % 3)
    val el = (75 * abs(sin(ph))).toInt() + 5
    Satellite(
        system = listOf(0, 0, 0, 1, 1, 2, 2, 4, 0, 2, 1, 0, 5, 3)[i],
        prn = listOf(3, 7, 11, 68, 75, 5, 12, 194, 22, 30, 82, 27, 127, 19)[i],
        elevation = el,
        azimuth = ((i * 47 + t * 3).toInt()) % 360,
        snr = 20 + el / 3,
        used = el > 20,
    )
}
