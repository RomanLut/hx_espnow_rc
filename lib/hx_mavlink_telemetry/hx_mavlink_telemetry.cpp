#include "hx_mavlink_telemetry.h"

#include "hx_crsf_protocol.h"

#include <math.h>
#include <string.h>

#define MAVLINK_V1_START            0xFE
#define MAVLINK_V2_START            0xFD
#define MAVLINK_V1_HEADER           6
#define MAVLINK_V2_HEADER           10
#define MAVLINK_V2_SIGNATURE        13

#define MSG_HEARTBEAT               0
#define MSG_SYS_STATUS              1
#define MSG_GPS_RAW_INT             24
#define MSG_ATTITUDE                30
#define MSG_GLOBAL_POSITION_INT     33
#define MSG_GPS_GLOBAL_ORIGIN       49
#define MSG_VFR_HUD                 74
#define MSG_BATTERY_STATUS          147
#define MSG_HOME_POSITION           242
#define MSG_STATUSTEXT              253

#define AUTOPILOT_GENERIC           0       //INAV, Betaflight
#define AUTOPILOT_ARDUPILOT         3
#define AUTOPILOT_INVALID           8       //not a flight controller
#define AUTOPILOT_BETAFLIGHT        22

#define TYPE_FIXED_WING             1
#define TYPE_GCS                    6
#define TYPE_ROVER                  10
#define TYPE_BOAT                   11
#define TYPE_VTOL_FIRST             19
#define TYPE_VTOL_LAST              25

#define BASE_MODE_ARMED             128
#define BASE_MODE_STABILIZE         16
#define BASE_MODE_GUIDED            8
#define BASE_MODE_AUTO              4

#define STATE_BOOT                  1
#define STATE_CALIBRATING           2
#define STATE_CRITICAL              5
#define STATE_EMERGENCY             6

#define SENSOR_PREARM_CHECK         0x10000000

//INAV repeats "UNABLE TO ARM" in turn with the reasons
#define UNABLE_TO_ARM_MS            5000

//Some messages are not sent without GPS. Do not wait for them longer.
#define GPS_WAIT_MS                 3000

#define UNKNOWN_16                  0xFFFF
#define PI_F                        3.14159265f

//=====================================================================
//=====================================================================
//Messages which are used, with CRC_EXTRA. Returns -1 for others.
static int getCrcExtra( uint32_t id )
{
    switch ( id )
    {
        case MSG_HEARTBEAT:             return 50;
        case MSG_SYS_STATUS:            return 124;
        case MSG_GPS_RAW_INT:           return 24;
        case MSG_ATTITUDE:              return 39;
        case MSG_GLOBAL_POSITION_INT:   return 104;
        case MSG_GPS_GLOBAL_ORIGIN:     return 39;
        case MSG_VFR_HUD:               return 20;
        case MSG_BATTERY_STATUS:        return 154;
        case MSG_HOME_POSITION:         return 104;
        case MSG_STATUSTEXT:            return 83;
        default:                        return -1;
    }
}

//=====================================================================
//=====================================================================
static uint16_t crcAccumulate( uint16_t crc, uint8_t value )
{
    uint8_t t = value ^ (uint8_t)crc;
    t ^= t << 4;
    return ( crc >> 8 ) ^ ( (uint16_t)t << 8 ) ^ ( (uint16_t)t << 3 ) ^ ( t >> 4 );
}

//=====================================================================
//=====================================================================
static uint16_t getU16( const uint8_t* p )
{
    return p[0] | ( (uint16_t)p[1] << 8 );
}

static int16_t getI16( const uint8_t* p )
{
    return (int16_t)getU16( p );
}

static uint32_t getU32( const uint8_t* p )
{
    return getU16( p ) | ( (uint32_t)getU16( p + 2 ) << 16 );
}

static int32_t getI32( const uint8_t* p )
{
    return (int32_t)getU32( p );
}

static float getFloat( const uint8_t* p )
{
    uint32_t bits = getU32( p );
    float value;
    memcpy( &value, &bits, 4 );
    return isfinite( value ) ? value : 0;
}

