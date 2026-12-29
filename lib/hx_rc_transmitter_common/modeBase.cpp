#include "modeBase.h"
#include "txProfileManager.h"

#include "HX_ESPNOW_RC_Master.h"

#include "modeEspNowRC.h"
#include "modeXiroMini.h"
#include "modeBLEGamepad.h"
#include "modeBLEMavlink.h"
#include "modeKYFPV.h"
#include "modeELRS.h"
#include "modeConfig.h"

#include "errorLog.h"

ModeBase* ModeBase::currentModeHandler;
int ModeBase::configSource = -1;

//Only change the profile selection. Preserve the actual CH16 value sent to the model.
void ModeBase::enterConfigUntilCH16Changes( int source )
{
    configSource = source;
}

ModeBase::TModeEventHandler ModeBase::eventHandler = NULL;
ModeBase::TDataflowEventHandler ModeBase::eventDataFlowHandler = NULL;
ModeBase::TUSBTelemetryOutputInit ModeBase::USBTelemetryOutputInit = NULL;
ModeBase::TCRSFTelemetryHandler ModeBase::CRSFTelemetryHandler = NULL;

//=====================================================================
//=====================================================================
//json can be NULL
void ModeBase::start(JsonDocument* json, HC06Interface* externalBTSerial)
{
    this->gotCH16ProfileTime = 0;
    this->CH16ProfileIndex = -1;

    if ( json )
    {
        this->initTelemetryOutput( json, externalBTSerial );
    }

    HXRCLOG.println("Waiting for CH16 profile");
}

//=====================================================================
//=====================================================================
void ModeBase::loop(
  const HXChannels* channels,
  HC06Interface* externalBTSerial,
  Smartport* sport
)
{
    if ( !channels->isFailsafe)
    {
        int s = getProfileIndexFromChannelValue(channels->channelValue[15]  );
        if ( s != configSource ) configSource = -1;
        else s = CONFIG_PROFILE_INDEX;

        if ( this->CH16ProfileIndex != s || !this->gotCH16ProfileTime )
        {
            HXRCLOG.print("Got profile:");
            HXRCLOG.println(s);

            this->CH16ProfileIndex = s;
            this->gotCH16ProfileTime = millis();
        }
    }
    else
    {
        this->gotCH16ProfileTime = 0;
    }

    unsigned long t = millis();
    unsigned long dt = t - this->lastCycleTime;
    this->lastCycleTime = t;

    if ( dt > 10 )
    {
        HXRCLOG.print("!Cycle time:");
        HXRCLOG.println(dt);
    }

    if ( sport != NULL )
    {
        sport->setR9PWR( this->txPowerDbm );
        sport->setProfileId( TXProfileManager::instance.getCurrentProfileIndex()>=0? TXProfileManager::instance.getCurrentProfileIndex() : 255 );
        sport->setDebug1( dt>5000? 5000 : 0 );

        if ( t - this->lastLuaTelemetryTime >= HXLUA_PERIOD_MS )
        {
            this->lastLuaTelemetryTime = t;
            const int profile = TXProfileManager::instance.getCurrentProfileIndex();
            HXLuaTelemetry telemetry;
            memset( &telemetry, 0, sizeof( telemetry ) );
            telemetry.profile = profile >= 0 ? profile : HXLUA_NO_PROFILE;
            this->getLuaTelemetry( &telemetry, sport );
            sport->setLuaTelemetry( telemetry );
        }

        sport->loop();
    }
}

//=====================================================================
//=====================================================================
boolean ModeBase::haveStableCH16ProfileSelection()
{
    return (this->gotCH16ProfileTime!=0) && ((millis() - this->gotCH16ProfileTime)> 1000) && (this->CH16ProfileIndex>=0);
}

//=====================================================================
//=====================================================================
boolean ModeBase::haveToChangeProfile()
{
    return this->haveStableCH16ProfileSelection() && (this->CH16ProfileIndex != TXProfileManager::instance.getCurrentProfileIndex() );
}

