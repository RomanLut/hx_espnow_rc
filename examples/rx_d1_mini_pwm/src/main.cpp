#include <Arduino.h>
#include "HX_ESPNOW_RC_Slave.h"
#include "HX_ESPNOW_RC_ReceiverSettings.h"
#include "rx_config.h"

#include <Servo.h>
#include <ArduinoOTA.h>

HXRCSlave hxrcSlave;

unsigned long lastStats = millis();
unsigned long telemetryTime = millis();
unsigned long analogReadTime = millis();
unsigned long failsafeStart = 0;
unsigned long idleStart = 0;
uint16_t battSum = 0;
uint16_t adcFiltered = 0;
bool lowBattery = false;
unsigned long lowBatteryStart = 0;
bool beepActive = false;
uint16_t beepDuty = 0;

bool servoOutputsAttached = false;
bool PWMOutputsAttached = false;
Servo servos[TOTAL_CHANNELS];
const uint8_t servoPins[TOTAL_CHANNELS] = SERVO_PINS;
const uint8_t pwmPins[TOTAL_CHANNELS] = PWM_PINS;
const uint8_t discretePins[TOTAL_CHANNELS] = DISCRETE_PINS;
const bool invertChannels[TOTAL_CHANNELS] = INVERT_CHANNELS;

struct HDriverPins
{
  uint8_t forward;
  uint8_t reverse;
};
const HDriverPins hdriverPins[TOTAL_CHANNELS] = HDRIVER_PINS;

//=====================================================================
//=====================================================================
uint16_t getOutputChannelValue(const HXRCChannels& channels, uint8_t index)
{
  uint16_t value = constrain(channels.getChannelValue(index), 1000, 2000);
  if (invertChannels[index])
  {
    value = 3000 - value;
  }
  return value;
}


//=====================================================================
//=====================================================================
void processIncomingTelemetry()
{
  uint8_t buffer[100];

  for ( int j = 0; j < 10; j++ )
  {
    uint16_t returnedSize = hxrcSlave.getIncomingTelemetry( 100, buffer );
    if ( returnedSize == 0 ) break;

    //process incoming telemetry here
  }
}

//=====================================================================
//=====================================================================
void fillOutgoingTelemetry()
{
  unsigned long t = millis();
  if ( t - telemetryTime > 100 )
  {
    telemetryTime = t;
  
    /*
    //write outgoing teemetry here
    if ( hxrcSlave.sendOutgoingTelemetry( buffer, len ))
    {
      outgoingTelVal = v;
      rateCounter += len;
    }
    */
  }
}

//=====================================================================
//=====================================================================
void attachServoOutputs(bool force)
{
  if ( !force && servoOutputsAttached ) return;
  servoOutputsAttached = true;

  for (uint8_t i = 0; i < TOTAL_CHANNELS; i++ )
  {
    if (servoPins[i] != NOPIN)
    {
      servos[i].attach(servoPins[i]);
    }
  }
}

//=====================================================================
//=====================================================================
void detachServoOutputs()
{
  if ( !servoOutputsAttached ) return;
  servoOutputsAttached = false;

  for (uint8_t i = 0; i < TOTAL_CHANNELS; i++ )
  {
    if (servoPins[i] != NOPIN)
    {
      servos[i].detach();
      digitalWrite(servoPins[i], LOW );  
    }
  }
}

//=====================================================================
//=====================================================================
void updateServoOutputs()
{
  static uint8_t counter = 0;

  if ( hxrcSlave.getReceiverStats().isFailsafe() || lowBattery )
  {
    if ( servoOutputsAttached )
    {
      detachServoOutputs();
      servoOutputsAttached = false;
    }
  }
  else
  {
    bool b = servoOutputsAttached;
    attachServoOutputs(false);

    HXRCChannels channels = hxrcSlave.getChannels();
    
    for (uint8_t i = 0; i < TOTAL_CHANNELS; i++ )
    {
      counter++;
      if (counter == TOTAL_CHANNELS) counter = 0;

      if (servoPins[counter] != NOPIN)
      {
        //calling Servo.writeMicroseconds() continuously will produce delay up to 20ms on each call,
        //because waveform generator will wait until previous settings are applied.
        //so avoid redundand calls to writeMicroseconds()
        uint16_t value = getOutputChannelValue(channels, counter);
        if ( servos[counter].readMicroseconds() != value )
        {
          servos[counter].writeMicroseconds(value);

          //in any case, update up to 1 servo at a time. 20 ms per servo is quite slow.
          //but if we just attached all servos after failsave (b == false), write all.
          if ( b ) break;
        }
      }
    }
  }
}

