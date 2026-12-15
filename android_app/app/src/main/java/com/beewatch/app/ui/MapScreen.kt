package com.beewatch.app.ui

import android.graphics.Paint
import android.graphics.drawable.GradientDrawable
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.FileDownload
import androidx.compose.material.icons.filled.MyLocation
import androidx.compose.material.icons.filled.Route
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.SmallFloatingActionButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalLifecycleOwner
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.beewatch.app.TrackPoint
import com.beewatch.app.WatchLink
import org.osmdroid.tileprovider.tilesource.TileSourceFactory
import org.osmdroid.util.BoundingBox
import org.osmdroid.util.GeoPoint
import org.osmdroid.views.CustomZoomButtonsController
import org.osmdroid.views.MapView
import org.osmdroid.views.overlay.Marker
import org.osmdroid.views.overlay.Polyline
import java.text.DateFormat
import java.util.Date
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.sin
import kotlin.math.sqrt

private val RANGES = listOf("Today" to 1, "24 h" to 2, "7 days" to 3, "All" to 0)

@Composable
fun MapScreen() {
    val ctx = LocalContext.current
    val all by WatchLink.repo.points.collectAsStateWithLifecycle()
    val st by WatchLink.status.collectAsStateWithLifecycle()
    var range by rememberSaveable { mutableIntStateOf(1) }
    var follow by remember { mutableStateOf(true) }

    val now = System.currentTimeMillis() / 1000
    val pts = remember(all, range) {
        val midnight = java.util.Calendar.getInstance().apply {
            set(java.util.Calendar.HOUR_OF_DAY, 0); set(java.util.Calendar.MINUTE, 0)
            set(java.util.Calendar.SECOND, 0)
        }.timeInMillis / 1000
        when (range) {
            1 -> all.filter { it.utc >= midnight }
            2 -> all.filter { it.utc >= now - 86400 }
            3 -> all.filter { it.utc >= now - 7 * 86400 }
            else -> all
        }
    }

    val saveGpx = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/gpx+xml")) { uri ->
        if (uri != null) {
            ctx.contentResolver.openOutputStream(uri)?.use { WatchLink.repo.exportGpx(it, pts) }
            WatchLink.say("Saved ${pts.size} points as GPX")
        }
    }

    val map = remember {
        MapView(ctx).apply {
            setTileSource(TileSourceFactory.MAPNIK)
            setMultiTouchControls(true)
            zoomController.setVisibility(CustomZoomButtonsController.Visibility.NEVER)
            controller.setZoom(15.0)
            minZoomLevel = 3.0
            // darken the map tiles to match the app
            overlayManager.tilesOverlay.setColorFilter(darkFilter())
        }
    }
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    DisposableEffect(lifecycle) {
        val obs = LifecycleEventObserver { _, e ->
            if (e == Lifecycle.Event.ON_RESUME) map.onResume()
            if (e == Lifecycle.Event.ON_PAUSE) map.onPause()
        }
        lifecycle.addObserver(obs)
        map.onResume()
        onDispose {
            lifecycle.removeObserver(obs)
            map.onPause()
        }
    }

    Box(Modifier.fillMaxSize()) {
        AndroidView(factory = { map }, modifier = Modifier.fillMaxSize(), update = { m ->
            m.overlays.clear()
            val geo = pts.map { GeoPoint(it.lat, it.lon, it.altM.toDouble()) }
            if (geo.size >= 2) {
                // glow + line: a wide transparent stroke under a narrow bright one
                m.overlays.add(Polyline(m).apply {
                    setPoints(geo)
                    outlinePaint.color = 0x55FFB300
                    outlinePaint.strokeWidth = 18f
                    outlinePaint.strokeCap = Paint.Cap.ROUND
                })
                m.overlays.add(Polyline(m).apply {
                    setPoints(geo)
                    outlinePaint.color = 0xFFFFB300.toInt()
                    outlinePaint.strokeWidth = 7f
                    outlinePaint.strokeCap = Paint.Cap.ROUND
                    outlinePaint.strokeJoin = Paint.Join.ROUND
                })
            }
            // a small dot for every point (tap for the time)
            val fmt = DateFormat.getDateTimeInstance(DateFormat.SHORT, DateFormat.SHORT)
            val step = maxOf(1, pts.size / 300)          // at most ~300 dots
            pts.forEachIndexed { i, p ->
                val last = i == pts.lastIndex
                val first = i == 0
                if (!first && !last && i % step != 0) return@forEachIndexed
                m.overlays.add(Marker(m).apply {
                    position = GeoPoint(p.lat, p.lon)
                    icon = dot(
                        if (last) 0xFF22C55E.toInt() else if (first) 0xFF38BDF8.toInt() else 0xFFFFE08A.toInt(),
                        if (last || first) 34 else 16,
                    )
                    setAnchor(Marker.ANCHOR_CENTER, Marker.ANCHOR_CENTER)
                    title = fmt.format(Date(p.utc * 1000))
                    snippet = "${p.altM} m  -  ${p.sats} sats  -  HDOP ${p.hdop}"
                })
            }
            // the watch right now (live status)
            val s = st
            if (s != null && s.hasFix) {
                m.overlays.add(Marker(m).apply {
                    position = GeoPoint(s.lat, s.lon)
                    icon = dot(0xFF22C55E.toInt(), 44, ring = true)
                    setAnchor(Marker.ANCHOR_CENTER, Marker.ANCHOR_CENTER)
                    title = "Watch now"
                })
            }
            if (follow) {
                when {
                    s != null && s.hasFix -> m.controller.setCenter(GeoPoint(s.lat, s.lon))
                    geo.size >= 2 -> m.post {
                        m.zoomToBoundingBox(BoundingBox.fromGeoPoints(geo).increaseByScale(1.3f), false)
                    }
                    geo.size == 1 -> m.controller.setCenter(geo[0])
                }
                follow = false
            }
            m.invalidate()
        })

        // ---- filter chips
        Row(
            Modifier.align(Alignment.TopCenter).padding(12.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            RANGES.forEach { (label, id) ->
                FilterChip(
                    selected = range == id, onClick = { range = id; follow = true }, label = { Text(label) },
                    colors = FilterChipDefaults.filterChipColors(containerColor = CardBg, selectedContainerColor = Honey,
                        selectedLabelColor = androidx.compose.ui.graphics.Color.Black),
                )
            }
        }

        // ---- stats card
        Card(
            Modifier.align(Alignment.BottomCenter).padding(12.dp).fillMaxWidth(),
            colors = CardDefaults.cardColors(containerColor = CardBg.copy(alpha = 0.94f)),
            shape = RoundedCornerShape(22.dp),
        ) {
            Row(Modifier.padding(16.dp), verticalAlignment = Alignment.CenterVertically) {
                Icon(Icons.Filled.Route, null, tint = Honey)
                Column(Modifier.weight(1f).padding(start = 12.dp)) {
                    Text("%.2f km".format(distanceKm(pts)), fontSize = 22.sp, fontWeight = FontWeight.Bold)
                    val span = if (pts.size >= 2) {
                        val f = DateFormat.getDateTimeInstance(DateFormat.SHORT, DateFormat.SHORT)
                        f.format(Date(pts.first().utc * 1000)) + "  to  " + f.format(Date(pts.last().utc * 1000))
                    } else "no track in this range yet"
                    Text("${pts.size} points  -  $span", color = Muted, fontSize = 12.sp)
                }
                SmallFloatingActionButton(onClick = { follow = true; map.invalidate() }, containerColor = Good) {
                    Icon(Icons.Filled.MyLocation, "centre")
                }
                SmallFloatingActionButton(
                    onClick = { saveGpx.launch("beewatch-track.gpx") },
                    containerColor = Sky, modifier = Modifier.padding(start = 8.dp),
                ) { Icon(Icons.Filled.FileDownload, "export GPX") }
            }
        }
    }
}