static int32_t roundLimited( float value, int32_t minValue, int32_t maxValue )
{
    if ( value <= minValue ) return minValue;
    if ( value >= maxValue ) return maxValue;
    return lrintf( value );
}

//=====================================================================
//=====================================================================
HXMavlinkTelemetry::HXMavlinkTelemetry()
{
    this->reset();
}

//=====================================================================
//=====================================================================
void HXMavlinkTelemetry::reset()
{
    this->length = 0;
    this->updated = 0;
    this->convertedCount = this->ignoredCount = this->crcErrorsCount = 0;
    this->version = 0;
    this->skipLeft = 0;
    this->skipIsMessage = this->messageEnded = this->synchronized = false;
    this->haveHeartbeat = false;
    this->systemId = this->componentId = 0;
    this->firstHeartbeatTime = this->now = 0;
    this->armed = this->failsafe = this->stateNotReady = this->prearmFailed = this->haveUnableToArm = false;
    this->unableToArmTime = 0;
    this->mode = MODE_ACRO;
    this->haveVoltage = this->haveCurrent = this->haveRemaining = this->haveCellVoltage = false;
    this->voltage = this->current = this->cellVoltage = 0;
    this->remaining = 0;
    this->capacity = 0;
    this->haveGPS = this->havePosition = this->hadFix = this->haveEph = false;
    this->fixType = this->satellites = 0;
    this->eph = 0;
    this->latitude = this->longitude = this->gpsAltitude = 0;
    this->speed = this->course = 0;
    this->homeIsExact = this->homeIsGuess = this->haveHome = false;
    this->homeLatitude = this->homeLongitude = 0;
    this->roll = this->pitch = this->yaw = 0;
    this->haveRelativeAltitude = false;
    this->altitude = 0;
    this->climb = 0;
    this->haveAirspeed = false;
    this->airspeed = 0;
}

//=====================================================================
//=====================================================================
uint8_t HXMavlinkTelemetry::takeUpdated()
{
    uint8_t res = this->updated;
    this->updated = 0;
    return res;
}

//=====================================================================
//=====================================================================
void HXMavlinkTelemetry::skip( uint8_t count )
{
    this->length -= count;
    memmove( this->buffer, this->buffer + count, this->length );
}

//=====================================================================
//=====================================================================
//Skip a byte which does not belong to a message which is used
void HXMavlinkTelemetry::skipByte()
{
    this->skip( 1 );
    this->synchronized = false;
    if ( this->skipLeft > 0 )
    {
        this->skipLeft--;
        this->messageEnded = this->skipLeft == 0;
    }
}

