package com.beewatch.app.ui

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.nativeCanvas
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.beewatch.app.BatteryPoint
import com.beewatch.app.PowerDay
import com.beewatch.app.PowerModel
import com.beewatch.app.WatchLink
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

private val RANGES = listOf("24 h" to 24, "3 days" to 72, "7 days" to 168, "30 days" to 720)
private val MODES = listOf(
    Triple("Normal", "Peripherals only when needed. Deep sleep after the time you set.", Honey),
    Triple("Performance", "Everything on: no deep sleep, always visible to the phone, motion always on.", Bad),
    Triple("Low power", "Just the time: no motion sensor or logging, dim screen, quick deep sleep. GPS only if the clock was not set for 3 days.", Good),
)

/** Battery and power: charge / discharge curve, life estimates, what uses the battery, power mode. */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun BatteryScreen() {
    val st by WatchLink.status.collectAsStateWithLifecycle()
    val report by WatchLink.power.collectAsStateWithLifecycle()
    val points by WatchLink.battery.points.collectAsStateWithLifecycle()
    val days by WatchLink.battery.days.collectAsStateWithLifecycle()
    val cfg by WatchLink.config.collectAsStateWithLifecycle()
    val state by WatchLink.state.collectAsStateWithLifecycle()
    val on = state == WatchLink.State.CONNECTED
    var range by rememberSaveable { mutableIntStateOf(24) }
    var showMv by rememberSaveable { mutableStateOf(false) }
    var capacity by remember { mutableIntStateOf(WatchLink.battery.capacityMah) }

    LaunchedEffect(on) { if (on) WatchLink.requestPower() }

    val pct = st?.batteryPct ?: report?.percent ?: points.lastOrNull()?.percent ?: 0
    val charging = st?.charging ?: report?.charging ?: false
    val mv = st?.batteryMv ?: report?.mv ?: points.lastOrNull()?.mv ?: 0
    val today = days.firstOrNull()
    val measured = PowerModel.measuredDrain(points)
    // a "typical" day: the most recent full day if we have one, else today
    val typical = days.drop(1).firstOrNull { it.trackedS > 20 * 3600 } ?: today
    val life = PowerModel.lifeByMode(typical, capacity)
    val mode = cfg["pwr"]

    Column(
        Modifier.verticalScroll(rememberScrollState()).padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        // ---- header
        Row(verticalAlignment = Alignment.CenterVertically) {
            Box(Modifier.size(96.dp), contentAlignment = Alignment.Center) {
                Canvas(Modifier.size(96.dp)) {
                    drawArc(Color(0xFF1F2430), 0f, 360f, false, style = Stroke(12f))
                    drawArc(
                        if (charging) Good else if (pct < 15) Bad else Honey,
                        -90f, 360f * pct / 100f, false, style = Stroke(12f, cap = StrokeCap.Round),
                    )
                }
                Text("$pct%", fontSize = 24.sp, fontWeight = FontWeight.Bold)
            }
            Column(Modifier.weight(1f).padding(start = 16.dp)) {
                Text("Battery", fontSize = 26.sp, fontWeight = FontWeight.Bold)
                Text(
                    (if (charging) "Charging" else "On battery") + "  -  %.2f V".format(mv / 1000.0),
                    color = if (charging) Good else Muted,
                )
                Text("Power mode: ${MODES.getOrElse(mode) { MODES[0] }.first}", color = Muted, fontSize = 13.sp)
            }
            IconButton(enabled = on, onClick = { WatchLink.launch { WatchLink.requestPower() } }) {
                Icon(Icons.Filled.Refresh, "refresh")
            }
        }

        // ---- life
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            val hoursLeft = when {
                charging -> null
                measured != null -> pct / measured
                report != null && report!!.hoursLeft > 0 -> report!!.hoursLeft.toDouble()
                else -> life.getOrNull(mode)?.let { it * pct / 100 }
            }
            LifeCard("TIME LEFT", hoursLeft?.let { fmtHours(it) } ?: if (charging) "charging" else "--",
                if (measured != null) "measured from the curve" else "estimated", Modifier.weight(1f))
            LifeCard("FULL CHARGE LASTS", life.getOrNull(mode)?.let { fmtHours(it) } ?: "--",
                "in ${MODES.getOrElse(mode) { MODES[0] }.first} mode", Modifier.weight(1f))
            LifeCard("DRAIN", measured?.let { "%.1f %%/h".format(it) } ?: "--",
                "while not charging", Modifier.weight(1f))
        }

        // ---- the curve
        Card(shape = RoundedCornerShape(22.dp), colors = CardDefaults.cardColors(containerColor = CardBg)) {
            Column(Modifier.padding(14.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text("Charge and discharge", fontWeight = FontWeight.SemiBold, modifier = Modifier.weight(1f))
                    Text(
                        if (showMv) "volts" else "percent", color = Sky, fontSize = 12.sp,
                        modifier = Modifier.clickable { showMv = !showMv }.padding(4.dp),
                    )
                }
                FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    RANGES.forEach { (l, h) ->
                        FilterChip(selected = range == h, onClick = { range = h }, label = { Text(l, fontSize = 12.sp) },
                            colors = FilterChipDefaults.filterChipColors(selectedContainerColor = Honey, selectedLabelColor = Color.Black))
                    }
                }
                val now = System.currentTimeMillis() / 1000
                val shown = points.filter { it.utc >= now - range * 3600L }
                BatteryChart(shown, now - range * 3600L, now, showMv, Modifier.fillMaxWidth().height(200.dp).padding(top = 8.dp))
                Row(Modifier.padding(top = 6.dp), horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                    Legend(Good, "charging"); Legend(Honey, "discharging")
                    Text("${points.size} readings kept on this phone", color = Muted, fontSize = 11.sp)
                }
                ChargeSessions(points)
            }
        }

        // ---- where the battery goes
        if (today != null) {
            UsageCard("Today", today)
        } else {
            Text("Connect the watch to see where the battery goes (firmware 1.2 or newer).", color = Muted)
        }
        if (days.size > 1) WeekCard(days.take(7).reversed())

        // ---- power mode
        Text("Power mode", fontSize = 20.sp, fontWeight = FontWeight.Bold)
        MODES.forEachIndexed { i, (name, text, color) ->
            Card(
                Modifier.fillMaxWidth().clickable(enabled = on) { WatchLink.launch { WatchLink.setSetting("pwr", i) } },
                shape = RoundedCornerShape(20.dp),
                border = BorderStroke(if (mode == i) 2.dp else 0.dp, if (mode == i) color else Color.Transparent),
                colors = CardDefaults.cardColors(containerColor = CardBg),
            ) {
                Row(Modifier.padding(14.dp), verticalAlignment = Alignment.CenterVertically) {
                    Box(Modifier.size(12.dp).background(color, RoundedCornerShape(50)))
                    Column(Modifier.weight(1f).padding(horizontal = 12.dp)) {
                        Text(name + if (mode == i) "  (active)" else "", fontWeight = FontWeight.SemiBold)
                        Text(text, color = Muted, fontSize = 12.sp)
                    }
                    Column(horizontalAlignment = Alignment.End) {
                        Text(fmtHours(life[i]), fontWeight = FontWeight.Bold, color = color)
                        Text("per charge", color = Muted, fontSize = 10.sp)
                    }
                }
            }
        }

        // ---- battery size
        Card(shape = RoundedCornerShape(20.dp), colors = CardDefaults.cardColors(containerColor = CardBg)) {
            Column(Modifier.padding(14.dp)) {
                Text("Battery size (for the estimates)", fontWeight = FontWeight.SemiBold)
                FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    listOf(150, 200, 250, 300, 400, 500, 800).forEach { c ->
                        FilterChip(selected = capacity == c, onClick = { capacity = c; WatchLink.battery.capacityMah = c },
                            label = { Text("$c mAh") },
                            colors = FilterChipDefaults.filterChipColors(selectedContainerColor = Honey, selectedLabelColor = Color.Black))
                    }
                }
                Text(
                    "Estimates use typical currents for each part (screen ${PowerModel.SCREEN_BASE_MA.toInt()} mA + backlight, " +
                        "GPS ${PowerModel.GPS_MA.toInt()} mA, deep sleep ${(PowerModel.DEEP_MA * 1000).toInt()} uA ...) " +
                        "and your real usage. \"Time left\" uses the measured curve when there is one.",
                    color = Muted, fontSize = 11.sp,
                )
            }
        }
    }
}

