#pragma once

#include <Arduino.h>

#include "hx_elrs_radio.h"
#include "hx_crsf_protocol.h"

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
    unsigned long lastOutputLinkTime;
    bool wasConnected;
    bool modelMismatch;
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
    void getLinkStatistics( const ELRSTelemetryState& state, HXCRSFLinkStatistics* stats );
    void sendLinkStatistics( const ELRSTelemetryState& state, Smartport* sport );
    void outputLinkStatistics( const ELRSTelemetryState& state, HC06Interface* externalBTSerial );
    void outputFrame( uint8_t* frame, uint8_t size, HC06Interface* externalBTSerial );
    void processFrames( HC06Interface* externalBTSerial, Smartport* sport );

public:
    static ModeELRS instance;
    static const char* name;

    //For the configuration page, JSON: measured frequency difference, ppm, elrs_frequency_trim which was used, and recommended one.
    //"null" if ELRS mode was not connected long enough since power on.
    static String getTrimProposal();
    uint8_t luaStatus() const { return ( wasConnected ? 1 : 0 ) | ( modelMismatch ? 4 : 0 ); }

    void start( JsonDocument* json, HC06Interface* externalBTSerial );

    void loop(
        const HXChannels* channels,
        HC06Interface* externalBTSerial,
        Smartport* sport
    );
};