//=====================================================================
//=====================================================================
void HXMavlinkTelemetry::push( uint8_t value, uint32_t timeMs )
{
    this->now = timeMs;

    //there is always a place: complete frame is removed from the buffer below
    this->buffer[this->length++] = value;

    while ( this->length > 0 )
    {
        const bool v2 = this->buffer[0] == MAVLINK_V2_START;
        const bool isStart = v2 || ( this->buffer[0] == MAVLINK_V1_START );

        if ( this->messageEnded )
        {
            this->messageEnded = false;
            this->synchronized = isStart;
            if ( isStart && this->skipIsMessage ) this->ignoredCount++;
        }

        if ( !isStart )
        {
            this->skipByte();
            continue;
        }

        const uint8_t header = v2 ? MAVLINK_V2_HEADER : MAVLINK_V1_HEADER;
        if ( this->length < header ) return;

        //Other messages are skipped as garbage, so a false start does not swallow the next message
        const uint32_t id = v2 ? this->buffer[7] | ( (uint32_t)getU16( this->buffer + 8 ) << 8 ) : this->buffer[5];
        const int crcExtra = getCrcExtra( id );
        const uint8_t size = this->buffer[1];
        if ( ( crcExtra < 0 ) || ( size > PAYLOAD_MAX ) || ( v2 && ( this->buffer[2] > 1 ) ) )  //1 - signed
        {
            if ( this->skipLeft == 0 )
            {
                this->skipLeft = header + size + 2 + ( v2 && ( this->buffer[2] & 1 ) ? MAVLINK_V2_SIGNATURE : 0 );
                this->skipIsMessage = true;
            }
            this->skipByte();
            continue;
        }

        if ( this->length < header + size + 2 ) return;

        uint16_t crc = 0xFFFF;
        for ( int i = 1; i < header + size; i++ ) crc = crcAccumulate( crc, this->buffer[i] );
        crc = crcAccumulate( crc, crcExtra );
        if ( crc != getU16( this->buffer + header + size ) )
        {
            //a start inside of other data is not an error
            if ( this->synchronized ) this->crcErrorsCount++;
            this->skipByte();
            continue;
        }

        //MAVLink 2 does not send zeros at the end
        uint8_t payload[PAYLOAD_MAX] = {};
        memcpy( payload, this->buffer + header, size );
        const uint8_t system = this->buffer[v2 ? 5 : 3];
        const uint8_t component = this->buffer[v2 ? 6 : 4];
        const bool isSigned = v2 && ( this->buffer[2] & 1 );
        this->skip( header + size + 2 );

        this->convertedCount++;
        this->version = v2 ? 2 : 1;
        this->synchronized = false;
        this->skipLeft = isSigned ? MAVLINK_V2_SIGNATURE : 0;
        this->skipIsMessage = false;
        this->messageEnded = !isSigned;

        if ( id == MSG_HEARTBEAT )
        {
            //ground station, camera, gimbal
            if ( ( payload[5] == AUTOPILOT_INVALID ) || ( payload[4] == TYPE_GCS ) ) continue;
            if ( !this->haveHeartbeat ) this->firstHeartbeatTime = timeMs;
            this->haveHeartbeat = true;
            this->systemId = system;
            this->componentId = component;
        }
        if ( this->haveHeartbeat && ( system == this->systemId ) && ( component == this->componentId ) )
        {
            this->processMessage( id, payload );
        }
    }
}

//=====================================================================
//=====================================================================
void HXMavlinkTelemetry::processMessage( uint32_t id, const uint8_t* p )
{
    switch ( id )
    {
        case MSG_HEARTBEAT:
            this->processHeartbeat( p );
            break;

        case MSG_SYS_STATUS:
        {
            const uint16_t v = getU16( p + 14 );
            const int16_t c = getI16( p + 16 );
            const int8_t percent = (int8_t)p[30];
            this->haveVoltage = ( v != 0 ) && ( v != UNKNOWN_16 );
            if ( this->haveVoltage ) this->voltage = v;
            this->haveCurrent = c >= 0;
            this->current = c >= 0 ? c : 0;
            this->haveRemaining = this->haveVoltage && ( percent >= 0 );
            if ( this->haveRemaining ) this->remaining = percent > 100 ? 100 : percent;
            //ArduPilot. INAV does not set it.
            this->prearmFailed = ( getU32( p ) & getU32( p + 4 ) & ~getU32( p + 8 ) & SENSOR_PREARM_CHECK ) != 0;
            this->updated |= MAVTELEM_BATTERY;
            break;
        }

        case MSG_BATTERY_STATUS:
            if ( p[32] == 0 ) this->processBattery( p );
            break;

        case MSG_GPS_RAW_INT:
            this->processGPS( p );
            break;

        case MSG_ATTITUDE:
            this->roll = getFloat( p + 4 );
            this->pitch = getFloat( p + 8 );
            this->yaw = getFloat( p + 12 );
            this->updated |= MAVTELEM_ATTITUDE;
            break;

        case MSG_GLOBAL_POSITION_INT:
            this->haveRelativeAltitude = true;
            this->altitude = getI32( p + 16 ) / 10;
            this->updated |= MAVTELEM_ALTITUDE;
            break;

        case MSG_GPS_GLOBAL_ORIGIN:
            //It is home in INAV and Betaflight. ArduPilot sends HOME_POSITION, its origin is another point.
            if ( !this->homeIsExact ) this->setHome( getI32( p ), getI32( p + 4 ) );
            break;

        case MSG_HOME_POSITION:
            this->homeIsExact = true;
            this->setHome( getI32( p ), getI32( p + 4 ) );
            break;

        case MSG_VFR_HUD:
            this->processVfrHud( p );
            break;

        case MSG_STATUSTEXT:
        {
            char text[51];
            memcpy( text, p + 1, 50 );
            text[50] = 0;
            if ( strstr( text, "UNABLE TO ARM" ) )
            {
                this->haveUnableToArm = true;
                this->unableToArmTime = this->now;
            }
            break;
        }
    }
}

