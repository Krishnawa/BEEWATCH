package com.beewatch.app

import android.app.Application
import android.app.NotificationChannel
import android.app.NotificationManager
import org.osmdroid.config.Configuration

class BeeApp : Application() {
    companion object {
        const val CHANNEL_LINK = "link"
        const val CHANNEL_ALERT = "alert"
    }

    override fun onCreate() {
        super.onCreate()
        WatchLink.init(this)

        // OpenStreetMap asks every app to identify itself.
        Configuration.getInstance().userAgentValue = packageName
        Configuration.getInstance().osmdroidBasePath = cacheDir

        val nm = getSystemService(NotificationManager::class.java)
        nm.createNotificationChannel(
            NotificationChannel(CHANNEL_LINK, "Watch connection", NotificationManager.IMPORTANCE_LOW)
        )
        nm.createNotificationChannel(
            NotificationChannel(CHANNEL_ALERT, "Find my phone", NotificationManager.IMPORTANCE_HIGH)
        )
    }
}
