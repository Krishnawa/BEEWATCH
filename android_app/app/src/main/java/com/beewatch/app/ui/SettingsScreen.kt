package com.beewatch.app.ui

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.nativeCanvas
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.beewatch.app.WatchLink
import kotlin.math.cos
import kotlin.math.roundToInt
import kotlin.math.sin

/** The watch's six theme colours, same order as ACCENTS[] in ui_core.c. */
val ACCENTS = listOf(
    "Honey" to Color(0xFFFFB300), "Sky" to Color(0xFF38BDF8), "Mint" to Color(0xFF22C55E),
    "Pink" to Color(0xFFF472B6), "Violet" to Color(0xFFA78BFA), "Teal" to Color(0xFF2DD4BF),
)

/** Full control of the watch's settings. Every change is sent at once ("SET key value"). */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun SettingsScreen() {
    val cfg by WatchLink.config.collectAsStateWithLifecycle()
    val state by WatchLink.state.collectAsStateWithLifecycle()
    val on = state == WatchLink.State.CONNECTED
    fun set(k: String, v: Int) = WatchLink.launch { WatchLink.setSetting(k, v) }
    val accent = ACCENTS.getOrElse(cfg["acc"]) { ACCENTS[0] }.second

    Column(
        Modifier.verticalScroll(rememberScrollState()).padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        Text("Watch settings", fontSize = 26.sp, fontWeight = FontWeight.Bold)
        Text(
            if (!on) "Connect the watch to change its settings." else if (!cfg.known) "Reading the watch..." else "Changes go to the watch immediately.",
            color = if (on) Muted else Bad, fontSize = 13.sp,
        )

        Section("Watch face", "Tap a face to put it on the watch. The big one is a live copy of your wrist.") {
            Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
                LiveWatchMirror(Modifier.fillMaxWidth(0.72f).aspectRatio(1f))
            }
            Text(FACE_INFO.getOrElse(cfg["face"]) { "" }, color = Muted, fontSize = 12.sp)
            FACE_NAMES.indices.chunked(3).forEach { row ->
                Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    row.forEach { i ->
                        val sel = cfg["face"] == i
                        Column(
                            Modifier.weight(1f).clip(RoundedCornerShape(16.dp)).clickable(enabled = on) { set("face", i) },
                            horizontalAlignment = Alignment.CenterHorizontally,
                        ) {
                            FacePreview(i, accent, Modifier.fillMaxWidth().aspectRatio(1f)
                                .border(BorderStroke(if (sel) 3.dp else 1.dp, if (sel) accent else Color(0xFF2A2E37)), CircleShape))
                            Text(FACE_NAMES[i], fontSize = 12.sp, color = if (sel) accent else Muted, modifier = Modifier.padding(top = 4.dp))
                        }
                    }
                    repeat(3 - row.size) { Box(Modifier.weight(1f)) }
                }
            }
            Text("Temperature: \"air\" is the outdoor weather your phone sent (Watch tab > Send weather). " +
                "Without it the watch shows its own sensor chip, marked \"watch\": warmed by your wrist, so higher than the air.",
                color = Muted, fontSize = 12.sp)
        }

        Section("Theme colour", null) {
            Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                ACCENTS.forEachIndexed { i, (name, c) ->
                    val sel = cfg["acc"] == i
                    Box(
                        Modifier.size(40.dp).clip(CircleShape).background(c)
                            .border(if (sel) 3.dp else 0.dp, Color.White, CircleShape)
                            .clickable(enabled = on) { set("acc", i) },
                    )
                }
            }
            Text(ACCENTS.getOrElse(cfg["acc"]) { ACCENTS[0] }.first, color = accent, fontSize = 13.sp)
        }

        Section("Display", null) {
            SliderRow("Brightness", cfg["bri"], 5, 100, "%", on) { set("bri", it) }
            Label("Rotate screen")
            Chips(listOf("Normal" to 0, "90°" to 1, "180° (other wrist)" to 2, "270°" to 3), cfg["rot"], on) { set("rot", it) }
            Label("Screen turns off after")
            Chips(listOf("5 s" to 5, "8 s" to 8, "15 s" to 15, "30 s" to 30, "60 s" to 60), cfg["tmo"], on) { set("tmo", it) }
            SwitchRow("24-hour clock", cfg["h24"] == 1, on) { set("h24", if (it) 1 else 0) }
        }

        Section("Smoothness", "Smooth keeps the processor at full speed while the screen is on, for 60 fps hands and slides. " +
            "Eco lets it slow down between frames: a little less battery, a little less fluid. Low power mode always uses Eco.") {
            Chips(listOf("Smooth" to 0, "Eco" to 1), cfg["eco"], on && cfg["pwr"] != 2) { set("eco", it) }
            SwitchRow("FPS counter on the watch", cfg["fps"] == 1, on) { set("fps", if (it) 1 else 0) }
            Text("The counter shows how many times per second the screen was redrawn, and how long one redraw took. " +
                "A still screen shows a low number because nothing needed redrawing.", color = Muted, fontSize = 12.sp)
            Label("Display link speed (the watch restarts)")
            Chips(listOf("80 MHz (fast)" to 0, "40 MHz (safe)" to 1), cfg["spi"], on) { set("spi", it) }
            Text("Use 40 MHz only if the screen shows noise or wrong colours. Holding the lower button while the watch " +
                "starts also uses 40 MHz for that start.", color = Muted, fontSize = 12.sp)
        }

        Section("Raise to wake", "Lift your wrist to light the screen, also from deep sleep.") {
            SwitchRow("Raise to wake", cfg["raise"] == 1, on) { set("raise", if (it) 1 else 0) }
            Label("Sensitivity")
            Chips(listOf("Low" to 0, "Normal" to 1, "High" to 2), cfg["rsens"], on && cfg["raise"] == 1) { set("rsens", it) }
            CalibrationBox(on && cfg["pwr"] != 2)
        }

        Section("Sound", null) {
            SwitchRow("Mute (alarms still ring)", cfg["mute"] == 1, on) { set("mute", if (it) 1 else 0) }
            SliderRow("Volume", cfg["vol"], 10, 100, "%", on && cfg["mute"] == 0) { set("vol", it) }
            SwitchRow("Hourly chime", cfg["chime"] == 1, on) { set("chime", if (it) 1 else 0) }
        }

        Section("Power", "Deep sleep saves the most battery; buttons, raise and alarms still wake the watch.") {
            Label("Power mode (details and battery life in the Battery tab)")
            Chips(listOf("Normal" to 0, "Performance" to 1, "Low power" to 2), cfg["pwr"], on) { set("pwr", it) }
            Label("Deep sleep after the screen is off for")
            Chips(listOf("Never" to 0, "15 s" to 15, "30 s" to 30, "1 min" to 60, "5 min" to 300), cfg["dslp"], on) { set("dslp", it) }
            Label("Bluetooth")
            Chips(listOf("Off" to 0, "When screen is on" to 1, "Always" to 2), cfg["ble"], on) { set("ble", it) }
            Text("Off: the phone can no longer connect until you change it on the watch.", color = Muted, fontSize = 12.sp)
        }

        Section("GPS", null) {
            Label("Save my location every")
            Chips(
                listOf("Off" to 0, "1 min" to 60, "5 min" to 300, "15 min" to 900, "30 min" to 1800, "60 min" to 3600),
                cfg["trk"], on,
            ) { set("trk", it) }
            SwitchRow("Set the clock from GPS once a day", cfg["gsync"] == 1, on) { set("gsync", if (it) 1 else 0) }
            SwitchRow("GPS demo (pretend ride, for testing)", cfg["sim"] == 1, on) {
                WatchLink.launch { WatchLink.gpsDemo(it) }
            }
        }

        Section("Activity", null) {
            SliderRow("Daily step goal", cfg["goal"], 2000, 20000, " steps", on, step = 500) { set("goal", it) }
            SliderRow("Height", cfg["hgt"], 120, 210, " cm", on) { set("hgt", it) }
            SliderRow("Weight", cfg["wgt"], 30, 150, " kg", on) { set("wgt", it) }
        }
    }
}

