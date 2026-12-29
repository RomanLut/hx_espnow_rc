#include "luaMenu.h"
#include <stdio.h>
#include <string.h>

static const int rates[] = { 50, 100, 150, 250, 333, 500 };
static const int powers[] = { 1, 10, 25, 50, 100, 130 };
static const int ratios[] = { -1, 0, 2, 4, 8, 16, 32, 64, 128 };

template<size_t N>
static int option( const int (&list)[N], int value, int fallback )
{
    for ( size_t i = 0; i < N; i++ ) if ( list[i] == value ) return i;
    return fallback;
}

#define SAVE_DELAY_MS 3000

struct Parameter
{
    const char* name;
    const char* options; //NULL for signed integer
    int8_t low, high, initial;
    const char* unit;
};

static const Parameter fields[] =
{
    { "ROOT", NULL, 0, 0, 0, "" },
    { "Active Prof.", NULL, 0, 0, 0, "" },
    { "Packet Rate", "50Hz;100Hz Full;150Hz;250Hz;333Hz Full;500Hz", 0, 5, 3, "" },
    { "Telem Ratio", "Std;Off;1:2;1:4;1:8;1:16;1:32;1:64;1:128", 0, 8, 0, "" },
    { "TX Power", "1;10;25;50;100;130", 0, 5, 4, "mW" },
    { "Switch Mode", NULL, 0, 0, 0, "" }, //see switchFields
    { "Model ID (-1 off)", NULL, -1, 63, -1, "" },
    { "Freq Trim", NULL, -100, 100, 0, "ppm" },
};

//Full packet rates have 3 other switch modes, as in ExpressLRS
static const char* const switchModes[2][3] = { { "WIDE", "HYBRID", NULL }, { "8CH", "16CH", "12CH" } };
static const Parameter switchFields[2] =
{
    { "Switch Mode", "Wide;Hybrid", 0, 1, 0, "" },
    { "Switch Mode", "8ch;16ch Rate/2;12ch Mixed", 0, 2, 0, "" },
};

bool LuaMenu::isFull( const int8_t* v )
{
    return rates[v[RATE]] == 100 || rates[v[RATE]] == 333;
}

void LuaMenu::begin( JsonDocument& json, int index )
{
    elrs = json["transmitter_mode"] == "ELRS";
    snprintf( active, sizeof(active), "%d", index + 1 );
    values[RATE] = option( rates, json["elrs_rate"] | 250, 3 );
    int ratio = json["elrs_telemetry"] | -1;
    values[TELEMETRY] = json["elrs_telemetry"] == "OFF" ? 1 : ratio > 0 ? option( ratios, ratio, 0 ) : 0;
    values[POWER] = option( powers, json["elrs_power"] | 100, 4 );
    values[SWITCHES] = 0;
    for ( int i = 1; i < 3; i++ )
    {
        if ( i < 2 && json["elrs_switch_mode"] == switchModes[0][i] ) values[SWITCHES] = i;
        if ( json["elrs_switch_mode"] == switchModes[1][i] ) values[SWITCHES] = i;
    }
    if ( values[SWITCHES] > switchFields[isFull( values )].high ) values[SWITCHES] = 0;
    int model = json["elrs_model_id"] | -1;
    values[MODEL] = model >= -1 && model <= 63 ? model : -1;
    int trim = json["elrs_frequency_trim"] | 0;
    values[TRIM] = trim >= -100 && trim <= 100 ? trim : 0;
    memcpy( original, values, sizeof(values) );
    changed = 0;
    saveFailed = false;
    finish( "" );
}

bool LuaMenu::edited() const
{
    return memcmp( original + RATE, values + RATE, WIFI_FOLDER - RATE ) != 0;
}

//Saving and applying interrupts the radio link: only while disarmed. After an error, wait for the next edit.
bool LuaMenu::needsSave( uint32_t now, bool disarmed ) const
{
    return disarmed && !saveFailed && edited() && now - changed >= SAVE_DELAY_MS;
}

void LuaMenu::onSaved( bool success )
{
    saveFailed = !success;
    if ( success ) memcpy( original, values, sizeof(values) );
}

