#pragma once

#include <stdint.h>
#include <stddef.h>

//CRSF frames, as exchanged between RC transmitter (EdgeTX/OpenTX) and external module.
//This file does not depend on hardware and Arduino. It is tested on PC, see test/hx_crsf_protocol_test.cpp
//
//Frame: <address> <length> <type> <payload> <crc8>
//length: number of bytes after length byte
//crc8: polynom 0xD5, over type and payload

#define CRSF_FRAME_SIZE_MAX             64
#define CRSF_CHANNELS_COUNT             16

#define CRSF_ADDRESS_BROADCAST          0x00
#define CRSF_ADDRESS_FLIGHT_CONTROLLER  0xC8    //also used as sync byte
#define CRSF_ADDRESS_RADIO              0xEA
#define CRSF_ADDRESS_LUA                0xEF    //legacy ExpressLRS script
#define CRSF_ADDRESS_MODULE             0xEE

#define CRSF_FRAMETYPE_GPS              0x02
#define CRSF_FRAMETYPE_VARIO            0x07
#define CRSF_FRAMETYPE_BATTERY          0x08
#define CRSF_FRAMETYPE_BARO_ALTITUDE    0x09
#define CRSF_FRAMETYPE_AIRSPEED         0x0A
#define CRSF_FRAMETYPE_LINK_STATISTICS  0x14
#define CRSF_FRAMETYPE_CHANNELS         0x16
#define CRSF_FRAMETYPE_ATTITUDE         0x1E
#define CRSF_FRAMETYPE_FLIGHT_MODE      0x21
#define CRSF_FRAMETYPE_DEVICE_PING      0x28
#define CRSF_FRAMETYPE_DEVICE_INFO      0x29
#define CRSF_FRAMETYPE_PARAMETER_ENTRY  0x2B
#define CRSF_FRAMETYPE_PARAMETER_READ   0x2C
#define CRSF_FRAMETYPE_PARAMETER_WRITE  0x2D
#define CRSF_FRAMETYPE_ELRS_STATUS      0x2E

struct HXCRSFRequest
{
    uint8_t origin, id, value; //chunk number for reads, one byte for writes
    bool write;
};

//channel values: 173 = -100%, 992 = 0%, 1811 = 100%. Same as SBUS.
#define CRSF_CHANNEL_MIN                173
#define CRSF_CHANNEL_MID                992
#define CRSF_CHANNEL_MAX                1811

//=====================================================================
//=====================================================================
uint8_t HXCRSFCrc8( const uint8_t* data, size_t length );

//=====================================================================
//=====================================================================
//Feed received bytes with push(). It returns true when frame with correct crc is available in getFrame().
//The frame is valid until next push().
class HXCRSFParser
{
private:
    uint8_t buffer[CRSF_FRAME_SIZE_MAX];
    uint8_t length;

    uint8_t frame[CRSF_FRAME_SIZE_MAX];

    uint32_t badBytes;

    void skip( uint8_t count );

public:
    HXCRSFParser();

    void reset();
    bool push( uint8_t value );

    const uint8_t* getFrame() const { return this->frame; }

    //bytes which do not belong to correct frames
    uint32_t getBadBytes() const { return this->badBytes; }

    uint8_t getType() const { return this->frame[2]; }

    //false if frame does not contain channels
    bool getChannels( uint16_t* channels ) const;

    //RC transmitter asks for connected devices ?
    bool isPing() const;
    bool getRequest( HXCRSFRequest& request ) const;
};

//=====================================================================
//=====================================================================
//"Up" is the link from RC transmitter to the model
typedef struct
{
    int8_t upRSSIDbm;       //negative
    uint8_t upLinkQuality;  //0..100. RC transmitter considers link lost if 0
    int8_t upSNR;
    uint8_t txPowerDbm;
    int8_t downRSSIDbm;     //negative
    uint8_t downLinkQuality;
    int8_t downSNR;
    int8_t upRSSI2Dbm;      //the second antenna of receiver, 0 - no antenna
    uint8_t antenna;        //0, 1
    uint8_t rate;           //number of packet rate in ExpressLRS
} HXCRSFLinkStatistics;

//Functions below fill buffer of CRSF_FRAME_SIZE_MAX bytes with a frame from module to RC transmitter,
//and return size of the frame.

uint8_t HXCRSFBuildLinkStatistics( uint8_t* buffer, const HXCRSFLinkStatistics& stats );

//CRSF_CHANNELS_COUNT values, 11 bits each
uint8_t HXCRSFBuildChannels( uint8_t* buffer, const uint16_t* channels );

//units: 0.1V, 0.1A, used mAh, remaining %
uint8_t HXCRSFBuildBattery( uint8_t* buffer, uint16_t voltage, uint16_t current, uint32_t capacity = 0, uint8_t remaining = 0 );

typedef struct
{
    int32_t latitude;       //1e-7 degree
    int32_t longitude;
    uint16_t speed;         //0.1 km/h
    uint16_t heading;       //0.01 degree
    int32_t altitude;       //m
    uint8_t satellites;
} HXCRSFGPS;

uint8_t HXCRSFBuildGPS( uint8_t* buffer, const HXCRSFGPS& gps );

//cm/s
uint8_t HXCRSFBuildVario( uint8_t* buffer, int16_t speed );

//0.1 km/h
uint8_t HXCRSFBuildAirspeed( uint8_t* buffer, uint16_t speed );

//1/10000 rad
uint8_t HXCRSFBuildAttitude( uint8_t* buffer, int16_t pitch, int16_t roll, uint16_t yaw );

uint8_t HXCRSFBuildAltitude( uint8_t* buffer, int32_t altitudeCm );

//EdgeTX shows up to 13 characters
uint8_t HXCRSFBuildFlightMode( uint8_t* buffer, const char* text );

//Values from frames of flight controller. Return false if frame does not contain them.
bool HXCRSFParseBattery( const uint8_t* frame, uint16_t* voltage, uint16_t* current );
//GPS or altitude frame
bool HXCRSFParseAltitude( const uint8_t* frame, int32_t* altitudeCm );

//The whole frame: size, crc
bool HXCRSFIsFrameValid( const uint8_t* frame, uint8_t size );

//Answer to ping. Without it EdgeTX 2.11+ sends pings instead of channels.
//EdgeTX shows up to 15 characters
uint8_t HXCRSFBuildDeviceInfo( uint8_t* buffer, const char* name, uint32_t version, uint8_t parameters = 0, bool elrs = false );

//Extended payload begins with destination and origin. Up to 58 bytes follow.
uint8_t HXCRSFBuildResponse( uint8_t* buffer, uint8_t type, uint8_t destination, const uint8_t* data, size_t size );
