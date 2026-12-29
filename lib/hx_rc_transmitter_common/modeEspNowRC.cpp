#include <Arduino.h>
#include <ArduinoOTA.h>
#include <esp_task_wdt.h>

#include "modeEspNowRC.h"
#include "txProfileManager.h"
#include "errorLog.h"

#include "HX_ESPNOW_RC_Slave.h"

#include "hx_crsf_protocol.h"

ModeEspNowRC ModeEspNowRC::instance;
const char* ModeEspNowRC::name = "ESPNOW";

//=====================================================================
//=====================================================================
ModeEspNowRC::ModeEspNowRC() : hxrcTelemetrySerial(&hxrcMaster)
{

}

//=====================================================================
//=====================================================================
void ModeEspNowRC::start( JsonDocument* json, HC06Interface* externalBTSerial )
{
    ModeBase::start( json, externalBTSerial );

    JsonDocument* profile = TXProfileManager::instance.getCurrentProfile();

    this->LRMode = (*profile)["espnow_long_range_mode"] | false;

    //Used in external module only. DIY controller has neither Smartport nor CRSF.
    this->mavlink2sport = (*profile)["mavlink2sport"] | true;
    this->mavlink2crsf = (*profile)["mavlink2crsf"] | true;
    this->mavlinkTelemetry.reset();
    this->linkCounters.reset();
    this->lastMavlinkCountTime = millis();
    this->lastMavlinkCount = 0;

    HXRCConfig config(
            (*profile)["espnow_channel"] | 3,
            (*profile)["espnow_key"] | 0,
            this->LRMode,
            -1, false);

    if ( this->LRMode ) 
    {
      HXRCLOG.print("LR Mode=true\n");
    }
    else
    {
      HXRCLOG.print("LR Mode=false\n");
    }

    String pktRate = (*profile)["packet_rate"] | "";
    if ( pktRate == "MAX" )
    {
        config.packetRatePeriodMS = HXRCConfig::PACKET_RATE_MAX;
    }
    else if ( pktRate != "" )
    {
        int pktRateInt = (*profile)["packet_rate"].as<int>() | 0;
        if ( pktRateInt > 0 )
        {
            config.packetRatePeriodMS = 1000 / pktRateInt;
        }
        else
        {
            ErrorLog::instance.write("Invalid packet rate:");
            ErrorLog::instance.write(pktRate.c_str());
            ErrorLog::instance.write("\n");
        }
    }

    String phyRate = (*profile)["phy_rate"] | "";
    if ( phyRate == "250K" )
    {
        config.wifiPhyRate = WIFI_PHY_RATE_LORA_250K;
    }
    else if ( phyRate == "500K" )
    {
        config.wifiPhyRate = WIFI_PHY_RATE_LORA_500K;
    }
    else if ( phyRate == "1M" )
    {
        config.wifiPhyRate = WIFI_PHY_RATE_1M_L;
    }
    else if ( phyRate == "2M" )
    {
        config.wifiPhyRate = WIFI_PHY_RATE_2M_L;
    }
    else if ( phyRate == "5M" )
    {
        config.wifiPhyRate = WIFI_PHY_RATE_5M_L;
    }
    else if ( phyRate == "11M" )
    {
        config.wifiPhyRate = WIFI_PHY_RATE_11M_L;
    }
    else if ( phyRate != "" )
    {
        ErrorLog::instance.write("Invalid phy rate:");
        ErrorLog::instance.write(phyRate.c_str());
        ErrorLog::instance.write("\n");
    }

    this->hxrcMaster.init(config);

    esp_task_wdt_reset();

    if ( (*profile)["ap_name"].as<const char*>() )
    {
        WiFi.softAP(
            (*profile)["ap_name"], 
            (*profile)["ap_password"] | "", 
            (*profile)["espnow_channel"] | 3);  //for ESPNOW RC mode, have to use channel configured for espnow rc

        ArduinoOTA.begin();  
    }

    esp_task_wdt_reset();

    this->lastStats = millis();
    this->lastFailsafe = true;
}


