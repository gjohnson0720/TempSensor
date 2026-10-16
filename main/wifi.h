#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

typedef enum
{
	WIFI_STATE_IDLE,
	WIFI_STATE_CONNECTING,
	WIFI_STATE_CONNECTED,
	WIFI_STATE_FAILED,
} wifi_state_t;

/* Connects to the access point, waiting up to timeout_ms for an IP address */
esp_err_t wifi_connect(const char *ssid, const char *password, int timeout_ms);
void wifi_disconnect(void);

wifi_state_t wifi_get_state(void);
/* Writes a short human-readable description of the connection (IP, RSSI or failure reason) */
void wifi_describe(char *buf, size_t size);
