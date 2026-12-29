#pragma once

#include <Arduino.h>

#include "hx_channels.h"
#include "hx_sbus_decoder.h"
#include "hx_crsf_port.h"
#include "smartport.h"

//=====================================================================
//=====================================================================
//Connection to RC transmitter. Protocol is detected automatically:
//- SBUS: channels on SBUS pin, Smartport telemetry on S.Port pin
//- CRSF: channels and telemetry on S.Port pin
//
//S.Port pin is input until SBUS signal is detected, because it is driven by RC transmitter in CRSF mode.
class RadioInput
{
public:
    enum Protocol
    {
        PROTOCOL_NONE,      //searching
        PROTOCOL_SBUS,
        PROTOCOL_CRSF
    };

private:
    Protocol protocol;
    int sportPin;

    HXSBUSDecoder sbusDecoder;
    HXCRSFPort crsfPort;
    Smartport sport;

    HXChannels channels;
    unsigned long lastSignalTime;
    unsigned long lastLoopTime;

    unsigned long lastTelemetryTime;
    uint8_t telemetryCycle;
    unsigned long lastFlightModeTime;       //from flight controller
    unsigned long lastBatteryTime;          //from flight controller

    void setProtocol( Protocol protocol );
    void readChannels();

public:
    RadioInput();

    void init( int sbusPin, int sportPin );
    void loop();

    //the last received values, with failsafe flag
    const HXChannels* getChannels() const { return &this->channels; }

    //Transmitter modes set sensor values here for both protocols
    Smartport* getSmartport() { return &this->sport; }

    //Send values which have been set since the last call, if protocol is CRSF. Smartport sends them in its own loop().
    void sendCRSFTelemetry();

    //Send frame of flight controller. Returns false if protocol is not CRSF.
    bool sendCRSFFrame( const uint8_t* frame, uint8_t size );

    Protocol getProtocol() const { return this->protocol; }
    HXCRSFPort& getCRSFPort() { return crsfPort; }
};
