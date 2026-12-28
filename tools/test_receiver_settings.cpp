#include "../lib/hx_espnow_rc/HX_ESPNOW_RC_ReceiverSettings.h"
#include <cassert>
#include <cstdio>

// Called by test_receiver_settings.mjs with a sector produced by the installer.
int main(int argc, char **argv)
{
    assert(argc == 2);
    FILE* file = fopen(argv[1], "rb");
    assert(file);
    uint8_t bytes[12];
    assert(fread(bytes, 1, sizeof(bytes), file) == sizeof(bytes));
    fclose(file);
    HXRCReceiverSettings settings = {3, 0};
    assert(settings.decode(bytes));
    assert(settings.channel == 9 && settings.key == 0x1234);

    // A bit error anywhere, including in the checksum, must leave both defaults intact.
    for (auto& byte : bytes)
    {
        settings = {7, 42};
        byte ^= 1;
        assert(!settings.decode(bytes));
        assert(settings.channel == 7 && settings.key == 42);
        byte ^= 1;
    }
    for (auto& byte : bytes) byte = 0xff;
    assert(!settings.decode(bytes));
}
