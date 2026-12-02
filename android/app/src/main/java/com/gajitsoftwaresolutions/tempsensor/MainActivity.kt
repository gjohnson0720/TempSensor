package com.gajitsoftwaresolutions.tempsensor

import android.Manifest
import android.content.pm.PackageManager
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.clickable
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.unit.dp
import androidx.core.content.ContextCompat
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel

private val BLE_PERMISSIONS = arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT)

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        setContent {
            MaterialTheme(colorScheme = if (isSystemInDarkTheme()) darkColorScheme() else lightColorScheme()) {
                App()
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun App(vm: MainViewModel = viewModel()) {
    val context = LocalContext.current
    var granted by remember {
        mutableStateOf(BLE_PERMISSIONS.all {
            ContextCompat.checkSelfPermission(context, it) == PackageManager.PERMISSION_GRANTED
        })
    }
    val launcher = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { result ->
        granted = result.values.all { it }
    }

    val connection by vm.ble.connection.collectAsStateWithLifecycle()
    val bleError by vm.ble.error.collectAsStateWithLifecycle()
    val message by vm.message.collectAsStateWithLifecycle()

    Scaffold(topBar = { TopAppBar(title = { Text("TempSensor Config") }) }) { padding ->
        Column(
            Modifier
                .padding(padding)
                .padding(horizontal = 16.dp)
                .fillMaxSize()
        ) {
            (bleError ?: message)?.let {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text(
                        it,
                        color = if (bleError != null) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.primary,
                        modifier = Modifier.weight(1f),
                    )
                    TextButton(onClick = vm::clearMessages) { Text("Dismiss") }
                }
            }
            when {
                !granted -> PermissionScreen { launcher.launch(BLE_PERMISSIONS) }
                connection == ConnectionState.DISCONNECTED -> ScanScreen(vm)
                connection == ConnectionState.CONNECTING -> Connecting()
                else -> DeviceScreen(vm)
            }
        }
    }
}

@Composable
private fun PermissionScreen(onRequest: () -> Unit) {
    Column(Modifier.padding(top = 24.dp), verticalArrangement = Arrangement.spacedBy(16.dp)) {
        Text("Bluetooth permission is needed to find and configure sensors.")
        Button(onClick = onRequest) { Text("Grant permission") }
    }
}

@Composable
private fun ScanScreen(vm: MainViewModel) {
    val devices by vm.ble.devices.collectAsStateWithLifecycle()
    val scanning by vm.ble.scanning.collectAsStateWithLifecycle()

    Column(Modifier.fillMaxSize()) {
        Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.padding(vertical = 12.dp)) {
            Button(onClick = { if (scanning) vm.ble.stopScan() else vm.ble.startScan() }) {
                Text(if (scanning) "Stop" else "Scan")
            }
            if (scanning) {
                Spacer(Modifier.width(16.dp))
                CircularProgressIndicator(Modifier.size(24.dp))
            }
        }
        if (devices.isEmpty()) {
            Text(
                if (scanning) "Looking for sensors in config mode…"
                else "Put the sensor in config mode, then tap Scan.",
                style = MaterialTheme.typography.bodyMedium,
            )
        }
        LazyColumn {
            items(devices, key = { it.address }) { d ->
                Column(
                    Modifier
                        .fillMaxWidth()
                        .clickable { vm.clearMessages(); vm.ble.connect(d.address) }
                        .padding(vertical = 12.dp)
                ) {
                    Text(d.name, fontWeight = FontWeight.Medium)
                    Text("${d.address}  ·  ${d.rssi} dBm", style = MaterialTheme.typography.bodySmall)
                }
                HorizontalDivider()
            }
        }
    }
}

@Composable
private fun Connecting() {
    Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.padding(top = 24.dp)) {
        CircularProgressIndicator(Modifier.size(24.dp))
        Spacer(Modifier.width(16.dp))
        Text("Connecting…")
    }
}

