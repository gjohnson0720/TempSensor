#pragma once

#include "esp_err.h"

/* Connects Wi-Fi and the MQTT broker, waiting up to timeout_ms for the broker connection */
esp_err_t mqtt_client_init(int timeout_ms);
void mqtt_client_deinit();
void mqtt_publish_value(const char* topic, double value);
/* Waits until every published message has been acknowledged by the broker */
esp_err_t mqtt_wait_published(int timeout_ms);