@Composable
private fun LifeCard(title: String, value: String, sub: String, modifier: Modifier) {
    Card(modifier, shape = RoundedCornerShape(18.dp), colors = CardDefaults.cardColors(containerColor = CardBg)) {
        Column(Modifier.padding(12.dp)) {
            Text(title, color = Muted, fontSize = 10.sp, letterSpacing = 1.sp)
            Text(value, fontSize = 20.sp, fontWeight = FontWeight.Bold, maxLines = 1)
            Text(sub, color = Muted, fontSize = 10.sp)
        }
    }
}

@Composable
private fun Legend(c: Color, text: String) {
    Row(verticalAlignment = Alignment.CenterVertically) {
        Box(Modifier.size(10.dp).background(c, RoundedCornerShape(3.dp)))
        Text(" $text", color = Muted, fontSize = 11.sp)
    }
}

/** % (or volts) over time; charging stretches green, discharging amber. */
@Composable
private fun BatteryChart(pts: List<BatteryPoint>, from: Long, to: Long, volts: Boolean, modifier: Modifier) {
    val fmt = remember(to - from) { SimpleDateFormat(if (to - from > 3 * 86400) "d MMM" else "HH:mm", Locale.getDefault()) }
    Canvas(modifier) {
        val left = 34f
        val bottom = size.height - 22f
        val w = size.width - left
        val txt = android.graphics.Paint().apply { color = 0xFF6B7280.toInt(); textSize = 22f; isAntiAlias = true }
        // grid
        for (i in 0..4) {
            val y = bottom - bottom * i / 4f
            drawLine(Color(0xFF1F2430), Offset(left, y), Offset(size.width, y), 1f)
            val label = if (volts) "%.1f".format(3.3 + 0.95 * i / 4) else "${i * 25}"
            drawContext.canvas.nativeCanvas.drawText(label, 0f, y + 7f, txt)
        }
        for (i in 0..4) {
            val t = from + (to - from) * i / 4
            val x = left + w * i / 4f
            txt.textAlign = if (i == 0) android.graphics.Paint.Align.LEFT else if (i == 4) android.graphics.Paint.Align.RIGHT else android.graphics.Paint.Align.CENTER
            drawContext.canvas.nativeCanvas.drawText(fmt.format(Date(t * 1000)), x, size.height - 2f, txt)
        }
        if (pts.size < 2) {
            txt.textAlign = android.graphics.Paint.Align.CENTER
            drawContext.canvas.nativeCanvas.drawText("no readings in this range yet", left + w / 2, bottom / 2, txt)
            return@Canvas
        }
        fun x(p: BatteryPoint) = left + w * ((p.utc - from).toFloat() / (to - from).toFloat())
        fun y(p: BatteryPoint): Float {
            val v = if (volts) ((p.mv - 3300) / 950f) else p.percent / 100f
            return bottom - bottom * v.coerceIn(0f, 1f)
        }
        // fill under the whole curve
        val fill = Path().apply {
            moveTo(x(pts[0]), bottom)
            pts.forEach { lineTo(x(it), y(it)) }
            lineTo(x(pts.last()), bottom)
            close()
        }
        drawPath(fill, Brush.verticalGradient(listOf(Honey.copy(alpha = 0.25f), Color.Transparent)))
        // segments, coloured by state; long gaps (watch off) are dashed
        for (i in 1 until pts.size) {
            val a = pts[i - 1]; val b = pts[i]
            val gap = b.utc - a.utc > 3 * 3600
            drawLine(
                if (b.charging) Good else Honey, Offset(x(a), y(a)), Offset(x(b), y(b)),
                strokeWidth = 5f, cap = StrokeCap.Round,
                pathEffect = if (gap) PathEffect.dashPathEffect(floatArrayOf(8f, 10f)) else null,
            )
        }
        drawCircle(Color.White, 6f, Offset(x(pts.last()), y(pts.last())))
    }
}

