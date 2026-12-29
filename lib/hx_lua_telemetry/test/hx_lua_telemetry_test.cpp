//Test of messages for Lua script on PC. This folder is not compiled by PlatformIO.
//g++ -Wall -Wextra -fsanitize=address,undefined -I../../hx_crsf -o lua_test hx_lua_telemetry_test.cpp ../hx_lua_telemetry.cpp ../../hx_crsf/hx_crsf_protocol.cpp && ./lua_test

#include "../hx_lua_telemetry.h"
#include "hx_crsf_protocol.h"

#include <stdio.h>
#include <string.h>

static int failed = 0;
static int passed = 0;

#define CHECK_EQUAL( a, b ) \
    { long long va = (long long)( a ), vb = (long long)( b ); if ( va == vb ) passed++; else { failed++; printf( "FAILED line %d: %s is %lld, expected %lld\n", __LINE__, #a, va, vb ); } }

//=====================================================================
//=====================================================================
static void testPack()
{
    HXLuaTelemetry t;
    memset( &t, 0, sizeof( t ) );
    t.mode = HXLUA_MODE_ESPNOW;
    t.profile = 2;
    t.connected = true;
    t.conversion = true;
    t.mavlinkVersion = 2;
    t.up = { 98, 67, 95, 28, 49, 1, 18250, 212, 120 };
    t.down = { 94, 71, 93, -5, 47, 3, 70000, 385, 5400 };
    t.resent = 41;
    t.crcErrors = 7;
    t.mavlinkReceived = 15230;
    t.mavlinkConverted = 9870;
    t.mavlinkRate = 42;
    t.mavlinkCrcErrors = 3;

    uint32_t w[HXLUA_WORDS_COUNT];
    HXLuaTelemetryPack( t, w );
    CHECK_EQUAL( w[0], 0x0101020B );
    CHECK_EQUAL( w[1], 0x62435F1C );
    CHECK_EQUAL( w[2], 0x5E475DFB );
    CHECK_EQUAL( w[3], ( 49 << 16 ) | 1 );
    CHECK_EQUAL( w[4], ( 47 << 16 ) | 3 );
    CHECK_EQUAL( w[5], 18250 );
    CHECK_EQUAL( w[6], 212 );
    CHECK_EQUAL( w[7], 70000 );
    CHECK_EQUAL( w[8], 385 );
    CHECK_EQUAL( w[9], ( 41 << 16 ) | 7 );
    CHECK_EQUAL( w[10], ( 120 << 16 ) | 5400 );
    CHECK_EQUAL( w[11], 15230 );
    CHECK_EQUAL( w[12], 9870 );
    CHECK_EQUAL( w[13], ( 42 << 16 ) | 3 );

    uint8_t f[CRSF_FRAME_SIZE_MAX];
    int size = HXLuaTelemetryBuildCRSF( w, f );
    CHECK_EQUAL( size, 62 );
    CHECK_EQUAL( HXCRSFIsFrameValid( f, size ), true );
    CHECK_EQUAL( f[2], HXLUA_CRSF_TYPE );
    CHECK_EQUAL( f[3], CRSF_ADDRESS_RADIO );
    CHECK_EQUAL( f[4], CRSF_ADDRESS_MODULE );
    for ( int i = 0; i < HXLUA_WORDS_COUNT; i++ )
    {
        const uint8_t* p = f + 5 + i * 4;
        CHECK_EQUAL( ( (uint32_t)p[0] << 24 ) | ( p[1] << 16 ) | ( p[2] << 8 ) | p[3], w[i] );
    }
}

//=====================================================================
//=====================================================================
static void testRate()
{
    CHECK_EQUAL( HXLuaGetRate( 50, 1000 ), 50 );
    CHECK_EQUAL( HXLuaGetRate( 50, 1004 ), 50 );
    CHECK_EQUAL( HXLuaGetRate( 100, 2000 ), 50 );
    CHECK_EQUAL( HXLuaGetRate( 50, 0 ), 0 );
    CHECK_EQUAL( HXLuaGetRate( 100000, 1000 ), 65535 );
    CHECK_EQUAL( HXLuaGetRate( 0xFFFFFFFF, 1 ), 65535 );
}

//=====================================================================
//=====================================================================
static void testCounters()
{
    HXLuaLinkCounters c;
    HXLuaTelemetry t;
    memset( &t, 0, sizeof( t ) );
    uint32_t now = 1000;

    //receiver is not turned on
    HXLuaLinkCounters::Sample s = {};
    for ( int i = 0; i < 100; i++ )
    {
        s.sent += 50;
        c.update( s, false, now += 1000 );
    }
    c.fill( &t );
    CHECK_EQUAL( t.up.total, 0 );
    CHECK_EQUAL( t.up.lost, 0 );
    CHECK_EQUAL( t.up.lostRate, 0 );

    //one hour: 180000 packets, all 16-bit counters except errors overflow
    c.update( s, true, now += 1000 );
    for ( int i = 0; i < 3600; i++ )
    {
        s.sent += 50; s.acknowledged += 48;
        s.received += 45; s.lost += 5;
        s.resent += 1;
        c.update( s, true, now += 1000 );
    }
    s.crcErrors += 2;
    c.update( s, true, now += 1000 );
    c.fill( &t );
    CHECK_EQUAL( t.up.total, 180000 );
    CHECK_EQUAL( t.up.lost, 7200 );
    CHECK_EQUAL( t.down.total, 180000 );
    CHECK_EQUAL( t.down.lost, 18000 );
    CHECK_EQUAL( t.resent, 3600 );
    CHECK_EQUAL( t.crcErrors, 2 );
    CHECK_EQUAL( t.up.rate, 0 );

    //link is lost: packets are still counted
    s.sent += 50;
    c.update( s, false, now += 1000 );
    c.fill( &t );
    CHECK_EQUAL( t.up.total, 180050 );
    CHECK_EQUAL( t.up.lost, 7250 );
    CHECK_EQUAL( t.up.rate, 0 );
    CHECK_EQUAL( t.up.lostRate, 50 );

    s.sent += 50; s.acknowledged += 49; s.received += 47; s.lost += 3;
    c.update( s, true, now += 1000 );
    c.fill( &t );
    CHECK_EQUAL( t.up.rate, 49 );
    CHECK_EQUAL( t.up.lostRate, 1 );
    CHECK_EQUAL( t.down.rate, 47 );
    CHECK_EQUAL( t.down.lostRate, 3 );

    //acknowledge of the previous packet
    s.sent += 50; s.acknowledged += 51;
    c.update( s, true, now += 1000 );
    c.fill( &t );
    CHECK_EQUAL( t.up.lostRate, 0 );

    c.reset();
    c.fill( &t );
    CHECK_EQUAL( t.up.total, 0 );
}

//=====================================================================
//=====================================================================
int main()
{
    testPack();
    testRate();
    testCounters();
    printf( "%d checks passed, %d failed\n", passed, failed );
    return failed != 0;
}
