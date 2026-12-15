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
    val sats: Int,
    val hdop: Float,
) {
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
                receivedAt = System.currentTimeMillis(),
            )
        } catch (e: Exception) {
            null
        }
    }
}
