#pragma once

#include <stdbool.h>
#include "esp_err.h"

/* Connects to the MQTT broker at uri (Wi-Fi must already be up), waiting up to timeout_ms */
esp_err_t mqtt_connect(const char *uri, int timeout_ms);
void mqtt_disconnect(void);
bool mqtt_is_connected(void);
void mqtt_publish_value(const char* topic, double value);
void mqtt_publish_text(const char *topic, const char *payload);
/* Waits until every published message has been acknowledged by the broker */
esp_err_t mqtt_wait_published(int timeout_ms);
