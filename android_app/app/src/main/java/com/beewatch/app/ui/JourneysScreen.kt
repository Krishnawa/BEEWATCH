package com.beewatch.app.ui

import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.CloudDownload
import androidx.compose.material.icons.filled.FileDownload
import androidx.compose.material.icons.filled.TableChart
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.beewatch.app.Journey
import com.beewatch.app.TrackPoint
import com.beewatch.app.WatchLink
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import kotlin.math.cos

private val DAY = SimpleDateFormat("EEEE, d MMMM yyyy", Locale.getDefault())
private val TIME = SimpleDateFormat("HH:mm", Locale.getDefault())
private val FULL = SimpleDateFormat("d MMM yyyy  HH:mm:ss", Locale.getDefault())

/** The Journeys tab: a list of journeys, newest first; tap one for its page. */
@Composable
fun JourneysScreen() {
    val all by WatchLink.repo.points.collectAsStateWithLifecycle()
    val st by WatchLink.status.collectAsStateWithLifecycle()
    val sync by WatchLink.sync.collectAsStateWithLifecycle()
    val journeys = remember(all) { Journey.split(all).reversed() }
    var openStart by rememberSaveable { mutableStateOf<Long?>(null) }

    val open = journeys.firstOrNull { it.startUtc == openStart }
    if (open != null) {
        BackHandler { openStart = null }
        JourneyPage(open, journeys.size - journeys.indexOf(open)) { openStart = null }
        return
    }

    LazyColumn(
        Modifier.fillMaxSize(),
        contentPadding = androidx.compose.foundation.layout.PaddingValues(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        item {
            // header: today's journeys on a map + the watch's live position
            val today = journeys.filter { DAY.format(Date(it.startUtc * 1000)) == DAY.format(Date()) }
            Card(shape = RoundedCornerShape(24.dp), colors = CardDefaults.cardColors(containerColor = CardBg)) {
                Box {
                    TrackMap(
                        tracks = (if (today.isNotEmpty()) today else journeys.take(1)).map { it.points },
                        live = st,
                        modifier = Modifier.fillMaxWidth().height(240.dp).clip(RoundedCornerShape(24.dp)),
                        fitKey = journeys.size,
                        showDots = false,
                    )
                    Text(
                        if (today.isNotEmpty()) "Today: ${today.size} journey${if (today.size > 1) "s" else ""}, %.1f km".format(today.sumOf { it.distanceKm })
                        else "Latest journey",
                        modifier = Modifier.align(Alignment.TopStart).padding(12.dp)
                            .background(Color(0xCC0B0B0F), RoundedCornerShape(12.dp)).padding(horizontal = 10.dp, vertical = 4.dp),
                        fontSize = 13.sp, fontWeight = FontWeight.SemiBold,
                    )
                }
            }
        }
        item {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text("Journeys", fontSize = 26.sp, fontWeight = FontWeight.Bold)
                    Text(
                        "${journeys.size} journeys, ${all.size} points, %.1f km in total".format(journeys.sumOf { it.distanceKm }),
                        color = Muted, fontSize = 13.sp,
                    )
                }
                OutlinedButton(onClick = { WatchLink.launch { WatchLink.syncLog() } }, enabled = sync == null) {
                    Icon(Icons.Filled.CloudDownload, null, Modifier.size(18.dp))
                    Text(if (sync == null) "  Download" else "  " + sync)
                }
            }
            Text("A new journey starts after a pause of more than 30 minutes.", color = Muted, fontSize = 12.sp)
        }
        if (journeys.isEmpty()) {
            item {
                Text(
                    "No journeys yet. Set a logging interval in Settings (watch), carry the watch, then tap Download.",
                    color = Muted, modifier = Modifier.padding(top = 24.dp),
                )
            }
        }
        var lastDay = ""
        journeys.forEachIndexed { idx, j ->
            val day = DAY.format(Date(j.startUtc * 1000))
            if (day != lastDay) {
                lastDay = day
                item(key = "d$day") {
                    Text(day, color = Honey, fontWeight = FontWeight.SemiBold, modifier = Modifier.padding(top = 8.dp))
                }
            }
            item(key = j.startUtc) {
                JourneyCard(j, journeys.size - idx, TRACK_COLORS[(journeys.size - idx - 1) % TRACK_COLORS.size]) {
                    openStart = j.startUtc
                }
            }
        }
    }
}