//=====================================================================
//=====================================================================
void calibrateESCs()
{
  bool flags[] = CALIBRATE_ESC_PINS;

  bool anyFlagSet = false;
  for (uint8_t i = 0; i < TOTAL_CHANNELS; i++ )
  {
    anyFlagSet |= flags[i];
  }
  if ( !anyFlagSet) return;

  for (uint8_t i = 0; i < TOTAL_CHANNELS; i++ )
  {
    if ( !flags[i] ) continue;
    servos[i].attach(servoPins[i]);
    servos[i].write(2000);
  }

  delay(5000);

  for (uint8_t i = 0; i < TOTAL_CHANNELS; i++ )
  {
    if ( !flags[i] ) continue;
    servos[i].attach(servoPins[i]);
    servos[i].write(1000);
  }

  delay(1000);
}

//=====================================================================
//=====================================================================
void attachPWMPins()
{
  if ( PWMOutputsAttached ) return;
  PWMOutputsAttached = true;
  
  analogWriteFreq( OUTPUT_PWM_FREQ_HZ );
  analogWriteResolution(10);
  
  for (uint8_t i = 0; i < TOTAL_CHANNELS; i++ )
  {
    if ((pwmPins[i] != NOPIN))
    {
      analogWrite( pwmPins[i], 0);
    }
  }
}

//=====================================================================
//=====================================================================
void attachPWMPinsBeep( bool force )
{
  if ( !force && !PWMOutputsAttached ) return;
  PWMOutputsAttached = false;
  
  analogWriteFreq( BEEP_FREQ );
  analogWriteResolution(10);
  
  for (uint8_t i = 0; i < TOTAL_CHANNELS; i++ )
  {
    if ((pwmPins[i] != NOPIN))
    {
      analogWrite( pwmPins[i], 0);
    }
  }
}

//=====================================================================
//=====================================================================
void writeBeepDutyValue( bool b, bool highVolume )
{
  beepActive = b;
  beepDuty = b ? (highVolume? BEEP_DUTY_VALUE_HIGH : BEEP_DUTY_VALUE):0;

  for (uint8_t i = 0; i < TOTAL_CHANNELS; i++ )
  {
    if (pwmPins[i] != NOPIN)
    {
      analogWrite(pwmPins[i], beepDuty);
    }
    if ((hdriverPins[i].forward != NOPIN) && (hdriverPins[i].reverse != NOPIN))
    {
      analogWrite(hdriverPins[i].forward, beepDuty);
      analogWrite(hdriverPins[i].reverse, 0);
    }
  }
}

//=====================================================================
//=====================================================================
void processBeep()
{
  bool b = false;
  bool high = false;

  bool fs = hxrcSlave.getReceiverStats().isFailsafe();
  
  if ( hxrcSlave.getReceiverStats().isFailsafe() ) 
  {
    if ( failsafeStart == 0 ) 
    {
      failsafeStart = millis();
    } 

    if ((millis() - failsafeStart) >= FAILSAFE_BEEP_DELAY_MS)
    {
      if ( (millis() % 3000) < 100 ) 
      {
        b = true;
      }
    }
  }
  else
  {
    failsafeStart = 0;
  }

  if ( (idleStart != 0) && ((millis() - idleStart) > IDLE_BEEP_DELAY_MS))
  {
      if ( (millis() % 3000) < 100 ) 
      {
        b |= true;
      }
  }

  if ( !fs && (MOTOR_BEEPER_CH >= 0) )
  {
    HXRCChannels channels = hxrcSlave.getChannels();
    if ( getOutputChannelValue(channels, MOTOR_BEEPER_CH) >= 1750) 
    {
      if ( (millis() % 3000) < 100 ) 
      {
        b |= true;
        high = true;
      }
    }
  }

  writeBeepDutyValue(b, high);
}

