//Run from examples/tx_external_module after installing the project's ArduinoJson dependency:
//g++ -std=c++11 -Iinclude -I../../lib/hx_crsf -I.pio/libdeps/esp32doit-devkit-v1/ArduinoJson/src test/lua_menu_test.cpp src/luaMenu.cpp ../../lib/hx_crsf/hx_crsf_protocol.cpp -o lua_test
#include "luaMenu.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void testRequests()
{
    HXCRSFParser parser;
    HXCRSFRequest req;
    uint8_t bytes[] = { 0xC8, 6, 0x2C, 0xEE, 0xEA, 2, 1, 0 };
    for ( int i = 0; i < 5; i++ )
    {
        if ( i == 1 ) { bytes[2] = 0x2D; bytes[4] = 0xEF; }
        if ( i == 2 ) bytes[3] = 0xEC;
        if ( i == 3 ) { bytes[3] = 0xEE; bytes[4] = 0xEC; }
        if ( i == 4 ) { bytes[4] = 0xEA; bytes[2] = 0x29; }
        bytes[7] = HXCRSFCrc8( bytes + 2, 5 );
        bool valid = false;
        for ( auto byte : bytes ) valid = parser.push( byte );
        assert( valid && parser.getRequest( req ) == ( i < 2 ) );
        if ( i < 2 ) assert( req.id == 2 && req.origin == bytes[4] && req.value == 1 && req.write == ( i == 1 ) );
    }
    uint8_t b[64];
    int n = HXCRSFBuildDeviceInfo( b, "HX", 0x010200, 10, true );
    assert( HXCRSFIsFrameValid( b, n ) && !memcmp( b + 8, "ELRS", 4 ) && b[17] == 4 && b[n-3] == 10 );
}

