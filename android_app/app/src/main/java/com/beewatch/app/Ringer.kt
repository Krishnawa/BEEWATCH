package com.beewatch.app

import android.app.NotificationManager
import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.media.AudioAttributes
import android.media.AudioManager
import android.media.Ringtone
import android.media.RingtoneManager
import android.os.Handler
import android.os.Looper
import androidx.core.app.NotificationCompat
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow

/** "Find my phone": rings loudly (alarm sound) until stopped or 30 s pass. */
object Ringer {
    private var tone: Ringtone? = null
    private val handler = Handler(Looper.getMainLooper())
    private val _ringing = MutableStateFlow(false)
    val ringing: StateFlow<Boolean> = _ringing
    private const val NOTIF_ID = 2

    fun start(ctx: Context) {
        handler.post {
            stop(ctx)
            val uri = RingtoneManager.getDefaultUri(RingtoneManager.TYPE_ALARM)
                ?: RingtoneManager.getDefaultUri(RingtoneManager.TYPE_RINGTONE)
            val am = ctx.getSystemService(Context.AUDIO_SERVICE) as AudioManager
            am.setStreamVolume(AudioManager.STREAM_ALARM, am.getStreamMaxVolume(AudioManager.STREAM_ALARM), 0)
            tone = RingtoneManager.getRingtone(ctx, uri)?.apply {
                audioAttributes = AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_ALARM)
                    .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION)
                    .build()
                play()
            }
            _ringing.value = true
            val stopIntent = PendingIntent.getBroadcast(
                ctx, 0, Intent(ctx, StopRingReceiver::class.java), PendingIntent.FLAG_IMMUTABLE
            )
            val n = NotificationCompat.Builder(ctx, BeeApp.CHANNEL_ALERT)
                .setSmallIcon(R.drawable.ic_stat_bee)
                .setContentTitle("Your watch is looking for this phone")
                .setContentText("Tap Stop when you found it")
                .setPriority(NotificationCompat.PRIORITY_MAX)
                .setCategory(NotificationCompat.CATEGORY_ALARM)
                .addAction(0, "Stop", stopIntent)
                .setDeleteIntent(stopIntent)
                .build()
            (ctx.getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager).notify(NOTIF_ID, n)
            handler.postDelayed({ stop(ctx) }, 30_000)
        }
    }

    fun stop(ctx: Context) {
        handler.removeCallbacksAndMessages(null)
        tone?.stop()
        tone = null
        _ringing.value = false
        (ctx.getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager).cancel(NOTIF_ID)
    }
}

class StopRingReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent?) {
        Ringer.stop(context)
    }
}
