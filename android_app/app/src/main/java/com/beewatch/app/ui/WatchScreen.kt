package com.beewatch.app.ui

import androidx.compose.animation.animateColorAsState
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
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.Send
import androidx.compose.material.icons.filled.BatteryChargingFull
import androidx.compose.material.icons.filled.Bluetooth
import androidx.compose.material.icons.filled.BluetoothSearching
import androidx.compose.material.icons.filled.Cloud
import androidx.compose.material.icons.filled.DirectionsWalk
import androidx.compose.material.icons.filled.GpsFixed
import androidx.compose.material.icons.filled.MyLocation
import androidx.compose.material.icons.filled.NotificationsActive
import androidx.compose.material.icons.filled.Sync
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.foundation.layout.aspectRatio
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.beewatch.app.WatchLink
import com.beewatch.app.WatchStatus
import java.text.DateFormat
import java.util.Date
import java.util.Locale
import kotlin.math.abs

@Composable
fun WatchScreen(onOpenMap: () -> Unit) {
    val state by WatchLink.state.collectAsStateWithLifecycle()
    val st by WatchLink.status.collectAsStateWithLifecycle()
    val sync by WatchLink.sync.collectAsStateWithLifecycle()
    val connected = state == WatchLink.State.CONNECTED
    var finding by remember { mutableStateOf(false) }
    var live by remember { mutableStateOf(false) }
    var msg by remember { mutableStateOf("") }

    Column(
        Modifier.verticalScroll(rememberScrollState()).padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        Header(state)

        // 1.3.0: a live copy of the face on your wrist (same layout, same numbers)
        if (connected) {
            Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
                LiveWatchMirror(Modifier.fillMaxWidth(0.62f).aspectRatio(1f))
            }
        }

        val s = st ?: WatchStatus()
        Row(horizontalArrangement = Arrangement.spacedBy(14.dp)) {
            Gauge(
                Modifier.weight(1f), "Battery", s.batteryPct / 100f, "${s.batteryPct}%",
                if (s.charging) "charging" else "%.2f V".format(Locale.US, s.batteryMv / 1000f),
                when {
                    s.charging -> Good
                    s.batteryPct < 15 -> Bad
                    s.batteryPct < 35 -> Honey
                    else -> Good
                },
                if (s.charging) Icons.Filled.BatteryChargingFull else null,
            )
            Gauge(
                Modifier.weight(1f), "Steps", (s.steps / 8000f).coerceAtMost(1f), "${s.steps}", "today",
                Honey, Icons.Filled.DirectionsWalk,
            )
        }

        GpsCard(s, connected, onOpenMap)

        sync?.let {
            Column {
                Text(it, color = Muted, fontSize = 13.sp)
                LinearProgressIndicator(Modifier.fillMaxWidth().padding(top = 4.dp))
            }
        }

        // ---- actions
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            Action(Modifier.weight(1f), if (finding) "Stop ringing" else "Find watch",
                Icons.Filled.NotificationsActive, if (finding) Bad else Honey, connected) {
                finding = !finding
                WatchLink.launch { WatchLink.findWatch(finding) }
            }
            Action(Modifier.weight(1f), "Sync track", Icons.Filled.Sync, Sky, connected) {
                WatchLink.launch { WatchLink.syncLog() }
            }
        }
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            Action(Modifier.weight(1f), if (live) "Live GPS: on" else "Live GPS: off",
                Icons.Filled.MyLocation, if (live) Good else Muted, connected) {
                live = !live
                WatchLink.launch { WatchLink.gpsLive(live) }
            }
            Action(Modifier.weight(1f), "Send weather", Icons.Filled.Cloud, Sky, connected) {
                WatchLink.launch { if (WatchLink.sendWeather()) WatchLink.say("Weather sent") }
            }
        }

        Row(verticalAlignment = Alignment.CenterVertically) {
            OutlinedTextField(
                value = msg, onValueChange = { msg = it.take(80) },
                label = { Text("Message to the watch") }, singleLine = true,
                modifier = Modifier.weight(1f),
            )
            IconButton(enabled = connected && msg.isNotBlank(), onClick = {
                val m = msg
                msg = ""
                WatchLink.launch { WatchLink.sendMessage(m) }
            }) { Icon(Icons.AutoMirrored.Filled.Send, "send") }
        }

        if (st != null) {
            Text(
                "Firmware ${s.firmware}  -  ${s.logCount} points on the watch  -  logging " +
                    (if (s.trackIntervalS == 0) "off" else "every ${s.trackIntervalS / 60} min"),
                color = Muted, fontSize = 12.sp,
            )
        }
    }
}

@Composable
private fun Header(state: WatchLink.State) {
    val color by animateColorAsState(
        when (state) {
            WatchLink.State.CONNECTED -> Sky
            WatchLink.State.DISCONNECTED -> Muted
            else -> Honey
        }, label = "conn"
    )
    Row(verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text("BEEWATCH", fontSize = 28.sp, fontWeight = FontWeight.Black, color = Honey)
            Text(
                when (state) {
                    WatchLink.State.CONNECTED -> "Connected"
                    WatchLink.State.CONNECTING -> "Connecting..."
                    WatchLink.State.SCANNING -> "Looking for your watch..."
                    WatchLink.State.DISCONNECTED -> "Not connected (watch asleep?)"
                }, color = color, fontSize = 14.sp
            )
        }
        FilledTonalButton(onClick = {
            if (state == WatchLink.State.DISCONNECTED) WatchLink.connect() else WatchLink.disconnect()
        }) {
            Icon(if (state == WatchLink.State.CONNECTED) Icons.Filled.Bluetooth else Icons.Filled.BluetoothSearching, null)
            Spacer(Modifier.width(6.dp))
            Text(if (state == WatchLink.State.DISCONNECTED) "Connect" else "Disconnect")
        }
    }
}

