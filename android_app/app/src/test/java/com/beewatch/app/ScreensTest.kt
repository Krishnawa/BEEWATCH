package com.beewatch.app

import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollTo
import androidx.test.core.app.ApplicationProvider
import com.beewatch.app.ui.BatteryScreen
import com.beewatch.app.ui.BeeTheme
import com.beewatch.app.ui.JourneysScreen
import com.beewatch.app.ui.MainScreen
import com.beewatch.app.ui.SettingsScreen
import com.beewatch.app.ui.SkyScreen
import com.beewatch.app.ui.ToolsScreen
import com.beewatch.app.ui.WatchScreen
import androidx.compose.runtime.mutableIntStateOf
import kotlinx.coroutines.flow.MutableStateFlow
import org.junit.Assert.assertEquals
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/**
 * Draws every screen on the PC (Robolectric) in the states a phone can be in and
 * fails if anything crashes. The Sky (GPS) page is tried with: no watch, no data
 * yet, satellites but no fix, a 3D fix, recorded signal history, Clear, the time
 * windows and picking a satellite.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class ScreensTest {
    @get:Rule val compose = createComposeRule()

    @Suppress("UNCHECKED_CAST")
    private fun <T> flow(name: String): MutableStateFlow<T> =
        WatchLink::class.java.getDeclaredField(name).apply { isAccessible = true }.get(WatchLink) as MutableStateFlow<T>

    private fun sats(withSignal: Boolean = true) = listOf(
        Satellite(0, 7, 45, 120, if (withSignal) 42 else 0, true),
        Satellite(1, 68, 30, 200, if (withSignal) 33 else 0, true),      // GLONASS slot 4
        Satellite(2, 11, 60, 300, if (withSignal) 28 else 0, false),
        Satellite(4, 194, 70, 10, if (withSignal) 22 else 0, false),     // QZSS 2
        Satellite(5, 40, 20, 90, 0, false),                              // SBAS 127, not heard
    )

    @Before fun reset() {
        WatchLink.init(ApplicationProvider.getApplicationContext())
        flow<WatchLink.State>("_state").value = WatchLink.State.DISCONNECTED
        flow<WatchStatus?>("_status").value = null
        flow<List<Satellite>>("_sky").value = emptyList()
        SignalHistory.clear()
    }

    private fun sky() = compose.setContent { BeeTheme { SkyScreen() } }

    @Test fun sky_noWatch_noData() {
        sky()
        compose.onNodeWithText("Satellites").assertIsDisplayed()
        compose.onNodeWithText("Signal over time").performScrollTo()
        compose.onNodeWithText("How to read the numbers").performScrollTo().assertIsDisplayed()
    }

    @Test fun sky_satellitesButNoFix_noHistory() {
        flow<WatchStatus?>("_status").value = WatchStatus(gps = 2, satsInView = 5)
        flow<List<Satellite>>("_sky").value = sats()
        sky()
        compose.onNodeWithText("GLONASS 4", substring = true).assertExists()
        compose.onNodeWithText("QZSS 2", substring = true).assertExists()
        compose.onNodeWithText("SBAS 127", substring = true).assertExists()
        compose.onNodeWithText("Signal over time").performScrollTo()
    }

    @Test fun sky_satellitesHeardNothing() {
        flow<List<Satellite>>("_sky").value = sats(withSignal = false)
        SignalHistory.add(sats(withSignal = false), 1_000L)
        SignalHistory.add(sats(withSignal = false), 2_000L)
        sky()
        compose.onNodeWithText("Signal over time").performScrollTo()
    }

    @Test fun sky_fix_withHistory_clear_windows_pick() {
        flow<WatchStatus?>("_status").value = WatchStatus(gps = 4, lat = 12.97, lon = 77.59, hdop = 0.8, satsUsed = 2, satsInView = 5)
        flow<List<Satellite>>("_sky").value = sats()
        val t0 = System.currentTimeMillis() - 60_000
        for (i in 0 until 30) SignalHistory.add(sats(), t0 + i * 2_000L)
        SignalHistory.add(sats(), t0 + 400_000L)          // after a gap
        sky()
        compose.onNodeWithText("excellent - lower is better").assertExists()
        compose.onNodeWithText("30 min").performScrollTo().performClick()
        compose.onNodeWithText("2 min").performScrollTo().performClick()
        compose.onAllNodesWithText("GPS 7  42")[0].performScrollTo().performClick()   // highlight
        compose.onAllNodesWithText("GPS 7  42")[0].performClick()                     // and back
        compose.onNodeWithText("Clear").performScrollTo().performClick()
        compose.waitForIdle()
        assertEquals(0, SignalHistory.samples.value.size)
        compose.onNodeWithText("How to read the numbers").performScrollTo().assertIsDisplayed()
    }

    @Test fun sky_onlyOldHistory_outsideWindow() {
        // samples exist, but none in the last 2 minutes
        val t0 = System.currentTimeMillis() - 20 * 60_000L
        SignalHistory.add(sats(), t0)
        SignalHistory.add(sats(), t0 + 1_000)
        flow<List<Satellite>>("_sky").value = sats()
        sky()
        compose.onNodeWithText("2 min").performScrollTo().performClick()
        compose.waitForIdle()
    }

    @Test fun satelliteNames() {
        assertEquals("GPS 7", Satellite(0, 7, 0, 0, 0, false).label)
        assertEquals("GLONASS 4", Satellite(1, 68, 0, 0, 0, false).label)
        assertEquals("ID 68", Satellite(1, 68, 0, 0, 0, false).rawIdNote)
        assertEquals("QZSS 2", Satellite(4, 194, 0, 0, 0, false).label)
        assertEquals("SBAS 127", Satellite(5, 40, 0, 0, 0, false).label)
        assertEquals("Galileo 11", Satellite(2, 11, 0, 0, 0, false).label)
        // QZSS sent as GP 193 is fixed up while parsing
        val raw = byteArrayOf(1, 0, 193.toByte(), 40, 10, 0, 30, 1)
        assertEquals("QZSS 1", Satellite.parseList(raw)[0].label)
        // short or empty packets must not crash
        assertEquals(0, Satellite.parseList(byteArrayOf()).size)
        assertEquals(0, Satellite.parseList(byteArrayOf(5, 1, 2)).size)
    }

    @Test fun otherScreens_noWatch() {
        val which = mutableIntStateOf(0)
        compose.setContent {
            BeeTheme {
                when (which.intValue) {
                    0 -> WatchScreen(onOpenMap = {})
                    1 -> JourneysScreen()
                    2 -> BatteryScreen()
                    3 -> SettingsScreen()
                    4 -> ToolsScreen()
                    else -> SkyScreen()
                }
            }
        }
        // the watch face ticks forever, so drive the clock by hand instead of waiting for idle
        compose.mainClock.autoAdvance = false
        for (i in listOf(0, 1, 2, 3, 4, 5, 0, 5, 3, 5)) { which.intValue = i; compose.mainClock.advanceTimeBy(1500) }
    }

    @Test fun permissionsDenied_showsPermissionPage() {
        compose.setContent { BeeTheme { MainScreen(permissionsOk = false, askPermissions = {}) } }
        compose.onNodeWithText("Allow Bluetooth").assertIsDisplayed()
    }
}
