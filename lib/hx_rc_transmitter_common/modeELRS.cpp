#include "modeELRS.h"

#include <esp_task_wdt.h>

//include for HXRCLOG usage
#include "HX_ESPNOW_RC_Common.h"

#include "txProfileManager.h"
#include "errorLog.h"

#define DEFAULT_RATE        250
#define DEFAULT_POWER       100
#define FREQUENCY_TRIM_MAX  100

#define STATS_PERIOD_MS     1000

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
    const int standard = rate >= 500 ? 128 : rate >= 250 ? 64 : rate >= 150 ? 32 : 16;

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
void ModeELRS::start( JsonDocument* json, HC06Interface* externalBTSerial )
{
    ModeBase::start( json, externalBTSerial );

    pinMode( LED_PIN, OUTPUT );
    this->lastStats = millis();
    this->radio.clearChannels();

    const char* phrase = (*json)["elrs_phrase"] | "";
    if ( !phrase[0] )
    {
        //do not send anything
        invalidParameter( "elrs_phrase" );
        return;
    }

    int rate = (*json)["elrs_rate"] | DEFAULT_RATE;
    if ( !ELRSTxProtocol::findRate( rate ) )
    {
        invalidParameter( "elrs_rate" );
        rate = DEFAULT_RATE;
    }

    int ratio = getTelemetryRatio( json, rate );

    const char* switchMode = (*json)["elrs_switch_mode"] | "WIDE";
    bool hybrid = strcmp( switchMode, "HYBRID" ) == 0;
    if ( !hybrid && ( strcmp( switchMode, "WIDE" ) != 0 ) ) invalidParameter( "elrs_switch_mode" );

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

    this->txPowerDbm = (uint8_t)( 10 * log10f( power ) + 0.5f );

    uint8_t uid[6];
    ELRSTxRadio::uidFromPhrase( phrase, uid );

    this->radio.setModelId( modelId );
    this->radio.setTrim( trim );

    esp_task_wdt_reset();

    if ( !this->radio.begin( uid, rate, ratio, hybrid, power ) )
    {
        ErrorLog::instance.write( "Unable to start ELRS radio\n" );
    }

    esp_task_wdt_reset();

    HXRCLOG.printf( "ELRS: %d Hz, telemetry 1:%d, %s switches, %d mW\n", rate, ratio, hybrid ? "hybrid" : "wide", power );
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

    if ( millis() - this->lastStats >= STATS_PERIOD_MS )
    {
        this->lastStats = millis();
        ELRSTxRadioStats stats;
        this->radio.getStats( &stats, true );
        HXRCLOG.printf( "ELRS packets:%u late:%u%s\n", stats.packets, stats.latePackets, channels->isFailsafe ? " RC transmitter FS!" : "" );
    }

    if ( haveToChangeProfile() )
    {
        rebootToRequestedProfile();
    }
}
