package com.beewatch.app

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothProfile
import android.bluetooth.BluetoothStatusCodes
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Context
import android.net.Uri
import android.os.Build
import android.util.Log
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withTimeoutOrNull
import java.util.TimeZone

/**
 * Everything about the Bluetooth connection to the watch, shared by the
 * screens and the background service.
 *
 * Android's BLE API allows only ONE operation (write, read, MTU ...) at a
 * time per connection, and reports the result later in a callback. So every
 * operation goes through [op], which holds a lock, starts the operation and
 * suspends until the matching callback completes `pending`.
 */
@SuppressLint("MissingPermission")   // permissions are requested in MainActivity before use
object WatchLink {
    private const val TAG = "WatchLink"

    enum class State { DISCONNECTED, SCANNING, CONNECTING, CONNECTED }

    private val _state = MutableStateFlow(State.DISCONNECTED)
    val state: StateFlow<State> = _state
    private val _status = MutableStateFlow<WatchStatus?>(null)
    val status: StateFlow<WatchStatus?> = _status
    private val _events = MutableSharedFlow<String>(extraBufferCapacity = 16)
    val events: SharedFlow<String> = _events
    private val _sync = MutableStateFlow<String?>(null)
    /** Text while a log download runs, e.g. "Downloading 140 / 900". */
    val sync: StateFlow<String?> = _sync
    private val _ota = MutableStateFlow(-1)
    val otaProgress: StateFlow<Int> = _ota
    private val _sky = MutableStateFlow<List<Satellite>>(emptyList())
    /** Satellites the watch sees right now (while its GPS is on). */
    val sky: StateFlow<List<Satellite>> = _sky
    private val _config = MutableStateFlow(WatchConfig())
    /** The watch's settings, as last reported. */
    val config: StateFlow<WatchConfig> = _config
    private val _message = MutableStateFlow<String?>(null)
    /** Last thing worth telling the user ("Synced 12 new points"). */
    val message: StateFlow<String?> = _message

