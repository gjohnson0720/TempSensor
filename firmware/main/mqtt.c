#include "mqtt.h"
#include "mqtt_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

static const char *TAG = "MQTT5";

#define MQTT_CONNECTED_BIT  BIT0
#define MQTT_FAILED_BIT     BIT1  /*!< disconnected or error; auto reconnect is disabled */
#define MQTT_PUBLISHED_BIT  BIT2  /*!< set on each PUBACK */

static esp_mqtt_client_handle_t client;
static EventGroupHandle_t mqtt_events;
static int published_count = 0;  /*!< written by the main task only */
static volatile int acked_count = 0;  /*!< written by the MQTT task only */


static esp_mqtt_client_handle_t mqtt5_app_start(const char *uri);
static void log_error_if_nonzero(const char *message, int error_code);

esp_err_t mqtt_connect(const char *uri, int timeout_ms)
{
	mqtt_disconnect();
	if (mqtt_events == NULL)
	{
		mqtt_events = xEventGroupCreate();
		if (mqtt_events == NULL)
			return ESP_ERR_NO_MEM;
	}
	xEventGroupClearBits(mqtt_events, MQTT_CONNECTED_BIT | MQTT_FAILED_BIT | MQTT_PUBLISHED_BIT);
	published_count = 0;
	acked_count = 0;

	client = mqtt5_app_start(uri);
	if (client == NULL)
		return ESP_FAIL;

	EventBits_t bits = xEventGroupWaitBits(mqtt_events, MQTT_CONNECTED_BIT | MQTT_FAILED_BIT,
			pdFALSE, pdFALSE, pdMS_TO_TICKS(timeout_ms));
	if (!(bits & MQTT_CONNECTED_BIT))
	{
		ESP_LOGE(TAG, "MQTT connect %s", (bits & MQTT_FAILED_BIT) ? "failed" : "timed out");
		return (bits & MQTT_FAILED_BIT) ? ESP_FAIL : ESP_ERR_TIMEOUT;
	}
	return ESP_OK;
}

void mqtt_disconnect(void)
{
	if (client != NULL)
	{
		esp_mqtt_client_stop(client);
		esp_mqtt_client_destroy(client);
		client = NULL;
	}
	if (mqtt_events != NULL)
		xEventGroupClearBits(mqtt_events, MQTT_CONNECTED_BIT);
}

bool mqtt_is_connected(void)
{
	return client != NULL && (xEventGroupGetBits(mqtt_events) & MQTT_CONNECTED_BIT);
}

void mqtt_publish_value(const char* topic, double value)
{
	char payload[12];
	snprintf(payload, sizeof(payload), "%.1f", value);
	mqtt_publish_text(topic, payload);
}

void mqtt_publish_text(const char *topic, const char *payload)
{
	ESP_LOGI(TAG, "sending %s=%s", topic, payload);
	int msg_id = esp_mqtt_client_publish(client, topic, payload, 0, 1, 1);
	if (msg_id < 0)
	{
		ESP_LOGE(TAG, "publish %s failed", topic);
		return;
	}
	published_count++;
	ESP_LOGI(TAG, "publish %s, msg_id=%d", topic, msg_id);
}

esp_err_t mqtt_wait_published(int timeout_ms)
{
	TickType_t start = xTaskGetTickCount();
	TickType_t timeout = pdMS_TO_TICKS(timeout_ms);

	while (acked_count < published_count)
	{
		TickType_t elapsed = xTaskGetTickCount() - start;
		if (elapsed >= timeout)
		{
			ESP_LOGE(TAG, "timed out waiting for acks (%d of %d)", acked_count, published_count);
			return ESP_ERR_TIMEOUT;
		}
		EventBits_t bits = xEventGroupWaitBits(mqtt_events, MQTT_PUBLISHED_BIT | MQTT_FAILED_BIT,
				pdFALSE, pdFALSE, timeout - elapsed);
		if (bits & MQTT_FAILED_BIT)
		{
			ESP_LOGE(TAG, "connection lost waiting for acks (%d of %d)", acked_count, published_count);
			return ESP_FAIL;
		}
		xEventGroupClearBits(mqtt_events, MQTT_PUBLISHED_BIT);
	}
	return ESP_OK;
}


