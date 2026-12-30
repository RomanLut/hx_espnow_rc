#include "modeELRS.h"

#include <esp_task_wdt.h>

//include for HXRCLOG usage
#include "HX_ESPNOW_RC_Common.h"

#include "hx_crsf_protocol.h"

#include "txProfileManager.h"
#include "errorLog.h"

#define DEFAULT_RATE        250
#define DEFAULT_POWER       100
#define FREQUENCY_TRIM_MAX  100

#define STATS_PERIOD_MS     1000
#define LINK_PERIOD_MS      100     //link statistics for RC transmitter
#define OUTPUT_LINK_PERIOD_MS 240   //link statistics and channels for HC-06 or USB serial. The period is the same as in ExpressLRS

#define APPLY_WAIT_MS       10000   //for the link after the profile was saved
#define APPLY_BLIND_MS      1000    //the same, if there is no telemetry
#define APPLY_ANNOUNCE_MS   1000

#define TRIM_SAMPLES_MIN    600     //100ms each. The crystal has to warm up
#define TRIM_AVERAGE        100     //samples
#define TRIM_MAGIC          0x454C5254

//Result of measurement for configuration mode. It survives reboot, but not power off.
//It is not saved to flash, because writing to flash stops the radio.
typedef struct
{
    uint32_t magic;
    int32_t profileIndex;
    int32_t trim;               //which was used
    int32_t error;              //ppm
    uint32_t check;
} TrimRecord;

RTC_NOINIT_ATTR static TrimRecord trimRecord;

ModeELRS ModeELRS::instance;
const char* ModeELRS::name = "ELRS";

//=====================================================================
//=====================================================================
void ModeELRS::invalidParameter( const char* name )
{
    ErrorLog::instance.write( "Invalid " );
    ErrorLog::instance.write( name );
    ErrorLog::instance.write( "\n" );
}

//=====================================================================
//=====================================================================
//0 - no telemetry
int ModeELRS::getTelemetryRatio( JsonDocument* json, int rate )
{
    //"Std" ratio of ExpressLRS
    const int standard = rate >= 333 ? 128 : rate >= 250 ? 64 : rate >= 100 ? 32 : 16;

    JsonVariant value = (*json)["elrs_telemetry"];
    if ( value.isNull() || ( value == "STD" ) ) return standard;
    if ( value == "OFF" ) return 0;

    int ratio = value | -1;
    if ( ( ratio >= 2 ) && ( ratio <= 128 ) && ( ( ratio & ( ratio - 1 ) ) == 0 ) ) return ratio;

    invalidParameter( "elrs_telemetry" );
    return standard;
}

//=====================================================================
//=====================================================================
//"Full" rates have their own switch modes. As in ExpressLRS, a mode is kept if only the rate was changed: WIDE - 8CH, HYBRID - 16CH.
ELRSSwitchMode ModeELRS::getSwitchMode( JsonDocument* json, int rate )
{
    const char* value = (*json)["elrs_switch_mode"] | "WIDE";
    if ( ( strcmp( value, "WIDE" ) == 0 ) || ( strcmp( value, "8CH" ) == 0 ) ) return ELRS_SWITCHES_WIDE;
    if ( ( strcmp( value, "HYBRID" ) == 0 ) || ( strcmp( value, "16CH" ) == 0 ) ) return ELRS_SWITCHES_HYBRID;
    if ( strcmp( value, "12CH" ) == 0 ) return ELRSTxProtocol::isFull( ELRSTxProtocol::findRate( rate ) ) ? ELRS_SWITCHES_12CH : ELRS_SWITCHES_WIDE;

    invalidParameter( "elrs_switch_mode" );
    return ELRS_SWITCHES_WIDE;
}

//=====================================================================
//=====================================================================
static uint32_t getTrimRecordCheck()
{
    return ~( trimRecord.magic ^ ( (uint32_t)trimRecord.profileIndex << 24 ) ^ ( (uint32_t)trimRecord.trim << 12 ) ^ (uint32_t)trimRecord.error );
}

