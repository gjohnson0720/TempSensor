#include "wifi.h"
#include <stdio.h>
#include <string.h>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

static const char *TAG = "WiFi";

#define WIFI_CONNECTED_BIT  BIT0

static EventGroupHandle_t wifi_events;
static esp_netif_t *sta_netif;
static bool started = false;
static volatile bool retry_on_disconnect = false;  /*!< cleared on timeout or wifi_disconnect */
static volatile wifi_state_t state = WIFI_STATE_IDLE;
static volatile uint8_t last_reason = 0;
static esp_ip4_addr_t ip_addr;

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
	if (base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED)
	{
		wifi_event_sta_disconnected_t *event = event_data;
		last_reason = event->reason;
		xEventGroupClearBits(wifi_events, WIFI_CONNECTED_BIT);
		if (retry_on_disconnect)
		{
			ESP_LOGI(TAG, "disconnected (reason %d), retrying", event->reason);
			state = WIFI_STATE_CONNECTING;
			esp_wifi_connect();
		}
		else if (state != WIFI_STATE_IDLE)
		{
			state = WIFI_STATE_FAILED;
		}
	}
	else if (base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP)
	{
		ip_event_got_ip_t *event = event_data;
		ip_addr = event->ip_info.ip;
		ESP_LOGI(TAG, "got ip " IPSTR, IP2STR(&ip_addr));
		state = WIFI_STATE_CONNECTED;
		xEventGroupSetBits(wifi_events, WIFI_CONNECTED_BIT);
	}
}

/* One-time setup of netif, the default event loop and the Wi-Fi driver */
static esp_err_t wifi_init(void)
{
	if (wifi_events != NULL)
		return ESP_OK;

	ESP_ERROR_CHECK(esp_netif_init());
	ESP_ERROR_CHECK(esp_event_loop_create_default());
	sta_netif = esp_netif_create_default_wifi_sta();

	wifi_init_config_t init_cfg = WIFI_INIT_CONFIG_DEFAULT();
	esp_err_t err = esp_wifi_init(&init_cfg);
	if (err != ESP_OK)
		return err;
	ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, wifi_event_handler, NULL));
	ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, NULL));
	ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));  /* credentials live in our own NVS namespace */

	wifi_events = xEventGroupCreate();
	return wifi_events != NULL ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t wifi_connect(const char *ssid, const char *password, int timeout_ms)
{
	esp_err_t err = wifi_init();
	if (err != ESP_OK)
	{
		ESP_LOGE(TAG, "wifi init failed: %s", esp_err_to_name(err));
		return err;
	}
	wifi_disconnect();

	if (ssid[0] == '\0')
	{
		ESP_LOGW(TAG, "no SSID configured");
		state = WIFI_STATE_FAILED;
		last_reason = 0;
		return ESP_ERR_INVALID_STATE;
	}

	wifi_config_t wifi_cfg = {
		.sta = {
			.scan_method = WIFI_ALL_CHANNEL_SCAN,
			.sort_method = WIFI_CONNECT_AP_BY_SIGNAL,
			.threshold.rssi = -127,
			.threshold.authmode = WIFI_AUTH_OPEN,
			.sae_pwe_h2e = WPA3_SAE_PWE_BOTH,
		},
	};
	strlcpy((char *)wifi_cfg.sta.ssid, ssid, sizeof(wifi_cfg.sta.ssid));
	strlcpy((char *)wifi_cfg.sta.password, password, sizeof(wifi_cfg.sta.password));

	ESP_LOGI(TAG, "connecting to \"%s\"", ssid);
	state = WIFI_STATE_CONNECTING;
	last_reason = 0;
	retry_on_disconnect = true;
	ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
	ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg));
	ESP_ERROR_CHECK(esp_wifi_start());
	started = true;
	esp_wifi_connect();

	EventBits_t bits = xEventGroupWaitBits(wifi_events, WIFI_CONNECTED_BIT, pdFALSE, pdTRUE,
			pdMS_TO_TICKS(timeout_ms));
	if (!(bits & WIFI_CONNECTED_BIT))
	{
		ESP_LOGE(TAG, "connect timed out (last reason %d)", last_reason);
		retry_on_disconnect = false;
		esp_wifi_disconnect();
		state = WIFI_STATE_FAILED;
		return ESP_ERR_TIMEOUT;
	}
	return ESP_OK;
}

void wifi_disconnect(void)
{
	retry_on_disconnect = false;
	if (started)
	{
		esp_wifi_disconnect();
		esp_wifi_stop();
		started = false;
	}
	if (wifi_events != NULL)
		xEventGroupClearBits(wifi_events, WIFI_CONNECTED_BIT);
	state = WIFI_STATE_IDLE;
}

wifi_state_t wifi_get_state(void)
{
	return state;
}

static const char *reason_text(uint8_t reason)
{
	switch (reason)
	{
	case 0:
		return "no SSID configured";
	case WIFI_REASON_NO_AP_FOUND:
		return "AP not found";
	case WIFI_REASON_AUTH_FAIL:
	case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
	case WIFI_REASON_HANDSHAKE_TIMEOUT:
		return "wrong password?";
	case WIFI_REASON_ASSOC_FAIL:
	case WIFI_REASON_CONNECTION_FAIL:
		return "connection failed";
	default:
		return "disconnected";
	}
}

void wifi_describe(char *buf, size_t size)
{
	switch (state)
	{
	case WIFI_STATE_IDLE:
		snprintf(buf, size, "off");
		break;
	case WIFI_STATE_CONNECTING:
		snprintf(buf, size, "connecting");
		break;
	case WIFI_STATE_CONNECTED:
	{
		wifi_ap_record_t ap;
		int rssi = (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) ? ap.rssi : 0;
		snprintf(buf, size, "connected " IPSTR " %ddBm", IP2STR(&ip_addr), rssi);
		break;
	}
	case WIFI_STATE_FAILED:
		snprintf(buf, size, "failed: %s (%d)", reason_text(last_reason), last_reason);
		break;
	}
}
