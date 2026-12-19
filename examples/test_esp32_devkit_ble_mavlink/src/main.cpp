/*
Test firmware for the BLEMAVLINK transmitter mode on a bare ESP32 devkit.

Runs ModeBLEMavlink with synthetic channels: CH1..CH4 sweep slowly between 1100 and 1900
with different periods, CH5..CH15 stay at 1500. Connect from the hx-esp32-cam-fpv GS
(Telemetry UART = "Bluetooth HXRC" or "Auto") and watch the RC stats on the GS;
the serial log (115200) prints BLE link statistics once per second.
*/

#include <Arduino.h>
#include <esp_task_wdt.h>
#include <ArduinoJson.h>

#include "modeBLEMavlink.h"
#include "hx_channels.h"

#define WDT_TIMEOUT_SECONDS 5

static DynamicJsonDocument profile(512);

//===================================================================================
//===================================================================================
// Starts the BLE MAVLink mode with an in-memory profile.
void setup()
{
  esp_task_wdt_init(WDT_TIMEOUT_SECONDS, true);
  esp_task_wdt_add(NULL);

  Serial.begin(115200);
  HXRCLOG.println("BLE MAVLink test start");

  deserializeJson(profile, "{\"transmitter_mode\":\"BLEMAVLINK\",\"ble_name\":\"HXRC\",\"packet_rate\":50}");

  ModeBase::currentModeHandler = &ModeBLEMavlink::instance;
  ModeBase::currentModeHandler->start(&profile, NULL);
}

//===================================================================================
//===================================================================================
// Returns a 1100...1900 triangle sweep with the given period.
static int16_t sweep(uint32_t t, uint32_t periodMs)
{
  uint32_t p = t % periodMs;
  uint32_t half = periodMs / 2;
  uint32_t v = p < half ? p : periodMs - p;
  return 1100 + (int16_t)(v * 800 / half);
}

//===================================================================================
//===================================================================================
// Feeds synthetic channels to the mode.
void loop()
{
  esp_task_wdt_reset();

  uint32_t t = millis();

  HXChannels channels;
  channels.isFailsafe = false;
  for ( int i = 0; i < HXRC_CHANNELS_COUNT; i++ )
  {
    channels.channelValue[i] = 1500;
  }
  channels.channelValue[0] = sweep(t, 4000);
  channels.channelValue[1] = sweep(t, 6000);
  channels.channelValue[2] = sweep(t, 8000);
  channels.channelValue[3] = sweep(t, 10000);
  //CH16 selects transmitter profile in ModeBase; a value below 950 selects none,
  //so the test never reboots into another profile
  channels.channelValue[15] = 850;

  ModeBase::currentModeHandler->loop(&channels, NULL, NULL);

  delay(1);
}
