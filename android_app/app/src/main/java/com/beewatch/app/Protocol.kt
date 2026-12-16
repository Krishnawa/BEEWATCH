package com.beewatch.app

import org.json.JSONObject
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.UUID

/**
 * The watch's Bluetooth protocol. Must match
 * firmware_full/docs/05-BLUETOOTH-PROTOCOL.md and components/ble/ble.c.
 */
object Protocol {
    private fun uuid(x: Int) = UUID.fromString(String.format("be0e%04x-8a3c-4f1e-9b6a-6d2f3c5a7e10", x))

    val SERVICE: UUID = uuid(0x0001)
    val STATUS: UUID = uuid(0x0002)
    val COMMAND: UUID = uuid(0x0003)
    val LOG: UUID = uuid(0x0004)
    val EVENT: UUID = uuid(0x0005)
    val OTA: UUID = uuid(0x0006)
    val SKY: UUID = uuid(0x0007)
    val CONFIG: UUID = uuid(0x0008)
    val POWER: UUID = uuid(0x0009)
    val CCCD: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")

    const val DEVICE_NAME = "BEEWATCH"
    const val RECORD_SIZE = 16
}

/** One logged position (16 bytes on the watch). */
data class TrackPoint(
    val utc: Long,          // seconds since 1970
    val lat: Double,
    val lon: Double,
    val altM: Int,
    val sats: Int,          // raw byte: bit 7 = recorded in GPS demo mode
    val hdop: Float,
) {
    val satCount get() = sats and 0x7F
    val demo get() = (sats and 0x80) != 0

    fun toBytes(): ByteArray {
        val b = ByteBuffer.allocate(Protocol.RECORD_SIZE).order(ByteOrder.LITTLE_ENDIAN)
        b.putInt(utc.toInt())
        b.putInt(Math.round(lat * 1e7).toInt())
        b.putInt(Math.round(lon * 1e7).toInt())
        b.putShort(altM.toShort())
        b.put(sats.toByte())
        b.put((hdop * 10).toInt().coerceIn(0, 255).toByte())
        return b.array()
    }

    companion object {
        fun fromBuffer(b: ByteBuffer): TrackPoint {
            val utc = b.int.toLong() and 0xFFFFFFFFL
            val lat = b.int / 1e7
            val lon = b.int / 1e7
            val alt = b.short.toInt()
            val sats = b.get().toInt() and 0xFF
            val hdop = (b.get().toInt() and 0xFF) / 10f
            return TrackPoint(utc, lat, lon, alt, sats, hdop)
        }
    }
}

/** A LOG notification: either records, or the end marker. */
sealed class LogPacket {
    data class Records(val firstIndex: Long, val points: List<TrackPoint>) : LogPacket()
    data class End(val total: Long) : LogPacket()

    companion object {
        fun parse(data: ByteArray): LogPacket? {
            if (data.size < 4) return null
            val b = ByteBuffer.wrap(data).order(ByteOrder.LITTLE_ENDIAN)
            val first = b.int.toLong() and 0xFFFFFFFFL
            if (first == 0xFFFFFFFFL) {
                val total = if (data.size >= 8) b.int.toLong() and 0xFFFFFFFFL else 0
                return End(total)
            }
            val n = (data.size - 4) / Protocol.RECORD_SIZE
            val pts = ArrayList<TrackPoint>(n)
            repeat(n) { pts.add(TrackPoint.fromBuffer(b)) }
            return Records(first, pts)
        }
    }
}

