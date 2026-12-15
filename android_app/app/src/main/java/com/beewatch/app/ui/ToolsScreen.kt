package com.beewatch.app.ui

import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.beewatch.app.Updater
import com.beewatch.app.WatchLink
import androidx.compose.ui.platform.LocalContext
import androidx.compose.runtime.mutableIntStateOf
import java.text.DateFormat
import java.util.Date

private val INTERVALS = listOf("Off" to 0, "1 min" to 60, "5 min" to 300, "15 min" to 900, "30 min" to 1800, "60 min" to 3600)

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun ToolsScreen() {
    val st by WatchLink.status.collectAsStateWithLifecycle()
    val state by WatchLink.state.collectAsStateWithLifecycle()
    val ota by WatchLink.otaProgress.collectAsStateWithLifecycle()
    val points by WatchLink.repo.points.collectAsStateWithLifecycle()
    val connected = state == WatchLink.State.CONNECTED
    var confirm by remember { mutableStateOf<String?>(null) }
    var raw by remember { mutableStateOf("") }
    var release by remember { mutableStateOf<Updater.Release?>(null) }
    var dl by remember { mutableIntStateOf(-1) }
    var dlWhat by remember { mutableStateOf("") }

    val pickBin = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) WatchLink.launch { WatchLink.updateFirmware(uri) }
    }

    Column(
        Modifier.verticalScroll(rememberScrollState()).padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        Section("Location logging", "How often the watch saves where it is, even while it sleeps.") {
            FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                INTERVALS.forEach { (label, sec) ->
                    FilterChip(
                        selected = st?.trackIntervalS == sec, enabled = connected,
                        onClick = { WatchLink.launch { WatchLink.setTrackInterval(sec) } },
                        label = { Text(label) },
                        colors = FilterChipDefaults.filterChipColors(selectedContainerColor = Honey,
                            selectedLabelColor = Color.Black),
                    )
                }
            }
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedButton(enabled = connected, onClick = { WatchLink.launch { WatchLink.markNow() } }) {
                    Text("Save position now")
                }
                OutlinedButton(enabled = connected, onClick = { WatchLink.launch { WatchLink.syncLog() } }) {
                    Text("Download")
                }
            }
            val last = WatchLink.repo.lastSyncMillis
            Text(
                "${points.size} points on this phone" +
                    (if (last > 0) ", last download " + DateFormat.getDateTimeInstance(DateFormat.SHORT, DateFormat.SHORT).format(Date(last)) else ""),
                color = Muted, fontSize = 12.sp,
            )
        }

        Section("Clock", "The app sets the watch's clock and time zone each time it connects.") {
            OutlinedButton(enabled = connected, onClick = { WatchLink.launch { WatchLink.syncTime(); WatchLink.say("Clock sent") } }) {
                Text("Set watch clock now")
            }
        }

        Section("Updates", "Check GitHub for the newest release. Watch firmware goes over Bluetooth (OTA); if anything goes wrong the watch keeps its old version. The app updates itself through Android's installer.") {
            val ctx = LocalContext.current
            val appVersion = remember {
                try { ctx.packageManager.getPackageInfo(ctx.packageName, 0).versionName ?: "?" } catch (e: Exception) { "?" }
            }
            Text("Watch firmware: ${st?.firmware?.ifEmpty { "?" } ?: "not connected"}     App: $appVersion",
                color = Muted, fontSize = 12.sp)
            if (ota >= 0) {
                Text("Sending to the watch... $ota %", color = Honey)
                LinearProgressIndicator(progress = { ota / 100f }, modifier = Modifier.fillMaxWidth(), color = Honey)
            } else if (dl >= 0) {
                Text("Downloading $dlWhat... $dl %", color = Sky)
                LinearProgressIndicator(progress = { dl / 100f }, modifier = Modifier.fillMaxWidth(), color = Sky)
            } else {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Button(onClick = {
                        WatchLink.launch {
                            val r = Updater.latest()
                            release = r
                            if (r == null) WatchLink.say("Could not reach GitHub")
                        }
                    }) { Text("Check GitHub") }
                    OutlinedButton(enabled = connected, onClick = { pickBin.launch(arrayOf("application/octet-stream", "*/*")) }) {
                        Text("Choose .bin file")
                    }
                }
                release?.let { r ->
                    val fwNew = st?.firmware?.let { Updater.newer(r.version, it) } ?: false
                    val appNew = Updater.newer(r.version, appVersion)
                    Text("Latest release: ${r.tag}", fontWeight = FontWeight.SemiBold)
                    // Two watch editions: Standard (firmware_full) and Turbo (firmware_turbo).
                    // The highlighted button keeps the edition the watch has now.
                    val isTurbo = st?.firmware?.contains("turbo") == true
                    listOf(
                        Triple("Standard", r.firmwareUrl, !isTurbo),
                        Triple("Turbo", r.turboUrl, isTurbo),
                    ).forEach { (edition, url, current) ->
                        if (url != null) {
                            val highlight = fwNew && current
                            Button(
                                enabled = connected,
                                colors = ButtonDefaults.buttonColors(containerColor = if (highlight) Good else CardBg),
                                onClick = {
                                    WatchLink.launch {
                                        dlWhat = "firmware"
                                        dl = 0
                                        val bin = Updater.download(url) { dl = it }
                                        dl = -1
                                        if (bin == null) WatchLink.say("Download failed") else WatchLink.updateFirmware(bin)
                                    }
                                },
                            ) {
                                Text(when {
                                    current && fwNew -> "Update watch to ${r.version} ($edition)"
                                    current -> "Re-install ${r.version} ($edition)"
                                    else -> "Switch watch to $edition ${r.version}"
                                })
                            }
                        }
                    }
                    if (r.turboUrl != null) {
                        Text("Turbo draws with both processor cores and faster memory for a higher frame rate. " +
                            "Standard is the tested, smaller edition. You can switch back any time.",
                            color = Muted, fontSize = 12.sp)
                    }
                    if (r.apkUrl != null) {
                        Button(
                            colors = ButtonDefaults.buttonColors(containerColor = if (appNew) Good else CardBg),
                            onClick = {
                                WatchLink.launch {
                                    dlWhat = "app"
                                    dl = 0
                                    val apk = Updater.download(r.apkUrl) { dl = it }
                                    dl = -1
                                    if (apk == null || apk.size < 100_000) {
                                        WatchLink.say("App download failed")
                                    } else {
                                        kotlinx.coroutines.withContext(kotlinx.coroutines.Dispatchers.Main) {
                                            if (!Updater.installApk(ctx, apk)) {
                                                WatchLink.say("Allow installs from BEEWATCH, then tap Update again")
                                            }
                                        }
                                    }
                                }
                            },
                        ) { Text(if (appNew) "Update app to ${r.version}" else "App is up to date (install again)") }
                        Text("Android asks you to confirm the install. Your journeys and settings stay.", color = Muted, fontSize = 11.sp)
                    }
                }
            }
        }

        Section("GNSS expert", "Send a raw RYS8830 command (see GNSS_COMMANDS.md), e.g. @GCD for a cold start. Replies appear in the watch's serial log.") {
            Row(verticalAlignment = Alignment.CenterVertically) {
                OutlinedTextField(raw, { raw = it.take(38) }, singleLine = true, modifier = Modifier.weight(1f),
                    label = { Text("@command") })
                TextButton(enabled = connected && raw.startsWith("@"), onClick = {
                    val c = raw
                    WatchLink.launch { WatchLink.command("GNSS $c") }
                }) { Text("Send") }
            }
        }

        Section("Watch power", "Restart the watch, or turn it off to save the battery (for storage or travel). " +
                "Turned off, it uses almost nothing, but alarms and location logging stop. " +
                "To turn it on again, hold BOTH watch buttons for about 3 seconds. " +
                "Holding both buttons for 3 s while it runs also turns it off.") {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedButton(enabled = connected, onClick = { confirm = "reboot" }) { Text("Restart watch") }
                OutlinedButton(enabled = connected, onClick = { confirm = "shutdown" }) { Text("Turn watch off") }
            }
        }

        Section("Data", null) {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedButton(enabled = connected, onClick = { confirm = "watch" }) { Text("Clear watch log") }
                OutlinedButton(onClick = { confirm = "phone" }) { Text("Clear phone copy") }
            }
            OutlinedButton(onClick = { WatchLink.forget(); WatchLink.say("Watch forgotten. Tap Connect to find it again.") }) {
                Text("Forget this watch")
            }
        }

        Text(
            "BEEWATCH app  -  map data (c) OpenStreetMap contributors  -  weather by Open-Meteo.com",
            color = Muted, fontSize = 11.sp,
        )
    }

    confirm?.let { what ->
        // One dialog for every "are you sure?" on this screen.
        val (title, body, action) = when (what) {
            "reboot" -> Triple("Restart the watch?",
                "It saves today's steps, restarts and connects again after a few seconds.", "Restart")
            "shutdown" -> Triple("Turn the watch off?",
                "Alarms, timers and location logging stop while it is off. " +
                    "To turn it on, hold BOTH watch buttons for about 3 seconds.", "Turn off")
            "watch" -> Triple("Delete the log on the watch?",
                "This cannot be undone. Download first if you want to keep it.", "Delete")
            else -> Triple("Delete the track on this phone?",
                "This cannot be undone. Download first if you want to keep it.", "Delete")
        }
        AlertDialog(
            onDismissRequest = { confirm = null },
            title = { Text(title) },
            text = { Text(body) },
            confirmButton = {
                Button(colors = ButtonDefaults.buttonColors(containerColor = Bad), onClick = {
                    when (what) {
                        "reboot" -> WatchLink.launch { WatchLink.rebootWatch() }
                        "shutdown" -> WatchLink.launch { WatchLink.shutdownWatch() }
                        "watch" -> WatchLink.launch { WatchLink.clearWatchLog() }
                        else -> WatchLink.repo.clear()
                    }
                    confirm = null
                }) { Text(action) }
            },
            dismissButton = { TextButton(onClick = { confirm = null }) { Text("Cancel") } },
        )
    }
}

@Composable
fun Section(title: String, help: String?, content: @Composable () -> Unit) {
    Card(
        colors = CardDefaults.cardColors(containerColor = CardBg), shape = RoundedCornerShape(22.dp),
        modifier = Modifier.fillMaxWidth(),
    ) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Text(title, fontWeight = FontWeight.Bold, fontSize = 17.sp)
            if (help != null) Text(help, color = Muted, fontSize = 13.sp)
            content()
        }
    }
}