    lateinit var repo: TrackRepository
        private set
    lateinit var battery: BatteryRepository
        private set
    private val _power = MutableStateFlow<PowerReport?>(null)
    /** The last power report from the watch. */
    val power: StateFlow<PowerReport?> = _power
    /** The last weather sent to the watch and when (for the face mirror). */
    private val _weather = MutableStateFlow<Pair<Weather.Now, Long>?>(null)
    val weather: StateFlow<Pair<Weather.Now, Long>?> = _weather
    private val _cal = MutableStateFlow<String?>(null)
    /** Raise calibration progress from the watch: "CAL START", "CAL 2/3", "CAL DONE" ... */
    val calibration: StateFlow<String?> = _cal
    private val pwrDays = ArrayList<PowerDay>()
    private val pwrHist = ArrayList<BatteryPoint>()
    private lateinit var app: Context
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)

    private var gatt: BluetoothGatt? = null
    private var wantConnected = false
    private var mtu = 23
    private val opLock = Mutex()
    @Volatile private var pending: CompletableDeferred<Int>? = null
    private var scanJob: Job? = null

    // log download
    private val logBuffer = ArrayList<TrackPoint>()
    @Volatile private var logEnd: CompletableDeferred<Long>? = null
    @Volatile private var lastLogPacketAt = 0L
    private var syncing = false

    // OTA
    @Volatile private var otaAnswer: CompletableDeferred<String>? = null

    fun init(ctx: Context) {
        if (::app.isInitialized) return
        app = ctx.applicationContext
        repo = TrackRepository(app)
        battery = BatteryRepository(app)
    }

    private val prefs get() = app.getSharedPreferences("watch", Context.MODE_PRIVATE)
    val savedAddress: String? get() = prefs.getString("address", null)

    private fun adapter() = (app.getSystemService(Context.BLUETOOTH_SERVICE) as BluetoothManager).adapter

    fun say(text: String) {
        _message.value = text
    }

    // ---------------------------------------------------------------- connect
    /** Connect to the saved watch, or scan for one named BEEWATCH. */
    fun connect() {
        wantConnected = true
        if (_state.value != State.DISCONNECTED) return
        val a = adapter() ?: return say("This phone has no Bluetooth")
        if (!a.isEnabled) return say("Please switch Bluetooth on")
        val addr = savedAddress
        if (addr != null) {
            connectTo(a.getRemoteDevice(addr), auto = false)
        } else {
            scan()
        }
    }

    fun disconnect() {
        wantConnected = false
        stopScan()
        gatt?.disconnect()
    }

    /** Forget the watch (to pair a different one). */
    fun forget() {
        disconnect()
        prefs.edit().remove("address").apply()
    }

    private val scanCallback = object : ScanCallback() {
        override fun onScanResult(callbackType: Int, result: ScanResult) {
            val rec = result.scanRecord
            val match = result.device.name == Protocol.DEVICE_NAME ||
                rec?.deviceName == Protocol.DEVICE_NAME ||
                rec?.serviceUuids?.any { it.uuid == Protocol.SERVICE } == true
            if (match && _state.value == State.SCANNING) {
                stopScan()
                prefs.edit().putString("address", result.device.address).apply()
                connectTo(result.device, auto = false)
            }
        }

        override fun onScanFailed(errorCode: Int) {
            _state.value = State.DISCONNECTED
            say("Scan failed ($errorCode)")
        }
    }

    private fun scan() {
        val scanner = adapter()?.bluetoothLeScanner ?: return
        _state.value = State.SCANNING
        val settings = ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build()
        scanner.startScan(null, settings, scanCallback)
        scanJob = scope.launch {
            delay(20_000)
            if (_state.value == State.SCANNING) {
                stopScan()
                _state.value = State.DISCONNECTED
                say("No watch found. Wake it up (press a button) and open the Phone page.")
            }
        }
    }

    private fun stopScan() {
        scanJob?.cancel()
        try {
            adapter()?.bluetoothLeScanner?.stopScan(scanCallback)
        } catch (e: Exception) {
            Log.w(TAG, "stopScan", e)
        }
        if (_state.value == State.SCANNING) _state.value = State.DISCONNECTED
    }

    private fun connectTo(dev: BluetoothDevice, auto: Boolean) {
        _state.value = State.CONNECTING
        // autoConnect = true: Android keeps trying in the background, which
        // is how we reconnect after the watch was in deep sleep.
        dev.connectGatt(app, auto, callback, BluetoothDevice.TRANSPORT_LE)
    }

    // ---------------------------------------------------------- GATT callback
    private val callback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, status: Int, newState: Int) {
            if (newState == BluetoothProfile.STATE_CONNECTED) {
                gatt = g
                scope.launch { setup(g) }
            } else if (newState == BluetoothProfile.STATE_DISCONNECTED) {
                g.close()
                if (gatt == g) gatt = null
                pending?.complete(-99)
                logEnd?.complete(-1)
                otaAnswer?.complete("OTA FAIL")
                _state.value = State.DISCONNECTED
                _sky.value = emptyList()
                if (wantConnected) {
                    scope.launch {
                        delay(2000)
                        val addr = savedAddress
                        if (wantConnected && addr != null && _state.value == State.DISCONNECTED) {
                            connectTo(adapter().getRemoteDevice(addr), auto = true)
                        }
                    }
                }
            }
        }

        override fun onMtuChanged(g: BluetoothGatt, newMtu: Int, status: Int) {
            mtu = newMtu
            pending?.complete(status)
        }

        override fun onServicesDiscovered(g: BluetoothGatt, status: Int) {
            pending?.complete(status)
        }

        override fun onDescriptorWrite(g: BluetoothGatt, d: BluetoothGattDescriptor, status: Int) {
            pending?.complete(status)
        }

        override fun onCharacteristicWrite(g: BluetoothGatt, c: BluetoothGattCharacteristic, status: Int) {
            pending?.complete(status)
        }

        override fun onCharacteristicRead(g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray, status: Int) {
            if (status == 0) handleNotify(c.uuid, value)
            pending?.complete(status)
        }

        @Deprecated("Deprecated in Java")
        override fun onCharacteristicRead(g: BluetoothGatt, c: BluetoothGattCharacteristic, status: Int) {
            if (Build.VERSION.SDK_INT < 33) {
                @Suppress("DEPRECATION")
                val v: ByteArray? = c.value
                if (status == 0 && v != null) handleNotify(c.uuid, v)
                pending?.complete(status)
            }
        }

        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray) {
            handleNotify(c.uuid, value)
        }

        @Deprecated("Deprecated in Java")
        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic) {
            if (Build.VERSION.SDK_INT < 33) {
                @Suppress("DEPRECATION")
                handleNotify(c.uuid, c.value ?: return)
            }
        }
    }

    /** Run one GATT operation and wait for its callback. Returns the GATT status (0 = ok). */
    private suspend fun op(timeoutMs: Long = 6000, start: (BluetoothGatt) -> Boolean): Int {
        opLock.withLock {
            val g = gatt ?: return -98
            val d = CompletableDeferred<Int>()
            pending = d
            if (!start(g)) {
                pending = null
                return -97
            }
            val r = withTimeoutOrNull(timeoutMs) { d.await() } ?: -96
            pending = null
            return r
        }
    }

    private fun ch(uuid: java.util.UUID) = gatt?.getService(Protocol.SERVICE)?.getCharacteristic(uuid)

    private suspend fun write(uuid: java.util.UUID, data: ByteArray, withResponse: Boolean = true): Int {
        val c = ch(uuid) ?: return -95
        val type = if (withResponse) BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT
        else BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE
        return op { g ->
            if (Build.VERSION.SDK_INT >= 33) {
                g.writeCharacteristic(c, data, type) == BluetoothStatusCodes.SUCCESS
            } else {
                @Suppress("DEPRECATION")
                run {
                    c.writeType = type
                    c.value = data
                    g.writeCharacteristic(c)
                }
            }
        }
    }

    private suspend fun enableNotify(uuid: java.util.UUID): Int {
        val c = ch(uuid) ?: return -95
        val d = c.getDescriptor(Protocol.CCCD) ?: return -94
        return op { g ->
            g.setCharacteristicNotification(c, true)
            if (Build.VERSION.SDK_INT >= 33) {
                g.writeDescriptor(d, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE) == BluetoothStatusCodes.SUCCESS
            } else {
                @Suppress("DEPRECATION")
                run {
                    d.value = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE
                    g.writeDescriptor(d)
                }
            }
        }
    }

    private suspend fun setup(g: BluetoothGatt) {
        op { it.requestMtu(247) }
        if (op(10_000) { it.discoverServices() } != 0 || ch(Protocol.STATUS) == null) {
            say("This device is not a BEEWATCH")
            g.disconnect()
            return
        }
        g.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_BALANCED)
        enableNotify(Protocol.STATUS)
        enableNotify(Protocol.LOG)
        enableNotify(Protocol.EVENT)
        enableNotify(Protocol.SKY)          // firmware 1.1+; harmless if missing
        enableNotify(Protocol.CONFIG)
        enableNotify(Protocol.POWER)        // firmware 1.2+
        ch(Protocol.CONFIG)?.let { c -> op { it.readCharacteristic(c) } }
        _state.value = State.CONNECTED
        syncTime()
        requestPower()
        say("Connected")
    }

    // ---------------------------------------------------------- notifications
    private fun handleNotify(uuid: java.util.UUID, value: ByteArray) {
        when (uuid) {
            Protocol.STATUS -> WatchStatus.parse(String(value))?.let { _status.value = it }
            Protocol.SKY -> Satellite.parseList(value).also { _sky.value = it; SignalHistory.add(it) }
            Protocol.CONFIG -> WatchConfig.parse(String(value))?.let { _config.value = it }
            Protocol.POWER -> handlePower(value)
            Protocol.LOG -> when (val p = LogPacket.parse(value)) {
                is LogPacket.Records -> {
                    synchronized(logBuffer) { logBuffer.addAll(p.points) }
                    lastLogPacketAt = System.currentTimeMillis()
                    val total = _status.value?.logCount ?: 0
                    _sync.value = "Downloading ${p.firstIndex + p.points.size} / $total"
                }
                is LogPacket.End -> logEnd?.complete(p.total)
                null -> {}
            }
            Protocol.EVENT -> {
                val text = String(value)
                Log.i(TAG, "event: $text")
                if (text.startsWith("OTA")) otaAnswer?.complete(text)
                if (text.startsWith("CAL")) {
                    _cal.value = text
                    when (text) {
                        "CAL DONE" -> say("Raise to wake calibrated")
                        "CAL FAILED" -> say("Calibration failed: try again")
                    }
                }
                if (text == "FINDPHONE") Ringer.start(app)
                if (text == "FOUND") say("Watch found!")
                // 1.4: answers to Restart / Turn off
                if (text == "REBOOTING") say("The watch is restarting")
                if (text == "SHUTTING DOWN") say("The watch is turning off. To turn it on, hold both buttons for about 3 seconds.")
                _events.tryEmit(text)
            }
        }
    }

    private fun handlePower(d: ByteArray) {
        if (d.isEmpty()) return
        val b = java.nio.ByteBuffer.wrap(d).order(java.nio.ByteOrder.LITTLE_ENDIAN)
        when (b.get().toInt()) {
            1 -> if (d.size >= 42) { b.get(); synchronized(pwrDays) { pwrDays.add(PowerDay.from(b)) } }
            2 -> {
                val n = b.get().toInt() and 0xFF
                synchronized(pwrDays) { repeat(minOf(n, b.remaining() / 8)) { pwrHist.add(BatteryPoint.from(b)) } }
            }
            3 -> if (d.size >= 10) {
                val mode = b.get().toInt() and 0xFF
                val pct = b.get().toInt() and 0xFF
                val chg = b.get().toInt() != 0
                val mv = b.short.toInt() and 0xFFFF
                val hl = b.short.toInt()
                val drain = (b.short.toInt() and 0xFFFF) / 100.0
                val (days, hist) = synchronized(pwrDays) {
                    val r = ArrayList(pwrDays) to ArrayList(pwrHist)
                    pwrDays.clear(); pwrHist.clear(); r
                }
                battery.addPoints(hist)
                battery.setDays(days)
                _power.value = PowerReport(days, hist, mode, pct, chg, mv, hl, drain)
            }
        }
    }

    /** Ask the watch for its battery history and power usage. */
    suspend fun requestPower(): Boolean = command("POWER")

    /** Open the raise-to-wake calibration on the watch. */
    suspend fun startRaiseCalibration(): Boolean {
        _cal.value = "CAL REQUESTED"
        return command("CAL RAISE")
    }

    suspend fun clearRaiseCalibration() = command("CAL CLEAR")

    // --------------------------------------------------------------- commands
    suspend fun command(text: String): Boolean {
        if (_state.value != State.CONNECTED) {
            say("Watch not connected")
            return false
        }
        return write(Protocol.COMMAND, text.toByteArray()) == 0
    }

    fun launch(block: suspend () -> Unit) {
        scope.launch { block() }
    }

    suspend fun syncTime() {
        val now = System.currentTimeMillis()
        val tzMin = TimeZone.getDefault().getOffset(now) / 60000
        command("TIME ${now / 1000} $tzMin")
    }

    /** Change one watch setting ("SET key value"); the watch echoes CONFIG back. */
    suspend fun setSetting(key: String, value: Int): Boolean {
        _config.value = _config.value.with(key, value)        // show it right away
        return command("SET $key $value")
    }

    suspend fun gpsDemo(on: Boolean): Boolean {
        _config.value = _config.value.with("sim", if (on) 1 else 0)
        return command(if (on) "SIM ON" else "SIM OFF")
    }

    suspend fun findWatch(on: Boolean) = command(if (on) "FIND" else "FIND STOP")

    /** Restart the watch (1.4; older watches restart too, just without the message). */
    suspend fun rebootWatch() = command("REBOOT")

    /** Turn the watch off (1.4). Only holding both of its buttons turns it on again. */
    suspend fun shutdownWatch() = command("SHUTDOWN")
    suspend fun setTrackInterval(seconds: Int) = command("TRACK $seconds")
    suspend fun gpsLive(on: Boolean) = command(if (on) "GPS ON" else "GPS OFF")
    suspend fun markNow() = command("MARK")
    suspend fun sendMessage(text: String) = command("NOTIFY " + text.take(80))

    suspend fun clearWatchLog(): Boolean {
        val ok = command("LOG CLEAR")
        if (ok) repo.nextWatchIndex = 0
        return ok
    }

    /** Fetch weather for the watch's position and send it to the watch. */
    suspend fun sendWeather(): Boolean {
        val s = _status.value
        val p = repo.points.value.lastOrNull()
        val (lat, lon) = when {
            s != null && (s.lat != 0.0 || s.lon != 0.0) -> s.lat to s.lon
            p != null -> p.lat to p.lon
            else -> return false.also { say("No position yet for the weather") }
        }
        val w = Weather.fetch(lat, lon) ?: return false.also { say("Weather download failed") }
        val ok = command("WEATHER ${w.tempC} ${w.code} ${w.text}")
        if (ok) _weather.value = w to System.currentTimeMillis()
        return ok
    }

    /** Download new location points from the watch. */
    suspend fun syncLog(): Int {
        if (syncing || _state.value != State.CONNECTED) return 0
        syncing = true
        try {
            var from = repo.nextWatchIndex
            val onWatch = _status.value?.logCount ?: Long.MAX_VALUE
            if (onWatch < from) from = 0          // the watch log was cleared or trimmed
            synchronized(logBuffer) { logBuffer.clear() }
            val end = CompletableDeferred<Long>()
            logEnd = end
            lastLogPacketAt = System.currentTimeMillis()
            _sync.value = "Asking the watch..."
            if (!command("LOG $from")) return 0
            while (!end.isCompleted) {
                delay(300)
                if (System.currentTimeMillis() - lastLogPacketAt > 15_000) {
                    say("Download stopped (no data)")
                    return 0
                }
            }
            val total = end.await()
            if (total < 0) return 0
            val got = synchronized(logBuffer) { ArrayList(logBuffer) }
            val added = repo.add(got)
            repo.nextWatchIndex = total
            repo.lastSyncMillis = System.currentTimeMillis()
            say(if (added > 0) "Synced $added new points" else "Already up to date")
            return added
        } finally {
            _sync.value = null
            logEnd = null
            syncing = false
        }
    }

    /** Send a firmware file (beewatch_full.bin) to the watch. */
    suspend fun updateFirmware(uri: Uri): Boolean {
        val data = app.contentResolver.openInputStream(uri)?.use { it.readBytes() } ?: return false
        return updateFirmware(data)
    }

    /** Send a firmware image (already in memory) to the watch. */
    suspend fun updateFirmware(data: ByteArray): Boolean {
        if (data.isEmpty() || data[0] != 0xE9.toByte()) {
            say("That is not an ESP32 firmware .bin file")
            return false
        }
        val ready = CompletableDeferred<String>()
        otaAnswer = ready
        if (!command("OTA BEGIN ${data.size}")) return false
        if (withTimeoutOrNull(15_000) { ready.await() } != "OTA READY") {
            say("Watch refused the update")
            return false
        }
        g_requestFast(true)
        val chunk = (mtu - 3).coerceIn(20, 500)
        var off = 0
        _ota.value = 0
        try {
            while (off < data.size) {
                val n = minOf(chunk, data.size - off)
                if (write(Protocol.OTA, data.copyOfRange(off, off + n), withResponse = true) != 0) {
                    say("Update failed at ${off * 100 / data.size}%")
                    command("OTA ABORT")
                    return false
                }
                off += n
                _ota.value = off * 100 / data.size
            }
            val done = CompletableDeferred<String>()
            otaAnswer = done
            command("OTA END")
            val ans = withTimeoutOrNull(20_000) { done.await() }
            say(if (ans == "OTA OK") "Update done, the watch restarts" else "Update failed on the watch")
            return ans == "OTA OK"
        } finally {
            _ota.value = -1
            otaAnswer = null
            g_requestFast(false)
        }
    }

    private fun g_requestFast(fast: Boolean) {
        gatt?.requestConnectionPriority(
            if (fast) BluetoothGatt.CONNECTION_PRIORITY_HIGH else BluetoothGatt.CONNECTION_PRIORITY_BALANCED
        )
    }
}
