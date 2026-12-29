#include "radioInput.h"

#include "HX_ESPNOW_RC_Common.h"
#include "HX_ESPNOW_RC_Version.h"

#define SIGNAL_LOST_MS          1000    //search for protocol again
#define LOOP_PAUSE_MS           100     //loop() was not called in time, signal is not lost
#define TELEMETRY_PERIOD_MS     100     //link statistics

//values of this module are shown again, if flight controller does not send them
#define FLIGHT_MODE_TIMEOUT_MS  5000
#define BATTERY_TIMEOUT_MS      5000

//quality of CRSF connection in the log, once per 2 seconds
//#define CRSF_LOG_STATISTICS

#define CRSF_DEVICE_NAME        "HX ESPNOW RC"

//=====================================================================
//=====================================================================
RadioInput::RadioInput()
{
    this->protocol = PROTOCOL_NONE;
    this->lastSignalTime = 0;
    this->lastLoopTime = 0;
    this->lastTelemetryTime = 0;
    this->telemetryCycle = 0;
    this->lastFlightModeTime = millis() - FLIGHT_MODE_TIMEOUT_MS;
    this->lastBatteryTime = millis() - BATTERY_TIMEOUT_MS;
}

//=====================================================================
//=====================================================================
void RadioInput::init( int sbusPin, int sportPin )
{
    this->sportPin = sportPin;
    this->sbusDecoder.init( sbusPin );

    this->channels.isFailsafe = true;
    for ( int i = 0; i < HXRC_CHANNELS_COUNT; i++ )
    {
        this->channels.channelValue[i] = this->sbusDecoder.getChannelValueInRange( i, 1000, 2000 );
    }

    this->setProtocol( PROTOCOL_NONE );
}

//=====================================================================
//=====================================================================
void RadioInput::setProtocol( Protocol protocol )
{
    this->protocol = protocol;

    //UART0 is used either for Smartport or for CRSF
    if ( protocol == PROTOCOL_SBUS )
    {
        this->crsfPort.end();
        this->sport.init( &Serial, this->sportPin );
        HXRCLOG.println( "RC transmitter: SBUS" );
    }
    else if ( protocol == PROTOCOL_CRSF )
    {
        HXRCLOG.printf( "RC transmitter: CRSF, baudrate %u%s\n", this->crsfPort.getBaudRate(), this->crsfPort.isInverted() ? ", inverted" : "" );
    }
    else
    {
        this->sport.end();
        if ( !this->crsfPort.begin( UART_NUM_0, this->sportPin, CRSF_DEVICE_NAME, HXRCGetVersionNumber() ) )
        {
            HXRCLOG.println( "Unable to start CRSF" );
        }
        HXRCLOG.println( "RC transmitter: searching for SBUS or CRSF" );
    }
}

//=====================================================================
//=====================================================================
void RadioInput::readChannels()
{
    if ( this->protocol == PROTOCOL_SBUS )
    {
        this->channels.isFailsafe = this->sbusDecoder.isFailsafe();
        for ( int i = 0; i < HXRC_CHANNELS_COUNT; i++ )
        {
            this->channels.channelValue[i] = this->sbusDecoder.getChannelValueInRange( i, 1000, 2000 );
        }
    }
    else if ( this->protocol == PROTOCOL_CRSF )
    {
        uint16_t values[CRSF_CHANNELS_COUNT];
        bool haveChannels = this->crsfPort.getChannels( values );
        this->channels.isFailsafe = !haveChannels || this->crsfPort.isFailsafe();
        if ( haveChannels )
        {
            for ( int i = 0; i < HXRC_CHANNELS_COUNT; i++ )
            {
                this->channels.channelValue[i] = map( constrain( values[i], CRSF_CHANNEL_MIN, CRSF_CHANNEL_MAX ), CRSF_CHANNEL_MIN, CRSF_CHANNEL_MAX, 1000, 2000 );
            }
        }
    }
    else
    {
        this->channels.isFailsafe = true;
    }
}

//=====================================================================
//=====================================================================
void RadioInput::loop()
{
    this->sbusDecoder.loop();

    //SBUS decoder is out of failsafe after several correct packets
    bool haveSBUS = !this->sbusDecoder.isFailsafe();
    bool haveCRSF = this->crsfPort.isStarted() && this->crsfPort.isConnected();
    unsigned long t = millis();

    //start of a transmitter mode takes up to 2 seconds
    unsigned long pause = t - this->lastLoopTime;
    if ( pause > LOOP_PAUSE_MS ) this->lastSignalTime += pause;
    this->lastLoopTime = t;

    if ( this->protocol == PROTOCOL_NONE )
    {
        if ( haveCRSF || haveSBUS )
        {
            this->lastSignalTime = t;
            this->setProtocol( haveCRSF ? PROTOCOL_CRSF : PROTOCOL_SBUS );
        }
    }
    else if ( this->protocol == PROTOCOL_SBUS ? haveSBUS : haveCRSF )
    {
        this->lastSignalTime = t;
    }
    else if ( t - this->lastSignalTime >= SIGNAL_LOST_MS )
    {
        this->setProtocol( PROTOCOL_NONE );
    }

    this->readChannels();

#ifdef CRSF_LOG_STATISTICS
    static unsigned long lastLogTime = 0;
    if ( t - lastLogTime >= 2000 )
    {
        lastLogTime = t;
        HXCRSFPort::Stats stats = this->crsfPort.getStats();
        HXRCLOG.printf( "CRSF %u%s: frames:%u bad bytes:%u late:%u overflows:%u answers:%u%s\n", this->crsfPort.getBaudRate(), haveCRSF ? "" : " searching",
            stats.frames, stats.badBytes, stats.lateFrames, stats.overflows, stats.answers, this->channels.isFailsafe ? " FS" : "" );
    }
#endif
}