@Composable
private fun Label(text: String) = Text(text, color = Muted, fontSize = 13.sp)

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun Chips(options: List<Pair<String, Int>>, value: Int, enabled: Boolean, onPick: (Int) -> Unit) {
    FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        options.forEach { (label, v) ->
            FilterChip(
                selected = value == v, enabled = enabled, onClick = { onPick(v) }, label = { Text(label) },
                colors = FilterChipDefaults.filterChipColors(selectedContainerColor = Honey, selectedLabelColor = Color.Black),
            )
        }
    }
}

@Composable
private fun SwitchRow(text: String, checked: Boolean, enabled: Boolean, onChange: (Boolean) -> Unit) {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Text(text, Modifier.weight(1f))
        Switch(
            checked = checked, enabled = enabled, onCheckedChange = onChange,
            colors = SwitchDefaults.colors(checkedTrackColor = Honey, checkedThumbColor = Color.Black),
        )
    }
}

/** A slider that only sends to the watch when you let go. */
@Composable
private fun SliderRow(
    text: String, value: Int, min: Int, max: Int, unit: String, enabled: Boolean,
    step: Int = 1, onDone: (Int) -> Unit,
) {
    var v by remember { mutableFloatStateOf(value.toFloat()) }
    LaunchedEffect(value) { v = value.toFloat() }
    Column {
        Row {
            Text(text, Modifier.weight(1f))
            Text("${v.roundToInt()}$unit", color = Honey, fontWeight = FontWeight.SemiBold)
        }
        Slider(
            value = v.coerceIn(min.toFloat(), max.toFloat()), enabled = enabled,
            onValueChange = { v = (Math.round(it / step) * step).toFloat() },
            onValueChangeFinished = { onDone(v.roundToInt()) },
            valueRange = min.toFloat()..max.toFloat(),
            colors = SliderDefaults.colors(thumbColor = Honey, activeTrackColor = Honey),
        )
    }
}

