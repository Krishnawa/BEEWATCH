package com.beewatch.app

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import java.util.Locale

/** Current weather from Open-Meteo (free, no API key). */
object Weather {
    data class Now(val tempC: Int, val code: Int, val text: String)

    suspend fun fetch(lat: Double, lon: Double): Now? = withContext(Dispatchers.IO) {
        try {
            val url = URL(
                String.format(
                    Locale.US,
                    "https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f&current=temperature_2m,weather_code",
                    lat, lon
                )
            )
            val c = url.openConnection() as HttpURLConnection
            c.connectTimeout = 8000
            c.readTimeout = 8000
            val body = c.inputStream.bufferedReader().readText()
            c.disconnect()
            val cur = JSONObject(body).getJSONObject("current")
            val code = cur.getInt("weather_code")
            Now(Math.round(cur.getDouble("temperature_2m")).toInt(), code, describe(code))
        } catch (e: Exception) {
            null
        }
    }

    /** WMO weather codes -> short text (fits the watch face). */
    fun describe(code: Int): String = when (code) {
        0 -> "Clear"
        1, 2 -> "Partly cloudy"
        3 -> "Cloudy"
        45, 48 -> "Fog"
        51, 53, 55, 56, 57 -> "Drizzle"
        61, 63, 65, 66, 67 -> "Rain"
        71, 73, 75, 77 -> "Snow"
        80, 81, 82 -> "Showers"
        85, 86 -> "Snow showers"
        95, 96, 99 -> "Thunderstorm"
        else -> "Weather"
    }
}