//=====================================================================
//=====================================================================
//custom_mode of ArduCopter. INAV and Betaflight use the same numbers.
static HXMavlinkTelemetry::Mode getCopterMode( uint32_t mode, bool ardupilot )
{
    switch ( mode )
    {
        case 1:     //ACRO
        case 14:    //FLIP
        case 28:    //TURTLE
            return HXMavlinkTelemetry::MODE_ACRO;
        case 2:     //ALT_HOLD
        case 13:    //SPORT
            return HXMavlinkTelemetry::MODE_ALTHOLD;
        case 3:     //AUTO
            return HXMavlinkTelemetry::MODE_WAYPOINT;
        case 4:     //GUIDED
        case 5:     //LOITER
        case 7:     //CIRCLE
        case 9:     //LAND
        case 11:    //DRIFT
        case 16:    //POSHOLD
        case 17:    //BRAKE
        case 19:    //AVOID_ADSB
        case 23:    //FOLLOW
        case 24:    //ZIGZAG
            return HXMavlinkTelemetry::MODE_POSHOLD;
        case 6:     //RTL
        case 21:    //SMART_RTL
        case 27:    //AUTO_RTL
            return HXMavlinkTelemetry::MODE_RTH;
        case 22:    //ArduCopter: FLOWHOLD. INAV: a mode which ArduCopter does not have, it is cruise or course hold
            return ardupilot ? HXMavlinkTelemetry::MODE_POSHOLD : HXMavlinkTelemetry::MODE_COURSE_HOLD;
        default:    //STABILIZE and others
            return HXMavlinkTelemetry::MODE_ANGLE;
    }
}

//=====================================================================
//=====================================================================
//custom_mode of ArduPlane. INAV uses the same numbers.
static HXMavlinkTelemetry::Mode getPlaneMode( uint32_t mode, bool ardupilot )
{
    switch ( mode )
    {
        case 0:     //MANUAL
            return HXMavlinkTelemetry::MODE_MANUAL;
        case 2:     //STABILIZE
            return ardupilot ? HXMavlinkTelemetry::MODE_ANGLE : HXMavlinkTelemetry::MODE_HORIZON;
        case 4:     //ACRO
            return HXMavlinkTelemetry::MODE_ACRO;
        case 6:     //FLY_BY_WIRE_B
        case 18:    //QHOVER
            return HXMavlinkTelemetry::MODE_ALTHOLD;
        case 7:     //CRUISE
            return HXMavlinkTelemetry::MODE_CRUISE;
        case 10:    //AUTO
            return HXMavlinkTelemetry::MODE_WAYPOINT;
        case 11:    //RTL
        case 21:    //QRTL
        case 26:    //AUTOLAND
            return HXMavlinkTelemetry::MODE_RTH;
        case 1:     //CIRCLE
        case 12:    //LOITER
        case 14:    //AVOID_ADSB
        case 15:    //GUIDED
        case 19:    //QLOITER
        case 20:    //QLAND
        case 24:    //THERMAL
        case 25:    //LOITER_ALT_QLAND
            return HXMavlinkTelemetry::MODE_POSHOLD;
        case 23:    //ArduPlane: QACRO. INAV: a mode which ArduPlane does not have, it is course hold
            return ardupilot ? HXMavlinkTelemetry::MODE_ACRO : HXMavlinkTelemetry::MODE_COURSE_HOLD;
        default:    //FLY_BY_WIRE_A and others
            return HXMavlinkTelemetry::MODE_ANGLE;
    }
}

