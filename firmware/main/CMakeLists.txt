idf_component_register(SRCS
	"app_main.c"
	"ble_server.c"
	"bme280.c"
	"config.c"
	"mqtt.c"
	"print.c"
	"sensors.c"
	"wifi.c"
	INCLUDE_DIRS "."
	PRIV_REQUIRES mqtt bt esp_app_format esp_driver_gpio esp_driver_i2c
		esp_event esp_hw_support esp_netif esp_partition esp_wifi nvs_flash)
