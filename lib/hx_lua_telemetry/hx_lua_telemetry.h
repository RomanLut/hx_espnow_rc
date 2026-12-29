#pragma once

#include <stdint.h>
#include <stddef.h>

//Statistics of the link for Lua script on RC transmitter (EdgeTX).
//
//The same 32-bit words are sent once per second with both protocols:
//- CRSF: one frame of type HXLUA_CRSF_TYPE. Destination, origin, then all words, the high byte is the first.
//- Smartport: one packet for each word, primId HXLUA_SPORT_PRIM_ID, dataId HXLUA_SPORT_DATA_ID + index of the word.
//EdgeTX does not make sensors from them, it only passes them to the script.
//
//"Up" is the link from RC transmitter to the model.
//0 in rssi, noise means that the value is not available.
//
//word  bits 31..24     23..16          15..8           7..0
//0     version         mode            profile         flags
//1     up: quality %   rssi, -dBm      noise, -dBm     snr, dB, signed
//2     down: the same
//3     up: packets/s received          up: packets/s lost
//4     down: the same
//5     up: packets, total
//6     up: packets lost
//7     down: packets, total
//8     down: packets lost
//9     down: packets resent            down: packets with incorrect crc
//10    up: telemetry, bytes/s          down: telemetry, bytes/s
//11    MAVLink messages received
//12    MAVLink messages converted to sensors
//13    MAVLink messages/s              MAVLink messages with incorrect crc
//
//Increase the version if meaning of the words is changed. New words can be added without it, up to 14 fit in CRSF frame.

#define HXLUA_VERSION               1
#define HXLUA_WORDS_COUNT           14

#define HXLUA_CRSF_TYPE             0x48
#define HXLUA_SPORT_PRIM_ID         0x32
#define HXLUA_SPORT_DATA_ID         0x48A0

#define HXLUA_PERIOD_MS             1000

#define HXLUA_MODE_OTHER            0
#define HXLUA_MODE_ESPNOW           1
#define HXLUA_MODE_ELRS             2

#define HXLUA_FLAG_CONNECTED        ( 1 << 0 )
#define HXLUA_FLAG_CONVERSION       ( 1 << 1 )  //MAVLink is converted to sensors
#define HXLUA_FLAG_MAVLINK_SHIFT    2           //2 bits: version of MAVLink, 0 - not detected

#define HXLUA_NO_PROFILE            255

//=====================================================================
//=====================================================================
struct HXLuaTelemetryLink
{
    uint8_t quality;
    uint8_t rssi;           //70 means -70dBm
    uint8_t noise;          //90 means -90dBm
    int8_t snr;
    uint16_t rate;          //packets/s, successful
    uint16_t lostRate;      //packets/s
    uint32_t total;         //including lost
    uint32_t lost;
    uint16_t speed;         //bytes/s
};

struct HXLuaTelemetry
{
    uint8_t mode;
    uint8_t profile;        //from 0
    bool connected;

    HXLuaTelemetryLink up;
    HXLuaTelemetryLink down;
    uint16_t resent;
    uint16_t crcErrors;

    bool conversion;
    uint8_t mavlinkVersion;
    uint32_t mavlinkReceived;
    uint32_t mavlinkConverted;
    uint16_t mavlinkRate;
    uint16_t mavlinkCrcErrors;
};

void HXLuaTelemetryPack( const HXLuaTelemetry& telemetry, uint32_t* words );

//buffer - CRSF_FRAME_SIZE_MAX bytes. Returns size of the frame.
uint8_t HXLuaTelemetryBuildCRSF( const uint32_t* words, uint8_t* buffer );

//=====================================================================
//=====================================================================
//Counters of the radio are 16 bit and overflow in 22 minutes at 50Hz. This class makes totals and rates from them.
//Packets are not counted until the first connection, so waiting for the receiver does not look like lost packets.
class HXLuaLinkCounters
{
public:
    struct Sample
    {
        uint16_t sent;          //including packets which were not sent in time
        uint16_t acknowledged;
        uint16_t received;
        uint16_t lost;
        uint16_t resent;
        uint16_t crcErrors;
    };

private:
    bool started;
    Sample last;
    uint32_t lastTime;

    uint32_t sent, acknowledged, received, lost, resent, crcErrors;
    uint16_t upRate, upLostRate, downRate, downLostRate;

public:
    HXLuaLinkCounters();

    void reset();

    //call at least once per minute
    void update( const Sample& sample, bool connected, uint32_t timeMs );

    void fill( HXLuaTelemetry* telemetry ) const;
};

//value/s, limited to 16 bit
uint16_t HXLuaGetRate( uint32_t count, uint32_t periodMs );
