#include "config.h"
#include <string.h>
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

static const char *TAG = "Config";

#define NVS_NAMESPACE  "app_cfg"
#define KEY_SSID       "ssid"
#define KEY_PASSWORD   "password"
#define KEY_BROKER     "broker"
#define KEY_TOPIC      "topic"

esp_err_t config_init(void)
{
	esp_err_t err = nvs_flash_init();
	if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND)
	{
		ESP_ERROR_CHECK(nvs_flash_erase());
		err = nvs_flash_init();
	}
	if (err != ESP_OK)
		ESP_LOGE(TAG, "nvs_flash_init failed: %s", esp_err_to_name(err));
	return err;
}

static void load_str(nvs_handle_t nvs, const char *key, char *out, size_t size, const char *def)
{
	size_t len = size;
	if (nvs == 0 || nvs_get_str(nvs, key, out, &len) != ESP_OK)
		strlcpy(out, def, size);
}

void config_load(app_config_t *cfg)
{
	nvs_handle_t nvs = 0;
	/* The namespace doesn't exist until the first save, so failing here just means "use defaults" */
	if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) != ESP_OK)
		nvs = 0;

	load_str(nvs, KEY_SSID, cfg->ssid, sizeof(cfg->ssid), CONFIG_WIFI_SSID);
	load_str(nvs, KEY_PASSWORD, cfg->password, sizeof(cfg->password), CONFIG_WIFI_PASSWORD);
	load_str(nvs, KEY_BROKER, cfg->broker, sizeof(cfg->broker), CONFIG_BROKER_URL);
	load_str(nvs, KEY_TOPIC, cfg->topic, sizeof(cfg->topic), CONFIG_MQTT_BASE_TOPIC);

	if (nvs != 0)
		nvs_close(nvs);
	ESP_LOGI(TAG, "ssid=\"%s\" broker=\"%s\" topic=\"%s\"", cfg->ssid, cfg->broker, cfg->topic);
}

esp_err_t config_save(const app_config_t *cfg)
{
	nvs_handle_t nvs;
	esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
	if (err != ESP_OK)
	{
		ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
		return err;
	}
	err = nvs_set_str(nvs, KEY_SSID, cfg->ssid);
	if (err == ESP_OK)
		err = nvs_set_str(nvs, KEY_PASSWORD, cfg->password);
	if (err == ESP_OK)
		err = nvs_set_str(nvs, KEY_BROKER, cfg->broker);
	if (err == ESP_OK)
		err = nvs_set_str(nvs, KEY_TOPIC, cfg->topic);
	if (err == ESP_OK)
		err = nvs_commit(nvs);
	nvs_close(nvs);

	if (err != ESP_OK)
		ESP_LOGE(TAG, "saving config failed: %s", esp_err_to_name(err));
	else
		ESP_LOGI(TAG, "saved ssid=\"%s\" broker=\"%s\" topic=\"%s\"", cfg->ssid, cfg->broker, cfg->topic);
	return err;
}