//=====================================================================
//=====================================================================
void ModeBase::startRequestedProfile( HC06Interface* externalBTSerial )
{
    HXRCLOG.print("Starting profile index=");
    HXRCLOG.println( CH16ProfileIndex );

    TXProfileManager::instance.setCurrentProfileIndex(CH16ProfileIndex);

    JsonDocument* json = TXProfileManager::instance.getCurrentProfile();

    if ( json )
    {
        const char* modeName = (*json)["transmitter_mode"] | "";

        if ( strcmp( modeName, ModeConfig::name ) == 0)
        {
            ModeBase::currentModeHandler = &ModeConfig::instance;
        }
        else if ( strcmp( modeName, ModeEspNowRC::name ) == 0)
        {
            ModeBase::currentModeHandler = &ModeEspNowRC::instance;
        }
        else if ( strcmp( modeName, ModeBLEGamepad::name ) == 0)
        {
            ModeBase::currentModeHandler = &ModeBLEGamepad::instance;
        }
        else if ( strcmp( modeName, ModeBLEMavlink::name ) == 0)
        {
            ModeBase::currentModeHandler = &ModeBLEMavlink::instance;
        }
        else if ( strcmp( modeName, ModeXiroMini::name ) == 0)
        {
            ModeBase::currentModeHandler = &ModeXiroMini::instance;
        }
        else if ( strcmp( modeName, ModeKYFPV::name ) == 0)
        {
            ModeBase::currentModeHandler = &ModeKYFPV::instance;
        }
        else if ( strcmp( modeName, ModeELRS::name ) == 0)
        {
            ModeBase::currentModeHandler = &ModeELRS::instance;
        }
        else
        {
            ErrorLog::instance.write("Unknown mode: ");
            ErrorLog::instance.write(modeName);
            ErrorLog::instance.write("\n");
        }

        ModeBase::currentModeHandler->start(json, externalBTSerial);
    }
}

//=====================================================================
//=====================================================================
void ModeBase::initTelemetryOutput( JsonDocument* json, HC06Interface* externalBTSerial )
{
    this->USBSerialTelemetryOutput = (*json)["usb_serial_telemetry_output"] | false;

    this->USBSerialBaudRate = (*json)["usb_serial_baudrate"] | 115200;
    if ( this->USBSerialBaudRate <= 0 )
    {
        ErrorLog::instance.write("Invalid USBSerial rate:");
        ErrorLog::instance.write((*json)["usb_serial_baudrate"] | "");
        ErrorLog::instance.write("\n");
    }

    if (this->USBSerialTelemetryOutput)
    {
        this->usbTelemetryOutputSerial = ModeBase::USBTelemetryOutputInit(this->USBSerialBaudRate);
    }
}


//=====================================================================
//=====================================================================
void ModeBase::rebootToRequestedProfile()
{
    HXRCLOG.print( "Rebooting to profile" );
    HXRCLOG.println( CH16ProfileIndex );
    delay(100);

    ESP.restart();
    delay(10000);
}

//=====================================================================
//=====================================================================
int ModeBase::getProfileIndexFromChannelValue( int value)
{
    //1001 => 51 / 100 = 0
    //1049 => 99 / 100 = 0
    //1050 => 100 / 100 = 1
    //1100 => 150 / 100 = 1
    //1149 => 199 / 100 = 1
    //1200 => 250 / 100 = 2 
    //...
    //1300 => 3
    //...
    //1900 => 9
    //1950...2000 => 9, there is no profile 11
    return min( (int)((value - 1000 + 50) / 100), CONFIG_PROFILE_INDEX );
}

//=====================================================================
//=====================================================================
void ModeBase::fire( const char* event )
{
    HXRCLOG.print("Event:");
    HXRCLOG.println(event);
    if (ModeBase::eventHandler)
    {
        ModeBase::eventHandler(event);
    }
}

//=====================================================================
//=====================================================================
void ModeBase::fireDataflowEvent()
{
    if (ModeBase::eventDataFlowHandler)
    {
        ModeBase::eventDataFlowHandler();
    }
}