static void mqtt5_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data)
{
    ESP_LOGD(TAG, "Event dispatched from event loop base=%s, event_id=%" PRIi32, base, event_id);
    esp_mqtt_event_handle_t event = event_data;

    ESP_LOGD(TAG, "free heap size is %" PRIu32 ", minimum %" PRIu32, esp_get_free_heap_size(), esp_get_minimum_free_heap_size());
    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "MQTT_EVENT_CONNECTED");
        xEventGroupSetBits(mqtt_events, MQTT_CONNECTED_BIT);
        break;
    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGI(TAG, "MQTT_EVENT_DISCONNECTED");
        xEventGroupClearBits(mqtt_events, MQTT_CONNECTED_BIT);
        xEventGroupSetBits(mqtt_events, MQTT_FAILED_BIT);
        break;
    case MQTT_EVENT_SUBSCRIBED:
        ESP_LOGI(TAG, "MQTT_EVENT_SUBSCRIBED, msg_id=%d", event->msg_id);
        break;
    case MQTT_EVENT_UNSUBSCRIBED:
        ESP_LOGI(TAG, "MQTT_EVENT_UNSUBSCRIBED, msg_id=%d", event->msg_id);
        break;
    case MQTT_EVENT_PUBLISHED:
        ESP_LOGI(TAG, "MQTT_EVENT_PUBLISHED, msg_id=%d", event->msg_id);
        acked_count++;
        xEventGroupSetBits(mqtt_events, MQTT_PUBLISHED_BIT);
        break;
    case MQTT_EVENT_DATA:
        ESP_LOGI(TAG, "MQTT_EVENT_DATA");
        ESP_LOGI(TAG, "payload_format_indicator is %d", event->property->payload_format_indicator);
        ESP_LOGI(TAG, "response_topic is %.*s", event->property->response_topic_len, event->property->response_topic);
        ESP_LOGI(TAG, "correlation_data is %.*s", event->property->correlation_data_len, event->property->correlation_data);
        ESP_LOGI(TAG, "content_type is %.*s", event->property->content_type_len, event->property->content_type);
        ESP_LOGI(TAG, "TOPIC=%.*s", event->topic_len, event->topic);
        ESP_LOGI(TAG, "DATA=%.*s", event->data_len, event->data);
        break;
    case MQTT_EVENT_ERROR:
        ESP_LOGI(TAG, "MQTT_EVENT_ERROR");
        ESP_LOGI(TAG, "MQTT5 return code is %d", event->error_handle->connect_return_code);
        if (event->error_handle->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT) {
            log_error_if_nonzero("reported from esp-tls", event->error_handle->esp_tls_last_esp_err);
            log_error_if_nonzero("reported from tls stack", event->error_handle->esp_tls_stack_err);
            log_error_if_nonzero("captured as transport's socket errno",  event->error_handle->esp_transport_sock_errno);
            ESP_LOGI(TAG, "Last errno string (%s)", strerror(event->error_handle->esp_transport_sock_errno));
        }
        xEventGroupSetBits(mqtt_events, MQTT_FAILED_BIT);
        break;
    default:
        ESP_LOGI(TAG, "Other event id:%d", event->event_id);
        break;
    }
}

esp_mqtt_client_handle_t mqtt5_app_start(const char *uri)
{
    esp_mqtt_client_config_t mqtt5_cfg = {
        .broker.address.uri = uri,
        .session.protocol_ver = MQTT_PROTOCOL_V_5,
        .network.disable_auto_reconnect = true,
//        .credentials.username = "123",
//        .credentials.authentication.password = "456",
//        .session.last_will.topic = "/topic/will",
//        .session.last_will.msg = "i will leave",
//        .session.last_will.msg_len = 12,
//        .session.last_will.qos = 1,
//        .session.last_will.retain = true,
    };

    esp_mqtt_client_handle_t client = esp_mqtt_client_init(&mqtt5_cfg);
    if (client == NULL) {
        ESP_LOGE(TAG, "esp_mqtt_client_init failed");
        return NULL;
    }

    esp_mqtt_client_register_event(client, ESP_EVENT_ANY_ID, mqtt5_event_handler, NULL);
    esp_mqtt_client_start(client);
    return client;
}

void log_error_if_nonzero(const char *message, int error_code)
{
    if (error_code != 0) {
        ESP_LOGE(TAG, "Last error %s: 0x%x", message, error_code);
    }
}