/** Little ticking pictures of the watch faces (sample numbers). */
@Composable
private fun FacePreview(face: Int, accent: Color, modifier: Modifier) {
    AnimatedFace(face, accent, FaceData(), java.util.TimeZone.getDefault().getOffset(System.currentTimeMillis()) / 60000, modifier)
}

/** Guided raise-to-wake calibration: the steps happen on the watch, this explains them. */
@Composable
private fun CalibrationBox(enabled: Boolean) {
    val cal by WatchLink.calibration.collectAsStateWithLifecycle()
    Column(
        Modifier.fillMaxWidth().clip(RoundedCornerShape(16.dp)).background(Color(0xFF0F131A)).padding(12.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        Text("Calibrate to your movement", fontWeight = FontWeight.SemiBold)
        Text(
            "If the screen does not wake when you look, or wakes by itself, teach the watch your own gesture:\n" +
                "1. Wear it on TOP of the wrist, screen up, buttons towards your hand, strap snug.\n" +
                "2. Rest: let your arm rest the way it usually does (at your side, or on the desk). Keep still, press BTN2.\n" +
                "3. Look: raise and turn your wrist to read the watch, the way you always do. Hold it, press BTN2.\n" +
                "4. Practice: lower your arm and raise it to look 3 times, at your normal speed. Each one beeps.\n" +
                "Afterwards use the same gesture to wake it. Redo it if you change wrist or rotate the screen.",
            color = Muted, fontSize = 12.sp,
        )
        val status = when (cal) {
            null -> null
            "CAL REQUESTED", "CAL START" -> "On the watch now: step 1 (rest)"
            "CAL DONE" -> "Calibrated"
            "CAL FAILED" -> "Not detected: try again"
            "CAL CLEARED" -> "Back to the standard detector"
            else -> "Practice raises: " + cal!!.removePrefix("CAL ")
        }
        if (status != null) Text(status, color = if (cal == "CAL DONE") Good else Honey, fontSize = 13.sp)
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            androidx.compose.material3.Button(
                enabled = enabled, onClick = { WatchLink.launch { WatchLink.startRaiseCalibration() } },
                colors = androidx.compose.material3.ButtonDefaults.buttonColors(containerColor = Honey),
            ) { Text("Start on the watch") }
            androidx.compose.material3.OutlinedButton(
                enabled = enabled, onClick = { WatchLink.launch { WatchLink.clearRaiseCalibration() } },
            ) { Text("Reset") }
        }
        if (!enabled) Text("Needs the watch connected and not in Low power mode.", color = Muted, fontSize = 11.sp)
    }
}
