#include "hx_crsf_protocol.h"

#include <string.h>

#define CRSF_LENGTH_MIN   2                             //type + crc
#define CRSF_LENGTH_MAX   ( CRSF_FRAME_SIZE_MAX - 2 )

//=====================================================================
//=====================================================================
uint8_t HXCRSFCrc8( const uint8_t* data, size_t length )
{
    uint8_t crc = 0;
    while ( length-- )
    {
        crc ^= *data++;
        for ( int i = 0; i < 8; i++ )
        {
            crc = ( crc & 0x80 ) ? ( crc << 1 ) ^ 0xD5 : crc << 1;
        }
    }
    return crc;
}

//=====================================================================
//=====================================================================
HXCRSFParser::HXCRSFParser()
{
    memset( this->frame, 0, sizeof( this->frame ) );
    this->badBytes = 0;
    this->reset();
}

//=====================================================================
//=====================================================================
void HXCRSFParser::reset()
{
    this->length = 0;
}

//=====================================================================
//=====================================================================
void HXCRSFParser::skip( uint8_t count )
{
    this->length -= count;
    memmove( this->buffer, this->buffer + count, this->length );
}

//=====================================================================
//=====================================================================
bool HXCRSFParser::push( uint8_t value )
{
    //there is always a place: complete frame is removed from the buffer below
    this->buffer[this->length++] = value;

    while ( this->length > 0 )
    {
        if ( this->buffer[0] != CRSF_ADDRESS_MODULE && this->buffer[0] != CRSF_ADDRESS_FLIGHT_CONTROLLER )
        {
            this->skip( 1 );
            this->badBytes++;
            continue;
        }

        if ( this->length < 2 ) return false;

        uint8_t len = this->buffer[1];
        if ( len < CRSF_LENGTH_MIN || len > CRSF_LENGTH_MAX )
        {
            this->skip( 1 );
            this->badBytes++;
            continue;
        }

        if ( this->length < len + 2 ) return false;

        if ( HXCRSFCrc8( this->buffer + 2, len - 1 ) != this->buffer[len + 1] )
        {
            //it was not the beginning of a frame. The frame can begin somewhere in received bytes.
            this->skip( 1 );
            this->badBytes++;
            continue;
        }

        memcpy( this->frame, this->buffer, len + 2 );
        this->skip( len + 2 );
        return true;
    }

    return false;
}

//=====================================================================
//=====================================================================
bool HXCRSFParser::getChannels( uint16_t* channels ) const
{
    //type + 22 bytes of channels + optional status byte + crc
    if ( this->getType() != CRSF_FRAMETYPE_CHANNELS || this->frame[1] < 24 ) return false;

    const uint8_t* p = this->frame + 3;
    uint32_t bits = 0;
    int count = 0;
    for ( int i = 0; i < CRSF_CHANNELS_COUNT; i++ )
    {
        while ( count < 11 )
        {
            bits |= (uint32_t)( *p++ ) << count;
            count += 8;
        }
        channels[i] = bits & 0x7FF;
        bits >>= 11;
        count -= 11;
    }
    return true;
}

//=====================================================================
//=====================================================================
bool HXCRSFParser::isPing() const
{
    return this->getType() == CRSF_FRAMETYPE_DEVICE_PING && this->frame[1] >= 4 &&
        ( this->frame[3] == CRSF_ADDRESS_BROADCAST || this->frame[3] == CRSF_ADDRESS_MODULE );
}

//=====================================================================
//=====================================================================
bool HXCRSFParser::getRequest( HXCRSFRequest& request ) const
{
    if ( frame[1] != 6 || frame[3] != CRSF_ADDRESS_MODULE ||
         ( frame[4] != CRSF_ADDRESS_RADIO && frame[4] != CRSF_ADDRESS_LUA ) ) return false;
    bool write = getType() == CRSF_FRAMETYPE_PARAMETER_WRITE;
    if ( !write && getType() != CRSF_FRAMETYPE_PARAMETER_READ ) return false;
    request = { frame[4], frame[5], frame[6], write };
    return true;
}

//payload is in the buffer already
static uint8_t finishFrame( uint8_t* buffer, uint8_t type, uint8_t payloadSize )
{
    buffer[0] = CRSF_ADDRESS_RADIO;
    buffer[1] = payloadSize + 2;
    buffer[2] = type;
    buffer[payloadSize + 3] = HXCRSFCrc8( buffer + 2, payloadSize + 1 );
    return payloadSize + 4;
}

//=====================================================================
//=====================================================================
static uint8_t* put16( uint8_t* p, uint16_t value )
{
    *p++ = value >> 8;
    *p++ = value & 0xff;
    return p;
}

