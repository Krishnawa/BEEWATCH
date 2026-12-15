package com.beewatch.app

import android.app.Notification
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder
import androidx.core.app.NotificationCompat
import androidx.core.content.ContextCompat
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.launch

/**
 * Keeps the Bluetooth link alive while the app is in the background, so
 * "find my phone" works and new location points are downloaded every
 * 15 minutes. Shows a small permanent notification (Android requires it).
 */
class WatchService : Service() {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
    private var started = false

    companion object {
        private const val NOTIF_ID = 1
        fun start(ctx: Context) {
            ContextCompat.startForegroundService(ctx, Intent(ctx, WatchService::class.java))
        }
        fun stop(ctx: Context) {
            ctx.stopService(Intent(ctx, WatchService::class.java))
        }
    }

    override fun onBind(intent: Intent?): IBinder? = null

    private fun notification(text: String): Notification {
        val open = PendingIntent.getActivity(
            this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE
        )
        return NotificationCompat.Builder(this, BeeApp.CHANNEL_LINK)
            .setSmallIcon(R.drawable.ic_stat_bee)
            .setContentTitle("BEEWATCH")
            .setContentText(text)
            .setContentIntent(open)
            .setOngoing(true)
            .setSilent(true)
            .build()
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val n = notification("Connecting...")
        if (Build.VERSION.SDK_INT >= 29) {
            startForeground(NOTIF_ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE)
        } else {
            startForeground(NOTIF_ID, n)
        }
        if (started) return START_STICKY
        started = true
        WatchLink.connect()

        val nm = getSystemService(NotificationManager::class.java)
        scope.launch {
            WatchLink.state.combine(WatchLink.status) { st, s -> st to s }.collect { (st, s) ->
                val text = when (st) {
                    WatchLink.State.CONNECTED ->
                        if (s != null) "Connected  -  battery ${s.batteryPct}%  -  ${s.gpsText}" else "Connected"
                    WatchLink.State.SCANNING -> "Looking for the watch..."
                    WatchLink.State.CONNECTING -> "Connecting..."
                    WatchLink.State.DISCONNECTED -> "Waiting for the watch (it may be asleep)"
                }
                nm.notify(NOTIF_ID, notification(text))
            }
        }
        // Every 15 minutes while connected: new points + fresh weather.
        scope.launch {
            delay(5_000)
            while (true) {
                if (WatchLink.state.value == WatchLink.State.CONNECTED) {
                    WatchLink.syncLog()
                    WatchLink.sendWeather()
                    WatchLink.requestPower()          // battery history for the Battery tab
                }
                delay(15 * 60_000L)
            }
        }
        return START_STICKY
    }

    override fun onDestroy() {
        scope.cancel()
        WatchLink.disconnect()
        super.onDestroy()
    }
}
