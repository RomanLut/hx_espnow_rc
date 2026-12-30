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
    int rateHz;
    enum ApplyState { APPLY_NONE, APPLY_WAIT, APPLY_ANNOUNCE };
    ApplyState applyState;
    unsigned long applyTime;
    bool applyConnected;        //receiver was connected when settings were changed
    JsonDocument* applyJson;
    int trim;
    float trimError;            //average, ppm
    int trimSamples;

    static void setChannels( ELRSTxRadio* radio, const HXChannels* channels );
    static int getTelemetryRatio( JsonDocument* json, int rate );
    static ELRSSwitchMode getSwitchMode( JsonDocument* json, int rate );
    static void invalidParameter( const char* name );

    bool startRadio( JsonDocument* json );
    static int getRate( JsonDocument* json );
    void processApply();
    void updateLed( bool haveChannels );
    void updateTrimProposal( const ELRSTelemetryState& state );
    void getLinkStatistics( const ELRSTelemetryState& state, HXCRSFLinkStatistics* stats );
    void sendLinkStatistics( const ELRSTelemetryState& state, Smartport* sport );
    void outputLinkStatistics( const ELRSTelemetryState& state, HC06Interface* externalBTSerial );
    void outputChannels( HC06Interface* externalBTSerial );
    void outputFrame( uint8_t* frame, uint8_t size, HC06Interface* externalBTSerial );
    void processFrames( HC06Interface* externalBTSerial, Smartport* sport );

protected:
    void getLuaTelemetry( HXLuaTelemetry* telemetry, Smartport* sport ) override;

public:
    static ModeELRS instance;
    static const char* name;

    //For the configuration page, JSON: measured frequency difference, ppm, elrs_frequency_trim which was used, and recommended one.
    //"null" if ELRS mode was not connected long enough since power on.
    static String getTrimProposal();
    uint8_t luaStatus() const { return ( wasConnected ? 1 : 0 ) | ( modelMismatch ? 4 : 0 ); }

    void start( JsonDocument* json, HC06Interface* externalBTSerial );

    //Changed settings of the running mode. Interrupts the link. Connected receiver is moved to the new rate first,
    //so it takes some time. The module is restarted if there is not enough memory to change the settings on the fly.
    void applySettings( JsonDocument* json );
    bool isApplying() const { return applyState != APPLY_NONE; }

    void loop(
        const HXChannels* channels,
        HC06Interface* externalBTSerial,
        Smartport* sport
    );
};
