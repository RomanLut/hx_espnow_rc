#pragma once

#define USE_SERIAL1_RX_PIN 27  //input pin for Serial1 ( SBUS decoder )
#define SPORT_PIN 18 //S.Port pin of the module bay, Serial0. SBUS mode: SPORT output. CRSF mode: channels and telemetry, half duplex

#define CP2102_RX_PIN  1  //if we use Serial0 for SPORT, we setup software serial to output to USB
#define CP2102_TX_PIN  3  //

#define HC06_INTERFACE_RX_PIN  35
#define HC06_INTERFACE_TX_PIN  32

//when SPORT support is enabled:
//- protocol of RC transmitter, SBUS or CRSF, is detected automatically (see radioInput.h). Without SPORT support, SBUS only.
//- UART0 TX and RX pins are remaped from USB to SPORT_PIN
//- UART0 initialized to 57600 baud rate for SPORT, or to detected baud rate for CRSF
//- Software UART 115200 is created and attached to USB
//- esp_log_set_vprintf() redirects ESP logging library to software uart
//- HXRCLOG is set to SoftwareSerial
#define USE_SPORT

//= Dependent definitions ========================================================
#ifdef USE_SPORT 
#else
#endif

/*
//=====================================================================
//=====================================================================
void HXRCGetLogStream(const char *fmt, va_list args)
{
  char buffer[256];
  vsnprintf(buffer, 256, fmt, args);
  buffer[255] = 0;
  Serial.print ("Redirected:");
  Serial.print (buffer);

  return strlen(buffer);
}

*/