//=====================================================================
//=====================================================================
void ModeELRS::updateTrimProposal( const ELRSTelemetryState& state )
{
    if ( !state.connected ) return;

    const float error = state.freqOffset / 2440.0f;
    this->trimSamples++;
    this->trimError += ( error - this->trimError ) / min( this->trimSamples, TRIM_AVERAGE );
    if ( this->trimSamples < TRIM_SAMPLES_MIN ) return;

    trimRecord.magic = TRIM_MAGIC;
    trimRecord.profileIndex = TXProfileManager::instance.getCurrentProfileIndex();
    trimRecord.trim = this->trim;
    trimRecord.error = lrintf( this->trimError );
    trimRecord.check = getTrimRecordCheck();
}

//=====================================================================
//=====================================================================
String ModeELRS::getTrimProposal()
{
    if ( ( trimRecord.magic != TRIM_MAGIC ) || ( trimRecord.check != getTrimRecordCheck() ) ) return "null";

    char s[100];
    snprintf( s, sizeof( s ), "{\"profile\":%d,\"error\":%d,\"used\":%d,\"value\":%d}",
        (int)trimRecord.profileIndex + 1, (int)trimRecord.error, (int)trimRecord.trim,
        (int)constrain( (int)( trimRecord.trim + trimRecord.error ), -FREQUENCY_TRIM_MAX, FREQUENCY_TRIM_MAX ) );
    return s;
}

//=====================================================================
//=====================================================================
void ModeELRS::start( JsonDocument* json, HC06Interface* externalBTSerial )
{
    ModeBase::start( json, externalBTSerial );

    pinMode( LED_PIN, OUTPUT );
    this->lastStats = millis();
    this->lastLinkTime = millis();
    this->lastOutputLinkTime = millis();
    this->wasConnected = false;
    this->modelMismatch = false;
    this->haveStatistics = false;
    this->trimError = 0;
    this->trimSamples = 0;
    this->applyState = APPLY_NONE;
    this->radio.clearChannels();

    this->startRadio( json );
}

//=====================================================================
//=====================================================================
int ModeELRS::getRate( JsonDocument* json )
{
    const int rate = (*json)["elrs_rate"] | DEFAULT_RATE;
    return ELRSTxProtocol::findRate( rate ) ? rate : DEFAULT_RATE;
}

//=====================================================================
//=====================================================================
void ModeELRS::applySettings( JsonDocument* json )
{
    this->applyJson = json;
    this->applyTime = millis();
    this->applyConnected = this->wasConnected;
    this->applyState = APPLY_WAIT;
}

//=====================================================================
//=====================================================================
//Receiver stays on its rate until power off, so it has to hear about the new rate while it is still connected.
//Saving of the profile has just stopped the radio for a while: wait until the link works again.
void ModeELRS::processApply()
{
    if ( this->applyState == APPLY_NONE ) return;

    const int rate = getRate( this->applyJson );
    const unsigned long elapsed = millis() - this->applyTime;

    if ( this->radio.isRunning() && ( rate != this->rateHz ) )
    {
        if ( this->applyState == APPLY_WAIT )
        {
            //without telemetry it is not known if there is a receiver
            const bool ready = this->applyConnected ? this->wasConnected && ( (int32_t)( this->radio.getLastTelemetryTime() - this->applyTime ) > 0 ) : elapsed >= APPLY_BLIND_MS;
            if ( !ready && ( elapsed < APPLY_WAIT_MS ) ) return;

            this->radio.announceRate( rate );
            this->applyTime = millis();
            this->applyState = APPLY_ANNOUNCE;
            return;
        }
        if ( !this->radio.isRateAnnounced() && ( elapsed < APPLY_ANNOUNCE_MS ) ) return;
    }

    this->applyState = APPLY_NONE;
    this->trimError = 0;
    this->trimSamples = 0;

    //Memory for telemetry can not be extended while the radio is used. Do not go on without telemetry.
    const bool haveMemory = !this->radio.isRunning() || !getTelemetryRatio( this->applyJson, rate ) || this->radio.haveTelemetryMemory( rate );
    if ( !haveMemory || !this->startRadio( this->applyJson ) ) this->rebootToRequestedProfile();
}