int ci = 0;
const char* m = "QUICK FOX JUMPS OVER THE LAZY DOG\n";

//=====================================================================
//=====================================================================
void ModeEspNowRC::processIncomingTelemetry(HC06Interface* externalBTSerial)
{
/*
      uint8_t c = hxrcTelemetrySerial.read();
      Serial.write( m[ci] );
      ci++;
      if ( m[ci] == 0 ) ci = 0;
*/      

  uint8_t buffer[256];

  if ( USBSerialTelemetryOutput )
  {
    //we do not call this->hxrcTelemetrySerial.getAvailable() as flushIn() is called explicitly
    
    int avOut = this->usbTelemetryOutputSerial->availableForWrite();

    while ( avOut > 0)
    {
      int count = hxrcTelemetrySerial.readUpTo( buffer, avOut > 256 ? 256 : avOut );
      if ( count == 0 ) break;
/*
  for ( int i =0; i < count; i++ )
  {
    buffer[i] = ci++;
  }
*/
/*
      static uint8_t b=0;
      for ( int i=0; i < count; i++ )
      {
          if ( buffer[i] != b++ )
          {
              b = buffer[i] + 1;
              hxrcMaster.getReceiverStats().onInvalidPacket();
          }
      }
*/
      this->usbTelemetryOutputSerial->write( buffer, count );
      this->parseTelemetry( buffer, count );

      avOut = this->usbTelemetryOutputSerial->availableForWrite();
    }
  }
  else
  {
    while ( this->hxrcTelemetrySerial.getAvailable() > 0 && externalBTSerial->availableForWrite() > 0)
    {
      uint8_t c = hxrcTelemetrySerial.read();
      externalBTSerial->write( c );
      this->parseTelemetry( &c, 1 );
    }
  }


/*
  while ( externalBTSerial->availableForWrite() > 0)
  {
    externalBTSerial->write(m[ci]);
    ci++;
    if ( m[ci]==0) ci=0;
  }
*/
}

//=====================================================================
//=====================================================================
void ModeEspNowRC::parseTelemetry( const uint8_t* data, int size )
{
  if ( !this->mavlink2sport && !this->mavlink2crsf ) return;

  unsigned long t = millis();
  while ( size-- > 0 ) this->mavlinkTelemetry.push( *data++, t );
}

//=====================================================================
//=====================================================================
//Translate MAVLink of flight controller to telemetry of RC transmitter
void ModeEspNowRC::sendMavlinkTelemetry( Smartport* sport )
{
  const uint8_t updated = this->mavlinkTelemetry.takeUpdated();
  if ( updated == 0 ) return;

  if ( sport != NULL && sport->isStarted() )
  {
    if ( !this->mavlink2sport ) return;

    const HXMavlinkTelemetry& m = this->mavlinkTelemetry;

    if ( updated & MAVTELEM_STATUS ) sport->setSportValue( SVI_MODE, m.getSportMode() );

    if ( updated & MAVTELEM_BATTERY )
    {
      if ( m.hasVoltage() ) sport->setVFAS( m.getSportVoltage() );
      if ( m.hasCellVoltage() ) sport->setSportValue( SVI_CELL_VOLTAGE, m.getSportCellVoltage() );
      if ( m.hasCurrent() ) sport->setSportValue( SVI_CURRENT, m.getSportCurrent() );
      if ( m.hasRemaining() ) sport->setSportValue( SVI_FUEL, m.getSportFuel() );
    }

    if ( updated & MAVTELEM_GPS )
    {
      sport->setSportValue( SVI_GPS_STATE, m.getSportGPSState() );
      sport->setSportValue( SVI_HOME_DISTANCE, m.getSportHomeDistance() );
      sport->setSportValue( SVI_GPS_SPEED, m.getSportGPSSpeed() );
      if ( m.hasPosition() )
      {
        sport->setSportValue( SVI_LATITUDE, m.getSportLatitude() );
        sport->setSportValue( SVI_LONGITUDE, m.getSportLongitude() );
        sport->setSportValue( SVI_GPS_ALTITUDE, (uint32_t)m.getSportGPSAltitude() );
        sport->setSportValue( SVI_GPS_COURSE, m.getSportCourse() );
      }
    }

    if ( updated & MAVTELEM_ATTITUDE )
    {
      sport->setSportValue( SVI_PITCH, (uint32_t)m.getSportPitch() );
      sport->setSportValue( SVI_ROLL, (uint32_t)m.getSportRoll() );
      sport->setSportValue( SVI_HEADING, m.getSportHeading() );
    }

    if ( updated & MAVTELEM_ALTITUDE ) sport->setAltitude( (uint32_t)m.getSportAltitude() );
    if ( updated & MAVTELEM_VARIO ) sport->setSportValue( SVI_VARIO, (uint32_t)m.getSportVario() );
    if ( updated & MAVTELEM_AIRSPEED ) sport->setSportValue( SVI_AIRSPEED, m.getSportAirspeed() );
  }
  else if ( this->mavlink2crsf && ModeBase::CRSFTelemetryHandler )
  {
    uint8_t frame[CRSF_FRAME_SIZE_MAX];
    for ( int i = 0; i < MAVTELEM_GROUPS_COUNT; i++ )
    {
      if ( !( updated & ( 1 << i ) ) ) continue;
      const uint8_t size = this->mavlinkTelemetry.buildCRSF( 1 << i, frame );
      //the handler ignores the frame if RC transmitter does not use CRSF
      if ( size > 0 ) ModeBase::CRSFTelemetryHandler( frame, size );
    }
  }
}

