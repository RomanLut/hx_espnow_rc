#include <Arduino.h>

#include <stdio.h>
#include <stdarg.h>

#include <SPIFFS.h> 

#include <esp_task_wdt.h>

#include "HX_ESPNOW_RC_Master.h"
#if HXRC_LOG_ENABLED
#include <SoftwareSerial.h>
#endif
#include "HX_ESPNOW_RC_Version.h"
#include "HX_ESPNOW_RC_SerialBuffer.h"
#include "hx_sbus_decoder.h"

#include "txProfileManager.h"

#include "tx_config.h"
#include "HC06Interface.h"

#include "smartport.h"

#ifdef USE_SPORT
#include "radioInput.h"
#include "luaSettings.h"
#endif

#include "modeIdle.h"

#include "hx_channels.h"

#define WDT_TIMEOUT_SECONDS 3  

static HC06Interface externalBTSerial;

#if HXRC_LOG_ENABLED
SoftwareSerial softwareSerial;
#endif
#ifdef USE_SPORT
static RadioInput radioInput;
#else
static HXSBUSDecoder sbusDecoder;
#endif

//=====================================================================
//=====================================================================
void initLedPin()
{
  pinMode(LED_PIN,OUTPUT);
  digitalWrite(LED_PIN, LOW );
}

//=====================================================================
//=====================================================================
void setLed( bool value )
{
  digitalWrite(LED_PIN, value ? HIGH : LOW );
}


#if defined(USE_SPORT) && HXRC_LOG_ENABLED
//=====================================================================
//=====================================================================
int log_vprintf(const char *fmt, va_list args)
{
  char buffer[256];
  vsnprintf(buffer, 256, fmt, args);
  buffer[255] = 0;
  softwareSerial.print (buffer);
  return strlen(buffer);
}
#endif

//=====================================================================
//=====================================================================
void onOTAprogress( uint a, uint b )  
{
  esp_task_wdt_reset();
}

//=====================================================================
//=====================================================================
HardwareSerial* USBTelemetryOutputInit (int baudRate)
{
  /*
  serial0/serial - SPORT or CRSF
  serial1 - SBUS
  serial2 - bt
  softwareserial - usb debug
  */

#if HXRC_LOG_ENABLED
   softwareSerial.begin( 115200, SWSERIAL_8N1, -1, HC06_INTERFACE_TX_PIN );
   HXRCSetLogStream(&softwareSerial);
#endif

   Serial2.begin(baudRate, SERIAL_8N1, CP2102_TX_PIN, CP2102_RX_PIN);  

   return &Serial2;
} 

#ifdef USE_SPORT
//=====================================================================
//=====================================================================
bool CRSFTelemetryHandler( const uint8_t* frame, uint8_t size )
{
  return radioInput.sendCRSFFrame( frame, size );
}
#endif

//=====================================================================
//=====================================================================
void setup()
{
#if !HXRC_LOG_ENABLED
  esp_log_level_set("*", ESP_LOG_NONE);
#endif
  esp_task_wdt_init(WDT_TIMEOUT_SECONDS, true); //enable panic so ESP32 restarts
  esp_task_wdt_add(NULL); //add current thread to WDT watch

#ifdef USE_SPORT
#if HXRC_LOG_ENABLED
  softwareSerial.begin( 115200, SWSERIAL_8N1, -1, CP2102_RX_PIN );
  softwareSerial.enableIntTx(true);
  //esp_log_level_set("*", ESP_LOG_DEBUG);    
  esp_log_set_vprintf(&log_vprintf);
  HXRCSetLogStream( &softwareSerial );
#endif
#else
  Serial.begin(115200, SERIAL_8N1);  
  pinMode(SPORT_PIN,INPUT);
#endif

  HXRCLOG.print("Start, version ");
  HXRCLOG.println(HXRCGetVersion());

  initLedPin();

#ifdef USE_SPORT
  radioInput.init( USE_SERIAL1_RX_PIN, SPORT_PIN );
#else
  sbusDecoder.init(USE_SERIAL1_RX_PIN);
#endif

  setLed(true);

  externalBTSerial.init(&Serial2, HC06_INTERFACE_RX_PIN, HC06_INTERFACE_TX_PIN);

  SPIFFS.begin(true); //true -> format if mount failed

  ModeBase::USBTelemetryOutputInit = &USBTelemetryOutputInit;
#ifdef USE_SPORT
  ModeBase::CRSFTelemetryHandler = &CRSFTelemetryHandler;
  initLuaSettings();
#endif

  ModeBase::currentModeHandler = &ModeIdle::instance;
  ModeBase::currentModeHandler->start(NULL, &externalBTSerial);

  esp_task_wdt_reset();
}

#ifndef USE_SPORT
//=====================================================================
//=====================================================================
void  getChannelValues( HXSBUSDecoder* sbusDecoder, HXChannels* channelValues )
{
  channelValues-> isFailsafe = sbusDecoder->isFailsafe();
  for ( int i = 0; i < HXRC_CHANNELS_COUNT; i++)
  {
    channelValues->channelValue[i] = sbusDecoder->getChannelValueInRange( i, 1000, 2000);
  }

}
#endif

//=====================================================================
//=====================================================================
void loop()
{
  esp_task_wdt_reset();

#ifdef USE_SPORT
  radioInput.loop();
  processLuaSettings( radioInput );
  ModeBase::currentModeHandler->loop( radioInput.getChannels(), &externalBTSerial, radioInput.getSmartport() );
  radioInput.sendCRSFTelemetry();
#else
  sbusDecoder.loop();

  HXChannels channelValues;
  getChannelValues( &sbusDecoder, &channelValues );

  ModeBase::currentModeHandler->loop( &channelValues, &externalBTSerial, NULL );
#endif  
}
