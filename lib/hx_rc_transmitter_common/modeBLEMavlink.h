#pragma once

#include <Arduino.h>

#include <freertos/FreeRTOS.h>
#include <freertos/stream_buffer.h>

#include "modeBase.h"
#include "hx_mavlink_rc_encoder.h"

class NimBLEServer;
class NimBLECharacteristic;

/*
BLE link to a ground station (hx-esp32-cam-fpv GS on Oculus Go / Android), without pairing.

The transmitter is a BLE peripheral with one custom GATT service that works as a
transparent byte pipe in both directions, replacing the ESP32-S3 USB receiver dongle:

  transmitter -> GS : MAVLink RC_CHANNELS_OVERRIDE frames, notifications on HXRC_BLE_TX_UUID
  GS -> transmitter : GS telemetry bytes (FC telemetry received from the air unit),
                      write-without-response to HXRC_BLE_RX_UUID

No characteristic requires encryption, so the GS connects without bonding and Android
shows no pairing dialog. Both sides must agree on these UUIDs; the GS copy lives in
hx-esp32-cam-fpv components_gs/android_shared/java/com/esp32camfpv/gscommon/BleTelemetryLink.kt.
*/
#define HXRC_BLE_SERVICE_UUID   "48585243-0001-4b5a-9a3e-6d1f2a7b0e51"
#define HXRC_BLE_TX_UUID        "48585243-0002-4b5a-9a3e-6d1f2a7b0e51"
#define HXRC_BLE_RX_UUID        "48585243-0003-4b5a-9a3e-6d1f2a7b0e51"

#define HXRC_BLE_DEFAULT_NAME           "HXRC"
#define HXRC_BLE_DEFAULT_PACKET_RATE    50
#define HXRC_BLE_RX_BUFFER_SIZE         2048

//===================================================================================
//===================================================================================
// Sends RC channels to a GS as MAVLink RC_CHANNELS_OVERRIDE over an unbonded BLE GATT
// connection and outputs the telemetry bytes written by the GS like ModeEspNowRC does.
class ModeBLEMavlink : public ModeBase
{
private:
    NimBLEServer* server;
    NimBLECharacteristic* txCharacteristic;
    StreamBufferHandle_t rxStream;

    HXMavlinkRCEncoder encoder;

    bool connected;
    unsigned long lastRSSIReadTime;
    unsigned long lastStatsTime;
    uint8_t rssiPercent;

    uint32_t framesSent;
    uint32_t bytesReceived;
    uint32_t notifyFailures;

    void setChannels( const HXChannels* channels );
    void sendFrame();
    void processIncomingTelemetry( HC06Interface* externalBTSerial );
    void updateRSSI();
    void printStats();

public:
    static ModeBLEMavlink instance;
    static const char* name;

    // Written from NimBLE host task callbacks, read from the loop task.
    volatile uint16_t connHandle;
    volatile uint16_t mtu;
    volatile uint32_t rxDropped;

    ModeBLEMavlink();

    void start( JsonDocument* json, HC06Interface* externalBTSerial );

    void loop(
        const HXChannels* channels,
        HC06Interface* externalBTSerial,
        Smartport* sport
    );

    // Called from the NimBLE host task.
    void onConnected( uint16_t connHandle );
    void onDisconnected();
    void onReceived( const uint8_t* data, size_t length );

    bool isConnected();
    uint8_t getRSSIPercent();
    uint32_t getFramesSent();
    uint32_t getBytesReceived();
};
