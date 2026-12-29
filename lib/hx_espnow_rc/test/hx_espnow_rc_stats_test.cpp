//Test of receiver statistics on PC. This folder is not compiled by PlatformIO.
//g++ -Wall -Wextra -fsanitize=address,undefined -Istubs -o stats_test hx_espnow_rc_stats_test.cpp ../HX_ESPNOW_RC_ReceiverStats.cpp && ./stats_test

#include "../HX_ESPNOW_RC_ReceiverStats.h"

#include <stdio.h>

#include <initializer_list>

static int failed = 0;
static int passed = 0;

#define CHECK( condition ) \
    { if ( condition ) passed++; else { failed++; printf( "FAILED line %d: %s\n", __LINE__, #condition ); } }

static unsigned long now = 5000;
unsigned long millis() { return now; }

static Stream logStream;
Stream* HXRCGetLogStream() { return &logStream; }

//=====================================================================
//=====================================================================
//Friend of the statistics, passes packets as the real class does
class HXRCMaster
{
public:
    HXRCReceiverStats stats;
    uint16_t sequenceId = 0;

    void receive( uint16_t packetId )
    {
        this->stats.onPacketReceived( packetId, ++this->sequenceId, 0, 0, 0 );
    }

    //50 packets per second, every "lostEach" is lost. 0 - nothing is lost.
    //Returns the next packet id
    uint16_t run( uint16_t packetId, int seconds, int lostEach )
    {
        for ( int i = 1; i <= seconds * 50; i++ )
        {
            now += 20;
            if ( lostEach == 0 || i % lostEach != 0 ) this->receive( packetId );
            packetId++;
            this->stats.getRSSI();
        }
        return packetId;
    }
};

//=====================================================================
//=====================================================================
static void testLost()
{
    HXRCMaster m;
    m.receive( 1 );
    m.receive( 2 );
    CHECK( m.stats.packetsLost == 0 );
    m.receive( 4 );
    CHECK( m.stats.packetsLost == 1 );
    m.receive( 10 );
    CHECK( m.stats.packetsLost == 6 );
    m.receive( 11 );
    CHECK( m.stats.packetsLost == 6 );
    CHECK( m.stats.packetsReceived == 5 );
}

//=====================================================================
//=====================================================================
//packetId is 16 bit and overflows after 22 minutes
static void testOverflow()
{
    HXRCMaster m;
    m.receive( 65534 );
    m.receive( 65535 );
    m.receive( 0 );
    m.receive( 1 );
    CHECK( m.stats.packetsLost == 0 );

    HXRCMaster m2;
    m2.receive( 65534 );
    m2.receive( 2 );        //65535, 0, 1
    CHECK( m2.stats.packetsLost == 3 );
}

//=====================================================================
//=====================================================================
//Packets sent before this device was turned on, or before the other device was restarted, are not lost
static void testRestart()
{
    for ( uint16_t first : { 0, 1, 2, 500, 40000, 65535 } )
    {
        HXRCMaster m;
        m.receive( first );
        CHECK( m.stats.packetsLost == 0 );
    }

    for ( uint16_t last : { 1, 5000, 32768, 40000, 60000 } )
    {
        HXRCMaster m;
        m.receive( last );
        m.receive( 1 );
        CHECK( m.stats.packetsLost == 0 );
        m.receive( 3 );
        CHECK( m.stats.packetsLost == 1 );
    }
}

//=====================================================================
//=====================================================================
static void testQuality()
{
    HXRCMaster m;
    uint16_t id = m.run( 1, 30, 0 );
    CHECK( m.stats.getRSSI() >= 98 );
    id = m.run( id, 30, 10 );
    CHECK( m.stats.getRSSI() >= 87 && m.stats.getRSSI() <= 91 );
    id = m.run( id, 30, 2 );
    CHECK( m.stats.getRSSI() >= 47 && m.stats.getRSSI() <= 51 );
    m.run( id, 30, 1 );
    CHECK( m.stats.getRSSI() == 0 );
}

//=====================================================================
//=====================================================================
int main()
{
    testLost();
    testOverflow();
    testRestart();
    testQuality();
    printf( "%d checks passed, %d failed\n", passed, failed );
    return failed != 0;
}
