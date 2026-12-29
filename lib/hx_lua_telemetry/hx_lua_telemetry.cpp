#include "hx_lua_telemetry.h"

#include "hx_crsf_protocol.h"

#include <string.h>

//=====================================================================
//=====================================================================
static uint16_t limit16( uint32_t value )
{
    return value > 0xFFFF ? 0xFFFF : value;
}

static uint32_t pack8( uint8_t a, uint8_t b, uint8_t c, uint8_t d )
{
    return ( (uint32_t)a << 24 ) | ( (uint32_t)b << 16 ) | ( (uint32_t)c << 8 ) | d;
}

static uint32_t pack16( uint16_t a, uint16_t b )
{
    return ( (uint32_t)a << 16 ) | b;
}

//=====================================================================
//=====================================================================
uint16_t HXLuaGetRate( uint32_t count, uint32_t periodMs )
{
    if ( periodMs == 0 ) return 0;
    const uint64_t rate = ( (uint64_t)count * 1000 + periodMs / 2 ) / periodMs;
    return rate > 0xFFFF ? 0xFFFF : rate;
}

//=====================================================================
//=====================================================================
void HXLuaTelemetryPack( const HXLuaTelemetry& t, uint32_t* words )
{
    uint8_t flags = ( t.mavlinkVersion & 3 ) << HXLUA_FLAG_MAVLINK_SHIFT;
    if ( t.connected ) flags |= HXLUA_FLAG_CONNECTED;
    if ( t.conversion ) flags |= HXLUA_FLAG_CONVERSION;

    words[0] = pack8( HXLUA_VERSION, t.mode, t.profile, flags );
    words[1] = pack8( t.up.quality, t.up.rssi, t.up.noise, (uint8_t)t.up.snr );
    words[2] = pack8( t.down.quality, t.down.rssi, t.down.noise, (uint8_t)t.down.snr );
    words[3] = pack16( t.up.rate, t.up.lostRate );
    words[4] = pack16( t.down.rate, t.down.lostRate );
    words[5] = t.up.total;
    words[6] = t.up.lost;
    words[7] = t.down.total;
    words[8] = t.down.lost;
    words[9] = pack16( t.resent, t.crcErrors );
    words[10] = pack16( t.up.speed, t.down.speed );
    words[11] = t.mavlinkReceived;
    words[12] = t.mavlinkConverted;
    words[13] = pack16( t.mavlinkRate, t.mavlinkCrcErrors );
}

//=====================================================================
//=====================================================================
uint8_t HXLuaTelemetryBuildCRSF( const uint32_t* words, uint8_t* buffer )
{
    uint8_t data[HXLUA_WORDS_COUNT * 4];
    static_assert( sizeof( data ) <= CRSF_FRAME_SIZE_MAX - 6, "does not fit in CRSF frame" );

    uint8_t* p = data;
    for ( int i = 0; i < HXLUA_WORDS_COUNT; i++ )
    {
        for ( int shift = 24; shift >= 0; shift -= 8 ) *p++ = words[i] >> shift;
    }
    return HXCRSFBuildResponse( buffer, HXLUA_CRSF_TYPE, CRSF_ADDRESS_RADIO, data, sizeof( data ) );
}

//=====================================================================
//=====================================================================
HXLuaLinkCounters::HXLuaLinkCounters()
{
    this->reset();
}

//=====================================================================
//=====================================================================
void HXLuaLinkCounters::reset()
{
    this->started = false;
    memset( &this->last, 0, sizeof( this->last ) );
    this->lastTime = 0;
    this->sent = this->acknowledged = this->received = this->lost = this->resent = this->crcErrors = 0;
    this->upRate = this->upLostRate = this->downRate = this->downLostRate = 0;
}

//=====================================================================
//=====================================================================
void HXLuaLinkCounters::update( const Sample& sample, bool connected, uint32_t timeMs )
{
    if ( this->started )
    {
        //difference is correct after overflow too
        const uint16_t sentCount = sample.sent - this->last.sent;
        const uint16_t acknowledgedCount = sample.acknowledged - this->last.acknowledged;
        const uint16_t receivedCount = sample.received - this->last.received;
        const uint16_t lostCount = sample.lost - this->last.lost;
        const uint32_t period = timeMs - this->lastTime;

        this->sent += sentCount;
        this->acknowledged += acknowledgedCount;
        this->received += receivedCount;
        this->lost += lostCount;
        this->resent += (uint16_t)( sample.resent - this->last.resent );
        this->crcErrors += (uint16_t)( sample.crcErrors - this->last.crcErrors );

        //acknowledge of the last packet can come in the next period
        this->upRate = HXLuaGetRate( acknowledgedCount, period );
        this->upLostRate = HXLuaGetRate( sentCount > acknowledgedCount ? sentCount - acknowledgedCount : 0, period );
        this->downRate = HXLuaGetRate( receivedCount, period );
        this->downLostRate = HXLuaGetRate( lostCount, period );
    }
    else if ( connected )
    {
        this->started = true;
    }

    this->last = sample;
    this->lastTime = timeMs;
}

//=====================================================================
//=====================================================================
void HXLuaLinkCounters::fill( HXLuaTelemetry* t ) const
{
    t->up.rate = this->upRate;
    t->up.lostRate = this->upLostRate;
    t->up.total = this->sent;
    t->up.lost = this->sent > this->acknowledged ? this->sent - this->acknowledged : 0;
    t->down.rate = this->downRate;
    t->down.lostRate = this->downLostRate;
    t->down.total = this->received + this->lost;
    t->down.lost = this->lost;
    t->resent = limit16( this->resent );
    t->crcErrors = limit16( this->crcErrors );
}