void LuaMenu::update( JsonDocument& json ) const
{
    if ( values[RATE] != original[RATE] ) json["elrs_rate"] = rates[values[RATE]];
    if ( values[TELEMETRY] != original[TELEMETRY] )
    {
        int ratio = ratios[values[TELEMETRY]];
        if ( ratio > 0 ) json["elrs_telemetry"] = ratio;
        else json["elrs_telemetry"] = ratio ? "STD" : "OFF";
    }
    if ( values[POWER] != original[POWER] ) json["elrs_power"] = powers[values[POWER]];
    if ( values[SWITCHES] != original[SWITCHES] || isFull( values ) != isFull( original ) ) json["elrs_switch_mode"] = switchModes[isFull( values )][values[SWITCHES]];
    if ( values[MODEL] != original[MODEL] )
    {
        if ( values[MODEL] < 0 ) json.remove( "elrs_model_id" );
        else json["elrs_model_id"] = values[MODEL];
    }
    if ( values[TRIM] != original[TRIM] ) json["elrs_frequency_trim"] = values[TRIM];
}

void LuaMenu::finish( const char* result )
{
    confirming = false;
    message = result;
}

bool LuaMenu::handle( const HXCRSFRequest& request, uint32_t now, bool disarmed )
{
    if ( confirming && now - clicked > 15000 ) finish( "Expired" );
    if ( !request.write || request.id < RATE || request.id > count() || request.id == WIFI_FOLDER ) return false;
    if ( request.id < WIFI_FOLDER )
    {
        finish( "" );
        int value = (int8_t)request.value;
        const Parameter& field = request.id == SWITCHES ? switchFields[isFull( values )] : fields[request.id];
        if ( value >= field.low && value <= field.high ) values[request.id] = value;
        if ( values[SWITCHES] > switchFields[isFull( values )].high ) values[SWITCHES] = 0;
        changed = now;
        saveFailed = false;
        return false;
    }

    //CRSF command steps: click, ask for confirmation, confirm, cancel, query.
    if ( request.value == 1 )
    {
        if ( !disarmed ) finish( "Lower CH5 first" );
        else
        {
            confirming = true;
            requester = request.origin;
            clicked = now;
            message = "Restart in WiFi mode?";
        }
    }
    if ( !confirming || request.origin != requester ) return false;
    if ( request.value == 5 ) finish( "" );
    if ( request.value == 4 )
    {
        finish( disarmed ? "Restarting" : "Lower CH5 first" );
        return disarmed;
    }
    return false;
}

uint8_t LuaMenu::entry( const HXCRSFRequest& request, uint8_t* frame ) const
{
    uint8_t id = request.id;
    if ( id > count() || ( request.write && id != ENABLE_WIFI ) ) return 0;
    //Field id, remaining chunks, parent id, type, name, type-specific data.
    uint8_t data[192] = { id, 0, 0, 0 };
    size_t n = 4;
    auto byte = [&]( uint8_t v ) { if ( n < sizeof(data) ) data[n] = v; n++; };
    auto text = [&]( const char* s ) { do { byte( *s ); } while ( *s++ ); };
    if ( id == ROOT )
    {
        data[3] = 11;
        text( "ROOT" );
        for ( int i = ACTIVE; i <= ( elrs ? WIFI_FOLDER : ACTIVE ); i++ ) byte( i );
        byte( 0xFF );
    }
    else if ( id == WIFI_FOLDER )
    {
        data[3] = 11;
        text( "WiFi Connectivity" );
        byte( ENABLE_WIFI );
        byte( 0xFF );
    }
    else if ( id == ACTIVE )
    {
        data[3] = 12;
        text( fields[ACTIVE].name );
        text( active );
    }
    else if ( id == ENABLE_WIFI )
    {
        data[2] = WIFI_FOLDER;
        data[3] = 13;
        text( "Enable WiFi" );
        byte( confirming ? 3 : 0 );
        byte( 50 ); //query timeout in 10 ms ticks
        text( message );
    }
    else
    {
        const Parameter& field = id == SWITCHES ? switchFields[isFull( values )] : fields[id];
        data[3] = field.options ? 9 : 1;
        text( field.name );
        if ( field.options ) text( field.options );
        byte( values[id] );
        byte( field.low );
        byte( field.high );
        byte( field.initial );
        text( field.unit );
    }
    const size_t chunk = CRSF_FRAME_SIZE_MAX - 8;
    size_t offset = request.write ? 0 : request.value * chunk;
    if ( n > sizeof(data) || offset >= n - 2 ) return 0;
    size_t remaining = n - 2 - offset;
    data[offset] = id;
    data[offset + 1] = ( remaining - 1 ) / chunk;
    return HXCRSFBuildResponse( frame, CRSF_FRAMETYPE_PARAMETER_ENTRY, request.origin,
                                data + offset, 2 + ( remaining > chunk ? chunk : remaining ) );
}
