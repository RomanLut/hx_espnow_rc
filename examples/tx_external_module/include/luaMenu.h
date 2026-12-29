#pragma once

#include <ArduinoJson.h>
#include "hx_crsf_protocol.h"

//One-byte CRSF values. Long option lists are read in chunks.
//Only the main loop touches this object. Edits are saved and applied 3 seconds after the last change.
class LuaMenu
{
    enum Field { ROOT, ACTIVE, RATE, TELEMETRY, POWER, SWITCHES, MODEL, TRIM, WIFI_FOLDER, ENABLE_WIFI };
    int8_t values[WIFI_FOLDER] = {};
    int8_t original[WIFI_FOLDER] = {};  //saved in the profile
    uint32_t changed;                   //time of the last edit
    bool saveFailed;
    char active[4];
    bool elrs;
    bool confirming;
    uint32_t clicked;
    uint8_t requester;
    const char* message;

    static bool isFull( const int8_t* v );

public:
    void begin( JsonDocument& json, int index );
    bool isELRS() const { return elrs; }
    uint8_t count() const { return elrs ? ENABLE_WIFI : ACTIVE; }
    bool edited() const;
    bool needsSave( uint32_t now, bool disarmed ) const;
    bool failed() const { return saveFailed; }
    void onSaved( bool success );
    void update( JsonDocument& json ) const;

    //Returns true if start of WiFi is confirmed.
    bool handle( const HXCRSFRequest& request, uint32_t now, bool disarmed );
    void finish( const char* result );
    uint8_t entry( const HXCRSFRequest& request, uint8_t* frame ) const;
};
