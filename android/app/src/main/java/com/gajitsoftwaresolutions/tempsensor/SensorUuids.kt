package com.gajitsoftwaresolutions.tempsensor

import java.util.UUID

/** GATT layout of the sensor's config service. Keep in sync with main/ble_server.h. */
object SensorUuids {
    private fun uuid(x: Int): UUID = UUID.fromString("8b6f%04x-3c2a-4e5b-9d7f-1a2b3c4d5e6f".format(x))

    val SERVICE: UUID = uuid(0x1000)
    val SSID: UUID = uuid(0x1001)
    val PASSWORD: UUID = uuid(0x1002)
    val BROKER: UUID = uuid(0x1003)
    val COMMAND: UUID = uuid(0x1004)
    val STATUS: UUID = uuid(0x1005)
    val TOPIC: UUID = uuid(0x1006)

    /** Client Characteristic Configuration descriptor, used to enable notifications */
    val CCCD: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")

    const val CMD_APPLY: Byte = 1
    const val CMD_EXIT: Byte = 2

    const val SSID_MAX = 32
    const val PASSWORD_MAX = 64
    const val BROKER_MAX = 127
    const val TOPIC_MAX = 64

    /** Mirrors valid_topic() in ble_server.c: non-empty, no wildcards, no trailing slash */
    fun isValidTopic(topic: String): Boolean =
        topic.isNotEmpty() && !topic.endsWith("/") && !topic.contains('+') && !topic.contains('#')
}
