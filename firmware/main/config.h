#pragma once

#include "esp_err.h"

#define CONFIG_SSID_MAX_LEN      32
#define CONFIG_PASSWORD_MAX_LEN  64
#define CONFIG_BROKER_MAX_LEN    127
#define CONFIG_TOPIC_MAX_LEN     64

typedef struct
{
	char ssid[CONFIG_SSID_MAX_LEN + 1];
	char password[CONFIG_PASSWORD_MAX_LEN + 1];
	char broker[CONFIG_BROKER_MAX_LEN + 1];
	char topic[CONFIG_TOPIC_MAX_LEN + 1];  /*!< base topic; readings go to <topic>/temperature etc. */
} app_config_t;

/* Initializes NVS; must be called before config_load/config_save (Wi-Fi also needs NVS) */
esp_err_t config_init(void);
/* Loads settings from NVS, using the Kconfig defaults for any that were never saved */
void config_load(app_config_t *cfg);
esp_err_t config_save(const app_config_t *cfg);
