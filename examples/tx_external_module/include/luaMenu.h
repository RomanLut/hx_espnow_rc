#pragma once

#include <ArduinoJson.h>
#include "hx_crsf_protocol.h"

//One-byte CRSF values. Long option lists are read in chunks.
//Only the main loop touches this object. Edits are staged until Apply is confirmed.
class LuaMenu
{
    enum Field { ROOT, ACTIVE, RATE, TELEMETRY, POWER, SWITCHES, MODEL, TRIM, APPLY, WIFI_FOLDER, ENABLE_WIFI };
    int8_t values[APPLY] = {};
    int8_t original[APPLY] = {};
    char active[4];
    bool elrs;
    uint8_t command;
    bool confirming;
    uint32_t clicked;
    uint8_t requester;
    const char* message;

public:
    void begin( JsonDocument& json, int index );
    bool isELRS() const { return elrs; }
    uint8_t count() const { return elrs ? ENABLE_WIFI : ACTIVE; }
    bool edited() const;
    void update( JsonDocument& json ) const;

    //Only a matching confirmation can request a restart.
    enum Action { NONE, APPLY_CHANGES, START_WIFI };
    Action handle( const HXCRSFRequest& request, uint32_t now, bool disarmed );
    void finish( const char* result );
    uint8_t entry( const HXCRSFRequest& request, uint8_t* frame ) const;
};
