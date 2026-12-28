#include "HX_ESPNOW_RC_ReceiverSettings.h"
#include <Arduino.h>

#if defined(ESP8266)
#include <flash_hal.h>
#elif defined(ESP32)
#include <esp_partition.h>
#endif

HXRCReceiverSettings HXRCReceiverSettings::load(uint8_t defaultChannel, uint16_t defaultKey)
{
    HXRCReceiverSettings settings = {defaultChannel, defaultKey};
    alignas(4) uint8_t data[12];
#if defined(ESP8266)
    // Same linker-reserved sector used by Arduino EEPROM. No filesystem mount.
    const uint32_t offset = EEPROM_start - 0x40200000;
    if (ESP.flashRead(offset, data, sizeof(data)))
        settings.decode(data);
#elif defined(ESP32)
    const esp_partition_t* partition = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "hxrc");
    if (partition && esp_partition_read(partition, 0, data, sizeof(data)) == ESP_OK)
        settings.decode(data);
#endif
    return settings;
}
