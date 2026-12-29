#pragma once

#include <stdint.h>
#include <stddef.h>

//Translates MAVLink telemetry of flight controller (INAV, ArduPilot, Betaflight) to sensors of RC controller,
//the same as INAV sends over Smartport and CRSF. It is made for INAV Lua script:
//https://github.com/iNavFlight/OpenTX-Telemetry-Widget
//
//MAVLink 1 and 2 are detected automatically. Other data in the stream is ignored.
//This file does not depend on hardware and Arduino. It is tested on PC, see test/hx_mavlink_telemetry_test.cpp

//Groups of sensors which have to be sent
#define MAVTELEM_STATUS         ( 1 << 0 )  //flight mode
#define MAVTELEM_BATTERY        ( 1 << 1 )
#define MAVTELEM_GPS            ( 1 << 2 )
#define MAVTELEM_ATTITUDE       ( 1 << 3 )
#define MAVTELEM_ALTITUDE       ( 1 << 4 )
#define MAVTELEM_VARIO          ( 1 << 5 )
#define MAVTELEM_AIRSPEED       ( 1 << 6 )
#define MAVTELEM_GROUPS_COUNT   7

//=====================================================================
//=====================================================================
class HXMavlinkTelemetry
{
public:
    enum Mode
    {
        MODE_ACRO,
        MODE_ANGLE,
        MODE_HORIZON,
        MODE_MANUAL,
        MODE_ALTHOLD,
        MODE_POSHOLD,
        MODE_WAYPOINT,
        MODE_RTH,
        MODE_CRUISE,
        MODE_COURSE_HOLD
    };

private:
    enum { PAYLOAD_MAX = 64, FRAME_MAX = 10 + PAYLOAD_MAX + 2 };

    uint8_t buffer[FRAME_MAX];
    uint8_t length;

    uint8_t updated;

    //statistics
    uint32_t convertedCount, ignoredCount, crcErrorsCount;
    uint8_t version;            //1, 2; 0 - not detected
    uint16_t skipLeft;          //bytes to the end of ignored message
    bool skipIsMessage;         //false - signature of processed message
    bool messageEnded;          //the next byte has to be a start of a message
    bool synchronized;          //the buffer begins where the previous message ended

    //flight controller which sends heartbeat
    bool haveHeartbeat;
    uint8_t systemId, componentId;
    uint32_t firstHeartbeatTime;
    uint32_t now;

    bool armed;
    bool failsafe;
    bool stateNotReady;         //initialization, calibration
    bool prearmFailed;
    bool haveUnableToArm;
    uint32_t unableToArmTime;
    Mode mode;

    bool haveVoltage, haveCurrent, haveRemaining, haveCellVoltage;
    uint16_t voltage;           //mV
    uint16_t current;           //cA
    uint8_t remaining;          //%
    uint16_t cellVoltage;       //mV
    uint32_t capacity;          //used, mAh

    bool haveGPS, havePosition, hadFix, haveEph;
    uint8_t fixType, satellites;
    uint16_t eph;
    int32_t latitude, longitude;
    int32_t gpsAltitude;        //above sea level, mm
    uint16_t speed;             //cm/s
    uint16_t course;            //0.01 degree

    bool homeIsExact;           //from HOME_POSITION
    bool homeIsGuess;           //position on arming
    bool haveHome;
    int32_t homeLatitude, homeLongitude;

    float roll, pitch, yaw;     //rad, pitch is positive when the nose is up

    bool haveRelativeAltitude;
    int32_t altitude;           //above home, cm
    int16_t climb;              //cm/s
    bool haveAirspeed;
    uint16_t airspeed;          //cm/s

    void skip( uint8_t count );
    void skipByte();
    void processMessage( uint32_t id, const uint8_t* p );
    void processHeartbeat( const uint8_t* p );
    void processGPS( const uint8_t* p );
    void processBattery( const uint8_t* p );
    void processVfrHud( const uint8_t* p );
    void setHome( int32_t latitude, int32_t longitude );
    bool haveFix() const { return this->fixType >= 3; }
    bool isReadyToArm() const;

public:
    HXMavlinkTelemetry();

    void reset();
    void push( uint8_t value, uint32_t timeMs );

    //Messages which are used here. Heartbeats of other devices are counted too.
    uint32_t getConvertedCount() const { return this->convertedCount; }
    //Other messages. Their crc can not be checked: the message is counted when the next one follows it.
    uint32_t getIgnoredCount() const { return this->ignoredCount; }
    //Messages which are used here, but damaged
    uint32_t getCrcErrorsCount() const { return this->crcErrorsCount; }
    uint8_t getVersion() const { return this->version; }

    //Returns groups MAVTELEM_... received since the last call
    uint8_t takeUpdated();

    //CRSF frame for one group. buffer - CRSF_FRAME_SIZE_MAX bytes. Returns size of the frame, 0 - nothing to send.
    uint8_t buildCRSF( uint8_t group, uint8_t* buffer ) const;

    //Smartport values, encoded as INAV does it. "has" functions: do not send if false.
    uint32_t getSportMode() const;              //Tmp1
    uint32_t getSportGPSState() const;          //Tmp2
    bool hasVoltage() const { return this->haveVoltage; }
    uint32_t getSportVoltage() const { return this->voltage / 10; }
    bool hasCurrent() const { return this->haveCurrent; }
    uint32_t getSportCurrent() const { return this->current / 10; }
    bool hasRemaining() const { return this->haveRemaining; }
    uint32_t getSportFuel() const { return this->remaining; }
    bool hasCellVoltage() const { return this->haveCellVoltage; }
    uint32_t getSportCellVoltage() const { return this->cellVoltage / 10; }
    bool hasPosition() const { return this->havePosition; }
    uint32_t getSportLatitude() const;
    uint32_t getSportLongitude() const;
    int32_t getSportGPSAltitude() const { return this->gpsAltitude / 10; }
    uint32_t getSportGPSSpeed() const { return (uint32_t)this->speed * 1944 / 100; }
    uint32_t getSportCourse() const { return this->course / 10; }
    uint32_t getSportHomeDistance() const;
    int32_t getSportPitch() const;
    int32_t getSportRoll() const;
    uint32_t getSportHeading() const;
    int32_t getSportAltitude() const { return this->altitude; }
    int32_t getSportVario() const { return this->climb; }
    uint32_t getSportAirspeed() const { return (uint32_t)this->airspeed * 1944 / 10000; }

    //Text in CRSF
    const char* getFlightModeText() const;
};