@Composable
private fun Gauge(
    modifier: Modifier, title: String, fraction: Float, big: String, small: String,
    color: Color, icon: ImageVector?,
) {
    Card(modifier, colors = CardDefaults.cardColors(containerColor = CardBg), shape = RoundedCornerShape(24.dp)) {
        Column(Modifier.fillMaxWidth().padding(16.dp), horizontalAlignment = Alignment.CenterHorizontally) {
            Text(title, color = Muted, fontSize = 13.sp)
            Box(Modifier.size(110.dp).padding(top = 8.dp), contentAlignment = Alignment.Center) {
                Canvas(Modifier.size(100.dp)) {
                    drawArc(Color(0xFF2A2E37), 135f, 270f, false, style = Stroke(10.dp.toPx(), cap = StrokeCap.Round))
                    drawArc(color, 135f, 270f * fraction.coerceIn(0f, 1f), false,
                        style = Stroke(10.dp.toPx(), cap = StrokeCap.Round))
                }
                Column(horizontalAlignment = Alignment.CenterHorizontally) {
                    if (icon != null) Icon(icon, null, tint = color, modifier = Modifier.size(18.dp))
                    Text(big, fontSize = 22.sp, fontWeight = FontWeight.Bold)
                }
            }
            Text(small, color = Muted, fontSize = 12.sp)
        }
    }
}

@Composable
private fun GpsCard(s: WatchStatus, connected: Boolean, onOpenMap: () -> Unit) {
    val fix = connected && s.hasFix
    val searching = connected && (s.gps == 1 || s.gps == 2)
    val pulse = rememberInfiniteTransition(label = "pulse").animateFloat(
        0.3f, 1f, infiniteRepeatable(tween(900), RepeatMode.Reverse), label = "a"
    )
    val accent = when {
        fix -> Good
        searching -> Honey
        else -> Muted
    }
    Card(
        colors = CardDefaults.cardColors(containerColor = if (fix) Color(0xFF0B2A18) else CardBg),
        shape = RoundedCornerShape(24.dp),
        modifier = Modifier.fillMaxWidth(),
        onClick = onOpenMap,
    ) {
        Column(Modifier.padding(18.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Box(
                    Modifier.size(12.dp).clip(CircleShape)
                        .background(accent.copy(alpha = if (searching) pulse.value else 1f))
                )
                Spacer(Modifier.width(8.dp))
                Icon(Icons.Filled.GpsFixed, null, tint = accent)
                Spacer(Modifier.width(6.dp))
                Text(if (connected) s.gpsText else "GPS", color = accent, fontWeight = FontWeight.Bold)
                Spacer(Modifier.weight(1f))
                Text("${s.satsUsed} / ${s.satsInView} sats", color = Muted, fontSize = 13.sp)
            }
            Spacer(Modifier.height(12.dp))
            if (s.lat != 0.0 || s.lon != 0.0) {
                Text(coord(s.lat, true), fontFamily = FontFamily.Monospace, fontSize = 22.sp, fontWeight = FontWeight.Bold)
                Text(coord(s.lon, false), fontFamily = FontFamily.Monospace, fontSize = 22.sp, fontWeight = FontWeight.Bold)
                Spacer(Modifier.height(8.dp))
                Row(horizontalArrangement = Arrangement.spacedBy(18.dp)) {
                    Stat("Altitude", "%.0f m".format(Locale.US, s.altM))
                    Stat("Speed", "%.1f km/h".format(Locale.US, s.speedKmh))
                    Stat("HDOP", "%.1f".format(Locale.US, s.hdop))
                }
            } else {
                Text(
                    if (connected) "No position yet. Open the GPS page on the watch outdoors, or switch on Live GPS."
                    else "Connect to see where your watch is.",
                    color = Muted
                )
            }
            if (s.receivedAt > 0) {
                Spacer(Modifier.height(6.dp))
                Text("updated " + DateFormat.getTimeInstance(DateFormat.MEDIUM).format(Date(s.receivedAt)),
                    color = Muted, fontSize = 11.sp)
            }
        }
    }
}

@Composable
private fun Stat(label: String, value: String) {
    Column {
        Text(label, color = Muted, fontSize = 11.sp)
        Text(value, fontWeight = FontWeight.SemiBold)
    }
}

@Composable
private fun Action(
    modifier: Modifier, text: String, icon: ImageVector, color: Color, enabled: Boolean, onClick: () -> Unit,
) {
    Card(
        onClick = onClick, enabled = enabled, modifier = modifier,
        colors = CardDefaults.cardColors(containerColor = CardBg), shape = RoundedCornerShape(18.dp),
    ) {
        Row(Modifier.padding(14.dp), verticalAlignment = Alignment.CenterVertically) {
            Icon(icon, null, tint = if (enabled) color else Muted)
            Spacer(Modifier.width(10.dp))
            Text(text, style = MaterialTheme.typography.labelLarge, color = if (enabled) Color.White else Muted)
        }
    }
}

fun coord(v: Double, lat: Boolean): String {
    val h = if (lat) (if (v >= 0) "N" else "S") else (if (v >= 0) "E" else "W")
    return "%.6f° %s".format(Locale.US, abs(v), h)
}
