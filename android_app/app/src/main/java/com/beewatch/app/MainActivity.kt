package com.beewatch.app

import android.Manifest
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.runtime.mutableStateOf
import androidx.core.content.ContextCompat
import com.beewatch.app.ui.BeeTheme
import com.beewatch.app.ui.MainScreen

class MainActivity : ComponentActivity() {

    private val permissionsGranted = mutableStateOf(false)

    private val needed: Array<String>
        get() = buildList {
            if (Build.VERSION.SDK_INT >= 31) {
                add(Manifest.permission.BLUETOOTH_SCAN)
                add(Manifest.permission.BLUETOOTH_CONNECT)
            } else {
                add(Manifest.permission.ACCESS_FINE_LOCATION)
            }
            if (Build.VERSION.SDK_INT >= 33) add(Manifest.permission.POST_NOTIFICATIONS)
        }.toTypedArray()

    private val requestPerms =
        registerForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { checkPermissions() }

    private fun checkPermissions() {
        // Notifications are nice to have; Bluetooth (or location on old phones) is required.
        val required = needed.filter { it != Manifest.permission.POST_NOTIFICATIONS }
        val ok = required.all {
            ContextCompat.checkSelfPermission(this, it) == PackageManager.PERMISSION_GRANTED
        }
        permissionsGranted.value = ok
        if (ok) WatchService.start(this)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        WatchLink.init(this)
        checkPermissions()
        if (!permissionsGranted.value) requestPerms.launch(needed)

        setContent {
            BeeTheme {
                MainScreen(
                    permissionsOk = permissionsGranted.value,
                    askPermissions = { requestPerms.launch(needed) },
                )
            }
        }
    }
}