//=====================================================================
//=====================================================================
static uint8_t* putText( uint8_t* p, const char* text, size_t maxLength )
{
    size_t len = strlen( text );
    if ( len > maxLength ) len = maxLength;
    memcpy( p, text, len );
    p += len;
    *p++ = 0;
    return p;
}

//=====================================================================
//=====================================================================
//index of power in EdgeTX: 0, 10, 25, 100, 500, 1000, 2000, 250, 50 mW
static uint8_t powerIndex( uint8_t dbm )
{
    if ( dbm < 5 ) return 0;
    if ( dbm < 12 ) return 1;   //10 mW
    if ( dbm < 16 ) return 2;   //25 mW
    if ( dbm < 19 ) return 8;   //50 mW
    if ( dbm < 22 ) return 3;   //100 mW
    if ( dbm < 26 ) return 7;   //250 mW
    if ( dbm < 29 ) return 4;   //500 mW
    if ( dbm < 32 ) return 5;   //1000 mW
    return 6;
}

//=====================================================================
//=====================================================================
uint8_t HXCRSFBuildLinkStatistics( uint8_t* buffer, const HXCRSFLinkStatistics& stats )
{
    uint8_t* p = buffer + 3;
    *p++ = (uint8_t)stats.upRSSIDbm;
    *p++ = (uint8_t)stats.upRSSI2Dbm;
    *p++ = stats.upLinkQuality;
    *p++ = (uint8_t)stats.upSNR;
    *p++ = stats.antenna;
    *p++ = stats.rate;
    *p++ = powerIndex( stats.txPowerDbm );
    *p++ = (uint8_t)stats.downRSSIDbm;
    *p++ = stats.downLinkQuality;
    *p++ = (uint8_t)stats.downSNR;
    return finishFrame( buffer, CRSF_FRAMETYPE_LINK_STATISTICS, p - buffer - 3 );
}

//=====================================================================
//=====================================================================
uint8_t HXCRSFBuildChannels( uint8_t* buffer, const uint16_t* channels )
{
    uint8_t* p = buffer + 3;
    uint32_t bits = 0;
    int count = 0;
    for ( int i = 0; i < CRSF_CHANNELS_COUNT; i++ )
    {
        bits |= (uint32_t)( channels[i] & 0x7FF ) << count;
        count += 11;
        while ( count >= 8 )
        {
            *p++ = bits & 0xff;
            bits >>= 8;
            count -= 8;
        }
    }
    return finishFrame( buffer, CRSF_FRAMETYPE_CHANNELS, p - buffer - 3 );
}

//=====================================================================
//=====================================================================
uint8_t HXCRSFBuildBattery( uint8_t* buffer, uint16_t voltage, uint16_t current, uint32_t capacity, uint8_t remaining )
{
    uint8_t* p = put16( buffer + 3, voltage );
    p = put16( p, current );
    if ( capacity > 0xFFFFFF ) capacity = 0xFFFFFF;
    *p++ = capacity >> 16;
    p = put16( p, capacity & 0xFFFF );
    *p++ = remaining;
    return finishFrame( buffer, CRSF_FRAMETYPE_BATTERY, p - buffer - 3 );
}

//=====================================================================
//=====================================================================
uint8_t HXCRSFBuildGPS( uint8_t* buffer, const HXCRSFGPS& gps )
{
    int32_t altitude = gps.altitude + 1000;
    if ( altitude < 0 ) altitude = 0;
    if ( altitude > 0xFFFF ) altitude = 0xFFFF;

    uint8_t* p = buffer + 3;
    p = put16( p, (uint32_t)gps.latitude >> 16 );
    p = put16( p, (uint32_t)gps.latitude & 0xFFFF );
    p = put16( p, (uint32_t)gps.longitude >> 16 );
    p = put16( p, (uint32_t)gps.longitude & 0xFFFF );
    p = put16( p, gps.speed );
    p = put16( p, gps.heading );
    p = put16( p, altitude );
    *p++ = gps.satellites;
    return finishFrame( buffer, CRSF_FRAMETYPE_GPS, p - buffer - 3 );
}

//=====================================================================
//=====================================================================
uint8_t HXCRSFBuildVario( uint8_t* buffer, int16_t speed )
{
    uint8_t* p = put16( buffer + 3, (uint16_t)speed );
    return finishFrame( buffer, CRSF_FRAMETYPE_VARIO, p - buffer - 3 );
}

//=====================================================================
//=====================================================================
uint8_t HXCRSFBuildAirspeed( uint8_t* buffer, uint16_t speed )
{
    uint8_t* p = put16( buffer + 3, speed );
    return finishFrame( buffer, CRSF_FRAMETYPE_AIRSPEED, p - buffer - 3 );
}

