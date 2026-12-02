package com.gajitsoftwaresolutions.tempsensor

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
import android.bluetooth.le.ScanFilter
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Context
import android.os.Build
import android.os.ParcelUuid
import android.util.Log
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withTimeout
import org.json.JSONException
import org.json.JSONObject
import java.io.IOException

data class SensorDevice(val address: String, val name: String, val rssi: Int)

data class SensorStatus(
    val wifi: String,
    val mqtt: String,
    val temperatureF: Double?,
    val humidity: Double?,
    val pressurePa: Double?,
    val firmware: String,
) {
    companion object {
        fun parse(json: String): SensorStatus? = try {
            val o = JSONObject(json)
            fun num(key: String) = if (o.isNull(key)) null else o.optDouble(key).takeUnless { it.isNaN() }
            SensorStatus(
                wifi = o.optString("wifi"),
                mqtt = o.optString("mqtt"),
                temperatureF = num("temp"),
                humidity = num("hum"),
                pressurePa = num("press"),
                firmware = o.optString("fw"),
            )
        } catch (e: JSONException) {
            null
        }
    }
}

enum class ConnectionState { DISCONNECTED, CONNECTING, CONNECTED }

/**
 * BLE client for the sensor's config service. Android allows only one outstanding GATT
 * operation at a time, so every operation goes through [runOp], which serializes them and
 * suspends until the matching callback arrives.
 *
 * Callers must hold BLUETOOTH_SCAN / BLUETOOTH_CONNECT before using this class.
 */
@SuppressLint("MissingPermission")
class SensorBle(private val context: Context, private val scope: CoroutineScope) {

    private val _devices = MutableStateFlow<List<SensorDevice>>(emptyList())
    val devices: StateFlow<List<SensorDevice>> = _devices
    private val _scanning = MutableStateFlow(false)
    val scanning: StateFlow<Boolean> = _scanning
    private val _connection = MutableStateFlow(ConnectionState.DISCONNECTED)
    val connection: StateFlow<ConnectionState> = _connection
    private val _status = MutableStateFlow<SensorStatus?>(null)
    val status: StateFlow<SensorStatus?> = _status
    private val _ssid = MutableStateFlow("")
    val ssid: StateFlow<String> = _ssid
    private val _broker = MutableStateFlow("")
    val broker: StateFlow<String> = _broker
    private val _topic = MutableStateFlow("")
    val topic: StateFlow<String> = _topic
    private val _error = MutableStateFlow<String?>(null)
    val error: StateFlow<String?> = _error

    private val adapter = context.getSystemService(BluetoothManager::class.java)?.adapter
    private var gatt: BluetoothGatt? = null
    private var scanJob: Job? = null

    private class OpResult(val status: Int, val value: ByteArray = ByteArray(0))

    private val opLock = Mutex()
    @Volatile private var pendingOp: CompletableDeferred<OpResult>? = null

    val bluetoothEnabled: Boolean get() = adapter?.isEnabled == true

    fun clearError() {
        _error.value = null
    }

    // ---- Scanning ----

    private val scanCallback = object : ScanCallback() {
        override fun onScanResult(callbackType: Int, result: ScanResult) {
            val name = result.scanRecord?.deviceName ?: result.device.name ?: "TempSensor"
            val device = SensorDevice(result.device.address, name, result.rssi)
            _devices.update { list -> (list.filter { it.address != device.address } + device).sortedBy { it.name } }
        }

        override fun onScanFailed(errorCode: Int) {
            _error.value = "Scan failed (error $errorCode)"
            _scanning.value = false
        }
    }

    fun startScan() {
        val scanner = adapter?.bluetoothLeScanner
        if (adapter?.isEnabled != true || scanner == null) {
            _error.value = "Bluetooth is off"
            return
        }
        stopScan()
        _devices.value = emptyList()
        val filter = ScanFilter.Builder().setServiceUuid(ParcelUuid(SensorUuids.SERVICE)).build()
        val settings = ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build()
        scanner.startScan(listOf(filter), settings, scanCallback)
        _scanning.value = true
        scanJob = scope.launch {
            delay(SCAN_PERIOD_MS)
            stopScan()
        }
    }