int main()
{
    testRequests();
    StaticJsonDocument<2048> doc;
    doc["transmitter_mode"] = "ELRS";
    doc["elrs_phrase"] = "private";
    doc["elrs_model_id"] = 12;
    LuaMenu menu;
    menu.begin( doc, 7 );
    assert( menu.count() == 9 && !menu.edited() );
    for ( uint8_t id = 0; id <= menu.count(); id++ )
    {
        uint8_t b[64], field[192] = {};
        int length = 0, remaining = -1;
        HXCRSFRequest req = { 0xEA, id, 0, false };
        do
        {
            int n = menu.entry( req, b );
            assert( HXCRSFIsFrameValid( b, n ) && b[2] == 0x2B && b[3] == 0xEA && b[4] == 0xEE && b[5] == id );
            assert( remaining < 0 || remaining == b[6] + 1 );
            remaining = b[6];
            memcpy( field + length, b + 7, n - 8 );
            length += n - 8;
            req.value++;
        } while ( remaining );
        assert( !menu.entry( req, b ) );
        if ( id == 0 ) assert( field[1] == 11 && field[7] == 1 && field[14] == 8 && field[15] == 0xFF );
        if ( id == 8 ) assert( field[1] == 11 && !strcmp( (char*)field + 2, "WiFi Connectivity" ) &&
                                field[length - 2] == 9 && field[length - 1] == 0xFF );
        if ( id == 9 ) assert( field[0] == 8 && field[1] == 13 && !strcmp( (char*)field + 2, "Enable WiFi" ) );
        if ( id == 1 ) assert( field[1] == 12 && !strcmp( (char*)field + 2, "Active Prof." ) &&
                               !strcmp( (char*)field + 15, "8" ) );
        if ( id == 2 ) assert( !strcmp( (char*)field + 2, "Packet Rate" ) );
        if ( id == 2 ) assert( !strcmp( (char*)field + 14, "50Hz;100Hz Full;150Hz;250Hz;333Hz Full;500Hz" ) );
        if ( id == 5 ) assert( !strcmp( (char*)field + 14, "Wide;Hybrid" ) );
        if ( id == 3 ) assert( !strcmp( (char*)field + 14, "Std;Off;1:2;1:4;1:8;1:16;1:32;1:64;1:128" ) );
    }

    auto write = [&]( uint8_t id, uint8_t value, uint32_t t, bool low ) {
        return menu.handle( { 0xEF, id, value, true }, t, low );
    };
    assert( !write( 1, 7, 0, true ) && !menu.edited() ); //Active Prof. is read-only
    assert( !write( 8, 1, 0, true ) && !write( 9, 4, 1, true ) ); //folder is read-only
    write( 9, 1, 2, false );
    assert( !write( 9, 4, 3, true ) );
    write( 9, 1, 4, true );
    assert( !write( 9, 4, 5, false ) );
    write( 9, 1, 6, true );
    write( 9, 5, 7, true );
    assert( !write( 9, 4, 8, true ) );
    write( 9, 1, 9, true );
    assert( !write( 9, 4, 16000, true ) );
    write( 9, 1, 17000, true );
    assert( !menu.handle( { 0xEA, 9, 4, true }, 17002, true ) );
    assert( write( 9, 4, 17003, true ) && !write( 9, 4, 17004, true ) );
    write( 2, 6, 0, true );
    write( 5, 2, 0, true );
    write( 7, 101, 0, true );
    assert( !menu.edited() && !menu.needsSave( 100000, true ) );
    write( 2, 5, 0, true );
    write( 3, 3, 0, true );
    write( 4, 5, 0, true );
    write( 5, 1, 0, true );
    write( 6, 255, 0, true );
    write( 7, 216, 1000, true );
    assert( menu.edited() && !doc.containsKey( "elrs_rate" ) );
    //3 seconds after the last change, only while disarmed
    assert( !menu.needsSave( 3999, true ) && !menu.needsSave( 9000, false ) && menu.needsSave( 4000, true ) );
    menu.onSaved( false );
    assert( menu.failed() && menu.edited() && !menu.needsSave( 9000, true ) );
    write( 7, 216, 10000, true );
    assert( !menu.failed() && menu.needsSave( 13000, true ) );
    menu.update( doc );
    assert( doc["elrs_rate"] == 500 && doc["elrs_telemetry"] == 4 && doc["elrs_power"] == 130 );
    assert( doc["elrs_frequency_trim"] == -40 && doc["elrs_switch_mode"] == "HYBRID" );
    assert( !doc.containsKey( "elrs_model_id" ) && doc["elrs_phrase"] == "private" );
    menu.onSaved( true );
    assert( !menu.edited() && !menu.needsSave( 100000, true ) );
    menu.begin( doc, 7 );
    write( 3, 1, 0, true );
    menu.update( doc );
    assert( doc["elrs_telemetry"] == "OFF" );
    write( 3, 0, 0, true );
    menu.update( doc );
    assert( doc["elrs_telemetry"] == "STD" );

    //Full packet rates have other switch modes
    menu.onSaved( true );
    write( 2, 4, 0, true );
    menu.update( doc );
    assert( doc["elrs_rate"] == 333 && doc["elrs_switch_mode"] == "16CH" );
    {
        uint8_t b[64];
        int n = menu.entry( { 0xEA, 5, 0, false }, b );
        assert( HXCRSFIsFrameValid( b, n ) && !strcmp( (char*)b + 7 + 14, "8ch;16ch Rate/2;12ch Mixed" ) );
    }
    write( 5, 3, 0, true );
    write( 5, 2, 0, true );
    menu.update( doc );
    assert( doc["elrs_switch_mode"] == "12CH" );
    menu.onSaved( true );
    menu.begin( doc, 7 );
    assert( !menu.edited() );
    write( 2, 1, 0, true );
    menu.update( doc );
    assert( doc["elrs_rate"] == 100 && doc["elrs_switch_mode"] == "12CH" );
    write( 2, 3, 0, true ); //there is no such mode at 250Hz
    menu.update( doc );
    assert( doc["elrs_rate"] == 250 && doc["elrs_switch_mode"] == "WIDE" );
    menu.onSaved( true );
    doc["elrs_switch_mode"] = "12CH";
    menu.begin( doc, 7 );
    write( 5, 1, 0, true );
    menu.update( doc );
    assert( doc["elrs_switch_mode"] == "HYBRID" );

    doc["transmitter_mode"] = "ESPNOW";
    menu.begin( doc, 0 );
    assert( menu.count() == 1 );
    for ( uint8_t id = 1; id <= 10; id++ )
    {
        assert( !write( id, 1, 0, true ) && !write( id, 4, 1, true ) );
    }
    assert( !menu.edited() );
    puts( "Lua menu checks passed" );
    return 0;
}