//=====================================================================
//=====================================================================
void updatePWMOutputs()
{
  if (lowBattery)
  {
    idleStart = 0;
    attachPWMPins();
    for (uint8_t i = 0; i < TOTAL_CHANNELS; i++ )
    {
      if (pwmPins[i] != NOPIN)
      {
        analogWrite(pwmPins[i], 0 );
      }
    }
    return;
  }

  bool fs = hxrcSlave.getReceiverStats().isFailsafe();
  HXRCChannels channels = hxrcSlave.getChannels();

  bool canBeep = true;

  for (uint8_t i = 0; i < TOTAL_CHANNELS; i++ )
  {
    if (pwmPins[i] != NOPIN)
    {
      if ( !fs && (getOutputChannelValue(channels, i) >= PWM_CH_MIN )) 
      {
        canBeep = false;
        break;
      }
    }

    if ((hdriverPins[i].forward != NOPIN))
    {
      if ( !fs && (
        (getOutputChannelValue(channels, i) >= (1500 + H_BRIDGE_DEADBAND_US)) || 
        (getOutputChannelValue(channels, i) <= (1500 - H_BRIDGE_DEADBAND_US))) 
      )
      {
        canBeep = false;
        break;
      }
    }

  }

  if ( canBeep )
  {
    if ( !fs && (idleStart == 0) )
    {
      idleStart = millis(); 
    }
    attachPWMPinsBeep(false);
    processBeep();
  }
  else
  {
    idleStart = 0;

    attachPWMPins();

    for (uint8_t i = 0; i < TOTAL_CHANNELS; i++ )
    {
      if (pwmPins[i] != NOPIN)
      {
        uint16_t value = getOutputChannelValue(channels, i);
        if ( value < PWM_CH_MIN ) 
        {
          analogWrite(pwmPins[i], 0 );  
        }
        else
        {
          analogWrite(pwmPins[i], map(value, 1000, 2000, 0, 1023 ) );  
        }
      }
    }
  }

}

//=====================================================================
//=====================================================================
void attachHDriverPins()
{
  //Use dedicated PWM frequency for H-bridge outputs (global for all analogWrite)
  analogWriteFreq(OUTPUT_PWM_FREQ_HZ);
  analogWriteResolution(10);

  for (uint8_t i = 0; i < TOTAL_CHANNELS; i++ )
  {
    if ((hdriverPins[i].forward != NOPIN) && (hdriverPins[i].reverse != NOPIN))
    {
      analogWrite( hdriverPins[i].forward, 0 );
      analogWrite( hdriverPins[i].reverse, 0 );
    }
  }
}

//=====================================================================
//=====================================================================
void updateHDriverOutputs()
{
  HXRCChannels channels = hxrcSlave.getChannels();
  bool fs = hxrcSlave.getReceiverStats().isFailsafe();

  for (uint8_t i = 0; i < TOTAL_CHANNELS; i++ )
  {
    uint8_t fwd = hdriverPins[i].forward;
    uint8_t rev = hdriverPins[i].reverse;

    if ((fwd == NOPIN) || (rev == NOPIN)) continue;

    if (beepActive && !lowBattery)
    {
      analogWrite(fwd, beepDuty);
      analogWrite(rev, 0);
      continue;
    }

    if (fs || lowBattery)
    {
      analogWrite(fwd, 0);
      analogWrite(rev, 0);
      continue;
    }

    uint16_t value = getOutputChannelValue(channels, i);
    int16_t v = (int16_t)value - 1500;
    int16_t mag = abs(v);

    if (mag < H_BRIDGE_DEADBAND_US)
    {
      int brake = ( getOutputChannelValue(channels, MOTOR_BEEPER_CH) >= 1750) ? 1023 : 0;
      analogWrite(fwd, brake);
      analogWrite(rev, brake);
      continue;
    }

    mag = constrain(mag, 0, 500);
    uint16_t duty = map(mag, 0, 500, 0, 1023);

    if (v > 0)
    {
      analogWrite(fwd, duty);
      analogWrite(rev, 0);
    }
    else
    {
      analogWrite(fwd, 0);
      analogWrite(rev, duty);
    }
  }
}

//=====================================================================
//=====================================================================
void updateDiscreteOutputs()
{
  if( hxrcSlave.getReceiverStats().isFailsafe() || lowBattery ) return;

  HXRCChannels channels = hxrcSlave.getChannels();

  for (uint8_t i = 0; i < TOTAL_CHANNELS; i++ )
  {
    if (discretePins[i] != NOPIN)
    {
      digitalWrite(discretePins[i], getOutputChannelValue(channels, i)>1200? HIGH : LOW );  
    }
  }
}

//=====================================================================
//=====================================================================
//write zeros to all outputs
void zeroOutputs()
{
  for (uint8_t i = 0; i < TOTAL_CHANNELS; i++ )
  {
    if (servoPins[i] != NOPIN)      { pinMode(servoPins[i], OUTPUT );      digitalWrite(servoPins[i], LOW );  }
    if (pwmPins[i] != NOPIN)        { pinMode(pwmPins[i], OUTPUT );        digitalWrite(pwmPins[i], LOW );    }
    if (discretePins[i] != NOPIN)   { pinMode(discretePins[i], OUTPUT );   digitalWrite(discretePins[i], LOW );}
    if (hdriverPins[i].forward != NOPIN) { pinMode(hdriverPins[i].forward, OUTPUT ); digitalWrite(hdriverPins[i].forward, LOW ); }
    if (hdriverPins[i].reverse != NOPIN) { pinMode(hdriverPins[i].reverse, OUTPUT ); digitalWrite(hdriverPins[i].reverse, LOW ); }
  }
}

