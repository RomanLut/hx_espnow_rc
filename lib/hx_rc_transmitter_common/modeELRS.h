#pragma once

#include <Arduino.h>

#include "hx_elrs_radio.h"

#include "modeBase.h"

//=====================================================================
//=====================================================================
//ExpressLRS 4.x transmitter, uses the radio of ESP32 directly.
//Wi-Fi and Bluetooth of ESP32 are not available in this mode.
class ModeELRS : public ModeBase
{
private:
    ELRSTxRadio radio;
    unsigned long lastStats;

    static void setChannels( ELRSTxRadio* radio, const HXChannels* channels );
    static int getTelemetryRatio( JsonDocument* json, int rate );
    static void invalidParameter( const char* name );

    void updateLed( bool haveChannels );

public:
    static ModeELRS instance;
    static const char* name;

    void start( JsonDocument* json, HC06Interface* externalBTSerial );

    void loop(
        const HXChannels* channels,
        HC06Interface* externalBTSerial,
        Smartport* sport
    );
};
