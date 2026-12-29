//Test of MAVLink translation on PC. This folder is not compiled by PlatformIO.
//Packets are made by the official MAVLink library.
//g++ -Wall -Wextra -Wno-address-of-packed-member -fsanitize=address,undefined -I../../hx_crsf -isystem ../../c_library_v2 -o mavlink_test hx_mavlink_telemetry_test.cpp ../hx_mavlink_telemetry.cpp ../../hx_crsf/hx_crsf_protocol.cpp && ./mavlink_test

#include "../hx_mavlink_telemetry.h"
#include "hx_crsf_protocol.h"

#include <common/mavlink.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failed = 0;
static int passed = 0;

#define CHECK( condition ) \
    { if ( condition ) passed++; else { failed++; printf( "FAILED line %d: %s\n", __LINE__, #condition ); } }

#define CHECK_EQUAL( a, b ) \
    { long long va = (long long)( a ), vb = (long long)( b ); if ( va == vb ) passed++; else { failed++; printf( "FAILED line %d: %s is %lld, expected %lld\n", __LINE__, #a, va, vb ); } }

static uint32_t now = 1000;

//=====================================================================
//=====================================================================
static void setVersion( int version )
{
    if ( version == 1 ) mavlink_get_channel_status( 0 )->flags |= MAVLINK_STATUS_FLAG_OUT_MAVLINK1;
    else mavlink_get_channel_status( 0 )->flags &= ~MAVLINK_STATUS_FLAG_OUT_MAVLINK1;
}

static void push( HXMavlinkTelemetry& t, const mavlink_message_t& m )
{
    uint8_t b[MAVLINK_MAX_PACKET_LEN];
    int size = mavlink_msg_to_send_buffer( b, &m );
    for ( int i = 0; i < size; i++ ) t.push( b[i], now );
}

static void heartbeat( HXMavlinkTelemetry& t, int type, int autopilot, int baseMode, int customMode, int state, int component = 1 )
{
    mavlink_message_t m;
    mavlink_msg_heartbeat_pack( 1, component, &m, type, autopilot, baseMode, customMode, state );
    push( t, m );
}

static void gps( HXMavlinkTelemetry& t, int fix, int sats, int32_t lat, int32_t lon, int eph = 120, int component = 1 )
{
    mavlink_message_t m;
    mavlink_msg_gps_raw_int_pack( 1, component, &m, 0, fix, lat, lon, 250000, eph, 65535, 1500, 9012, sats, 0, 0, 0, 0, 0 );
    push( t, m );
}

static void attitude( HXMavlinkTelemetry& t, float roll, float pitch, float yaw )
{
    mavlink_message_t m;
    mavlink_msg_attitude_pack( 1, 1, &m, 0, roll, pitch, yaw, 0, 0, 0 );
    push( t, m );
}

static void origin( HXMavlinkTelemetry& t, int32_t lat, int32_t lon )
{
    mavlink_message_t m;
    mavlink_msg_gps_global_origin_pack( 1, 1, &m, lat, lon, 0, 0 );
    push( t, m );
}

static void statusText( HXMavlinkTelemetry& t, const char* s )
{
    char text[50] = {};
    strncpy( text, s, 49 );
    mavlink_message_t m;
    mavlink_msg_statustext_pack( 1, 1, &m, 5, text );
    push( t, m );
}

static int get16( const uint8_t* p ) { return ( p[0] << 8 ) | p[1]; }
static int32_t get32( const uint8_t* p ) { return ( (uint32_t)get16( p ) << 16 ) | get16( p + 2 ); }

#define ARMED 128

//=====================================================================
//=====================================================================
static void testSensors( int version )
{
    setVersion( version );
    HXMavlinkTelemetry t;
    uint8_t f[CRSF_FRAME_SIZE_MAX];
    mavlink_message_t m;

    //nothing before heartbeat
    attitude( t, 1, 1, 1 );
    CHECK_EQUAL( t.takeUpdated(), 0 );

    heartbeat( t, 2, 0, ARMED, 0, 4 );
    CHECK_EQUAL( t.takeUpdated(), MAVTELEM_STATUS );
    CHECK_EQUAL( t.takeUpdated(), 0 );

    mavlink_msg_sys_status_pack( 1, 1, &m, 0, 0, 0, 0, 15870, 1234, 76, 0, 0, 0, 0, 0, 0 );
    push( t, m );
    uint16_t cells[10] = { 3967, 3967, 3967, 3967, 65535, 65535, 65535, 65535, 65535, 65535 };
    mavlink_msg_battery_status_pack( 1, 1, &m, 0, 0, 0, 32767, cells, 1234, 70000, -1, 76, 0, 0 );
    push( t, m );
    CHECK_EQUAL( t.takeUpdated(), MAVTELEM_BATTERY );
    CHECK( t.hasVoltage() && t.hasCurrent() && t.hasRemaining() && t.hasCellVoltage() );
    CHECK_EQUAL( t.getSportVoltage(), 1587 );
    CHECK_EQUAL( t.getSportCurrent(), 123 );
    CHECK_EQUAL( t.getSportFuel(), 76 );
    CHECK_EQUAL( t.getSportCellVoltage(), 396 );
    int size = t.buildCRSF( MAVTELEM_BATTERY, f );
    CHECK( HXCRSFIsFrameValid( f, size ) );
    CHECK_EQUAL( f[1], 10 );    //EdgeTX considers longer frame another sensor
    CHECK_EQUAL( get16( f + 3 ), 159 );
    CHECK_EQUAL( get16( f + 5 ), 123 );
    CHECK_EQUAL( ( f[7] << 16 ) | get16( f + 8 ), 70000 );
    CHECK_EQUAL( f[10], 76 );

    //INAV without cell count sends voltage of the whole battery
    cells[0] = 15870; cells[1] = cells[2] = cells[3] = 65535;
    mavlink_msg_battery_status_pack( 1, 1, &m, 0, 0, 0, 32767, cells, -1, -1, -1, -1, 0, 0 );
    push( t, m );
    CHECK( !t.hasCellVoltage() );

    //no sensors
    mavlink_msg_sys_status_pack( 1, 1, &m, 0, 0, 0, 0, 0, -1, 100, 0, 0, 0, 0, 0, 0 );
    push( t, m );
    CHECK( !t.hasVoltage() && !t.hasCurrent() && !t.hasRemaining() );
    CHECK_EQUAL( t.buildCRSF( MAVTELEM_BATTERY, f ), 0 );
    t.takeUpdated();

    //relative altitude
    mavlink_msg_global_position_int_pack( 1, 1, &m, 0, 0, 0, 250000, -12340, 0, 0, 0, 0 );
    push( t, m );
    CHECK_EQUAL( t.takeUpdated(), MAVTELEM_ALTITUDE );
    CHECK_EQUAL( t.getSportAltitude(), -1234 );
    size = t.buildCRSF( MAVTELEM_ALTITUDE, f );
    int32_t altitude;
    CHECK( HXCRSFIsFrameValid( f, size ) && HXCRSFParseAltitude( f, &altitude ) && altitude == -1230 );

    //altitude of VFR_HUD can be above sea level
    mavlink_msg_vfr_hud_pack( 1, 1, &m, 0, 10, 90, 50, 250, -1.5f );
    now += 10000;
    push( t, m );
    CHECK_EQUAL( t.takeUpdated(), MAVTELEM_VARIO );
    CHECK_EQUAL( t.getSportAltitude(), -1234 );
    CHECK_EQUAL( t.getSportVario(), -150 );
    size = t.buildCRSF( MAVTELEM_VARIO, f );
    CHECK( HXCRSFIsFrameValid( f, size ) && size == 6 && (int16_t)get16( f + 3 ) == -150 );

    mavlink_msg_vfr_hud_pack( 1, 1, &m, 20, 10, 90, 50, 250, 0 );
    push( t, m );
    CHECK_EQUAL( t.takeUpdated(), MAVTELEM_VARIO | MAVTELEM_AIRSPEED );
    CHECK_EQUAL( t.getSportAirspeed(), 388 );    //38.8 knots
    size = t.buildCRSF( MAVTELEM_AIRSPEED, f );
    CHECK( HXCRSFIsFrameValid( f, size ) && get16( f + 3 ) == 720 );

    //GPS
    gps( t, 3, 12, 504501234, -305234567 );
    CHECK_EQUAL( t.takeUpdated(), MAVTELEM_GPS );
    CHECK_EQUAL( t.getSportLatitude(), 504501234LL * 3 / 50 );
    CHECK_EQUAL( t.getSportLongitude(), 0xC0000000LL | ( 305234567LL * 3 / 50 ) );
    CHECK_EQUAL( t.getSportGPSAltitude(), 25000 );
    CHECK_EQUAL( t.getSportGPSSpeed(), 29160 );  //29.16 knots
    CHECK_EQUAL( t.getSportCourse(), 901 );
    CHECK_EQUAL( t.getSportGPSState(), 12 + 800 + 1000 );
    size = t.buildCRSF( MAVTELEM_GPS, f );
    CHECK( HXCRSFIsFrameValid( f, size ) && size == 19 );
    CHECK_EQUAL( get32( f + 3 ), 504501234 );
    CHECK_EQUAL( get32( f + 7 ), -305234567 );
    CHECK_EQUAL( get16( f + 11 ), 540 );         //54 km/h
    CHECK_EQUAL( get16( f + 13 ), 9012 );
    CHECK_EQUAL( get16( f + 15 ), 1000 - 12 );   //above home
    CHECK_EQUAL( f[17], 12 );

    //home, 300m and 400m away
    origin( t, 504501234 - 26949, -305234567 + 56434 );
    CHECK_EQUAL( t.getSportGPSState(), 12 + 800 + 3000 );
    CHECK( abs( (int)t.getSportHomeDistance() - 500 ) <= 1 );

    //position is kept if the fix is lost
    gps( t, 1, 3, 0, 0 );
    CHECK_EQUAL( t.getSportLatitude(), 504501234LL * 3 / 50 );
    CHECK_EQUAL( t.getSportGPSState(), 3 + 800 + 2000 );
    CHECK( abs( (int)t.getSportHomeDistance() - 500 ) <= 1 );

    //accuracy: unknown, bad
    gps( t, 3, 12, 1, 1, 65535 );
    CHECK_EQUAL( t.getSportGPSState() / 100 % 10, 8 );
    gps( t, 3, 12, 1, 1, 2000 );
    CHECK_EQUAL( t.getSportGPSState() / 100 % 10, 4 );
    gps( t, 0, 0, 0, 0, 9999 );
    CHECK_EQUAL( t.getSportGPSState() / 100 % 10, 0 );
}

//=====================================================================
//=====================================================================
static void testAttitude()
{
    HXMavlinkTelemetry t;
    uint8_t f[CRSF_FRAME_SIZE_MAX];
    heartbeat( t, 2, 0, 0, 0, 3 );

    //nose is up 10 degrees, heading 270
    attitude( t, 0.349066f, 0.174533f, -1.570796f );
    CHECK_EQUAL( t.getSportPitch(), -100 );
    CHECK_EQUAL( t.getSportRoll(), 200 );
    CHECK_EQUAL( t.getSportHeading(), 27000 );
    int size = t.buildCRSF( MAVTELEM_ATTITUDE, f );
    CHECK( HXCRSFIsFrameValid( f, size ) && size == 10 );
    CHECK_EQUAL( (int16_t)get16( f + 3 ), -1745 );
    CHECK_EQUAL( (int16_t)get16( f + 5 ), 3491 );

    //the same as EdgeTX and the script do
    for ( int degree = 0; degree < 360; degree++ )
    {
        float yaw = degree * 3.14159265f / 180;
        if ( degree > 180 ) yaw -= 2 * 3.14159265f;
        attitude( t, 0, 0, yaw );
        CHECK_EQUAL( t.getSportHeading(), degree * 100 );
        t.buildCRSF( MAVTELEM_ATTITUDE, f );
        double value = ( (int16_t)get16( f + 7 ) / 10 ) / 1000.0;
        double heading = ( value < 0 ? value + 6.55 : value ) * 180 / 3.14159265;
        CHECK( fabs( heading - degree ) < 0.5 );
    }

    attitude( t, NAN, INFINITY, NAN );
    CHECK_EQUAL( t.getSportPitch(), 0 );
    CHECK_EQUAL( t.getSportHeading(), 0 );
}

//=====================================================================
//=====================================================================
static void checkMode( int line, int type, int autopilot, int customMode, uint32_t sport, const char* text, int state = 4 )
{
    HXMavlinkTelemetry t;
    heartbeat( t, type, autopilot, ARMED | 1, customMode, state );
    uint8_t f[CRSF_FRAME_SIZE_MAX];
    int size = t.buildCRSF( MAVTELEM_STATUS, f );
    bool ok = t.getSportMode() == sport && HXCRSFIsFrameValid( f, size ) && strcmp( (char*)f + 3, text ) == 0;
    if ( ok ) passed++;
    else { failed++; printf( "FAILED line %d: %u %s\n", line, (unsigned)t.getSportMode(), (char*)f + 3 ); }
}

#define MODE( ... ) checkMode( __LINE__, __VA_ARGS__ )

static void testModes()
{
    //INAV copter
    MODE( 2, 0, 1, 5, "ACRO" );
    MODE( 2, 0, 0, 15, "ANGL" );
    MODE( 2, 0, 2, 215, "AH" );
    MODE( 2, 0, 16, 615, "HOLD" );
    MODE( 2, 0, 4, 615, "HOLD" );
    MODE( 2, 0, 6, 1215, "RTH" );
    MODE( 2, 0, 3, 2215, "WP" );
    MODE( 2, 0, 22, 8015, "CRSH" );
    MODE( 2, 0, 6, 40005, "!FS!", 5 );

    //INAV plane
    MODE( 1, 0, 0, 45, "MANU" );
    MODE( 1, 0, 4, 5, "ACRO" );
    MODE( 1, 0, 5, 15, "ANGL" );
    MODE( 1, 0, 2, 25, "HOR" );
    MODE( 1, 0, 6, 215, "AH" );
    MODE( 1, 0, 7, 8215, "CRUZ" );
    MODE( 1, 0, 23, 8015, "CRSH" );
    MODE( 1, 0, 12, 615, "HOLD" );
    MODE( 1, 0, 11, 1215, "RTH" );
    MODE( 1, 0, 10, 2215, "WP" );
    MODE( 1, 0, 13, 15, "ANGL" );
    MODE( 10, 0, 11, 1215, "RTH" );     //rover uses numbers of a plane

    //ArduPilot
    MODE( 2, 3, 22, 615, "HOLD" );
    MODE( 1, 3, 23, 5, "ACRO" );
    MODE( 1, 3, 2, 15, "ANGL" );
    MODE( 10, 3, 4, 615, "HOLD" );
    MODE( 10, 3, 10, 2215, "WP" );

    //Betaflight
    MODE( 2, 22, 0, 5, "ACRO" );
    MODE( 2, 22, 1, 15, "ANGL" );
    MODE( 2, 22, 7, 40005, "!FS!" );
}

//=====================================================================
//=====================================================================
static void testArming()
{
    HXMavlinkTelemetry t;

    heartbeat( t, 1, 0, 1, 5, 2 );      //calibration
    CHECK_EQUAL( t.getSportMode(), 12 );
    CHECK( strcmp( t.getFlightModeText(), "!ERR" ) == 0 );

    heartbeat( t, 1, 0, 1, 11, 3 );
    CHECK_EQUAL( t.getSportMode(), 11 );
    CHECK( strcmp( t.getFlightModeText(), "OK" ) == 0 );

    gps( t, 1, 4, 0, 0 );
    CHECK_EQUAL( t.getSportMode(), 12 );
    CHECK( strcmp( t.getFlightModeText(), "WAIT" ) == 0 );

    gps( t, 3, 8, 500000000, 300000000 );
    CHECK( strcmp( t.getFlightModeText(), "OK" ) == 0 );

    statusText( t, "UNABLE TO ARM" );
    CHECK( strcmp( t.getFlightModeText(), "!ERR" ) == 0 );
    now += 4000;
    statusText( t, "THROTTLE IS NOT LOW" );
    CHECK_EQUAL( t.getSportMode(), 12 );
    now += 1001;
    statusText( t, "" );
    CHECK_EQUAL( t.getSportMode(), 11 );

    //ArduPilot
    mavlink_message_t m;
    const uint32_t prearm = 0x10000000;
    mavlink_msg_sys_status_pack( 1, 1, &m, prearm, prearm, 0, 0, 12000, 0, 50, 0, 0, 0, 0, 0, 0 );
    push( t, m );
    CHECK_EQUAL( t.getSportMode(), 12 );
    mavlink_msg_sys_status_pack( 1, 1, &m, prearm, prearm, prearm, 0, 12000, 0, 50, 0, 0, 0, 0, 0, 0 );
    push( t, m );
    CHECK_EQUAL( t.getSportMode(), 11 );

    //position on arming is home, if flight controller does not send it
    CHECK_EQUAL( t.getSportGPSState(), 8 + 800 + 1000 );
    heartbeat( t, 1, 0, 1 | ARMED, 5, 4 );
    CHECK_EQUAL( t.getSportGPSState(), 8 + 800 + 3000 );
    CHECK_EQUAL( t.getSportHomeDistance(), 0 );
    origin( t, 0, 0 );
    CHECK_EQUAL( t.getSportGPSState(), 8 + 800 + 3000 );
    gps( t, 3, 8, 500100000, 300000000 );
    CHECK_EQUAL( t.getSportHomeDistance(), 1113 );

    //another place of takeoff
    heartbeat( t, 1, 0, 1, 5, 3 );
    heartbeat( t, 1, 0, 1 | ARMED, 5, 4 );
    CHECK_EQUAL( t.getSportHomeDistance(), 0 );

    //flight controller sends it later
    origin( t, 500000000, 300000000 );
    CHECK_EQUAL( t.getSportHomeDistance(), 1113 );
    heartbeat( t, 1, 0, 1, 5, 3 );
    heartbeat( t, 1, 0, 1 | ARMED, 5, 4 );
    CHECK_EQUAL( t.getSportHomeDistance(), 1113 );

    //HOME_POSITION is more important than origin
    float q[4] = {};
    mavlink_msg_home_position_pack( 1, 1, &m, 500200000, 300000000, 0, 0, 0, 0, q, 0, 0, 0, 0 );
    push( t, m );
    origin( t, 1, 1 );
    CHECK_EQUAL( t.getSportHomeDistance(), 1113 );
}

//=====================================================================
//=====================================================================
static void testWithoutGPS()
{
    HXMavlinkTelemetry t;
    heartbeat( t, 2, 0, 0, 0, 3 );
    CHECK_EQUAL( t.takeUpdated(), MAVTELEM_STATUS );
    now += 3000;
    heartbeat( t, 2, 0, 0, 0, 3 );
    CHECK_EQUAL( t.takeUpdated(), MAVTELEM_STATUS | MAVTELEM_GPS );
    CHECK( !t.hasPosition() );
    CHECK_EQUAL( t.getSportGPSState() % 100, 0 );
    CHECK( strcmp( t.getFlightModeText(), "OK" ) == 0 );

    mavlink_message_t m;
    mavlink_msg_vfr_hud_pack( 1, 1, &m, 0, 0, 0, 0, 12.34f, 0 );
    push( t, m );
    CHECK_EQUAL( t.takeUpdated(), MAVTELEM_VARIO | MAVTELEM_ALTITUDE );
    CHECK_EQUAL( t.getSportAltitude(), 1234 );
}

//=====================================================================
//=====================================================================
static void testStream()
{
    HXMavlinkTelemetry t;

    //ground station and camera
    heartbeat( t, 6, 8, 0, 0, 4, 190 );
    heartbeat( t, 30, 8, ARMED, 0, 4, 100 );
    CHECK_EQUAL( t.takeUpdated(), 0 );
    heartbeat( t, 2, 0, 0, 0, 3 );
    CHECK_EQUAL( t.takeUpdated(), MAVTELEM_STATUS );
    gps( t, 3, 9, 1, 1, 100, 154 );     //another component
    CHECK_EQUAL( t.takeUpdated(), 0 );

    //every message is received after garbage, other messages, damaged and incomplete messages. Both versions in one stream.
    for ( int i = 0; i < 20000; i++ )
    {
        setVersion( 1 + ( rand() & 1 ) );
        mavlink_message_t m;
        uint8_t b[MAVLINK_MAX_PACKET_LEN];
        int kind = rand() % 4;
        if ( kind == 0 )
        {
            for ( int k = rand() % 40; k > 0; k-- ) t.push( rand() & 3 ? rand() : 0xFC + ( rand() & 3 ), now );
        }
        else
        {
            if ( kind == 1 ) mavlink_msg_param_value_pack( 1, 1, &m, "PARAMETER_NAME__", rand(), 9, 100, rand() );
            else mavlink_msg_attitude_pack( 1, 1, &m, rand(), 9, 9, 9, 9, 9, 9 );
            int size = mavlink_msg_to_send_buffer( b, &m );
            if ( kind == 2 ) b[10 + rand() % ( size - 12 )] ^= 1 << ( rand() & 7 );
            if ( kind == 3 ) size = 1 + rand() % ( size - 1 );
            for ( int k = 0; k < size; k++ ) t.push( b[k], now );
        }
        //the previous incomplete message can hold bytes: they are released by the next data
        t.takeUpdated();
        for ( int k = 0; k < 3; k++ ) attitude( t, 0, 0, 1 );
        CHECK( t.takeUpdated() & MAVTELEM_ATTITUDE );
        CHECK_EQUAL( t.getSportHeading(), 5730 );
    }
}

//=====================================================================
//=====================================================================
static void testCounters( int version )
{
    setVersion( version );
    HXMavlinkTelemetry t;
    mavlink_message_t m;
    CHECK_EQUAL( t.getVersion(), 0 );

    //text before the first message
    for ( const char* p = "INAV 7.1\r\n"; *p; p++ ) t.push( *p, now );
    CHECK_EQUAL( t.getConvertedCount() + t.getIgnoredCount() + t.getCrcErrorsCount(), 0 );

    heartbeat( t, 2, 0, 0, 0, 4 );
    CHECK_EQUAL( t.getVersion(), version );
    CHECK_EQUAL( t.getConvertedCount(), 1 );

    for ( int i = 0; i < 100; i++ )
    {
        attitude( t, 0, 0, 1 );
        for ( int k = 0; k < 2; k++ )
        {
            mavlink_msg_param_value_pack( 1, 1, &m, "PARAMETER_NAME__", i, 9, 100, i );
            push( t, m );
        }
    }
    attitude( t, 0, 0, 1 );
    CHECK_EQUAL( t.getConvertedCount(), 102 );
    CHECK_EQUAL( t.getIgnoredCount(), 200 );
    CHECK_EQUAL( t.getCrcErrorsCount(), 0 );

    //damaged messages
    uint8_t b[MAVLINK_MAX_PACKET_LEN];
    for ( int i = 0; i < 10; i++ )
    {
        mavlink_msg_attitude_pack( 1, 1, &m, 0, 0, 0, 1, 0, 0, 0 );
        int size = mavlink_msg_to_send_buffer( b, &m );
        b[size - 5] ^= 1;
        for ( int k = 0; k < size; k++ ) t.push( b[k], now );
        attitude( t, 0, 0, 1 );
    }
    CHECK_EQUAL( t.getConvertedCount(), 112 );
    CHECK_EQUAL( t.getIgnoredCount(), 200 );
    CHECK_EQUAL( t.getCrcErrorsCount(), 10 );

    t.reset();
    CHECK_EQUAL( t.getConvertedCount() + t.getIgnoredCount() + t.getCrcErrorsCount() + t.getVersion(), 0 );
}

//=====================================================================
//=====================================================================
//13 bytes of signature follow the message
static void testSignedCounters()
{
    setVersion( 2 );
    HXMavlinkTelemetry t;
    mavlink_signing_t signing = {};
    mavlink_signing_streams_t streams = {};
    signing.flags = MAVLINK_SIGNING_FLAG_SIGN_OUTGOING;
    mavlink_get_channel_status( 0 )->signing = &signing;
    mavlink_get_channel_status( 0 )->signing_streams = &streams;

    mavlink_message_t m;
    for ( int i = 0; i < 100; i++ )
    {
        heartbeat( t, 2, 0, 0, 0, 4 );
        mavlink_msg_param_value_pack( 1, 1, &m, "PARAMETER_NAME__", i, 9, 100, i );
        push( t, m );
    }
    heartbeat( t, 2, 0, 0, 0, 4 );
    mavlink_get_channel_status( 0 )->signing = NULL;
    mavlink_get_channel_status( 0 )->signing_streams = NULL;

    CHECK_EQUAL( t.getConvertedCount(), 101 );
    CHECK_EQUAL( t.getIgnoredCount(), 100 );
    CHECK_EQUAL( t.getCrcErrorsCount(), 0 );
}

//=====================================================================
//=====================================================================
int main()
{
    testSensors( 1 );
    testSensors( 2 );
    testAttitude();
    testModes();
    testArming();
    testWithoutGPS();
    testStream();
    testCounters( 1 );
    testCounters( 2 );
    testSignedCounters();
    printf( "%d checks passed, %d failed\n", passed, failed );
    return failed != 0;
}
