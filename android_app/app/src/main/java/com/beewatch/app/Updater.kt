package com.beewatch.app

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.provider.Settings
import androidx.core.content.FileProvider
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL

/**
 * Looks for the newest BEEWATCH release on GitHub
 * (github.com/Krishnawa/BEEWATCH/releases). A release carries:
 *   beewatch_full.bin   the watch firmware (sent over Bluetooth = OTA)
 *   beewatch-app.apk    this app
 */
object Updater {
    private const val API = "https://api.github.com/repos/Krishnawa/BEEWATCH/releases/latest"

    data class Release(
        val tag: String,           // "v1.1.0"
        val version: String,       // "1.1.0"
        val notes: String,
        val pageUrl: String,
        val firmwareUrl: String?,
        val apkUrl: String?,
        val turboUrl: String? = null,   // 1.3.1: the TURBO watch edition (firmware_turbo)
    )

    suspend fun latest(): Release? = withContext(Dispatchers.IO) {
        try {
            val c = URL(API).openConnection() as HttpURLConnection
            c.setRequestProperty("Accept", "application/vnd.github+json")
            c.connectTimeout = 10000
            c.readTimeout = 10000
            val j = JSONObject(c.inputStream.bufferedReader().readText())
            c.disconnect()
            val assets = j.getJSONArray("assets")
            var fw: String? = null
            var apk: String? = null
            var turbo: String? = null
            for (i in 0 until assets.length()) {
                val a = assets.getJSONObject(i)
                val name = a.getString("name")
                val url = a.getString("browser_download_url")
                if (name == "beewatch_full.bin") fw = url
                if (name == "beewatch_turbo.bin") turbo = url
                if (name.endsWith(".apk")) apk = url
            }
            val tag = j.getString("tag_name")
            Release(tag, tag.removePrefix("v"), j.optString("body"), j.getString("html_url"), fw, apk, turbo)
        } catch (e: Exception) {
            null
        }
    }

    suspend fun download(url: String, progress: (Int) -> Unit = {}): ByteArray? = withContext(Dispatchers.IO) {
        try {
            val c = URL(url).openConnection() as HttpURLConnection
            c.instanceFollowRedirects = true
            c.connectTimeout = 15000
            c.readTimeout = 30000
            val total = c.contentLength
            val out = java.io.ByteArrayOutputStream(if (total > 0) total else 1 shl 20)
            c.inputStream.use { input ->
                val buf = ByteArray(16384)
                while (true) {
                    val n = input.read(buf)
                    if (n < 0) break
                    out.write(buf, 0, n)
                    if (total > 0) progress(out.size() * 100 / total)
                }
            }
            c.disconnect()
            out.toByteArray()
        } catch (e: Exception) {
            null
        }
    }

    /**
     * Hand a downloaded APK to Android's installer. Android shows its own
     * "Update this app?" screen; the user taps Install. The first time,
     * Android asks to allow installs from BEEWATCH (returns false then:
     * allow it, come back and tap Update again).
     */
    fun installApk(ctx: Context, apk: ByteArray): Boolean {
        if (!ctx.packageManager.canRequestPackageInstalls()) {
            ctx.startActivity(
                Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:${ctx.packageName}"))
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            )
            return false
        }
        val dir = java.io.File(ctx.cacheDir, "updates").apply { mkdirs() }
        val f = java.io.File(dir, "beewatch-app.apk")
        f.writeBytes(apk)
        val uri = FileProvider.getUriForFile(ctx, "${ctx.packageName}.files", f)
        ctx.startActivity(
            Intent(Intent.ACTION_VIEW)
                .setDataAndType(uri, "application/vnd.android.package-archive")
                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_ACTIVITY_NEW_TASK)
        )
        return true
    }

    /** true if version a is newer than b ("1.10.0" > "1.9.2"). */
    fun newer(a: String, b: String): Boolean {
        val x = a.split('.', '-').mapNotNull { it.toIntOrNull() }
        val y = b.split('.', '-').mapNotNull { it.toIntOrNull() }
        for (i in 0 until maxOf(x.size, y.size)) {
            val p = x.getOrElse(i) { 0 }
            val q = y.getOrElse(i) { 0 }
            if (p != q) return p > q
        }
        return false
    }
}