private fun dot(color: Int, sizePx: Int, ring: Boolean = false) = GradientDrawable().apply {
    shape = GradientDrawable.OVAL
    setColor(color)
    setSize(sizePx, sizePx)
    setStroke(if (ring) 8 else 3, if (ring) 0x6622C55E else 0xFF0B0B0F.toInt())
}

/** Dim and slightly invert-free darkening of map tiles. */
private fun darkFilter() = android.graphics.ColorMatrixColorFilter(
    android.graphics.ColorMatrix(
        floatArrayOf(
            0.55f, 0f, 0f, 0f, 0f,
            0f, 0.55f, 0f, 0f, 0f,
            0f, 0f, 0.6f, 0f, 0f,
            0f, 0f, 0f, 1f, 0f,
        )
    )
)

/** Length of the track along the ground (haversine formula). */
fun distanceKm(pts: List<TrackPoint>): Double {
    var d = 0.0
    for (i in 1 until pts.size) {
        val a = pts[i - 1]
        val b = pts[i]
        val dLat = Math.toRadians(b.lat - a.lat)
        val dLon = Math.toRadians(b.lon - a.lon)
        val h = sin(dLat / 2) * sin(dLat / 2) +
            cos(Math.toRadians(a.lat)) * cos(Math.toRadians(b.lat)) * sin(dLon / 2) * sin(dLon / 2)
        d += 6371.0 * 2 * atan2(sqrt(h), sqrt(1 - h))
    }
    return d
}
