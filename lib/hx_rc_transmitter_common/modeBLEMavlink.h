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

Key and lock:
  The GS writes HXRC_BLE_AUTH_UUID right after connecting, before it subscribes:
    [0]    protocol version (HXRC_BLE_PROTOCOL_VERSION)
    [1..2] key, little endian; must equal "ble_key" of the profile
    [3..4] GS device id, little endian, nonzero; stable per GS
  The transmitter locks to the first GS that passes the key check, until power down.
  It disconnects a GS with another version, key or device id, and a GS that does not
  authenticate within HXRC_BLE_AUTH_TIMEOUT_MS. RC frames are sent, and GS telemetry is
  accepted, only after authentication.

  Advertising carries manufacturer data (company id 0xFFFF), so the GS can skip
  transmitters with another key, or locked to another GS, without connecting:
    [0..1] 0xFF 0xFF company id
    [2]    protocol version
    [3..4] key, little endian
    [5..6] locked GS device id, little endian; 0 = not locked
*/
#define HXRC_BLE_SERVICE_UUID   "48585243-0001-4b5a-9a3e-6d1f2a7b0e51"
#define HXRC_BLE_TX_UUID        "48585243-0002-4b5a-9a3e-6d1f2a7b0e51"
#define HXRC_BLE_RX_UUID        "48585243-0003-4b5a-9a3e-6d1f2a7b0e51"
#define HXRC_BLE_AUTH_UUID      "48585243-0004-4b5a-9a3e-6d1f2a7b0e51"

#define HXRC_BLE_PROTOCOL_VERSION       1
#define HXRC_BLE_AUTH_SIZE              5
#define HXRC_BLE_AUTH_TIMEOUT_MS        5000
#define HXRC_BLE_KEY_MAX                99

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

    uint16_t key;

    void updateAdvertisingData();
    void checkAuthTimeout();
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
    // GS of the current connection passed the key and lock check.
    volatile bool authenticated;
    // GS of the current connection enabled notifications on the RC (TX) characteristic.
    volatile bool subscribed;
    volatile unsigned long connectTime;
    // GS device id this transmitter is locked to until power down; 0 = not locked.
    volatile uint16_t lockedGsId;
    volatile uint32_t authRejects;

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
    void onAuth( uint16_t connHandle, const uint8_t* data, size_t length );
    void onSubscribeChanged( uint16_t connHandle, uint16_t subValue );

    bool isConnected();
    uint8_t getRSSIPercent();
    uint32_t getFramesSent();
    uint32_t getBytesReceived();
};