//=====================================================================
//=====================================================================
static HXMavlinkTelemetry::Mode getArduRoverMode( uint32_t mode )
{
    switch ( mode )
    {
        case 1:     //ACRO
            return HXMavlinkTelemetry::MODE_ACRO;
        case 3:     //STEERING
            return HXMavlinkTelemetry::MODE_ANGLE;
        case 10:    //AUTO
            return HXMavlinkTelemetry::MODE_WAYPOINT;
        case 11:    //RTL
        case 12:    //SMART_RTL
            return HXMavlinkTelemetry::MODE_RTH;
        case 0:     //MANUAL
            return HXMavlinkTelemetry::MODE_MANUAL;
        default:    //HOLD, LOITER, FOLLOW, GUIDED...
            return HXMavlinkTelemetry::MODE_POSHOLD;
    }
}

//=====================================================================
//=====================================================================
static HXMavlinkTelemetry::Mode getBetaflightMode( uint32_t mode )
{
    switch ( mode )
    {
        case 0:
            return HXMavlinkTelemetry::MODE_ACRO;
        case 2:
            return HXMavlinkTelemetry::MODE_HORIZON;
        case 3:
            return HXMavlinkTelemetry::MODE_ALTHOLD;
        case 4:     //position hold
        case 8:     //guided
        case 9:     //takeoff
        case 10:    //land
        case 11:    //hold
            return HXMavlinkTelemetry::MODE_POSHOLD;
        case 5:     //autopilot
            return HXMavlinkTelemetry::MODE_WAYPOINT;
        case 6:
            return HXMavlinkTelemetry::MODE_RTH;
        default:    //angle
            return HXMavlinkTelemetry::MODE_ANGLE;
    }
}

//=====================================================================
//=====================================================================
void HXMavlinkTelemetry::processHeartbeat( const uint8_t* p )
{
    const uint32_t customMode = getU32( p );
    const uint8_t type = p[4];
    const uint8_t autopilot = p[5];
    const uint8_t baseMode = p[6];
    const uint8_t state = p[7];

    const bool wasArmed = this->armed;
    this->armed = ( baseMode & BASE_MODE_ARMED ) != 0;
    this->failsafe = this->armed && ( ( state == STATE_CRITICAL ) || ( state == STATE_EMERGENCY ) );
    this->stateNotReady = ( state == STATE_BOOT ) || ( state == STATE_CALIBRATING );
    if ( this->armed ) this->haveUnableToArm = false;

    const bool ardupilot = autopilot == AUTOPILOT_ARDUPILOT;
    const bool ground = ( type == TYPE_ROVER ) || ( type == TYPE_BOAT );
    if ( autopilot == AUTOPILOT_BETAFLIGHT )
    {
        this->mode = getBetaflightMode( customMode );
        if ( this->armed && ( customMode == 7 ) ) this->failsafe = true;
    }
    else if ( ardupilot && ground )
    {
        this->mode = getArduRoverMode( customMode );
    }
    else if ( ardupilot || ( autopilot == AUTOPILOT_GENERIC ) )
    {
        const bool plane = ( type == TYPE_FIXED_WING ) || ( ( type >= TYPE_VTOL_FIRST ) && ( type <= TYPE_VTOL_LAST ) );
        this->mode = plane || ground ? getPlaneMode( customMode, ardupilot ) : getCopterMode( customMode, ardupilot );
    }
    else
    {
        //numbers of modes are not known
        this->mode = baseMode & BASE_MODE_AUTO ? MODE_WAYPOINT :
            baseMode & BASE_MODE_GUIDED ? MODE_POSHOLD :
            baseMode & BASE_MODE_STABILIZE ? MODE_ANGLE : MODE_ACRO;
    }

    //flight controller does not tell where home is
    if ( this->armed && !wasArmed && ( !this->haveHome || this->homeIsGuess ) && this->haveFix() )
    {
        this->setHome( this->latitude, this->longitude );
        this->homeIsGuess = this->haveHome;
    }

    this->updated |= MAVTELEM_STATUS;

    //Lua script requires these sensors, even if there is no GPS
    if ( !this->haveGPS && ( this->now - this->firstHeartbeatTime >= GPS_WAIT_MS ) ) this->updated |= MAVTELEM_GPS;
}