    fun stopScan() {
        scanJob?.cancel()
        scanJob = null
        if (_scanning.value) {
            adapter?.bluetoothLeScanner?.stopScan(scanCallback)
            _scanning.value = false
        }
    }

    // ---- Connection ----

    fun connect(address: String) {
        stopScan()
        disconnect()
        val device = adapter?.getRemoteDevice(address) ?: return
        _connection.value = ConnectionState.CONNECTING
        _status.value = null
        gatt = device.connectGatt(context, false, gattCallback, BluetoothDevice.TRANSPORT_LE)
    }

    fun disconnect() {
        gatt?.let {
            it.disconnect()
            it.close()
        }
        gatt = null
        failPendingOp()
        _connection.value = ConnectionState.DISCONNECTED
    }

    private fun failPendingOp() {
        pendingOp?.complete(OpResult(BluetoothGatt.GATT_FAILURE))
    }

    /** MTU, service discovery, initial reads and status notifications */
    private suspend fun setUpConnection() {
        try {
            runOp { it.requestMtu(DESIRED_MTU) }
            runOp { it.discoverServices() }
            if (service() == null)
                throw IOException("Device doesn't have the TempSensor service")
            readSettings()
            readStatus()
            enableStatusNotifications()
            _connection.value = ConnectionState.CONNECTED
        } catch (e: Exception) {
            Log.w(TAG, "connection setup failed", e)
            _error.value = "Connect failed: ${e.message}"
            disconnect()
        }
    }

    // ---- Public operations ----

    suspend fun readSettings() {
        _ssid.value = readString(SensorUuids.SSID)
        _broker.value = readString(SensorUuids.BROKER)
        _topic.value = readString(SensorUuids.TOPIC)
    }

    suspend fun readStatus() {
        val json = readString(SensorUuids.STATUS)
        _status.value = SensorStatus.parse(json)
    }

    /** Sends the settings, then tells the device to save them and reconnect. A blank password keeps the current one. */
    suspend fun apply(ssid: String, password: String, broker: String, topic: String) {
        write(SensorUuids.SSID, ssid.toByteArray())
        if (password.isNotEmpty())
            write(SensorUuids.PASSWORD, password.toByteArray())
        write(SensorUuids.BROKER, broker.toByteArray())
        write(SensorUuids.TOPIC, topic.toByteArray())
        write(SensorUuids.COMMAND, byteArrayOf(SensorUuids.CMD_APPLY))
        _ssid.value = ssid
        _broker.value = broker
        _topic.value = topic
    }

    /** Tells the device to leave config mode and go back to its sleep cycle; it disconnects shortly after */
    suspend fun exitConfigMode() {
        write(SensorUuids.COMMAND, byteArrayOf(SensorUuids.CMD_EXIT))
    }

    // ---- GATT plumbing ----

    private fun service() = gatt?.getService(SensorUuids.SERVICE)

    private fun characteristic(uuid: java.util.UUID): BluetoothGattCharacteristic =
        service()?.getCharacteristic(uuid) ?: throw IOException("Characteristic $uuid not found")

    private suspend fun readString(uuid: java.util.UUID): String {
        val ch = characteristic(uuid)
        return runOp { it.readCharacteristic(ch) }.value.decodeToString()
    }

