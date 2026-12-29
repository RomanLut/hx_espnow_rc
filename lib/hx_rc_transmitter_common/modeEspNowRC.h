#pragma once

#include <Arduino.h>

#include <stdio.h>
#include <stdarg.h>

#include "HX_ESPNOW_RC_Master.h"
#include "HX_ESPNOW_RC_SerialBuffer.h"

#include "hx_mavlink_telemetry.h"

#include "modeBase.h"

//=====================================================================
//=====================================================================
class ModeEspNowRC : public ModeBase
{
private:
    unsigned long lastStats;
    bool lastFailsafe;

    HXRCMaster hxrcMaster;
    HXRCSerialBuffer<1024> hxrcTelemetrySerial;

    //for RC transmitter: Smartport or CRSF
    HXMavlinkTelemetry mavlinkTelemetry;
    bool mavlink2sport;
    bool mavlink2crsf;

    //for Lua script
    HXLuaLinkCounters linkCounters;
    unsigned long lastMavlinkCountTime;
    uint32_t lastMavlinkCount;

    void setChannels(const HXChannels* channels);
    void fillOutgoingTelemetry(HC06Interface* externalBTSerial);
    void processIncomingTelemetry(HC06Interface* externalBTSerial);
    void parseTelemetry(const uint8_t* data, int size);
    void sendMavlinkTelemetry(Smartport* sport);

protected:
    void getLuaTelemetry( HXLuaTelemetry* telemetry, Smartport* sport ) override;

public:
    static ModeEspNowRC instance;
    static const char* name;

    bool LRMode;

    ModeEspNowRC();

    void start( JsonDocument* json, HC06Interface* externalBTSerial);

    void loop(
        const HXChannels* channels,
        HC06Interface* externalBTSerial,
        Smartport* sport
    );
};