//=====================================================================
//=====================================================================
uint8_t HXCRSFBuildAttitude( uint8_t* buffer, int16_t pitch, int16_t roll, uint16_t yaw )
{
    uint8_t* p = put16( buffer + 3, (uint16_t)pitch );
    p = put16( p, (uint16_t)roll );
    p = put16( p, yaw );
    return finishFrame( buffer, CRSF_FRAMETYPE_ATTITUDE, p - buffer - 3 );
}

//=====================================================================
//=====================================================================
uint8_t HXCRSFBuildAltitude( uint8_t* buffer, int32_t altitudeCm )
{
    //0.1m + 1000m, or meters with highest bit set
    int32_t dm = altitudeCm / 10 + 10000;
    if ( dm < 0 ) dm = 0;
    uint16_t value;
    if ( dm < 0x8000 )
    {
        value = dm;
    }
    else
    {
        int32_t m = altitudeCm / 100;
        value = 0x8000 | ( m > 0x7FFF ? 0x7FFF : m );
    }

    uint8_t* p = put16( buffer + 3, value );
    return finishFrame( buffer, CRSF_FRAMETYPE_BARO_ALTITUDE, p - buffer - 3 );
}

//=====================================================================
//=====================================================================
static uint16_t get16( const uint8_t* p )
{
    return ( (uint16_t)p[0] << 8 ) | p[1];
}

//=====================================================================
//=====================================================================
bool HXCRSFParseBattery( const uint8_t* frame, uint16_t* voltage, uint16_t* current )
{
    if ( ( frame[2] != CRSF_FRAMETYPE_BATTERY ) || ( frame[1] < 6 ) ) return false;
    *voltage = get16( frame + 3 );
    *current = get16( frame + 5 );
    return true;
}

//=====================================================================
//=====================================================================
bool HXCRSFParseAltitude( const uint8_t* frame, int32_t* altitudeCm )
{
    if ( ( frame[2] == CRSF_FRAMETYPE_GPS ) && ( frame[1] >= 17 ) )
    {
        //latitude, longitude, speed, heading, altitude in m + 1000m, satellites
        *altitudeCm = ( (int32_t)get16( frame + 15 ) - 1000 ) * 100;
        return true;
    }

    if ( ( frame[2] == CRSF_FRAMETYPE_BARO_ALTITUDE ) && ( frame[1] >= 4 ) )
    {
        uint16_t value = get16( frame + 3 );
        *altitudeCm = value & 0x8000 ? (int32_t)( value & 0x7FFF ) * 100 : ( (int32_t)value - 10000 ) * 10;
        return true;
    }

    return false;
}

//=====================================================================
//=====================================================================
bool HXCRSFIsFrameValid( const uint8_t* frame, uint8_t size )
{
    return ( size >= 4 ) && ( size <= CRSF_FRAME_SIZE_MAX ) && ( frame[1] == size - 2 ) && ( HXCRSFCrc8( frame + 2, size - 3 ) == frame[size - 1] );
}

//=====================================================================
//=====================================================================
uint8_t HXCRSFBuildFlightMode( uint8_t* buffer, const char* text )
{
    uint8_t* p = putText( buffer + 3, text, 13 );
    return finishFrame( buffer, CRSF_FRAMETYPE_FLIGHT_MODE, p - buffer - 3 );
}

//=====================================================================
//=====================================================================
uint8_t HXCRSFBuildDeviceInfo( uint8_t* buffer, const char* name, uint32_t version, uint8_t parameters, bool elrs )
{
    uint8_t* p = buffer + 3;
    *p++ = CRSF_ADDRESS_RADIO;           //destination
    *p++ = CRSF_ADDRESS_MODULE;          //origin
    p = putText( p, name, 15 );
    memset( p, 0, 14 );                  //serial number, hardware version, software version: 4 bytes each; number of parameters; version of parameters
    if ( elrs )
    {
        memcpy( p, "ELRS", 4 );
        version = 0x00040000; //ELRS protocol compatibility for the Lua script.
    }
    p[12] = parameters;
    p[13] = parameters ? 1 : 0;
    p[8] = version >> 24;
    p[9] = version >> 16;
    p[10] = version >> 8;
    p[11] = version;
    p += 14;
    return finishFrame( buffer, CRSF_FRAMETYPE_DEVICE_INFO, p - buffer - 3 );
}

uint8_t HXCRSFBuildResponse( uint8_t* buffer, uint8_t type, uint8_t destination, const uint8_t* data, size_t size )
{
    if ( size > CRSF_FRAME_SIZE_MAX - 6 ) return 0;
    buffer[3] = destination;
    buffer[4] = CRSF_ADDRESS_MODULE;
    memcpy( buffer + 5, data, size );
    return finishFrame( buffer, type, size + 2 );
}