/** The STATUS JSON. */
data class WatchStatus(
    val utc: Long = 0,
    val tzMin: Int = 0,
    val batteryPct: Int = 0,
    val batteryMv: Int = 0,
    val charging: Boolean = false,
    val gps: Int = 0,          // 0 off, 1 starting, 2 searching, 3 = 2D, 4 = 3D
    val lat: Double = 0.0,
    val lon: Double = 0.0,
    val altM: Double = 0.0,
    val speedKmh: Double = 0.0,
    val satsUsed: Int = 0,
    val satsInView: Int = 0,
    val hdop: Double = 0.0,
    val steps: Long = 0,
    val logCount: Long = 0,
    val trackIntervalS: Int = 0,
    val firmware: String = "",
    val otaPct: Int = -1,
    val courseDeg: Int = 0,
    val simulated: Boolean = false,
    val chipTempC: Int = -99,  // 1.3.0: motion-sensor chip inside the watch (wrist-warmed, not air); -99 = unknown
    val receivedAt: Long = 0,
) {
    val hasFix get() = gps >= 3
    val gpsText
        get() = when (gps) {
            0 -> "GPS off"
            1 -> "Starting"
            2 -> "Searching"
            3 -> "2D fix"
            else -> "3D fix"
        }

    companion object {
        fun parse(text: String): WatchStatus? = try {
            val j = JSONObject(text)
            WatchStatus(
                utc = j.optLong("t"),
                tzMin = j.optInt("tz"),
                batteryPct = j.optInt("bat"),
                batteryMv = j.optInt("mv"),
                charging = j.optInt("chg") != 0,
                gps = j.optInt("gps"),
                lat = j.optDouble("lat", 0.0),
                lon = j.optDouble("lon", 0.0),
                altM = j.optDouble("alt", 0.0),
                speedKmh = j.optDouble("spd", 0.0),
                satsUsed = j.optInt("sats"),
                satsInView = j.optInt("view"),
                hdop = j.optDouble("hdop", 0.0),
                steps = j.optLong("steps"),
                logCount = j.optLong("log"),
                trackIntervalS = j.optInt("trk"),
                firmware = j.optString("fw"),
                otaPct = j.optInt("ota", -1),
                courseDeg = j.optInt("crs"),
                simulated = j.optInt("sim") != 0,
                chipTempC = j.optInt("tmp", -99),
                receivedAt = System.currentTimeMillis(),
            )
        } catch (e: Exception) {
            null
        }
    }
}

/** One satellite from the SKY characteristic. */
data class Satellite(
    val system: Int,        // 0 GPS, 1 GLONASS, 2 Galileo, 3 BeiDou, 4 QZSS, 5 SBAS
    val prn: Int,
    val elevation: Int,     // degrees above the horizon
    val azimuth: Int,       // compass degrees
    val snr: Int,           // dB-Hz, 0 = not heard
    val used: Boolean,
) {
    val systemName get() = SYSTEMS.getOrElse(system) { "?" }

    /**
     * The satellite's own number within its system. The watch passes on the ID from the
     * GPS module's GSV sentences (RYS8830 / Sony CXD5605: NMEA 4.10, one talker per system,
     * GP GPS + SBAS, GL GLONASS, GA Galileo, BD BeiDou, GQ QZSS). NMEA shifts some ranges:
     *   GPS 1-32 as is            SBAS 33-64 = PRN 120-151 (ID + 87)
     *   GLONASS 65-96 = slot 1-32 Galileo 1-36 as is
     *   BeiDou 1-63 as is (older firmware 201-263 = ID - 200)
     *   QZSS 1-10 as is (NMEA 4.11) or 193-202 = QZSS 1-10 (ID - 192)
     * The ID the module sent stays in [prn] and is shown next to the label when it differs.
     */
    val number
        get() = when (system) {
            1 -> if (prn in 65..96) prn - 64 else prn
            3 -> if (prn in 201..263) prn - 200 else prn
            4 -> if (prn in 193..202) prn - 192 else prn
            5 -> if (prn in 33..64) prn + 87 else prn
            else -> prn
        }

    /** "GPS 7", "GLONASS 4", "QZSS 2", "SBAS 127" */
    val label get() = "$systemName $number"

    /** The raw ID from the module when it is not the same as [number], e.g. "ID 68". */
    val rawIdNote get() = if (number != prn) "ID $prn" else ""

    /** Unique per satellite across systems (GPS 7 and Galileo 7 differ). */
    val key get() = (system shl 8) or prn

    companion object {
        val SYSTEMS = listOf("GPS", "GLONASS", "Galileo", "BeiDou", "QZSS", "SBAS")

        /** [count][count x 7 bytes: sys, prn, elev, az lo, az hi, snr, used] */
        fun parseList(d: ByteArray): List<Satellite> {
            if (d.isEmpty()) return emptyList()
            val n = minOf(d[0].toInt() and 0xFF, (d.size - 1) / 7)
            return List(n) { i ->
                val o = 1 + i * 7
                val sys = d[o].toInt() and 0xFF
                val prn = d[o + 1].toInt() and 0xFF
                Satellite(
                    // NMEA 4.10 lets a module report QZSS as GP 193-202; the watch firmware
                    // only catches that for "GN", so fix it up here.
                    system = if (sys == 0 && prn in 193..202) 4 else sys,
                    prn = prn,
                    elevation = d[o + 2].toInt(),
                    azimuth = (d[o + 3].toInt() and 0xFF) or ((d[o + 4].toInt() and 0xFF) shl 8),
                    snr = d[o + 5].toInt() and 0xFF,
                    used = d[o + 6].toInt() != 0,
                )
            }
        }
    }
}