@Composable
private fun JourneyCard(j: Journey, number: Int, color: Long, onClick: () -> Unit) {
    Card(
        Modifier.fillMaxWidth().clickable(onClick = onClick),
        shape = RoundedCornerShape(22.dp),
        colors = CardDefaults.cardColors(containerColor = CardBg),
    ) {
        Row(Modifier.padding(14.dp), verticalAlignment = Alignment.CenterVertically) {
            RouteThumb(j.points, Color(color), Modifier.size(76.dp))
            Column(Modifier.weight(1f).padding(start = 14.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text("Journey $number", fontWeight = FontWeight.Bold, fontSize = 17.sp)
                    if (j.demo) Badge("DEMO", Honey)
                }
                Text(
                    "${TIME.format(Date(j.startUtc * 1000))} - ${TIME.format(Date(j.endUtc * 1000))}  (${duration(j.durationS)})",
                    color = Muted, fontSize = 13.sp,
                )
                Row(Modifier.padding(top = 6.dp), horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                    Stat("%.2f".format(j.distanceKm), "km")
                    Stat("%.0f".format(j.avgSpeedKmh), "km/h avg")
                    Stat("${j.climbM}", "m climb")
                }
            }
        }
    }
}

@Composable
private fun Badge(text: String, color: Color) {
    Text(
        text, color = Color.Black, fontSize = 10.sp, fontWeight = FontWeight.Bold,
        modifier = Modifier.padding(start = 8.dp).background(color, RoundedCornerShape(6.dp))
            .padding(horizontal = 6.dp, vertical = 1.dp),
    )
}

@Composable
private fun Stat(value: String, unit: String) {
    Column {
        Text(value, fontWeight = FontWeight.SemiBold, fontSize = 16.sp)
        Text(unit, color = Muted, fontSize = 11.sp)
    }
}

/** The route's shape, drawn small (no map tiles needed). */
@Composable
fun RouteThumb(pts: List<TrackPoint>, color: Color, modifier: Modifier) {
    Canvas(modifier.clip(RoundedCornerShape(18.dp)).background(Color(0xFF0F131A))) {
        if (pts.size < 2) return@Canvas
        val k = cos(Math.toRadians(pts[0].lat))
        val xs = pts.map { it.lon * k }
        val ys = pts.map { it.lat }
        val minX = xs.min(); val maxX = xs.max(); val minY = ys.min(); val maxY = ys.max()
        val span = maxOf(maxX - minX, maxY - minY, 1e-6)
        val pad = size.minDimension * 0.16f
        val sc = (size.minDimension - 2 * pad) / span.toFloat()
        val ox = (size.width - (maxX - minX).toFloat() * sc) / 2
        val oy = (size.height - (maxY - minY).toFloat() * sc) / 2
        fun at(i: Int) = Offset(ox + ((xs[i] - minX).toFloat() * sc), size.height - (oy + (ys[i] - minY).toFloat() * sc))
        val path = Path().apply {
            moveTo(at(0).x, at(0).y)
            for (i in 1 until pts.size) lineTo(at(i).x, at(i).y)
        }
        drawPath(path, color.copy(alpha = 0.3f), style = Stroke(9f, cap = StrokeCap.Round, join = StrokeJoin.Round))
        drawPath(path, color, style = Stroke(3.5f, cap = StrokeCap.Round, join = StrokeJoin.Round))
        drawCircle(Good, 5f, at(0))
        drawCircle(Bad, 5f, at(pts.lastIndex))
    }
}