//=====================================================================
//=====================================================================
//Returns false if the radio or its telemetry is not started
bool ModeELRS::startRadio( JsonDocument* json )
{
    const char* phrase = (*json)["elrs_phrase"] | "";
    if ( !phrase[0] )
    {
        //do not send anything
        invalidParameter( "elrs_phrase" );
        return true;
    }

    int rate = (*json)["elrs_rate"] | DEFAULT_RATE;
    if ( !ELRSTxProtocol::findRate( rate ) )
    {
        invalidParameter( "elrs_rate" );
        rate = DEFAULT_RATE;
    }

    int ratio = getTelemetryRatio( json, rate );

    const ELRSSwitchMode switchMode = getSwitchMode( json, rate );

    int power = (*json)["elrs_power"] | DEFAULT_POWER;
    if ( !ELRSTxRadio::isPowerSupported( power ) )
    {
        invalidParameter( "elrs_power" );
        power = DEFAULT_POWER;
    }

    int modelId = (*json)["elrs_model_id"] | -1;
    if ( ( modelId < -1 ) || ( modelId > 63 ) )
    {
        invalidParameter( "elrs_model_id" );
        modelId = -1;
    }

    int trim = (*json)["elrs_frequency_trim"] | 0;
    if ( abs( trim ) > FREQUENCY_TRIM_MAX )
    {
        invalidParameter( "elrs_frequency_trim" );
        trim = 0;
    }

    this->rateHz = rate;
    this->rateCode = ELRSTxProtocol::findRate( rate )->code;
    this->txPowerDbm = (uint8_t)( 10 * log10f( power ) + 0.5f );

    uint8_t uid[6];
    ELRSTxRadio::uidFromPhrase( phrase, uid );

    this->radio.setModelId( modelId );
    this->trim = trim;
    this->radio.setTrim( trim );

    esp_task_wdt_reset();

    bool ok = false;
    if ( !this->radio.begin( uid, rate, ratio, switchMode, power ) )
    {
        ErrorLog::instance.write( "Unable to start ELRS radio\n" );
    }
    else if ( ratio && !this->radio.isTelemetryEnabled() )
    {
        ErrorLog::instance.write( "ELRS telemetry: not enough memory\n" );
    }
    else
    {
        ok = true;
    }

    esp_task_wdt_reset();

    static const char* const names[2][3] = { { "WIDE", "HYBRID", "" }, { "8CH", "16CH", "12CH" } };
    HXRCLOG.printf( "ELRS: %d Hz, telemetry 1:%d, %s, %d mW\n", rate, ratio, names[ELRSTxProtocol::isFull( ELRSTxProtocol::findRate( rate ) )][switchMode], power );
    return ok;
}

//=====================================================================
//=====================================================================
void ModeELRS::setChannels( ELRSTxRadio* radio, const HXChannels* channels )
{
    static_assert( ELRS_CHANNELS_COUNT == HXRC_CHANNELS_COUNT, "channels count" );

    //1000...2000 => 172...1811
    uint16_t values[ELRS_CHANNELS_COUNT];
    for ( int i = 0; i < ELRS_CHANNELS_COUNT; i++ )
    {
        int v = constrain( channels->channelValue[i], 1000, 2000 ) - 1000;
        values[i] = 172 + ( v * ( 1811 - 172 ) + 500 ) / 1000;
    }
    radio->setChannels( values );
}

//=====================================================================
//=====================================================================
//On - transmitting, slow blinking - no channels from RC controller, fast blinking - error
void ModeELRS::updateLed( bool haveChannels )
{
    unsigned long t = millis();
    bool on = !this->radio.isRunning() ? ( t & 128 ) != 0 : haveChannels || ( ( t & 512 ) != 0 );
    digitalWrite( LED_PIN, on ? HIGH : LOW );
}

//=====================================================================
//=====================================================================
void ModeELRS::getLinkStatistics( const ELRSTelemetryState& state, HXCRSFLinkStatistics* stats )
{
    memset( stats, 0, sizeof( *stats ) );
    stats->upRSSIDbm = state.uplink.rssi1;
    stats->upRSSI2Dbm = state.uplink.rssi2;
    stats->antenna = state.uplink.antenna;
    //RC transmitter considers link lost if 0
    stats->upLinkQuality = state.connected && state.haveUplink ? state.uplink.linkQuality : 0;
    stats->upSNR = state.uplink.snr;
    stats->rate = this->rateCode;
    stats->txPowerDbm = this->txPowerDbm;
    stats->downRSSIDbm = state.downRssi;
    stats->downLinkQuality = state.downLinkQuality;
    stats->downSNR = state.downSnr;
}

