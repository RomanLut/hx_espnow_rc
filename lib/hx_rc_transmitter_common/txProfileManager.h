#pragma once

#include <Arduino.h> 
#include <ArduinoJson.h>

#define LED_PIN 2  //LED pin of ESP32. REVIEW: this def does not belong here

#define CONFIG_PROFILE_INDEX 9

#define JSON_BUFFER_SIZE 16384
#define JSON_SPARE_SIZE 1024    //for changes of the loaded profile

//=====================================================================
//=====================================================================
class TXProfileManager
{
private:
  int currentProfileIndex;
  DynamicJsonDocument json;

  void loadConfig( int profileIndex );
  void readConfig( int profileIndex );
  void loadConfigProfile();
public:

  static TXProfileManager instance;  

  TXProfileManager();

  JsonDocument* getCurrentProfile();
  int getCurrentProfileIndex();
  void setCurrentProfileIndex(int index);
};
