package com.beewatch.app.ui

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color

val Honey = Color(0xFFFFB300)
val Good = Color(0xFF22C55E)       // GPS fix, charging, connected: the "positive" colour
val Bad = Color(0xFFEF4444)
val Sky = Color(0xFF38BDF8)
val CardBg = Color(0xFF16181F)
val Muted = Color(0xFF9CA3AF)
val Bg = Color(0xFF0B0B0F)

@Composable
fun BeeTheme(content: @Composable () -> Unit) {
    MaterialTheme(
        colorScheme = darkColorScheme(
            primary = Honey,
            onPrimary = Color.Black,
            secondary = Sky,
            tertiary = Good,
            background = Bg,
            surface = Bg,
            surfaceVariant = CardBg,
            surfaceContainer = CardBg,
            error = Bad,
        ),
        content = content,
    )
}