//=====================================================================
//=====================================================================
void HXMavlinkTelemetry::processGPS( const uint8_t* p )
{
    this->haveGPS = true;
    this->fixType = p[28];
    this->satellites = p[29] == 255 ? 0 : p[29] > 99 ? 99 : p[29];
    this->eph = getU16( p + 20 );
    this->haveEph = ( this->eph != UNKNOWN_16 ) && ( this->eph != 0 );

    if ( this->haveFix() ) this->hadFix = true;

    //keep the last known position if the fix is lost: it is required to find the model
    if ( this->haveFix() || !this->hadFix )
    {
        this->havePosition = true;
        this->latitude = getI32( p + 8 );
        this->longitude = getI32( p + 12 );
        this->gpsAltitude = getI32( p + 16 );
        const uint16_t v = getU16( p + 24 );
        const uint16_t c = getU16( p + 26 );
        this->speed = v == UNKNOWN_16 ? 0 : v;
        if ( c < 36000 ) this->course = c;
    }

    this->updated |= MAVTELEM_GPS;
}

//=====================================================================
//=====================================================================
void HXMavlinkTelemetry::processBattery( const uint8_t* p )
{
    const int32_t consumed = getI32( p );
    if ( consumed >= 0 ) this->capacity = consumed;

    uint32_t sum = 0;
    int count = 0;
    bool cells = true;
    for ( int i = 0; i < 10; i++ )
    {
        const uint16_t v = getU16( p + 10 + i * 2 );
        if ( ( v == UNKNOWN_16 ) || ( v == 0 ) ) continue;
        if ( v > 5000 ) cells = false;      //voltage of the whole battery
        sum += v;
        count++;
    }
    this->haveCellVoltage = cells && ( count > 0 );
    if ( this->haveCellVoltage ) this->cellVoltage = sum / count;

    this->updated |= MAVTELEM_BATTERY;
}

//=====================================================================
//=====================================================================
void HXMavlinkTelemetry::processVfrHud( const uint8_t* p )
{
    this->climb = roundLimited( getFloat( p + 12 ) * 100, -32768, 32767 );
    this->updated |= MAVTELEM_VARIO;

    this->airspeed = roundLimited( getFloat( p ) * 100, 0, 30000 );
    if ( this->airspeed >= 100 ) this->haveAirspeed = true;
    if ( this->haveAirspeed ) this->updated |= MAVTELEM_AIRSPEED;

    //INAV does not send GLOBAL_POSITION_INT without GPS, altitude is above home here.
    //In ArduPilot it is above sea level, but there is always GLOBAL_POSITION_INT.
    if ( !this->haveRelativeAltitude && ( this->now - this->firstHeartbeatTime >= GPS_WAIT_MS ) )
    {
        this->altitude = roundLimited( getFloat( p + 8 ) * 100, -1000000, 10000000 );
        this->updated |= MAVTELEM_ALTITUDE;
    }
}

//=====================================================================
//=====================================================================
void HXMavlinkTelemetry::setHome( int32_t latitude, int32_t longitude )
{
    //INAV sends zeros until home is set. Home which was found on arming is kept.
    if ( latitude == 0 && longitude == 0 )
    {
        if ( !this->homeIsGuess ) this->haveHome = false;
        return;
    }
    this->haveHome = true;
    this->homeIsGuess = false;
    this->homeLatitude = latitude;
    this->homeLongitude = longitude;
}

