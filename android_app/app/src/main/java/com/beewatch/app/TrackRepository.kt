package com.beewatch.app

import android.content.Context
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import java.io.File
import java.io.OutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.TimeZone

/**
 * The phone's copy of the watch's location log: a file of 16-byte records in
 * the same format as on the watch (app files folder, "track.bin").
 */
class TrackRepository(context: Context) {
    private val file = File(context.filesDir, "track.bin")
    private val prefs = context.getSharedPreferences("track", Context.MODE_PRIVATE)
    private val _points = MutableStateFlow<List<TrackPoint>>(emptyList())
    val points: StateFlow<List<TrackPoint>> = _points

    /** Index of the next record to ask the watch for. */
    var nextWatchIndex: Long
        get() = prefs.getLong("next", 0)
        set(v) = prefs.edit().putLong("next", v).apply()

    var lastSyncMillis: Long
        get() = prefs.getLong("lastSync", 0)
        set(v) = prefs.edit().putLong("lastSync", v).apply()

    init {
        load()
    }

    private fun load() {
        if (!file.exists()) return
        val bytes = file.readBytes()
        val b = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
        val list = ArrayList<TrackPoint>(bytes.size / Protocol.RECORD_SIZE)
        while (b.remaining() >= Protocol.RECORD_SIZE) list.add(TrackPoint.fromBuffer(b))
        _points.value = list
    }

    /** Add points, skipping any we already have (same or older time). */
    @Synchronized
    fun add(newPoints: List<TrackPoint>): Int {
        val lastUtc = _points.value.lastOrNull()?.utc ?: 0L
        val fresh = newPoints.filter { it.utc > lastUtc && (it.lat != 0.0 || it.lon != 0.0) }
            .sortedBy { it.utc }
        if (fresh.isEmpty()) return 0
        file.appendBytes(fresh.fold(ByteArray(0)) { acc, p -> acc + p.toBytes() })
        _points.value = _points.value + fresh
        return fresh.size
    }

    @Synchronized
    fun clear() {
        file.delete()
        nextWatchIndex = 0
        _points.value = emptyList()
    }

    /** Write a CSV file (opens in Excel / Sheets): one row per point with the
     *  full local date and time, plus UTC, so nothing is ambiguous. */
    fun exportCsv(out: OutputStream, pts: List<TrackPoint>) {
        val local = SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US)
        val iso = SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss'Z'", Locale.US).apply {
            timeZone = TimeZone.getTimeZone("UTC")
        }
        val w = out.bufferedWriter()
        w.write("local_date_time,utc,unix_time,latitude,longitude,altitude_m,satellites,hdop,demo\n")
        for (p in pts) {
            val d = Date(p.utc * 1000)
            w.write(
                String.format(
                    Locale.US, "%s,%s,%d,%.7f,%.7f,%d,%d,%.1f,%d\n",
                    local.format(d), iso.format(d), p.utc, p.lat, p.lon, p.altM, p.satCount, p.hdop,
                    if (p.demo) 1 else 0,
                )
            )
        }
        w.flush()
    }

    /** Write a GPX file (opens in Google Earth, Strava, OsmAnd ...). */
    fun exportGpx(out: OutputStream, pts: List<TrackPoint>, name: String = "BEEWATCH track") {
        val iso = SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss'Z'", Locale.US).apply {
            timeZone = TimeZone.getTimeZone("UTC")
        }
        val w = out.bufferedWriter()
        w.write("""<?xml version="1.0" encoding="UTF-8"?>""" + "\n")
        w.write("""<gpx version="1.1" creator="BEEWATCH" xmlns="http://www.topografix.com/GPX/1/1">""" + "\n")
        w.write("<trk><name>$name</name><trkseg>\n")
        for (p in pts) {
            w.write(
                String.format(
                    Locale.US, "<trkpt lat=\"%.7f\" lon=\"%.7f\"><ele>%d</ele><time>%s</time><sat>%d</sat><hdop>%.1f</hdop></trkpt>\n",
                    p.lat, p.lon, p.altM, iso.format(Date(p.utc * 1000)), p.satCount, p.hdop
                )
            )
        }
        w.write("</trkseg></trk></gpx>\n")
        w.flush()
    }
}
