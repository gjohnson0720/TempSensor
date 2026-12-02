#include "ble_server.h"
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_mac.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

static const char *TAG = "BLE";

/* 8b6fXXXX-3c2a-4e5b-9d7f-1a2b3c4d5e6f, bytes in little-endian order */
#define SENSOR_UUID(x) BLE_UUID128_INIT(0x6f, 0x5e, 0x4d, 0x3c, 0x2b, 0x1a, 0x7f, 0x9d, \
		0x5b, 0x4e, 0x2a, 0x3c, (x) & 0xff, ((x) >> 8) & 0xff, 0x6f, 0x8b)

static const ble_uuid128_t svc_uuid = SENSOR_UUID(0x1000);
static const ble_uuid128_t ssid_uuid = SENSOR_UUID(0x1001);
static const ble_uuid128_t password_uuid = SENSOR_UUID(0x1002);
static const ble_uuid128_t broker_uuid = SENSOR_UUID(0x1003);
static const ble_uuid128_t command_uuid = SENSOR_UUID(0x1004);
static const ble_uuid128_t status_uuid = SENSOR_UUID(0x1005);
static const ble_uuid128_t topic_uuid = SENSOR_UUID(0x1006);

#define STATUS_MAX_LEN 240  /*!< fits one notification at the 247 byte MTU the app requests */

static SemaphoreHandle_t lock;  /*!< guards staged and status */
static app_config_t staged;
static char status[STATUS_MAX_LEN + 1] = "{}";
static volatile ble_cmd_t pending_cmd = BLE_CMD_NONE;
static uint16_t status_handle;
static volatile uint16_t conn_handle = BLE_HS_CONN_HANDLE_NONE;
static uint8_t own_addr_type;
static char device_name[20];
static bool started = false;

static void advertise(void);