//=====================================================================
//=====================================================================
void setup()
{
#if defined(DEBUG_LOOP_PIN)
    pinMode(DEBUG_LOOP_PIN, OUTPUT );  
    digitalWrite(DEBUG_LOOP_PIN, LOW );  
#endif

  zeroOutputs();

  Serial.begin(115200);
  Serial.println("Start");

  const auto radioSettings = HXRCReceiverSettings::load(USE_WIFI_CHANNEL, USE_KEY);
  hxrcSlave.init(
      HXRCConfig(
          radioSettings.channel,
          radioSettings.key,
          LED_BUILTIN, true));

  //REVIEW: receiver does not work if AP is not initialized?
  WiFi.softAP("hxrcr", NULL, radioSettings.channel);

  ArduinoOTA.begin();  

  calibrateESCs();

  attachPWMPinsBeep(true);
  writeBeepDutyValue(true, false);
  delay(100);
  writeBeepDutyValue(false, false);
  delay(100);
  writeBeepDutyValue(true, false);
  delay(100);
  writeBeepDutyValue(false, false);
  attachPWMPins();
  attachHDriverPins();
  detachServoOutputs(); //ensure PWM/H-driver freq setup does not interfere with servo timing before first use
}

//=====================================================================
//=====================================================================
//returns true if all PWM outputs are at minimum OR failsafe
bool isThrottleLow() 
{
  if ( hxrcSlave.getReceiverStats().isFailsafe() ) return true;

  HXRCChannels channels = hxrcSlave.getChannels();
  
  for (uint8_t i = 0; i < TOTAL_CHANNELS; i++ )
  {
    if (pwmPins[i] != NOPIN)
    {
      if ( getOutputChannelValue(channels, i) >= PWM_CH_MIN ) return false;
    }
  }

  return true;
}

//=====================================================================
//=====================================================================
void loop()
{
  //unsigned long t = millis();

#if defined(DEBUG_LOOP_PIN)
    digitalWrite(DEBUG_LOOP_PIN, HIGH );  
#endif

  processIncomingTelemetry();
  fillOutgoingTelemetry();

  if ( (millis() - analogReadTime) > 500 )
  {
    //should not read ADC with high frequency. It will kill Wifi.
    analogReadTime = millis();

    //without filter, A1 = ( analogRead(0) + 2 ) >> 2

    uint16_t v = analogRead(0);
    if ( battSum == 0 ) 
    {
      battSum = v << 1;
    }
    else
    {
      battSum = battSum - (( battSum + 4 ) >> 3) + ((v + 2) >> 2);
    }

    adcFiltered = (battSum + 4 ) >> 3;
    hxrcSlave.setA1( adcFiltered );

    //Low-battery detection (raw ADC units)
    bool wasLow = lowBattery;
    if (BATTERY_THRESHOLD == 0)
    {
      lowBattery = false;
      lowBatteryStart = 0;
    }
    else if (adcFiltered < BATTERY_THRESHOLD)
    {
      if (lowBatteryStart == 0) lowBatteryStart = millis();
      if (!lowBattery && (millis() - lowBatteryStart >= BATTERY_THRESHOLD_PERIOD_MS))
      {
        lowBattery = true;
      }
    }
    else
    {
      lowBatteryStart = 0;
      lowBattery = false;
    }

    if (lowBattery && !wasLow)
    {
      zeroOutputs();
    }
  }

  hxrcSlave.loop();

  if (millis() - lastStats > 1000)
  {
    lastStats = millis();
    hxrcSlave.getTransmitterStats().printStats();
    hxrcSlave.getReceiverStats().printStats();
    Serial.print("ADC0: ");
    Serial.println(adcFiltered);
  }

  if ( !lowBattery )
  {
    updateServoOutputs();
    updatePWMOutputs();
    updateHDriverOutputs();
    updateDiscreteOutputs();
  }

#if defined(DEBUG_LOOP_PIN)
    digitalWrite(DEBUG_LOOP_PIN, LOW );  
#endif

  //Serial.println(millis()-t);

  if ( hxrcSlave.getReceiverStats().isFailsafe() )
  {
    ArduinoOTA.handle();  
  }
}

