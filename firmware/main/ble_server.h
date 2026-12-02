#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "config.h"

/*
 * GATT service for configuring the sensor from a phone. All UUIDs are
 * 8b6fXXXX-3c2a-4e5b-9d7f-1a2b3c4d5e6f with XXXX:
 *   1000  service
 *   1001  SSID      read/write  UTF-8, max 32 bytes
 *   1002  password  write only  UTF-8, max 64 bytes
 *   1003  broker    read/write  UTF-8 URI, max 127 bytes
 *   1004  command   write       1 byte, see ble_cmd_t
 *   1005  status    read/notify UTF-8 JSON: wifi, mqtt, temp (F), hum (%), press (Pa), fw
 *   1006  topic     read/write  UTF-8 MQTT base topic, max 64 bytes; no wildcards,
 *                               no trailing '/'. Readings publish to <topic>/temperature etc.
 * Writes to SSID/password/broker/topic are only staged; BLE_CMD_APPLY saves them.
 * Keep this table in sync with android/app/.../SensorUuids.kt.
 */

typedef enum
{
	BLE_CMD_NONE = 0,
	BLE_CMD_APPLY = 1,  /*!< save staged settings to NVS and reconnect */
	BLE_CMD_EXIT = 2,   /*!< leave config mode and resume the sleep cycle */
} ble_cmd_t;

esp_err_t ble_server_start(const app_config_t *cfg);
void ble_server_stop(void);
bool ble_server_connected(void);
/* Replaces the status JSON and notifies subscribed clients */
void ble_server_set_status(const char *json);
/* Returns and clears the last command; for BLE_CMD_APPLY, cfg receives the staged settings */
ble_cmd_t ble_server_take_command(app_config_t *cfg);