static int read_str(struct ble_gatt_access_ctxt *ctxt, const char *value)
{
	xSemaphoreTake(lock, portMAX_DELAY);
	int rc = os_mbuf_append(ctxt->om, value, strlen(value));
	xSemaphoreGive(lock);
	return rc == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

/* A publish topic can't be empty, contain wildcards, or end in '/' (we append "/<leaf>") */
static bool valid_topic(const char *s)
{
	size_t len = strlen(s);
	return len > 0 && s[len - 1] != '/' && strpbrk(s, "+#") == NULL;
}

static int write_str(struct ble_gatt_access_ctxt *ctxt, char *dest, size_t size, bool (*validate)(const char *))
{
	char buf[CONFIG_BROKER_MAX_LEN + 1];
	uint16_t len = OS_MBUF_PKTLEN(ctxt->om);
	if (len >= size || len >= sizeof(buf))
		return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
	if (ble_hs_mbuf_to_flat(ctxt->om, buf, sizeof(buf) - 1, &len) != 0)
		return BLE_ATT_ERR_UNLIKELY;
	buf[len] = '\0';
	if (validate != NULL && !validate(buf))
		return BLE_ATT_ERR_VALUE_NOT_ALLOWED;

	xSemaphoreTake(lock, portMAX_DELAY);
	strlcpy(dest, buf, size);
	xSemaphoreGive(lock);
	return 0;
}

static int chr_access(uint16_t conn, uint16_t attr_handle, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
	const ble_uuid_t *uuid = ctxt->chr->uuid;
	bool is_write = ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR;

	if (ble_uuid_cmp(uuid, &ssid_uuid.u) == 0)
		return is_write ? write_str(ctxt, staged.ssid, sizeof(staged.ssid), NULL) : read_str(ctxt, staged.ssid);
	if (ble_uuid_cmp(uuid, &password_uuid.u) == 0)
		return write_str(ctxt, staged.password, sizeof(staged.password), NULL);
	if (ble_uuid_cmp(uuid, &broker_uuid.u) == 0)
		return is_write ? write_str(ctxt, staged.broker, sizeof(staged.broker), NULL) : read_str(ctxt, staged.broker);
	if (ble_uuid_cmp(uuid, &topic_uuid.u) == 0)
		return is_write ? write_str(ctxt, staged.topic, sizeof(staged.topic), valid_topic) : read_str(ctxt, staged.topic);
	if (ble_uuid_cmp(uuid, &status_uuid.u) == 0)
		return read_str(ctxt, status);
	if (ble_uuid_cmp(uuid, &command_uuid.u) == 0)
	{
		uint8_t cmd;
		if (OS_MBUF_PKTLEN(ctxt->om) != 1 || os_mbuf_copydata(ctxt->om, 0, 1, &cmd) != 0)
			return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
		if (cmd != BLE_CMD_APPLY && cmd != BLE_CMD_EXIT)
			return BLE_ATT_ERR_VALUE_NOT_ALLOWED;
		ESP_LOGI(TAG, "command %d", cmd);
		pending_cmd = cmd;
		return 0;
	}
	return BLE_ATT_ERR_UNLIKELY;
}

static const struct ble_gatt_svc_def gatt_svcs[] = {
	{
		.type = BLE_GATT_SVC_TYPE_PRIMARY,
		.uuid = &svc_uuid.u,
		.characteristics = (struct ble_gatt_chr_def[]) {
			{ .uuid = &ssid_uuid.u, .access_cb = chr_access, .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE },
			{ .uuid = &password_uuid.u, .access_cb = chr_access, .flags = BLE_GATT_CHR_F_WRITE },
			{ .uuid = &broker_uuid.u, .access_cb = chr_access, .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE },
			{ .uuid = &command_uuid.u, .access_cb = chr_access, .flags = BLE_GATT_CHR_F_WRITE },
			{ .uuid = &status_uuid.u, .access_cb = chr_access, .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
					.val_handle = &status_handle },
			{ .uuid = &topic_uuid.u, .access_cb = chr_access, .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE },
			{ 0 },
		},
	},
	{ 0 },
};

static int gap_event(struct ble_gap_event *event, void *arg)
{
	switch (event->type)
	{
	case BLE_GAP_EVENT_CONNECT:
		ESP_LOGI(TAG, "connect %s, status=%d", event->connect.status == 0 ? "ok" : "failed", event->connect.status);
		if (event->connect.status == 0)
			conn_handle = event->connect.conn_handle;
		else
			advertise();
		break;
	case BLE_GAP_EVENT_DISCONNECT:
		ESP_LOGI(TAG, "disconnect, reason=%d", event->disconnect.reason);
		conn_handle = BLE_HS_CONN_HANDLE_NONE;
		advertise();
		break;
	case BLE_GAP_EVENT_ADV_COMPLETE:
		advertise();
		break;
	case BLE_GAP_EVENT_MTU:
		ESP_LOGI(TAG, "mtu=%d", event->mtu.value);
		break;
	case BLE_GAP_EVENT_SUBSCRIBE:
		ESP_LOGI(TAG, "subscribe attr=%d notify=%d", event->subscribe.attr_handle, event->subscribe.cur_notify);
		break;
	default:
		break;
	}
	return 0;
}

static void advertise(void)
{
	if (ble_gap_adv_active())
		return;

	/* The 128-bit UUID and the name don't both fit in 31 bytes, so the name goes in the scan response */
	struct ble_hs_adv_fields fields = {
		.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP,
		.uuids128 = &svc_uuid,
		.num_uuids128 = 1,
		.uuids128_is_complete = 1,
	};
	int rc = ble_gap_adv_set_fields(&fields);
	if (rc != 0)
	{
		ESP_LOGE(TAG, "ble_gap_adv_set_fields failed: %d", rc);
		return;
	}

	struct ble_hs_adv_fields rsp = {
		.name = (uint8_t *)device_name,
		.name_len = strlen(device_name),
		.name_is_complete = 1,
	};
	rc = ble_gap_adv_rsp_set_fields(&rsp);
	if (rc != 0)
	{
		ESP_LOGE(TAG, "ble_gap_adv_rsp_set_fields failed: %d", rc);
		return;
	}

	struct ble_gap_adv_params params = {
		.conn_mode = BLE_GAP_CONN_MODE_UND,
		.disc_mode = BLE_GAP_DISC_MODE_GEN,
	};
	rc = ble_gap_adv_start(own_addr_type, NULL, BLE_HS_FOREVER, &params, gap_event, NULL);
	if (rc != 0)
		ESP_LOGE(TAG, "ble_gap_adv_start failed: %d", rc);
	else
		ESP_LOGI(TAG, "advertising as %s", device_name);
}

static void on_sync(void)
{
	ble_hs_util_ensure_addr(0);
	ble_hs_id_infer_auto(0, &own_addr_type);
	advertise();
}

static void on_reset(int reason)
{
	ESP_LOGW(TAG, "host reset, reason=%d", reason);
}

static void host_task(void *param)
{
	nimble_port_run();  /* returns after nimble_port_stop() */
	nimble_port_freertos_deinit();
}

esp_err_t ble_server_start(const app_config_t *cfg)
{
	if (started)
		return ESP_OK;
	if (lock == NULL)
	{
		lock = xSemaphoreCreateMutex();
		if (lock == NULL)
			return ESP_ERR_NO_MEM;
	}
	staged = *cfg;
	pending_cmd = BLE_CMD_NONE;

	uint8_t mac[6];
	esp_read_mac(mac, ESP_MAC_BT);
	snprintf(device_name, sizeof(device_name), "TempSensor-%02X%02X", mac[4], mac[5]);

	esp_err_t err = nimble_port_init();
	if (err != ESP_OK)
	{
		ESP_LOGE(TAG, "nimble_port_init failed: %s", esp_err_to_name(err));
		return err;
	}
	ble_hs_cfg.sync_cb = on_sync;
	ble_hs_cfg.reset_cb = on_reset;

	ble_svc_gap_init();
	ble_svc_gatt_init();
	int rc = ble_gatts_count_cfg(gatt_svcs);
	if (rc == 0)
		rc = ble_gatts_add_svcs(gatt_svcs);
	if (rc == 0)
		rc = ble_svc_gap_device_name_set(device_name);
	if (rc != 0)
	{
		ESP_LOGE(TAG, "GATT setup failed: %d", rc);
		nimble_port_deinit();
		return ESP_FAIL;
	}

	nimble_port_freertos_init(host_task);
	started = true;
	return ESP_OK;
}

void ble_server_stop(void)
{
	if (!started)
		return;
	if (nimble_port_stop() == 0)
		nimble_port_deinit();
	started = false;
	conn_handle = BLE_HS_CONN_HANDLE_NONE;
}

bool ble_server_connected(void)
{
	return conn_handle != BLE_HS_CONN_HANDLE_NONE;
}

void ble_server_set_status(const char *json)
{
	if (lock == NULL)
		return;
	xSemaphoreTake(lock, portMAX_DELAY);
	bool changed = strncmp(status, json, STATUS_MAX_LEN) != 0;
	if (changed)
		strlcpy(status, json, sizeof(status));
	xSemaphoreGive(lock);

	if (changed && started && ble_server_connected())
		ble_gatts_chr_updated(status_handle);
}

ble_cmd_t ble_server_take_command(app_config_t *cfg)
{
	ble_cmd_t cmd = pending_cmd;
	if (cmd == BLE_CMD_NONE)
		return cmd;
	pending_cmd = BLE_CMD_NONE;
	if (cmd == BLE_CMD_APPLY)
	{
		xSemaphoreTake(lock, portMAX_DELAY);
		*cfg = staged;
		xSemaphoreGive(lock);
	}
	return cmd;
}
