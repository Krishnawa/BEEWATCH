package com.beewatch.app.ui

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.BatteryChargingFull
import androidx.compose.material.icons.filled.Build
import androidx.compose.material.icons.filled.Route
import androidx.compose.material.icons.filled.SatelliteAlt
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material.icons.filled.Watch
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.Icon
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.Scaffold
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.beewatch.app.Ringer
import com.beewatch.app.WatchLink

@Composable
fun MainScreen(permissionsOk: Boolean, askPermissions: () -> Unit) {
    var tab by rememberSaveable { mutableIntStateOf(0) }
    val snack = remember { SnackbarHostState() }
    val message by WatchLink.message.collectAsStateWithLifecycle()
    val ringing by Ringer.ringing.collectAsStateWithLifecycle()
    val ctx = LocalContext.current

    LaunchedEffect(message) {
        message?.takeIf { it.isNotEmpty() }?.let {
            snack.showSnackbar(it)
            WatchLink.say("")
        }
    }

    Scaffold(
        snackbarHost = { SnackbarHost(snack) },
        bottomBar = {
            NavigationBar(containerColor = CardBg) {
                NavigationBarItem(selected = tab == 0, onClick = { tab = 0 }, alwaysShowLabel = false,
                    icon = { Icon(Icons.Filled.Watch, null) }, label = { Text("Watch") })
                NavigationBarItem(selected = tab == 1, onClick = { tab = 1 }, alwaysShowLabel = false,
                    icon = { Icon(Icons.Filled.Route, null) }, label = { Text("Journeys") })
                NavigationBarItem(selected = tab == 2, onClick = { tab = 2 }, alwaysShowLabel = false,
                    icon = { Icon(Icons.Filled.SatelliteAlt, null) }, label = { Text("Sky") })
                NavigationBarItem(selected = tab == 3, onClick = { tab = 3 }, alwaysShowLabel = false,
                    icon = { Icon(Icons.Filled.BatteryChargingFull, null) }, label = { Text("Battery") })
                NavigationBarItem(selected = tab == 4, onClick = { tab = 4 }, alwaysShowLabel = false,
                    icon = { Icon(Icons.Filled.Settings, null) }, label = { Text("Settings") })
                NavigationBarItem(selected = tab == 5, onClick = { tab = 5 }, alwaysShowLabel = false,
                    icon = { Icon(Icons.Filled.Build, null) }, label = { Text("Tools") })
            }
        },
    ) { pad ->
        Box(Modifier.padding(pad).fillMaxSize()) {
            if (!permissionsOk) {
                Column(Modifier.fillMaxSize().padding(32.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                    Text("BEEWATCH needs Bluetooth permission to talk to your watch.")
                    Button(onClick = askPermissions, modifier = Modifier.padding(top = 16.dp)) {
                        Text("Allow Bluetooth")
                    }
                }
            } else {
                when (tab) {
                    0 -> WatchScreen(onOpenMap = { tab = 1 })
                    1 -> JourneysScreen()
                    2 -> SkyScreen()
                    3 -> BatteryScreen()
                    4 -> SettingsScreen()
                    else -> ToolsScreen()
                }
            }
        }
    }

    if (ringing) {
        AlertDialog(
            onDismissRequest = { Ringer.stop(ctx) },
            confirmButton = { Button(onClick = { Ringer.stop(ctx) }) { Text("Found it") } },
            title = { Text("Your watch is looking for this phone") },
            text = { Text("Someone pressed \"find my phone\" on the BEEWATCH.") },
        )
    }
}