/** Every watch setting (CONFIG JSON). Keys are the "SET key value" names. */
data class WatchConfig(val values: Map<String, Int> = emptyMap()) {
    operator fun get(key: String): Int = values[key] ?: DEFAULTS[key] ?: 0
    fun with(key: String, v: Int) = WatchConfig(values + (key to v))
    val known get() = values.isNotEmpty()

    companion object {
        val DEFAULTS = mapOf(
            "bri" to 60, "face" to 0, "acc" to 0, "tmo" to 8, "dslp" to 60, "tz" to 330,
            "ble" to 1, "raise" to 1, "rsens" to 1, "chime" to 0, "mute" to 0, "h24" to 1,
            "gsync" to 1, "goal" to 8000, "trk" to 0, "hgt" to 170, "wgt" to 65, "vol" to 80,
            "rot" to 0, "sim" to 0, "pwr" to 0,
            "fps" to 0, "eco" to 0, "spi" to 0,   // 1.3.0
        )

        fun parse(text: String): WatchConfig? = try {
            val j = JSONObject(text)
            WatchConfig(j.keys().asSequence().associateWith { j.optInt(it) })
        } catch (e: Exception) {
            null
        }
    }
}

/** One battery reading from the watch's history (8 bytes). */
data class BatteryPoint(val utc: Long, val mv: Int, val percent: Int, val charging: Boolean) {
    fun toBytes(): ByteArray = ByteBuffer.allocate(8).order(ByteOrder.LITTLE_ENDIAN).apply {
        putInt(utc.toInt()); putShort(mv.toShort()); put(percent.toByte()); put(if (charging) 1 else 0)
    }.array()

    companion object {
        fun from(b: ByteBuffer) = BatteryPoint(
            b.int.toLong() and 0xFFFFFFFFL, b.short.toInt() and 0xFFFF,
            b.get().toInt() and 0xFF, b.get().toInt() != 0,
        )
    }
}

/** Seconds spent in each state on one day (power_day_t, 40 bytes). */
data class PowerDay(
    val day: Long,          // local days since 1970
    val screenS: Long, val briSum: Long, val awakeS: Long, val deepS: Long,
    val gpsS: Long, val bleS: Long, val advS: Long, val buzzS: Long,
    val wakes: Int, val mode: Int,
) {
    val avgBrightness get() = if (screenS > 0) (briSum / screenS).toInt() else 0
    val trackedS get() = screenS + awakeS + deepS

    companion object {
        fun from(b: ByteBuffer): PowerDay {
            fun u() = b.int.toLong() and 0xFFFFFFFFL
            val d = u(); val scr = u(); val bri = u(); val awk = u(); val dsl = u()
            val gps = u(); val ble = u(); val adv = u(); val buz = u()
            val wakes = b.short.toInt() and 0xFFFF
            val mode = b.get().toInt() and 0xFF
            b.get()
            return PowerDay(d, scr, bri, awk, dsl, gps, ble, adv, buz, wakes, mode)
        }
    }
}

/** The answer to "POWER": usage per day + battery history + current state. */
data class PowerReport(
    val days: List<PowerDay>,           // [0] = today
    val history: List<BatteryPoint>,
    val mode: Int, val percent: Int, val charging: Boolean, val mv: Int,
    val hoursLeft: Int, val drainPctPerH: Double,
    val receivedAt: Long = System.currentTimeMillis(),
)
