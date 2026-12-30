//Test of CRSF frames on PC. This folder is not compiled by PlatformIO.
//g++ -Wall -Wextra -fsanitize=address,undefined -o crsf_test hx_crsf_protocol_test.cpp ../hx_crsf_protocol.cpp && ./crsf_test

#include "../hx_crsf_protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <initializer_list>

static int failed = 0;
static int passed = 0;

#define CHECK( condition ) \
    { if ( condition ) passed++; else { failed++; printf( "FAILED line %d: %s\n", __LINE__, #condition ); } }

//=====================================================================
//=====================================================================
//Frame with channels, as EdgeTX makes it: 16 x 11 bits, then a status byte ( older versions do not send it )
static int buildChannels( uint8_t* p, const uint16_t* channels, bool withStatus )
{
    memset( p, 0, 28 );
    int size = withStatus ? 25 : 24;
    p[0] = CRSF_ADDRESS_MODULE;
    p[1] = size;
    p[2] = CRSF_FRAMETYPE_CHANNELS;
    for ( int bit = 0; bit < 16 * 11; bit++ )
    {
        if ( channels[bit / 11] >> ( bit % 11 ) & 1 ) p[3 + bit / 8] |= 1 << ( bit % 8 );
    }
    if ( withStatus ) p[25] = 2;
    p[size + 1] = HXCRSFCrc8( p + 2, size - 1 );
    return size + 2;
}

//=====================================================================
//=====================================================================
static int feed( HXCRSFParser& parser, const uint8_t* data, int size )
{
    int count = 0;
    for ( int i = 0; i < size; i++ ) if ( parser.push( data[i] ) ) count++;
    return count;
}

//=====================================================================
//=====================================================================
static void testCrc()
{
    CHECK( HXCRSFCrc8( (const uint8_t*)"123456789", 9 ) == 0xBC );    //CRC-8/DVB-S2
}

//=====================================================================
//=====================================================================
static void testChannels()
{
    for ( int k = 0; k < 2000; k++ )
    {
        uint16_t in[16], out[16];
        for ( int i = 0; i < 16; i++ ) in[i] = k == 0 ? 0 : k == 1 ? 2047 : rand() & 2047;

        uint8_t frame[64];
        int size = buildChannels( frame, in, k & 1 );

        HXCRSFParser parser;
        CHECK( feed( parser, frame, size ) == 1 );
        CHECK( parser.getChannels( out ) && memcmp( in, out, sizeof( in ) ) == 0 );
        CHECK( !parser.isPing() );

        //the same payload, without status byte: telemetry viewer does not accept other sizes
        uint8_t built[64];
        CHECK( HXCRSFBuildChannels( built, in ) == 26 );
        buildChannels( frame, in, false );
        CHECK( built[0] == CRSF_ADDRESS_RADIO && memcmp( built + 1, frame + 1, 25 ) == 0 );
    }
}

//=====================================================================
//=====================================================================
static void testDamaged()
{
    uint16_t in[16], out[16];
    for ( int i = 0; i < 16; i++ ) in[i] = 173 + i * 100;
    uint8_t frame[64];
    int size = buildChannels( frame, in, true );

    //frame with one wrong bit is not accepted, wherever it is; correct frames after it are
    for ( int bit = 0; bit < size * 8; bit++ )
    {
        uint8_t bad[64];
        memcpy( bad, frame, size );
        bad[bit / 8] ^= 1 << ( bit % 8 );
        HXCRSFParser parser;
        int count = feed( parser, bad, size );
        CHECK( count == 0 );
        for ( int i = 0; i < 4; i++ ) count += feed( parser, frame, size );
        CHECK( count >= 2 );
        CHECK( parser.getChannels( out ) && memcmp( in, out, sizeof( in ) ) == 0 );
    }

    //start in the middle of a frame
    for ( int from = 1; from < size; from++ )
    {
        HXCRSFParser parser;
        feed( parser, frame + from, size - from );
        parser.reset();
        CHECK( feed( parser, frame, size ) == 1 );
    }

    //noise: does not crash, almost nothing is accepted
    HXCRSFParser parser;
    int count = 0;
    for ( int i = 0; i < 3000000; i++ ) if ( parser.push( rand() & 0xff ) ) count++;
    printf( "accepted from 3000000 random bytes: %d frames\n", count );
    CHECK( count < 300 );
}

//=====================================================================
//=====================================================================
static void testPing()
{
    uint8_t ping[] = { 0xC8, 4, 0x28, 0x00, 0xEA, 0 };
    ping[5] = HXCRSFCrc8( ping + 2, 3 );
    HXCRSFParser parser;
    CHECK( feed( parser, ping, sizeof( ping ) ) == 1 );
    CHECK( parser.isPing() );
    uint16_t out[16];
    CHECK( !parser.getChannels( out ) );
}

//=====================================================================
//=====================================================================
static bool frameOk( const uint8_t* p, int size, uint8_t type )
{
    return size <= CRSF_FRAME_SIZE_MAX && p[0] == 0xEA && p[1] == size - 2 && p[2] == type && HXCRSFCrc8( p + 2, size - 3 ) == p[size - 1];
}

//=====================================================================
//=====================================================================
//Frames are read the way EdgeTX does it
static void testTelemetry()
{
    uint8_t b[64];

    HXCRSFLinkStatistics s = { -70, 99, 20, 20, -65, 98, -3, -80, 1, 27 };
    int size = HXCRSFBuildLinkStatistics( b, s );
    CHECK( frameOk( b, size, 0x14 ) && size == 14 );
    CHECK( (int8_t)b[3] == -70 && b[5] == 99 && (int8_t)b[6] == 20 && b[9] == 3 && (int8_t)b[10] == -65 && b[11] == 98 && (int8_t)b[12] == -3 );
    CHECK( (int8_t)b[4] == -80 && b[7] == 1 && b[8] == 27 );
    CHECK( HXCRSFIsFrameValid( b, size ) && !HXCRSFIsFrameValid( b, size - 1 ) );
    b[5]++;
    CHECK( !HXCRSFIsFrameValid( b, size ) );

    size = HXCRSFBuildBattery( b, 126, 15 );
    CHECK( frameOk( b, size, 0x08 ) && size == 12 );
    CHECK( ( b[3] << 8 | b[4] ) == 126 && ( b[5] << 8 | b[6] ) == 15 );
    uint16_t voltage, current;
    int32_t altitude;
    CHECK( HXCRSFParseBattery( b, &voltage, &current ) && voltage == 126 && current == 15 );
    CHECK( !HXCRSFParseAltitude( b, &altitude ) );

    static const int32_t alt[] = { 0, 100, -5000, 123450, 227660, 227670, 300000, -100000, -200000 };
    for ( int32_t a : alt )
    {
        size = HXCRSFBuildAltitude( b, a );
        CHECK( frameOk( b, size, 0x09 ) && b[1] == 4 );
        int32_t v = b[3] << 8 | b[4];
        v = v & 0x8000 ? ( v & 0x7FFF ) * 100 : ( v - 10000 ) * 10;
        int32_t expected = a < -100000 ? -100000 : a;
        CHECK( abs( v - expected ) < 100 );
        CHECK( HXCRSFParseAltitude( b, &altitude ) && altitude == v );
        CHECK( !HXCRSFParseBattery( b, &voltage, &current ) );
    }

    //GPS, altitude 123m
    uint8_t gps[] = { 0xEA, 17, 0x02, 1, 2, 3, 4, 5, 6, 7, 8, 0, 1, 0, 2, 1123 >> 8, 1123 & 0xff, 9, 0 };
    CHECK( HXCRSFParseAltitude( gps, &altitude ) && altitude == 12300 );

    for ( const char* text : { "Profile 1", "Profile 10", "much longer than possible" } )
    {
        size = HXCRSFBuildFlightMode( b, text );
        CHECK( frameOk( b, size, 0x21 ) );
        int end = b[1] < 16 ? b[1] : 16;
        b[end] = 0;    //EdgeTX does it
        CHECK( strncmp( (char*)b + 3, text, 13 ) == 0 );
    }

    for ( const char* name : { "HX", "HX ESPNOW RC", "much longer than possible" } )
    {
        size = HXCRSFBuildDeviceInfo( b, name, 0x01020304 );
        CHECK( frameOk( b, size, 0x29 ) );
        CHECK( b[3] == 0xEA && b[4] == 0xEE );
        int nameSize = b[1] - 18;
        char shown[16]; strncpy( shown, (char*)b + 5, 16 ); shown[15] = 0;
        CHECK( strncmp( shown, name, 15 ) == 0 );
        CHECK( nameSize == (int)strlen( shown ) + 1 );
        CHECK( strncmp( (char*)b + 5 + nameSize, "ELRS", 4 ) != 0 );
        CHECK( b[13 + nameSize] == 1 && b[14 + nameSize] == 2 && b[15 + nameSize] == 3 && b[16 + nameSize] == 4 );
        CHECK( b[17 + nameSize] == 0 );    //number of parameters
    }
}

//=====================================================================
//=====================================================================
int main()
{
    testCrc();
    testChannels();
    testDamaged();
    testPing();
    testTelemetry();
    printf( "%d checks passed, %d failed\n", passed, failed );
    return failed != 0;
}