/** The last few charging sessions: from what %, to what %, how long. */
@Composable
private fun ChargeSessions(pts: List<BatteryPoint>) {
    val sessions = remember(pts) {
        val out = ArrayList<Triple<BatteryPoint, BatteryPoint, Long>>()
        var start: BatteryPoint? = null
        var prev: BatteryPoint? = null
        for (p in pts) {
            if (p.charging && start == null) start = prev ?: p
            if (!p.charging && start != null) {
                out.add(Triple(start, prev ?: p, (prev ?: p).utc - start.utc)); start = null
            }
            prev = p
        }
        if (start != null && prev != null) out.add(Triple(start, prev, prev.utc - start.utc))
        out.takeLast(3).reversed()
    }
    if (sessions.isEmpty()) return
    val f = SimpleDateFormat("d MMM yyyy, HH:mm", Locale.getDefault())
    Column(Modifier.padding(top = 10.dp)) {
        Text("Recent charges", fontWeight = FontWeight.SemiBold, fontSize = 13.sp)
        sessions.forEach { (a, b, s) ->
            val rate = if (s > 0) (b.percent - a.percent) / (s / 3600.0) else 0.0
            Text(
                "${f.format(Date(a.utc * 1000))}:  ${a.percent}% to ${b.percent}% in ${duration(s)}" +
                    if (rate > 0) "  (%.0f %%/h)".format(rate) else "",
                color = Muted, fontSize = 12.sp,
            )
        }
    }
}