/** The page of one journey: map, numbers, elevation and speed charts, every point. */
@Composable
private fun JourneyPage(j: Journey, number: Int, onBack: () -> Unit) {
    val ctx = LocalContext.current
    val st by WatchLink.status.collectAsStateWithLifecycle()
    val stamp = SimpleDateFormat("yyyy-MM-dd_HHmm", Locale.US).format(Date(j.startUtc * 1000))
    val saveGpx = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/gpx+xml")) { uri ->
        if (uri != null) {
            ctx.contentResolver.openOutputStream(uri)?.use { WatchLink.repo.exportGpx(it, j.points, "BEEWATCH journey $stamp") }
            WatchLink.say("Saved ${j.points.size} points as GPX")
        }
    }
    val saveCsv = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("text/csv")) { uri ->
        if (uri != null) {
            ctx.contentResolver.openOutputStream(uri)?.use { WatchLink.repo.exportCsv(it, j.points) }
            WatchLink.say("Saved ${j.points.size} points as CSV")
        }
    }

    LazyColumn(Modifier.fillMaxSize(), contentPadding = androidx.compose.foundation.layout.PaddingValues(bottom = 24.dp)) {
        item {
            Box {
                TrackMap(listOf(j.points), live = st, modifier = Modifier.fillMaxWidth().height(330.dp), fitKey = j.startUtc)
                IconButton(
                    onClick = onBack,
                    modifier = Modifier.padding(10.dp).background(Color(0xCC0B0B0F), RoundedCornerShape(50)),
                ) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "back") }
            }
        }
        item {
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text("Journey $number", fontSize = 26.sp, fontWeight = FontWeight.Bold)
                    if (j.demo) Badge("DEMO", Honey)
                }
                Text(DAY.format(Date(j.startUtc * 1000)), color = Honey)
                Text(
                    "${FULL.format(Date(j.startUtc * 1000))}  to  ${FULL.format(Date(j.endUtc * 1000))}",
                    color = Muted, fontSize = 13.sp,
                )
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    BigStat("%.2f".format(j.distanceKm), "km", Modifier.weight(1f))
                    BigStat(duration(j.durationS), "time", Modifier.weight(1f))
                    BigStat("%.0f".format(j.avgSpeedKmh), "km/h avg", Modifier.weight(1f))
                }
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    BigStat("%.0f".format(j.maxSpeedKmh), "km/h max", Modifier.weight(1f))
                    BigStat("${j.climbM}", "m climb", Modifier.weight(1f))
                    BigStat("${j.minAltM}-${j.maxAltM}", "m altitude", Modifier.weight(1f))
                }
                ChartCard("Elevation", "m", j.points.map { it.altM.toDouble() }, Color(0xFF2DD4BF))
                ChartCard("Speed", "km/h", j.speeds(), Honey)
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    OutlinedButton(onClick = { saveGpx.launch("beewatch-$stamp.gpx") }) {
                        Icon(Icons.Filled.FileDownload, null, Modifier.size(18.dp)); Text("  GPX")
                    }
                    OutlinedButton(onClick = { saveCsv.launch("beewatch-$stamp.csv") }) {
                        Icon(Icons.Filled.TableChart, null, Modifier.size(18.dp)); Text("  CSV (Excel)")
                    }
                }
                Text("Every point (${j.points.size})", fontWeight = FontWeight.Bold, fontSize = 17.sp,
                    modifier = Modifier.padding(top = 8.dp))
            }
        }
        items(j.points.reversed()) { p ->
            Row(
                Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 5.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Box(Modifier.size(8.dp).background(if (p.demo) Honey else Good, RoundedCornerShape(50)))
                Spacer(Modifier.width(10.dp))
                Column(Modifier.weight(1f)) {
                    Text(FULL.format(Date(p.utc * 1000)), fontSize = 13.sp, fontWeight = FontWeight.Medium)
                    Text(
                        "%.6f, %.6f".format(p.lat, p.lon), color = Muted, fontSize = 12.sp,
                        fontFamily = FontFamily.Monospace,
                    )
                }
                Column(horizontalAlignment = Alignment.End) {
                    Text("${p.altM} m", fontSize = 13.sp)
                    Text("${p.satCount} sats", color = Muted, fontSize = 11.sp)
                }
            }
        }
    }
}

@Composable
private fun BigStat(value: String, label: String, modifier: Modifier) {
    Card(modifier, shape = RoundedCornerShape(18.dp), colors = CardDefaults.cardColors(containerColor = CardBg)) {
        Column(Modifier.padding(12.dp)) {
            Text(value, fontSize = 20.sp, fontWeight = FontWeight.Bold, maxLines = 1)
            Text(label, color = Muted, fontSize = 11.sp)
        }
    }
}

/** A small filled line chart. */
@Composable
private fun ChartCard(title: String, unit: String, values: List<Double>, color: Color) {
    Card(shape = RoundedCornerShape(20.dp), colors = CardDefaults.cardColors(containerColor = CardBg)) {
        Column(Modifier.padding(14.dp)) {
            Row {
                Text(title, fontWeight = FontWeight.SemiBold, modifier = Modifier.weight(1f))
                if (values.isNotEmpty()) {
                    Text("%.0f - %.0f %s".format(values.min(), values.max(), unit), color = Muted, fontSize = 12.sp)
                }
            }
            Canvas(Modifier.fillMaxWidth().height(110.dp).padding(top = 8.dp)) {
                if (values.size < 2) return@Canvas
                val lo = values.min()
                val hi = maxOf(values.max(), lo + 1.0)
                fun pt(i: Int) = Offset(
                    i * size.width / (values.size - 1),
                    size.height - ((values[i] - lo) / (hi - lo)).toFloat() * size.height * 0.9f - size.height * 0.05f,
                )
                val line = Path().apply {
                    moveTo(pt(0).x, pt(0).y)
                    for (i in 1 until values.size) lineTo(pt(i).x, pt(i).y)
                }
                val fill = Path().apply {
                    addPath(line)
                    lineTo(size.width, size.height)
                    lineTo(0f, size.height)
                    close()
                }
                drawPath(fill, Brush.verticalGradient(listOf(color.copy(alpha = 0.45f), color.copy(alpha = 0f))))
                drawPath(line, color, style = Stroke(4f, cap = StrokeCap.Round, join = StrokeJoin.Round))
            }
        }
    }
}

fun duration(s: Long): String {
    val h = s / 3600
    val m = s / 60 % 60
    return if (h > 0) "${h}h ${m}m" else "${m} min"
}