//=====================================================================
//=====================================================================
//CRSF frame for HC-06, or for USB serial if it is enabled in the profile.
//The frame is dropped if there is no space for the whole frame: do not block the loop and do not send a part of it.
void ModeELRS::outputFrame( uint8_t* frame, uint8_t size, HC06Interface* externalBTSerial )
{
    frame[0] = CRSF_ADDRESS_FLIGHT_CONTROLLER;  //sync byte, always 0xC8 on serial port. It is not included in CRC.

    if ( this->USBSerialTelemetryOutput )
    {
        if ( this->usbTelemetryOutputSerial->availableForWrite() >= size ) this->usbTelemetryOutputSerial->write( frame, size );
    }
    else if ( externalBTSerial->availableForWrite() >= size )
    {
        for ( int i = 0; i < size; i++ ) externalBTSerial->write( frame[i] );
    }
}

//=====================================================================
//=====================================================================
void ModeELRS::outputLinkStatistics( const ELRSTelemetryState& state, HC06Interface* externalBTSerial )
{
    HXCRSFLinkStatistics stats;
    this->getLinkStatistics( state, &stats );

    uint8_t frame[CRSF_FRAME_SIZE_MAX];
    const uint8_t size = HXCRSFBuildLinkStatistics( frame, stats );
    this->outputFrame( frame, size, externalBTSerial );
}

//=====================================================================
//=====================================================================
//Channels as they reach flight controller. Their number and resolution depend on the switch mode.
void ModeELRS::outputChannels( HC06Interface* externalBTSerial )
{
    static_assert( ELRS_CHANNELS_COUNT == CRSF_CHANNELS_COUNT, "channels count" );

    uint16_t channels[ELRS_CHANNELS_COUNT];
    if ( !this->radio.getReceivedChannels( channels ) ) return;

    uint8_t frame[CRSF_FRAME_SIZE_MAX];
    const uint8_t size = HXCRSFBuildChannels( frame, channels );
    this->outputFrame( frame, size, externalBTSerial );
}

//=====================================================================
//=====================================================================
//Link statistics for RC transmitter
void ModeELRS::sendLinkStatistics( const ELRSTelemetryState& state, Smartport* sport )
{
    HXCRSFLinkStatistics stats;
    this->getLinkStatistics( state, &stats );

    uint8_t frame[CRSF_FRAME_SIZE_MAX];
    if ( ModeBase::CRSFTelemetryHandler && ModeBase::CRSFTelemetryHandler( frame, HXCRSFBuildLinkStatistics( frame, stats ) ) ) return;

    if ( sport != NULL )
    {
        //Smartport names are from the point of view of this module: "RX" values come from receiver.
        sport->setRSSI( stats.upLinkQuality );
        if ( stats.upLinkQuality > 0 )
        {
            sport->setRXRSSIDbm( -( stats.antenna ? stats.upRSSI2Dbm : stats.upRSSIDbm ) );
            sport->setRXSNR( max( 0, (int)stats.upSNR ) );
            sport->setRXRSSI( stats.downLinkQuality );
            sport->setRSSIDbm( -stats.downRSSIDbm );
            sport->setSNR( max( 0, (int)stats.downSNR ) );
        }
    }
}

//=====================================================================
//=====================================================================
//Noise and counters are not available
void ModeELRS::getLuaTelemetry( HXLuaTelemetry* telemetry, Smartport* sport )
{
    ELRSTelemetryState state;
    this->radio.getTelemetry( &state );
    HXCRSFLinkStatistics stats;
    this->getLinkStatistics( state, &stats );

    telemetry->mode = HXLUA_MODE_ELRS;
    telemetry->connected = stats.upLinkQuality > 0;
    if ( !telemetry->connected ) return;

    telemetry->up.quality = stats.upLinkQuality;
    telemetry->up.rssi = -( stats.antenna ? stats.upRSSI2Dbm : stats.upRSSIDbm );
    telemetry->up.snr = stats.upSNR;
    telemetry->down.quality = stats.downLinkQuality;
    telemetry->down.rssi = -stats.downRSSIDbm;
    telemetry->down.snr = stats.downSNR;
}

