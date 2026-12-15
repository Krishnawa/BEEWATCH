package com.beewatch.app

import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.max
import kotlin.math.sin
import kotlin.math.sqrt

/**
 * A journey: points logged one after another without a long pause.
 *
 * The log is cut into journeys wherever
 *   - there is no point for more than 30 minutes (the watch was off, asleep
 *     without logging, or you stopped logging), or
 *   - the watch stayed in one place (within [STILL_RADIUS_M]) for more than
 *     30 minutes while logging carried on (parked, at home, in the office).
 * If the logging interval itself is longer than 30 minutes, the gap limit
 * grows to 3 x that interval, so a slow log is not cut at every point.
 */
data class Journey(val points: List<TrackPoint>) {
    val startUtc get() = points.first().utc
    val endUtc get() = points.last().utc
    val durationS get() = endUtc - startUtc
    val demo get() = points.any { it.demo }

    val distanceKm: Double by lazy { distanceKm(points) }

    /** Fastest speed between two consecutive points (km/h). */
    val maxSpeedKmh: Double by lazy {
        var m = 0.0
        for (i in 1 until points.size) {
            val dt = points[i].utc - points[i - 1].utc
            if (dt > 0) m = max(m, metres(points[i - 1], points[i]) / dt * 3.6)
        }
        m
    }

    val avgSpeedKmh get() = if (durationS > 0) distanceKm / (durationS / 3600.0) else 0.0
    val minAltM get() = points.minOf { it.altM }
    val maxAltM get() = points.maxOf { it.altM }

    /** Total climb, ignoring wiggles smaller than 3 m (GPS altitude noise). */
    val climbM: Int by lazy {
        var up = 0
        var ref = points.first().altM
        for (p in points) {
            if (p.altM - ref >= 3) { up += p.altM - ref; ref = p.altM }
            else if (ref - p.altM >= 3) ref = p.altM
        }
        up
    }

    /** Speed (km/h) at each point, for the chart (first point = 0). */
    fun speeds(): List<Double> = points.indices.map { i ->
        if (i == 0) 0.0 else {
            val dt = points[i].utc - points[i - 1].utc
            if (dt > 0) metres(points[i - 1], points[i]) / dt * 3.6 else 0.0
        }
    }

    companion object {
        const val PAUSE_S = 30 * 60L
        const val STILL_RADIUS_M = 60.0

        fun split(all: List<TrackPoint>): List<Journey> {
            if (all.isEmpty()) return emptyList()
            val pts = all.sortedBy { it.utc }

            // typical logging interval (median gap) -> gap limit
            val gaps = (1 until pts.size).map { pts[it].utc - pts[it - 1].utc }.sorted()
            val typical = if (gaps.isEmpty()) 0L else gaps[gaps.size / 2]
            val gapLimit = max(PAUSE_S, typical * 3)

            // 1) cut at time gaps
            val runs = ArrayList<MutableList<TrackPoint>>()
            var cur = mutableListOf(pts[0])
            for (i in 1 until pts.size) {
                if (pts[i].utc - pts[i - 1].utc > gapLimit) {
                    runs.add(cur); cur = mutableListOf()
                }
                cur.add(pts[i])
            }
            runs.add(cur)

            // 2) cut each run where it stood still for more than 30 minutes
            val out = ArrayList<Journey>()
            for (run in runs) {
                var part = mutableListOf<TrackPoint>()
                var i = 0
                while (i < run.size) {
                    val anchor = run[i]
                    var j = i
                    while (j + 1 < run.size && metres(anchor, run[j + 1]) < STILL_RADIUS_M) j++
                    if (run[j].utc - anchor.utc > PAUSE_S) {
                        // a long stop from i to j: end the journey at the arrival
                        // point, start the next one at the departure point
                        part.add(anchor)
                        if (part.isNotEmpty()) out.add(Journey(part))
                        part = mutableListOf(run[j])
                        i = j + 1
                    } else {
                        part.add(anchor)
                        i++
                    }
                }
                if (part.isNotEmpty()) out.add(Journey(part))
            }
            // a "journey" of one point at a stop is not interesting on its own
            return out.filter { it.points.size >= 2 || out.size == 1 }
        }

        fun metres(a: TrackPoint, b: TrackPoint): Double {
            val dLat = Math.toRadians(b.lat - a.lat)
            val dLon = Math.toRadians(b.lon - a.lon)
            val h = sin(dLat / 2) * sin(dLat / 2) +
                cos(Math.toRadians(a.lat)) * cos(Math.toRadians(b.lat)) * sin(dLon / 2) * sin(dLon / 2)
            return 6371000.0 * 2 * atan2(sqrt(h), sqrt(1 - h))
        }
    }
}

/** Length of a track along the ground (haversine formula), km. */
fun distanceKm(pts: List<TrackPoint>): Double {
    var d = 0.0
    for (i in 1 until pts.size) d += Journey.metres(pts[i - 1], pts[i])
    return d / 1000.0
}