@Composable
private fun DeviceScreen(vm: MainViewModel) {
    val status by vm.ble.status.collectAsStateWithLifecycle()
    val currentSsid by vm.ble.ssid.collectAsStateWithLifecycle()
    val currentBroker by vm.ble.broker.collectAsStateWithLifecycle()
    val currentTopic by vm.ble.topic.collectAsStateWithLifecycle()
    val busy by vm.busy.collectAsStateWithLifecycle()

    // Re-seed the fields whenever the device reports new values
    var ssid by rememberSaveable(currentSsid) { mutableStateOf(currentSsid) }
    var broker by rememberSaveable(currentBroker) { mutableStateOf(currentBroker) }
    var topic by rememberSaveable(currentTopic) { mutableStateOf(currentTopic) }
    val topicValid = SensorUuids.isValidTopic(topic.trim())
    var password by rememberSaveable { mutableStateOf("") }

    Column(
        Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState())
            .padding(vertical = 12.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp),
    ) {
        Card(Modifier.fillMaxWidth()) {
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Text("Status", style = MaterialTheme.typography.titleMedium)
                val s = status
                if (s == null) {
                    Text("No status yet")
                } else {
                    StatusRow("Wi-Fi", s.wifi)
                    StatusRow("MQTT", s.mqtt)
                    StatusRow("Temperature", s.temperatureF?.let { "%.1f °F".format(it) } ?: "—")
                    StatusRow("Humidity", s.humidity?.let { "%.1f %%".format(it) } ?: "—")
                    StatusRow("Pressure", s.pressurePa?.let { "%.1f hPa".format(it / 100) } ?: "—")
                    StatusRow("Firmware", s.firmware)
                }
                TextButton(onClick = vm::refresh, enabled = !busy) { Text("Refresh") }
            }
        }

        Card(Modifier.fillMaxWidth()) {
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Text("Settings", style = MaterialTheme.typography.titleMedium)
                OutlinedTextField(
                    value = ssid,
                    onValueChange = { if (it.toByteArray().size <= SensorUuids.SSID_MAX) ssid = it },
                    label = { Text("Wi-Fi SSID") },
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth(),
                )
                OutlinedTextField(
                    value = password,
                    onValueChange = { if (it.toByteArray().size <= SensorUuids.PASSWORD_MAX) password = it },
                    label = { Text("Wi-Fi password") },
                    placeholder = { Text("Leave blank to keep current") },
                    singleLine = true,
                    visualTransformation = PasswordVisualTransformation(),
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Password),
                    modifier = Modifier.fillMaxWidth(),
                )
                OutlinedTextField(
                    value = broker,
                    onValueChange = { if (it.toByteArray().size <= SensorUuids.BROKER_MAX) broker = it },
                    label = { Text("Broker URL") },
                    placeholder = { Text("mqtt://192.168.1.10") },
                    singleLine = true,
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri),
                    modifier = Modifier.fillMaxWidth(),
                )
                OutlinedTextField(
                    value = topic,
                    onValueChange = { if (it.toByteArray().size <= SensorUuids.TOPIC_MAX) topic = it },
                    label = { Text("MQTT base topic") },
                    placeholder = { Text("home/default") },
                    supportingText = {
                        Text(
                            if (topic.isBlank() || topicValid) "Publishes to ${topic.trim().ifBlank { "<topic>" }}/temperature, …"
                            else "No + or # wildcards, and no trailing /"
                        )
                    },
                    isError = topic.isNotBlank() && !topicValid,
                    singleLine = true,
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri),
                    modifier = Modifier.fillMaxWidth(),
                )
                Button(
                    onClick = {
                        vm.apply(ssid.trim(), password, broker.trim(), topic.trim())
                        password = ""
                    },
                    enabled = !busy && ssid.isNotBlank() && broker.isNotBlank() && topicValid,
                ) { Text("Save & apply") }
            }
        }

        Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            OutlinedButton(onClick = vm::exitConfigMode, enabled = !busy) { Text("Exit config mode") }
            OutlinedButton(onClick = vm.ble::disconnect) { Text("Disconnect") }
        }
    }
}

@Composable
private fun StatusRow(label: String, value: String) {
    Row {
        Text(label, modifier = Modifier.width(110.dp), style = MaterialTheme.typography.bodyMedium)
        Text(value, style = MaterialTheme.typography.bodyMedium, fontWeight = FontWeight.Medium)
    }
}