/** Where today's battery went, by part. */
@Composable
private fun UsageCard(title: String, d: PowerDay) {
    val parts = PowerModel.parts(d)
    val total = parts.sumOf { it.mah }.coerceAtLeast(0.001)
    Card(shape = RoundedCornerShape(22.dp), colors = CardDefaults.cardColors(containerColor = CardBg)) {
        Column(Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text("$title: what uses the battery", fontWeight = FontWeight.SemiBold)
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                MiniStat(duration(d.screenS), "screen on", Modifier.weight(1f))
                MiniStat("${d.avgBrightness}%", "avg brightness", Modifier.weight(1f))
                MiniStat("%.1f mAh".format(total), "used (est.)", Modifier.weight(1f))
            }
            // stacked bar
            Canvas(Modifier.fillMaxWidth().height(18.dp).clip(RoundedCornerShape(9.dp))) {
                var x = 0f
                parts.forEach { p ->
                    val w = (p.mah / total).toFloat() * size.width
                    drawRect(Color(p.color), Offset(x, 0f), Size(w, size.height))
                    x += w
                }
            }
            parts.forEach { p ->
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Box(Modifier.size(10.dp).background(Color(p.color), RoundedCornerShape(3.dp)))
                    Text("  " + p.name, Modifier.weight(1f), fontSize = 13.sp)
                    Text("%.1f mAh".format(p.mah), fontSize = 13.sp, color = Muted)
                    Text("  %3.0f%%".format(p.mah / total * 100), fontSize = 13.sp, fontWeight = FontWeight.SemiBold)
                }
            }
            Text(
                "Awake ${duration(d.awakeS)}, deep sleep ${duration(d.deepS)}, GPS ${duration(d.gpsS)}, " +
                    "phone connected ${duration(d.bleS)}, ${d.wakes} wake-ups.",
                color = Muted, fontSize = 11.sp,
            )
        }
    }
}

@Composable
private fun MiniStat(v: String, l: String, modifier: Modifier) {
    Column(modifier) {
        Text(v, fontWeight = FontWeight.Bold, fontSize = 16.sp)
        Text(l, color = Muted, fontSize = 11.sp)
    }
}

/** Screen-on minutes and estimated mAh per day. */
@Composable
private fun WeekCard(days: List<PowerDay>) {
    val f = SimpleDateFormat("EEE", Locale.getDefault())
    Card(shape = RoundedCornerShape(22.dp), colors = CardDefaults.cardColors(containerColor = CardBg)) {
        Column(Modifier.padding(14.dp)) {
            Text("Last days", fontWeight = FontWeight.SemiBold)
            Text("bar = estimated mAh, number = screen-on minutes", color = Muted, fontSize = 11.sp)
            val mah = days.map { PowerModel.parts(it).sumOf { p -> p.mah } }
            val max = (mah.maxOrNull() ?: 1.0).coerceAtLeast(1.0)
            Canvas(Modifier.fillMaxWidth().height(130.dp).padding(top = 8.dp)) {
                val n = days.size
                val bw = size.width / n * 0.6f
                val txt = android.graphics.Paint().apply {
                    color = 0xFF9CA3AF.toInt(); textSize = 22f; isAntiAlias = true
                    textAlign = android.graphics.Paint.Align.CENTER
                }
                for (i in 0 until n) {
                    val cx = size.width / n * (i + 0.5f)
                    val h = ((mah[i] / max) * (size.height - 50f)).toFloat()
                    drawRoundRect(
                        Brush.verticalGradient(listOf(Honey, Honey.copy(alpha = 0.4f))),
                        Offset(cx - bw / 2, size.height - 24f - h), Size(bw, h), CornerRadius(8f),
                    )
                    drawContext.canvas.nativeCanvas.drawText("${days[i].screenS / 60}", cx, size.height - 30f - h, txt)
                    drawContext.canvas.nativeCanvas.drawText(f.format(Date(days[i].day * 86400_000L + 43200_000L)), cx, size.height - 2f, txt)
                }
            }
        }
    }
}

fun fmtHours(h: Double): String = when {
    h <= 0 -> "--"
    h >= 48 -> "%.1f days".format(h / 24)
    else -> "%.0f h".format(h)
}
