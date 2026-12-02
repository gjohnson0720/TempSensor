# TempSensor Config (Android)

Phone app for configuring the sensor over BLE: Wi-Fi SSID/password, MQTT broker URL,
MQTT base topic, and a live status view (Wi-Fi, MQTT, temperature, humidity, pressure, firmware version).

## Build

Open this `android/` folder (not the repo root) in Android Studio and let it sync.
Requires Android 12+ (minSdk 31) on the phone. If Studio asks for a Gradle wrapper,
accept; `gradle/wrapper/gradle-wrapper.properties` pins the version.

## Using it

1. Put the sensor in config mode. While `BLE_ALWAYS_ON` is enabled in menuconfig
   it is always in config mode; otherwise power cycle the sensor or press its
   EN/reset button. It stays in config mode until you exit, or for
   `BLE_IDLE_TIMEOUT_S` with no phone connected.
2. Tap **Scan**, then tap the `TempSensor-XXXX` device.
3. Edit settings and tap **Save & apply**. A blank password keeps the current one.
   The sensor saves to NVS, reconnects, and publishes right away; watch the status card.
4. **Exit config mode** sends the sensor back to its deep-sleep cycle.

## Protocol

The GATT layout is documented in `../main/ble_server.h` and mirrored in `SensorUuids.kt`.
