package com.beewatch.app.ui

import android.graphics.Paint
import android.graphics.drawable.GradientDrawable
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.viewinterop.AndroidView
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import com.beewatch.app.TrackPoint
import com.beewatch.app.WatchStatus
import org.osmdroid.tileprovider.tilesource.TileSourceFactory
import org.osmdroid.util.BoundingBox
import org.osmdroid.util.GeoPoint
import org.osmdroid.views.CustomZoomButtonsController
import org.osmdroid.views.MapView
import org.osmdroid.views.overlay.Marker
import org.osmdroid.views.overlay.Polyline
import java.text.DateFormat
import java.util.Date

/** Colours for drawing several journeys on one map. */
val TRACK_COLORS = listOf(0xFFFFB300, 0xFF38BDF8, 0xFFA78BFA, 0xFFF472B6, 0xFF2DD4BF, 0xFFFB923C)

/**
 * An OpenStreetMap view showing one or more tracks (each its own colour),
 * a dot per point (tap for date and time) and the watch's live position.
 * [fitKey]: when it changes, the map zooms to fit the tracks again.
 */
@Composable
fun TrackMap(
    tracks: List<List<TrackPoint>>,
    live: WatchStatus?,
    modifier: Modifier = Modifier,
    fitKey: Any? = null,
    showDots: Boolean = true,
) {
    val ctx = LocalContext.current
    var fittedFor by remember { mutableStateOf<Any?>(Unit) }

    val map = remember {
        MapView(ctx).apply {
            setTileSource(TileSourceFactory.MAPNIK)
            setMultiTouchControls(true)
            zoomController.setVisibility(CustomZoomButtonsController.Visibility.NEVER)
            controller.setZoom(15.0)
            minZoomLevel = 3.0
            overlayManager.tilesOverlay.setColorFilter(darkFilter())   // match the dark app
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

    AndroidView(factory = { map }, modifier = modifier, update = { m ->
        m.overlays.clear()
        val fmt = DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.MEDIUM)
        val allGeo = ArrayList<GeoPoint>()
        tracks.forEachIndexed { ti, pts ->
            val color = TRACK_COLORS[ti % TRACK_COLORS.size].toInt()
            val geo = pts.map { GeoPoint(it.lat, it.lon, it.altM.toDouble()) }
            allGeo.addAll(geo)
            if (geo.size >= 2) {
                // glow + line: a wide see-through stroke under a narrow bright one
                m.overlays.add(Polyline(m).apply {
                    setPoints(geo)
                    outlinePaint.color = (color and 0x00FFFFFF) or 0x55000000
                    outlinePaint.strokeWidth = 18f
                    outlinePaint.strokeCap = Paint.Cap.ROUND
                })
                m.overlays.add(Polyline(m).apply {
                    setPoints(geo)
                    outlinePaint.color = color
                    outlinePaint.strokeWidth = 7f
                    outlinePaint.strokeCap = Paint.Cap.ROUND
                    outlinePaint.strokeJoin = Paint.Join.ROUND
                })
            }
            val step = if (showDots) maxOf(1, pts.size / 250) else Int.MAX_VALUE
            pts.forEachIndexed { i, p ->
                val last = i == pts.lastIndex
                val first = i == 0
                if (!first && !last && (i % step != 0)) return@forEachIndexed
                m.overlays.add(Marker(m).apply {
                    position = GeoPoint(p.lat, p.lon)
                    icon = dot(
                        if (last) 0xFFEF4444.toInt() else if (first) 0xFF22C55E.toInt() else 0xFFFFE08A.toInt(),
                        if (last || first) 30 else 14,
                    )
                    setAnchor(Marker.ANCHOR_CENTER, Marker.ANCHOR_CENTER)
                    title = (if (first) "Start  " else if (last) "End  " else "") + fmt.format(Date(p.utc * 1000))
                    snippet = "${p.altM} m  -  ${p.satCount} sats  -  HDOP ${p.hdop}" + if (p.demo) "  (demo)" else ""
                })
            }
        }
        val s = live
        if (s != null && s.hasFix) {
            m.overlays.add(Marker(m).apply {
                position = GeoPoint(s.lat, s.lon)
                icon = dot(0xFF22C55E.toInt(), 44, ring = true)
                setAnchor(Marker.ANCHOR_CENTER, Marker.ANCHOR_CENTER)
                title = "Watch now"
            })
        }
        if (fittedFor != fitKey) {
            fittedFor = fitKey
            when {
                allGeo.size >= 2 -> m.post {
                    m.zoomToBoundingBox(BoundingBox.fromGeoPoints(allGeo).increaseByScale(1.35f), false)
                }
                allGeo.size == 1 -> m.controller.setCenter(allGeo[0])
                s != null && s.hasFix -> m.controller.setCenter(GeoPoint(s.lat, s.lon))
            }
        }
        m.invalidate()
    })
}

private fun dot(color: Int, sizePx: Int, ring: Boolean = false) = GradientDrawable().apply {
    shape = GradientDrawable.OVAL
    setColor(color)
    setSize(sizePx, sizePx)
    setStroke(if (ring) 8 else 3, if (ring) 0x6622C55E else 0xFF0B0B0F.toInt())
}

/** Dim the map tiles to suit the dark app. */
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