//=====================================================================
//=====================================================================
//RC transmitter shows a negative value
static int8_t negativeDbm( uint32_t value )
{
    return -(int8_t)( value > 127 ? 127 : value );
}

//=====================================================================
//=====================================================================
void RadioInput::sendCRSFTelemetry()
{
    if ( this->protocol != PROTOCOL_CRSF ) return;

    unsigned long t = millis();
    if ( t - this->lastTelemetryTime < TELEMETRY_PERIOD_MS ) return;
    this->lastTelemetryTime = t;
    this->telemetryCycle++;

    uint8_t frame[CRSF_FRAME_SIZE_MAX];
    uint32_t value;

    //Link quality is set by every mode which has a connection.
    //Smartport names are from the point of view of this module: "RX" values come from receiver.
    if ( this->sport.takeSportValue( SVI_RSSI, &value ) )
    {
        HXCRSFLinkStatistics stats;
        memset( &stats, 0, sizeof( stats ) );
        stats.upLinkQuality = value > 100 ? 100 : value;
        if ( this->sport.takeSportValue( SVI_RX_RSSI_DBM, &value ) ) stats.upRSSIDbm = negativeDbm( value );
        stats.upRSSI2Dbm = stats.upRSSIDbm;
        if ( this->sport.takeSportValue( SVI_RX_SNR, &value ) ) stats.upSNR = (int8_t)value;
        if ( this->sport.takeSportValue( SVI_R9_PWR_ID, &value ) ) stats.txPowerDbm = value;
        if ( this->sport.takeSportValue( SVI_RSSI_DBM, &value ) ) stats.downRSSIDbm = negativeDbm( value );
        if ( this->sport.takeSportValue( SVI_RX_RSSI, &value ) ) stats.downLinkQuality = value > 100 ? 100 : value;
        if ( this->sport.takeSportValue( SVI_SNR, &value ) ) stats.downSNR = (int8_t)value;
        this->crsfPort.setTelemetry( frame, HXCRSFBuildLinkStatistics( frame, stats ) );
    }

    if ( this->sport.takeSportValue( SVI_ALTITUDE, &value ) )
    {
        this->crsfPort.setTelemetry( frame, HXCRSFBuildAltitude( frame, (int32_t)value ) );
    }

    //statistics for Lua script. All words are set at once.
    if ( this->sport.takeSportValue( SVI_LUA_FIRST, &value ) )
    {
        uint32_t words[HXLUA_WORDS_COUNT] = { value };
        for ( int i = 1; i < HXLUA_WORDS_COUNT; i++ ) this->sport.takeSportValue( SVI_LUA_FIRST + i, &words[i] );
        this->crsfPort.setTelemetry( frame, HXLuaTelemetryBuildCRSF( words, frame ) );
    }

    //slow values, twice per second
    if ( this->telemetryCycle % 5 == 0 )
    {
        //A1 and A2 are shown as value/10, the same as in Smartport with disabled ratio
        uint32_t a1, a2;
        bool haveA1 = this->sport.takeSportValue( SVI_A1, &a1 );
        bool haveA2 = this->sport.takeSportValue( SVI_A2, &a2 );
        bool haveVFAS = this->sport.takeSportValue( SVI_VFAS, &value );
        //battery of flight controller is shown instead of A1 and A2
        if ( ( haveA1 || haveA2 || haveVFAS ) && ( millis() - this->lastBatteryTime >= BATTERY_TIMEOUT_MS ) )
        {
            uint16_t voltage = haveVFAS ? value / 10 : haveA1 ? a1 : 0;
            this->crsfPort.setTelemetry( frame, HXCRSFBuildBattery( frame, voltage, haveA2 ? a2 : 0 ) );
        }

        //flight mode of flight controller is shown instead of the profile
        if ( this->sport.takeSportValue( SVI_PROFILE_ID, &value ) && ( millis() - this->lastFlightModeTime >= FLIGHT_MODE_TIMEOUT_MS ) )
        {
            char text[16];
            if ( value < 255 )
            {
                snprintf( text, sizeof( text ), "Profile %u", (unsigned)value + 1 );
            }
            else
            {
                strcpy( text, "No profile" );
            }
            this->crsfPort.setTelemetry( frame, HXCRSFBuildFlightMode( frame, text ) );
        }
    }
}

//=====================================================================
//=====================================================================
bool RadioInput::sendCRSFFrame( const uint8_t* frame, uint8_t size )
{
    if ( this->protocol != PROTOCOL_CRSF ) return false;

    if ( frame[2] == CRSF_FRAMETYPE_FLIGHT_MODE ) this->lastFlightModeTime = millis();
    if ( frame[2] == CRSF_FRAMETYPE_BATTERY ) this->lastBatteryTime = millis();
    this->crsfPort.setTelemetry( frame, size );
    return true;
}