//=====================================================================
//=====================================================================
bool HXMavlinkTelemetry::isReadyToArm() const
{
    if ( this->stateNotReady || this->prearmFailed ) return false;
    return !this->haveUnableToArm || ( this->now - this->unableToArmTime >= UNABLE_TO_ARM_MS );
}

//=====================================================================
//=====================================================================
//See frskyGetFlightMode() in INAV:
//1 - ready to arm, 2 - not ready, 4 - armed
//10 - angle, 20 - horizon, 40 - manual
//100 - heading hold, 200 - altitude hold, 400 - position hold
//1000 - RTH, 2000 - waypoints, 8000 - course hold
//40000 - failsafe
uint32_t HXMavlinkTelemetry::getSportMode() const
{
    if ( !this->armed )
    {
        //the script shows other modes instead of "ready to arm"
        const uint32_t selected = this->mode == MODE_HORIZON ? 20 : ( this->mode == MODE_ACRO ) || ( this->mode == MODE_MANUAL ) ? 0 : 10;
        return selected + ( this->isReadyToArm() && ( !this->haveGPS || this->haveFix() ) ? 1 : 2 );
    }

    if ( this->failsafe ) return 40005;

    switch ( this->mode )
    {
        case MODE_ANGLE:        return 15;
        case MODE_HORIZON:      return 25;
        case MODE_MANUAL:       return 45;
        case MODE_ALTHOLD:      return 215;
        case MODE_POSHOLD:      return 615;
        case MODE_WAYPOINT:     return 2215;
        case MODE_RTH:          return 1215;
        case MODE_CRUISE:       return 8215;
        case MODE_COURSE_HOLD:  return 8015;
        default:                return 5;
    }
}

//=====================================================================
//=====================================================================
//The script knows only these texts
const char* HXMavlinkTelemetry::getFlightModeText() const
{
    if ( !this->armed )
    {
        if ( this->haveGPS && !this->haveFix() ) return "WAIT";
        return this->isReadyToArm() ? "OK" : "!ERR";
    }

    if ( this->failsafe ) return "!FS!";

    switch ( this->mode )
    {
        case MODE_ANGLE:        return "ANGL";
        case MODE_HORIZON:      return "HOR";
        case MODE_MANUAL:       return "MANU";
        case MODE_ALTHOLD:      return "AH";
        case MODE_POSHOLD:      return "HOLD";
        case MODE_WAYPOINT:     return "WP";
        case MODE_RTH:          return "RTH";
        case MODE_CRUISE:       return "CRUZ";
        case MODE_COURSE_HOLD:  return "CRSH";
        default:                return "ACRO";
    }
}

//=====================================================================
//=====================================================================
//See frskyGetGPSState() in INAV: satellites + 100 * accuracy (0..9, 9 is the best) + 1000 - fix + 2000 - home
uint32_t HXMavlinkTelemetry::getSportGPSState() const
{
    uint32_t accuracy;
    if ( this->haveEph )
    {
        const int steps = ( (int)this->eph - 51 ) / 50;
        accuracy = steps <= 0 ? 9 : steps >= 9 ? 0 : 9 - steps;
    }
    else
    {
        //the same estimation as the script does for CRSF
        const int count = this->satellites + 10 > 25 ? 25 : this->satellites + 10;
        accuracy = ( count * 36 + 50 ) / 100;
    }
    //eph is not HDOP in INAV. The script beeps if the digit is lower than 4.
    if ( this->haveFix() && ( accuracy < 4 ) ) accuracy = 4;

    return this->satellites + accuracy * 100 + ( this->haveFix() ? 1000 : 0 ) + ( this->haveHome ? 2000 : 0 );
}

//=====================================================================
//=====================================================================
//1/10000 of minute, flags: 0x80000000 - longitude, 0x40000000 - negative
static uint32_t encodeSportCoordinate( int32_t value, bool isLongitude )
{
    uint32_t v = value < 0 ? 0u - (uint32_t)value : (uint32_t)value;
    v = ( v + v / 2 ) / 25;
    if ( isLongitude ) v |= 0x80000000;
    if ( value < 0 ) v |= 0x40000000;
    return v;
}