//=====================================================================
//=====================================================================
void ModeEspNowRC::getLuaTelemetry( HXLuaTelemetry* telemetry, Smartport* sport )
{
  HXRCTransmitterStats& up = hxrcMaster.getTransmitterStats();
  HXRCReceiverStats& down = hxrcMaster.getReceiverStats();
  const unsigned long t = millis();

  telemetry->mode = HXLUA_MODE_ESPNOW;
  telemetry->connected = !down.isFailsafe();

  telemetry->up.quality = up.getRSSI();
  telemetry->up.rssi = down.getRemoteRSSIDbm();
  telemetry->up.noise = down.getRemoteNoiseFloor();
  telemetry->up.snr = down.getRemoteSNR();
  telemetry->up.speed = min( up.getTelemetrySendSpeed(), (uint32_t)0xFFFF );

  telemetry->down.quality = down.getRSSI();
  telemetry->down.rssi = up.getRSSIDbm();
  telemetry->down.noise = up.getNoiseFloor();
  telemetry->down.snr = up.getSNR();
  telemetry->down.speed = min( down.getTelemetryReceivedSpeed(), (uint32_t)0xFFFF );

  HXLuaLinkCounters::Sample sample;
  sample.sent = up.packetsSentTotal + up.packetsNotSentInTime;
  sample.acknowledged = up.packetsAcknowledged;
  sample.received = down.packetsReceived;
  sample.lost = down.packetsLost;
  sample.resent = down.packetsRetransmit;
  sample.crcErrors = down.packetsCRCError;
  this->linkCounters.update( sample, telemetry->connected, t );
  this->linkCounters.fill( telemetry );

  const HXMavlinkTelemetry& m = this->mavlinkTelemetry;
  telemetry->conversion = sport->isStarted() ? this->mavlink2sport : this->mavlink2crsf;
  telemetry->mavlinkVersion = m.getVersion();
  telemetry->mavlinkConverted = m.getConvertedCount();
  telemetry->mavlinkReceived = m.getConvertedCount() + m.getIgnoredCount();
  telemetry->mavlinkCrcErrors = min( m.getCrcErrorsCount(), (uint32_t)0xFFFF );
  telemetry->mavlinkRate = HXLuaGetRate( telemetry->mavlinkReceived - this->lastMavlinkCount, t - this->lastMavlinkCountTime );
  this->lastMavlinkCount = telemetry->mavlinkReceived;
  this->lastMavlinkCountTime = t;
}

