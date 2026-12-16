package com.beewatch.app

import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow

/**
 * Keeps the last 30 minutes of satellite signal strengths (C/N0, dB-Hz) from the SKY
 * notifications, so the Satellites screen can draw them over time and two antennas can be
 * compared. Lives for as long as the app process does; "Clear" starts a new comparison.
 */
object SignalHistory {
    class Sample(
        val t: Long,                 // phone time, ms
        val snr: Map<Int, Int>,      // Satellite.key -> dB-Hz, only satellites actually heard
        val top4: Float,             // average of the 4 strongest heard (fewer if fewer heard)
        val used: Int,
        val heard: Int,
    )

    const val KEEP_MS = 30 * 60_000L
    private const val MAX_SAMPLES = 4000

    private val _samples = MutableStateFlow<List<Sample>>(emptyList())
    val samples: StateFlow<List<Sample>> = _samples

    /** Last known details of every satellite in the history (for names and colours).
     *  Written from the Bluetooth thread, read by the screen: a concurrent map. */
    val seen = java.util.concurrent.ConcurrentHashMap<Int, Satellite>()

    @Synchronized
    fun add(sats: List<Satellite>, now: Long = System.currentTimeMillis()) {
        if (sats.isEmpty()) return
        val heard = sats.filter { it.snr > 0 }
        sats.forEach { seen[it.key] = it }
        val top = heard.map { it.snr }.sortedDescending().take(4)
        val s = Sample(
            t = now,
            snr = heard.associate { it.key to it.snr },
            top4 = if (top.isEmpty()) 0f else top.average().toFloat(),
            used = sats.count { it.used },
            heard = heard.size,
        )
        _samples.value = (_samples.value + s).filter { now - it.t <= KEEP_MS }.takeLast(MAX_SAMPLES)
    }

    @Synchronized
    fun clear() {
        _samples.value = emptyList()
        seen.clear()
    }
}
