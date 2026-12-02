package com.gajitsoftwaresolutions.tempsensor

import android.app.Application
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.launch

class MainViewModel(app: Application) : AndroidViewModel(app) {
    val ble = SensorBle(app, viewModelScope)

    private val _busy = MutableStateFlow(false)
    val busy: StateFlow<Boolean> = _busy
    private val _message = MutableStateFlow<String?>(null)
    val message: StateFlow<String?> = _message

    fun clearMessages() {
        _message.value = null
        ble.clearError()
    }

    fun refresh() = launchOp("Refresh") {
        ble.readSettings()
        ble.readStatus()
    }

    fun apply(ssid: String, password: String, broker: String, topic: String) = launchOp("Save") {
        ble.apply(ssid, password, broker, topic)
        _message.value = "Saved. The sensor is reconnecting with the new settings…"
    }

    fun exitConfigMode() = launchOp("Exit") {
        ble.exitConfigMode()
        _message.value = "Sensor is leaving config mode"
    }

    private fun launchOp(what: String, block: suspend () -> Unit) {
        if (_busy.value)
            return
        clearMessages()
        viewModelScope.launch {
            _busy.value = true
            try {
                block()
            } catch (e: Exception) {
                _message.value = "$what failed: ${e.message}"
            } finally {
                _busy.value = false
            }
        }
    }

    override fun onCleared() {
        ble.stopScan()
        ble.disconnect()
    }
}
