#pragma once

#include <stdint.h>

// First 12 bytes of the receiver settings sector. tools/web/receiver.js writes
// the same little-endian record: "HXRC", version, channel, key, CRC-32.
struct HXRCReceiverSettings
{
    uint8_t channel;
    uint16_t key;

    static HXRCReceiverSettings load(uint8_t defaultChannel, uint16_t defaultKey);

    bool decode(const uint8_t (&data)[12])
    {
        if (data[0] != 'H' || data[1] != 'X' || data[2] != 'R' || data[3] != 'C' ||
            data[4] != 1 || data[5] < 1 || data[5] > 13)
            return false;

        uint32_t crc = 0xffffffff;
        for (int i = 0; i < 8; ++i)
        {
            crc ^= data[i];
            for (int bit = 0; bit < 8; ++bit)
                crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
        }
        crc = ~crc;
        for (int i = 0; i < 4; ++i)
            if (data[8 + i] != uint8_t(crc >> (8 * i)))
                return false;

        channel = data[5];
        key = data[6] | (uint16_t(data[7]) << 8);
        return true;
    }
};