uint32_t HXMavlinkTelemetry::getSportLatitude() const
{
    return encodeSportCoordinate( this->latitude, false );
}

uint32_t HXMavlinkTelemetry::getSportLongitude() const
{
    return encodeSportCoordinate( this->longitude, true );
}

//=====================================================================
//=====================================================================
uint32_t HXMavlinkTelemetry::getSportHomeDistance() const
{
    if ( !this->haveHome || !this->hadFix ) return 0;

    const float metersPerUnit = 0.0111319491f;  //1e-7 degree
    int64_t dLon = (int64_t)this->longitude - this->homeLongitude;
    if ( dLon > 1800000000 ) dLon -= 3600000000LL;
    if ( dLon < -1800000000 ) dLon += 3600000000LL;
    const float x = dLon * metersPerUnit * cosf( this->homeLatitude * 1e-7f * PI_F / 180 );
    const float y = ( (int64_t)this->latitude - this->homeLatitude ) * metersPerUnit;
    return lrintf( sqrtf( x * x + y * y ) );
}

//=====================================================================
//=====================================================================
//INAV: 0.1 degree, pitch is positive when the nose is down
int32_t HXMavlinkTelemetry::getSportPitch() const
{
    return roundLimited( -this->pitch * 1800 / PI_F, -1800, 1800 );
}

int32_t HXMavlinkTelemetry::getSportRoll() const
{
    return roundLimited( this->roll * 1800 / PI_F, -1800, 1800 );
}

//=====================================================================
//=====================================================================
//0...2*PI
static float normalizeYaw( float yaw )
{
    yaw = fmodf( yaw, 2 * PI_F );
    return yaw < 0 ? yaw + 2 * PI_F : yaw;
}

uint32_t HXMavlinkTelemetry::getSportHeading() const
{
    return roundLimited( normalizeYaw( this->yaw ) * 18000 / PI_F, 0, 36000 ) % 36000;
}

//=====================================================================
//=====================================================================
uint8_t HXMavlinkTelemetry::buildCRSF( uint8_t group, uint8_t* buffer ) const
{
    switch ( group )
    {
        case MAVTELEM_STATUS:
            return HXCRSFBuildFlightMode( buffer, this->getFlightModeText() );

        case MAVTELEM_BATTERY:
            if ( !this->haveVoltage ) return 0;
            return HXCRSFBuildBattery( buffer, ( this->voltage + 50 ) / 100, ( this->current + 5 ) / 10, this->capacity, this->haveRemaining ? this->remaining : 0 );

        case MAVTELEM_GPS:
        {
            //Altitude is above home, as in INAV: this sensor and altitude below have the same name in EdgeTX before 2.12
            HXCRSFGPS gps;
            gps.latitude = this->latitude;
            gps.longitude = this->longitude;
            gps.speed = ( (uint32_t)this->speed * 36 + 50 ) / 100;
            gps.heading = this->course;
            gps.altitude = this->altitude / 100;
            gps.satellites = this->satellites;
            return HXCRSFBuildGPS( buffer, gps );
        }

        case MAVTELEM_ATTITUDE:
            //The script expects yaw 0...2*PI, which is negative in EdgeTX after PI
            return HXCRSFBuildAttitude( buffer,
                roundLimited( -this->pitch * 10000, -31416, 31416 ),
                roundLimited( this->roll * 10000, -31416, 31416 ),
                (uint16_t)roundLimited( normalizeYaw( this->yaw ) * 10000, 0, 62831 ) );

        case MAVTELEM_ALTITUDE:
            return HXCRSFBuildAltitude( buffer, this->altitude );

        case MAVTELEM_VARIO:
            return HXCRSFBuildVario( buffer, this->climb );

        case MAVTELEM_AIRSPEED:
            return HXCRSFBuildAirspeed( buffer, ( (uint32_t)this->airspeed * 36 + 50 ) / 100 );

        default:
            return 0;
    }
}