    @Suppress("DEPRECATION")
    private suspend fun write(uuid: java.util.UUID, value: ByteArray) {
        val ch = characteristic(uuid)
        val type = BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT
        runOp { g ->
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                g.writeCharacteristic(ch, value, type) == BluetoothStatusCodes.SUCCESS
            } else {
                ch.writeType = type
                ch.value = value
                g.writeCharacteristic(ch)
            }
        }
    }

    @Suppress("DEPRECATION")
    private suspend fun enableStatusNotifications() {
        val ch = characteristic(SensorUuids.STATUS)
        val cccd = ch.getDescriptor(SensorUuids.CCCD) ?: return
        val value = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE
        gatt?.setCharacteristicNotification(ch, true)
        runOp { g ->
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                g.writeDescriptor(cccd, value) == BluetoothStatusCodes.SUCCESS
            } else {
                cccd.value = value
                g.writeDescriptor(cccd)
            }
        }
    }

    private suspend fun runOp(start: (BluetoothGatt) -> Boolean): OpResult {
        val result = opLock.withLock {
            val g = gatt ?: throw IOException("Not connected")
            val deferred = CompletableDeferred<OpResult>()
            pendingOp = deferred
            try {
                if (!start(g))
                    throw IOException("GATT busy")
                withTimeout(OP_TIMEOUT_MS) { deferred.await() }
            } finally {
                pendingOp = null
            }
        }
        if (result.status != BluetoothGatt.GATT_SUCCESS)
            throw IOException("GATT error ${result.status}")
        return result
    }

    private fun completeOp(status: Int, value: ByteArray = ByteArray(0)) {
        pendingOp?.complete(OpResult(status, value))
    }

    private val gattCallback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, status: Int, newState: Int) {
            Log.i(TAG, "connection state $newState status $status")
            scope.launch {
                if (g != gatt)
                    return@launch
                if (newState == BluetoothProfile.STATE_CONNECTED && status == BluetoothGatt.GATT_SUCCESS) {
                    setUpConnection()
                } else {
                    if (_connection.value == ConnectionState.CONNECTING)
                        _error.value = "Couldn't connect (status $status)"
                    disconnect()
                }
            }
        }

        override fun onMtuChanged(g: BluetoothGatt, mtu: Int, status: Int) {
            Log.i(TAG, "mtu $mtu")
            completeOp(status)
        }

        override fun onServicesDiscovered(g: BluetoothGatt, status: Int) = completeOp(status)

        override fun onCharacteristicRead(
            g: BluetoothGatt, ch: BluetoothGattCharacteristic, value: ByteArray, status: Int,
        ) = completeOp(status, value)

        @Deprecated("Used before Android 13")
        @Suppress("DEPRECATION")
        override fun onCharacteristicRead(g: BluetoothGatt, ch: BluetoothGattCharacteristic, status: Int) =
            completeOp(status, ch.value ?: ByteArray(0))

        override fun onCharacteristicWrite(g: BluetoothGatt, ch: BluetoothGattCharacteristic, status: Int) =
            completeOp(status)

        override fun onDescriptorWrite(g: BluetoothGatt, d: BluetoothGattDescriptor, status: Int) =
            completeOp(status)

        override fun onCharacteristicChanged(g: BluetoothGatt, ch: BluetoothGattCharacteristic, value: ByteArray) =
            onStatusNotification(ch, value)

        @Deprecated("Used before Android 13")
        @Suppress("DEPRECATION")
        override fun onCharacteristicChanged(g: BluetoothGatt, ch: BluetoothGattCharacteristic) =
            onStatusNotification(ch, ch.value ?: ByteArray(0))
    }

    private fun onStatusNotification(ch: BluetoothGattCharacteristic, value: ByteArray) {
        if (ch.uuid != SensorUuids.STATUS)
            return
        val parsed = SensorStatus.parse(value.decodeToString())
        if (parsed != null) {
            _status.value = parsed
        } else {
            // Notification was cut off (small MTU); fall back to a full read
            scope.launch { runCatching { readStatus() } }
        }
    }

    companion object {
        private const val TAG = "SensorBle"
        private const val SCAN_PERIOD_MS = 15_000L
        private const val OP_TIMEOUT_MS = 5_000L
        private const val DESIRED_MTU = 247
    }
}