//=====================================================================
//=====================================================================
void ModeEspNowRC::fillOutgoingTelemetry(HC06Interface* externalBTSerial)
{
  while ( (externalBTSerial->available() > 0) && (hxrcTelemetrySerial.getAvailableForWrite() > 0) )
  {
    uint8_t c = externalBTSerial->read();
    //HXRCLOG.print(char(c));
    hxrcTelemetrySerial.write(c);
  }
  
}


//=====================================================================
//=====================================================================
void ModeEspNowRC::setChannels( const HXChannels* channels )
{
    if (!channels->isFailsafe)
    {
        //15 channels
        for ( int i = 0; i < HXRC_CHANNELS_COUNT-1; i++ )
        {
          uint16_t r = channels->channelValue[i];
          //if ( i == 3 ) HXRCLOG.println(r);
          hxrcMaster.setChannelValue( i, r );
        }
    }

    //use channel 16 to transmit failsafe flag (SBUS signal lost)
    hxrcMaster.setChannelValue( 15, channels->isFailsafe ? 1 : 0 );
}


//=====================================================================
//=====================================================================
void ModeEspNowRC::loop(
        const HXChannels* channels,
        HC06Interface* externalBTSerial,
        Smartport* sport
    )
{
//int t1 = millis();

  ModeBase::loop(channels, externalBTSerial, sport);

  setChannels(channels);

  hxrcTelemetrySerial.flushIn();


  processIncomingTelemetry(externalBTSerial);  //2ms 
  sendMavlinkTelemetry(sport);


  fillOutgoingTelemetry( externalBTSerial);
  hxrcTelemetrySerial.flushOut();

  hxrcMaster.loop();
  hxrcMaster.updateLed( LED_PIN, true );  //LED_PIN is not inverted. Pass"inverted" flag so led is ON in idle mode

  if (millis() - lastStats > 1000)
  {
    lastStats = millis();
    hxrcMaster.getTransmitterStats().printStats();
    hxrcMaster.getReceiverStats().printStats();
    if ( channels->isFailsafe) HXRCLOG.print("RC transmitter FS!\n");
  }

  if ( this->lastFailsafe != hxrcMaster.getReceiverStats().isFailsafe() )
  {
    this->lastFailsafe = hxrcMaster.getReceiverStats().isFailsafe();
    this->fire( this->lastFailsafe ? EVENT_DISCONNECTED : EVENT_CONNECTED );  
  } 

  if ( sport != NULL )
  {
    sport->setRSSI(hxrcMaster.getTransmitterStats().getRSSI());
    sport->setRSSIDbm( hxrcMaster.getTransmitterStats().getRSSIDbm() );
    sport->setNoiseFloor(hxrcMaster.getTransmitterStats().getNoiseFloor());
    sport->setSNR(hxrcMaster.getTransmitterStats().getSNR());

    sport->setRXRSSI(hxrcMaster.getReceiverStats().getRSSI());
    sport->setRXRSSIDbm( hxrcMaster.getReceiverStats().getRemoteRSSIDbm() );
    sport->setRXNoiseFloor(hxrcMaster.getReceiverStats().getRemoteNoiseFloor());
    sport->setRXSNR(hxrcMaster.getReceiverStats().getRemoteSNR());

    sport->setA1(hxrcMaster.getA1());
    sport->setA2(hxrcMaster.getA2());

    sport->setDebug2(hxrcMaster.getTransmitterStats().getRate()>=0? hxrcMaster.getTransmitterStats().getRate():255);
    sport->setDebug3(hxrcMaster.getTransmitterStats().getSuccessfulPacketRate());

    sport->loop();
  }

  if ( hxrcMaster.getReceiverStats().isFailsafe() && (*TXProfileManager::instance.getCurrentProfile())["ap_name"].as<const char*>() )
  {
    ArduinoOTA.handle();  
  }

  if ( !hxrcMaster.getReceiverStats().isFailsafe() )
  {
    this->fireDataflowEvent();
  }

  if ( haveToChangeProfile() )
  {
    rebootToRequestedProfile();
  }

/*
t1 = millis() - t1;
if ( t1 > 1 )
{
    HXRCLOG.print("!Time:");
    HXRCLOG.println(t1);
}
*/
}