//=====================================================================
//=====================================================================
//Telemetry of flight controller
void ModeELRS::processFrames( HC06Interface* externalBTSerial, Smartport* sport )
{
    static_assert( ELRS_FRAME_SIZE_MAX <= CRSF_FRAME_SIZE_MAX, "frame size" );

    uint8_t frame[CRSF_FRAME_SIZE_MAX];
    int size = this->radio.takeTelemetryFrame( frame );
    if ( ( size == 0 ) || !HXCRSFIsFrameValid( frame, size ) ) return;

    this->outputFrame( frame, size, externalBTSerial );

    frame[0] = CRSF_ADDRESS_RADIO;
    if ( ModeBase::CRSFTelemetryHandler && ModeBase::CRSFTelemetryHandler( frame, size ) ) return;

    if ( sport != NULL )
    {
        uint16_t voltage, current;
        if ( HXCRSFParseBattery( frame, &voltage, &current ) )
        {
            sport->setVFAS( voltage * 10 );
            sport->setA2( min( (int)current, 255 ) );
        }

        int32_t altitude;
        if ( HXCRSFParseAltitude( frame, &altitude ) ) sport->setAltitude( (uint32_t)altitude );
    }
}

//=====================================================================
//=====================================================================
void ModeELRS::loop(
        const HXChannels* channels,
        HC06Interface* externalBTSerial,
        Smartport* sport
    )
{
    ModeBase::loop( channels, externalBTSerial, sport );

    if ( channels->isFailsafe )
    {
        //receiver has to detect failsafe
        this->radio.clearChannels();
    }
    else
    {
        setChannels( &this->radio, channels );
    }

    this->updateLed( !channels->isFailsafe );

    ELRSTelemetryState state;
    this->radio.getTelemetry( &state );
    this->modelMismatch = state.connected && state.haveUplink && !state.uplink.modelMatch;

    if ( this->wasConnected != state.connected )
    {
        this->wasConnected = state.connected;
        this->fire( state.connected ? EVENT_CONNECTED : EVENT_DISCONNECTED );
    }
    if ( state.connected ) this->fireDataflowEvent();

    //link statistics are not sent before the first connection
    if ( state.haveUplink ) this->haveStatistics = true;
    if ( this->haveStatistics && ( millis() - this->lastLinkTime >= LINK_PERIOD_MS ) )
    {
        this->lastLinkTime = millis();
        this->updateTrimProposal( state );
        this->sendLinkStatistics( state, sport );
    }
    if ( this->haveStatistics && ( millis() - this->lastOutputLinkTime >= OUTPUT_LINK_PERIOD_MS ) )
    {
        this->lastOutputLinkTime = millis();
        this->outputLinkStatistics( state, externalBTSerial );
        this->outputChannels( externalBTSerial );
    }
    this->processFrames( externalBTSerial, sport );
    this->processApply();

#if HXRC_LOG_ENABLED
    if ( millis() - this->lastStats >= STATS_PERIOD_MS )
    {
        this->lastStats = millis();
        ELRSTxRadioStats stats;
        this->radio.getStats( &stats, true );
        HXRCLOG.printf( "ELRS packets:%u late:%u%s", stats.packets, stats.latePackets, channels->isFailsafe ? " RC transmitter FS!" : "" );
        if ( state.connected )
        {
            HXRCLOG.printf( " LQ:%u RSSI:%d telemetry:%u/%u lost:%u RSSI:%d freq:%.1fppm", state.uplink.linkQuality, state.uplink.antenna ? state.uplink.rssi2 : state.uplink.rssi1, stats.telemetryPackets, stats.telemetrySlots, stats.telemetryLost, state.downRssi, state.freqOffset / 2440.0f );
        }
        HXRCLOG.println();
    }
#endif

    if ( haveToChangeProfile() )
    {
        rebootToRequestedProfile();
    }
}
