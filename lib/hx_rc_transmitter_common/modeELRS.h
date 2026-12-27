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
    unsigned long lastLinkTime;
    bool wasConnected;
    bool haveStatistics;
    uint8_t rateCode;
    int trim;
    float trimError;            //average, ppm
    int trimSamples;

    static void setChannels( ELRSTxRadio* radio, const HXChannels* channels );
    static int getTelemetryRatio( JsonDocument* json, int rate );
    static void invalidParameter( const char* name );

    void updateLed( bool haveChannels );
    void updateTrimProposal( const ELRSTelemetryState& state );
    void sendLinkStatistics( const ELRSTelemetryState& state, Smartport* sport );
    void processFrames( HC06Interface* externalBTSerial, Smartport* sport );

public:
    static ModeELRS instance;
    static const char* name;

    //Text for the configuration page: value of elrs_frequency_trim, measured since power on.
    //Empty if ELRS mode was not connected long enough.
    static String getTrimProposal();

    void start( JsonDocument* json, HC06Interface* externalBTSerial );

    void loop(
        const HXChannels* channels,
        HC06Interface* externalBTSerial,
        Smartport* sport
    );
};
