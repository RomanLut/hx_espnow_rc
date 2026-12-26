#include <Arduino.h>
#include <esp_task_wdt.h>

#include <NimBLEDevice.h>

//include for HXRCLOG usage
#include "HX_ESPNOW_RC_Common.h"

#include "modeBLEMavlink.h"
#include "txProfileManager.h"
#include "errorLog.h"

ModeBLEMavlink ModeBLEMavlink::instance;
const char* ModeBLEMavlink::name = "BLEMAVLINK";

//requested connection interval, units of 1.25ms: 7.5...10ms
//Measured on Oculus Go: it grants 10ms; RC frame gaps p99 30ms, max ~35ms.
//With Android's own CONNECTION_PRIORITY_HIGH (15ms) gaps reached 45-59ms.
#define BLE_CONN_INTERVAL_MIN   6
#define BLE_CONN_INTERVAL_MAX   8
//supervision timeout, units of 10ms
#define BLE_SUPERVISION_TIMEOUT 100

//ATT notification header size: payload per notification is MTU - 3
#define ATT_NOTIFY_HEADER_SIZE  3

//MAVLink v2 maximum frame size (MAVLINK_MAX_PACKET_LEN)
#define MAVLINK_FRAME_SIZE_MAX  280

//notify bit of the onSubscribe() subValue (NIMBLE_SUB_NOTIFY, private to NimBLECharacteristic.cpp)
#define BLE_SUB_NOTIFY          0x0001

//===================================================================================
//===================================================================================
// Collects the bytes of one MAVLink frame written by HXMavlinkRCEncoder::loop(), so the
// frame can be sent as one notification instead of a byte stream.
class FrameCaptureStream : public Stream
{
public:
    uint8_t buffer[MAVLINK_FRAME_SIZE_MAX];
    size_t length = 0;

    void clear() { this->length = 0; }

    size_t write( uint8_t c ) override
    {
        if ( this->length >= sizeof( this->buffer ) ) return 0;
        this->buffer[this->length++] = c;
        return 1;
    }

    size_t write( const uint8_t* data, size_t size ) override
    {
        size_t n = 0;
        while ( n < size && this->write( data[n] ) ) n++;
        return n;
    }

    int availableForWrite() override { return sizeof( this->buffer ) - this->length; }
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
    void flush() override {}
};

static FrameCaptureStream frameCapture;

//===================================================================================
//===================================================================================
// Tracks GS connections for ModeBLEMavlink.
class ModeBLEMavlinkServerCallbacks : public NimBLEServerCallbacks
{
    void onConnect( NimBLEServer* server, ble_gap_conn_desc* desc ) override
    {
        ModeBLEMavlink::instance.onConnected( desc->conn_handle );
    }

    void onDisconnect( NimBLEServer* server, ble_gap_conn_desc* desc ) override
    {
        ModeBLEMavlink::instance.onDisconnected();
    }

    void onMTUChange( uint16_t MTU, ble_gap_conn_desc* desc ) override
    {
        ModeBLEMavlink::instance.mtu = MTU;
    }
};

//===================================================================================
//===================================================================================
// Receives GS -> transmitter telemetry bytes written to the RX characteristic.
class ModeBLEMavlinkRxCallbacks : public NimBLECharacteristicCallbacks
{
    void onWrite( NimBLECharacteristic* characteristic, ble_gap_conn_desc* desc ) override
    {
        NimBLEAttValue value = characteristic->getValue();
        ModeBLEMavlink::instance.onReceived( value.data(), value.length() );
    }
};

//===================================================================================
//===================================================================================
// Receives the GS key and device id written right after connecting.
class ModeBLEMavlinkAuthCallbacks : public NimBLECharacteristicCallbacks
{
    void onWrite( NimBLECharacteristic* characteristic, ble_gap_conn_desc* desc ) override
    {
        NimBLEAttValue value = characteristic->getValue();
        ModeBLEMavlink::instance.onAuth( desc->conn_handle, value.data(), value.length() );
    }
};

//===================================================================================
//===================================================================================
// Tracks the GS subscription to RC notifications and asks for a short connection interval
// once the GS has subscribed.
//
// The request is sent here, not in onConnect(): the GS calls requestConnectionPriority(HIGH)
// right after connecting, which sets a 11.25-15ms interval and would override an earlier
// request from this side. Sent after the subscription, which the GS does last, this request
// wins when the central accepts it; otherwise the GS's 15ms interval stays as a fallback.
class ModeBLEMavlinkTxCallbacks : public NimBLECharacteristicCallbacks
{
    void onSubscribe( NimBLECharacteristic* characteristic, ble_gap_conn_desc* desc, uint16_t subValue ) override
    {
        ModeBLEMavlink::instance.onSubscribeChanged( desc->conn_handle, subValue );
        if ( subValue != 0 )
        {
            NimBLEDevice::getServer()->updateConnParams( desc->conn_handle, BLE_CONN_INTERVAL_MIN, BLE_CONN_INTERVAL_MAX, 0, BLE_SUPERVISION_TIMEOUT );
        }
    }
};

static ModeBLEMavlinkServerCallbacks serverCallbacks;
static ModeBLEMavlinkRxCallbacks rxCallbacks;
static ModeBLEMavlinkTxCallbacks txCallbacks;
static ModeBLEMavlinkAuthCallbacks authCallbacks;

//===================================================================================
//===================================================================================
// Initializes the mode in disconnected state; BLE is started in start().
ModeBLEMavlink::ModeBLEMavlink()
{
    this->server = NULL;
    this->txCharacteristic = NULL;
    this->rxStream = NULL;
    this->connected = false;
    this->connHandle = BLE_HS_CONN_HANDLE_NONE;
    this->mtu = 23;
    this->rssiPercent = 0;
    this->lastRSSIReadTime = 0;
    this->lastStatsTime = 0;
    this->framesSent = 0;
    this->bytesReceived = 0;
    this->notifyFailures = 0;
    this->rxDropped = 0;
    this->key = 0;
    this->authenticated = false;
    this->subscribed = false;
    this->connectTime = 0;
    this->lockedGsId = 0;
    this->authRejects = 0;
}

//===================================================================================
//===================================================================================
// Starts the BLE peripheral: GATT service with TX (notify) and RX (write) characteristics,
// advertising the service UUID so the GS can find the transmitter without pairing.
void ModeBLEMavlink::start( JsonDocument* json, HC06Interface* externalBTSerial )
{
    ModeBase::start( json, externalBTSerial );

    const char* bleName = HXRC_BLE_DEFAULT_NAME;
    int packetRate = HXRC_BLE_DEFAULT_PACKET_RATE;
    int bleKey = 0;
    if ( json )
    {
        bleName = (*json)["ble_name"] | HXRC_BLE_DEFAULT_NAME;
        packetRate = (*json)["packet_rate"] | HXRC_BLE_DEFAULT_PACKET_RATE;
        bleKey = (*json)["ble_key"] | 0;
    }
    if ( packetRate <= 0 || packetRate > 100 )
    {
        ErrorLog::instance.write("Invalid BLE packet rate\n");
        packetRate = HXRC_BLE_DEFAULT_PACKET_RATE;
    }
    if ( bleKey < 0 || bleKey > HXRC_BLE_KEY_MAX )
    {
        ErrorLog::instance.write("Invalid BLE key\n");
        bleKey = 0;
    }
    this->key = (uint16_t)bleKey;

    HXRCLOG.print("BLE MAVLink start, name=");
    HXRCLOG.print(bleName);
    HXRCLOG.print(" rate=");
    HXRCLOG.print(packetRate);
    HXRCLOG.print(" key=");
    HXRCLOG.println(this->key);

    pinMode(LED_PIN,OUTPUT);
    digitalWrite(LED_PIN, HIGH );

    this->encoder.init( 1000 / packetRate, false );

    this->rxStream = xStreamBufferCreate( HXRC_BLE_RX_BUFFER_SIZE, 1 );

    esp_task_wdt_reset();

    NimBLEDevice::init( bleName );
    NimBLEDevice::setPower( ESP_PWR_LVL_P9 );
    //one MAVLink RC frame (up to 46 bytes) per notification when the GS accepts it
    NimBLEDevice::setMTU( 247 );

    this->server = NimBLEDevice::createServer();
    this->server->setCallbacks( &serverCallbacks, false );

    NimBLEService* service = this->server->createService( HXRC_BLE_SERVICE_UUID );
    this->txCharacteristic = service->createCharacteristic( HXRC_BLE_TX_UUID, NIMBLE_PROPERTY::NOTIFY );
    this->txCharacteristic->setCallbacks( &txCallbacks );
    NimBLECharacteristic* rx = service->createCharacteristic( HXRC_BLE_RX_UUID, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR );
    rx->setCallbacks( &rxCallbacks );
    NimBLECharacteristic* auth = service->createCharacteristic( HXRC_BLE_AUTH_UUID, NIMBLE_PROPERTY::WRITE );
    auth->setCallbacks( &authCallbacks );
    service->start();

    NimBLEAdvertising* advertising = NimBLEDevice::getAdvertising();
    //128-bit service UUID fills the advertising packet; the name goes to the scan response
    advertising->addServiceUUID( HXRC_BLE_SERVICE_UUID );
    advertising->setScanResponse( true );
    this->updateAdvertisingData();
    advertising->start();

    esp_task_wdt_reset();

    HXRCLOG.print("BLE address: ");
    HXRCLOG.println( NimBLEDevice::getAddress().toString().c_str() );
}

//===================================================================================
//===================================================================================
// Records a new GS connection; called from the NimBLE host task.
void ModeBLEMavlink::onConnected( uint16_t connHandle )
{
    this->mtu = 23;
    this->authenticated = false;
    this->subscribed = false;
    this->connectTime = millis();
    this->connHandle = connHandle;
}

//===================================================================================
//===================================================================================
// Records GS disconnection; NimBLE restarts advertising by itself.
void ModeBLEMavlink::onDisconnected()
{
    this->connHandle = BLE_HS_CONN_HANDLE_NONE;
    this->authenticated = false;
    this->subscribed = false;
}

//===================================================================================
//===================================================================================
// Records whether the GS of the current connection receives RC notifications; called from
// the NimBLE host task.
// NimBLE also reports a subscription change with subValue 0 when a connection ends, which
// can arrive after a new connection was recorded, so events of other handles are ignored.
void ModeBLEMavlink::onSubscribeChanged( uint16_t connHandle, uint16_t subValue )
{
    if ( connHandle != this->connHandle ) return;
    this->subscribed = ( subValue & BLE_SUB_NOTIFY ) != 0;
}

//===================================================================================
//===================================================================================
// Checks the GS key and device id; called from the NimBLE host task.
// Locks to the first GS which passes the check, until power down; disconnects any other.
void ModeBLEMavlink::onAuth( uint16_t connHandle, const uint8_t* data, size_t length )
{
    if ( connHandle != this->connHandle ) return;

    bool ok = ( length == HXRC_BLE_AUTH_SIZE ) && ( data[0] == HXRC_BLE_PROTOCOL_VERSION );
    uint16_t gsKey = ok ? (uint16_t)( data[1] | ( data[2] << 8 ) ) : 0;
    uint16_t gsId = ok ? (uint16_t)( data[3] | ( data[4] << 8 ) ) : 0;

    ok = ok && ( gsKey == this->key ) && ( gsId != 0 ) &&
        ( this->lockedGsId == 0 || this->lockedGsId == gsId );

    if ( !ok )
    {
        this->authRejects++;
        this->server->disconnect( connHandle );
        return;
    }

    if ( this->lockedGsId == 0 )
    {
        this->lockedGsId = gsId;
        //advertising is stopped while connected; NimBLE uses new data when it restarts advertising
        this->updateAdvertisingData();
    }
    this->authenticated = true;
}

//===================================================================================
//===================================================================================
// Puts protocol version, key and locked GS id into advertising manufacturer data.
void ModeBLEMavlink::updateAdvertisingData()
{
    uint16_t lockedId = this->lockedGsId;
    const uint8_t data[7] = {
        0xFF, 0xFF,  //company id: reserved for internal use
        HXRC_BLE_PROTOCOL_VERSION,
        (uint8_t)( this->key & 0xFF ), (uint8_t)( this->key >> 8 ),
        (uint8_t)( lockedId & 0xFF ), (uint8_t)( lockedId >> 8 )
    };
    NimBLEDevice::getAdvertising()->setManufacturerData( std::string( (const char*)data, sizeof( data ) ) );
}

//===================================================================================
//===================================================================================
// Disconnects a central which did not authenticate in time, so it does not keep the
// only connection slot from the locked GS.
void ModeBLEMavlink::checkAuthTimeout()
{
    uint16_t handle = this->connHandle;
    if ( handle == BLE_HS_CONN_HANDLE_NONE || this->authenticated ) return;
    if ( millis() - this->connectTime < HXRC_BLE_AUTH_TIMEOUT_MS ) return;

    this->connectTime = millis();  //do not repeat the request every loop while disconnecting
    this->authRejects++;
    this->server->disconnect( handle );
}

//===================================================================================
//===================================================================================
// Queues GS -> transmitter bytes for the loop task; drops them when the queue is full,
// as a serial port without flow control would.
void ModeBLEMavlink::onReceived( const uint8_t* data, size_t length )
{
    if ( this->rxStream == NULL || !this->authenticated ) return;
    size_t sent = xStreamBufferSend( this->rxStream, data, length, 0 );
    if ( sent < length )
    {
        this->rxDropped += length - sent;
    }
}

//===================================================================================
//===================================================================================
// Copies transmitter channels 1..15 into the encoder and puts BLE link quality into
// channel 16, matching the ESP-NOW USB receiver output.
void ModeBLEMavlink::setChannels( const HXChannels* channels )
{
    for ( int i = 0; i < MAVLINK_RC_CHANNELS_COUNT - 1; i++ )
    {
        this->encoder.setChannelValue( i, channels->channelValue[i] );
    }
    this->encoder.setChannelValue( MAVLINK_RC_CHANNELS_COUNT - 1, 1000 + ((uint16_t)this->rssiPercent) * 10 );

    //no frames are sent while the input has no valid channels (e.g. SBUS lost in external module),
    //so the GS and the flight controller see the RC link loss
    this->encoder.setFailsafe( channels->isFailsafe );
}

//===================================================================================
//===================================================================================
// Sends a due RC frame as notifications of up to MTU-3 bytes.
void ModeBLEMavlink::sendFrame()
{
    frameCapture.clear();
    if ( !this->encoder.loop( frameCapture ) ) return;

    uint16_t handle = this->connHandle;
    if ( handle == BLE_HS_CONN_HANDLE_NONE || !this->authenticated || !this->subscribed ) return;

    size_t chunkSize = this->mtu > ATT_NOTIFY_HEADER_SIZE ? this->mtu - ATT_NOTIFY_HEADER_SIZE : 20;
    size_t offset = 0;
    while ( offset < frameCapture.length )
    {
        size_t len = frameCapture.length - offset;
        if ( len > chunkSize ) len = chunkSize;

        //ble_gattc_notify_custom() reports mbuf exhaustion, NimBLECharacteristic::notify() does not
        struct os_mbuf* om = ble_hs_mbuf_from_flat( frameCapture.buffer + offset, len );
        if ( om == NULL || ble_gattc_notify_custom( handle, this->txCharacteristic->getHandle(), om ) != 0 )
        {
            this->notifyFailures++;
            return;
        }
        offset += len;
    }
    this->framesSent++;
}

//===================================================================================
//===================================================================================
// Outputs GS telemetry to USB serial or the HC-06 port, like ModeEspNowRC.
void ModeBLEMavlink::processIncomingTelemetry( HC06Interface* externalBTSerial )
{
    uint8_t buffer[256];

    while ( true )
    {
        int avOut;
        if ( this->USBSerialTelemetryOutput )
        {
            avOut = this->usbTelemetryOutputSerial->availableForWrite();
        }
        else if ( externalBTSerial != NULL )
        {
            avOut = externalBTSerial->availableForWrite();
        }
        else
        {
            avOut = sizeof( buffer );  //no output: drain and count only
        }

        if ( avOut <= 0 ) break;

        size_t count = xStreamBufferReceive( this->rxStream, buffer, avOut > (int)sizeof( buffer ) ? sizeof( buffer ) : avOut, 0 );
        if ( count == 0 ) break;

        this->bytesReceived += count;

        if ( this->USBSerialTelemetryOutput )
        {
            this->usbTelemetryOutputSerial->write( buffer, count );
        }
        else if ( externalBTSerial != NULL )
        {
            for ( size_t i = 0; i < count; i++ )
            {
                externalBTSerial->write( buffer[i] );
            }
        }
    }
}

//===================================================================================
//===================================================================================
// Reads connection RSSI twice per second and maps -95...-45 dBm to 0...100%.
void ModeBLEMavlink::updateRSSI()
{
    if ( millis() - this->lastRSSIReadTime < 500 ) return;
    this->lastRSSIReadTime = millis();

    uint16_t handle = this->connHandle;
    int8_t rssi;
    if ( handle == BLE_HS_CONN_HANDLE_NONE || ble_gap_conn_rssi( handle, &rssi ) != 0 )
    {
        this->rssiPercent = 0;
        return;
    }

    int p = ( (int)rssi + 95 ) * 2;
    if ( p < 0 ) p = 0;
    if ( p > 100 ) p = 100;
    this->rssiPercent = p;
}

//===================================================================================
//===================================================================================
// Prints link statistics once per second.
void ModeBLEMavlink::printStats()
{
    if ( millis() - this->lastStatsTime < 1000 ) return;
    this->lastStatsTime = millis();

    HXRCLOG.print("BLE connected:");
    HXRCLOG.print( this->connected ? 1 : 0 );
    HXRCLOG.print(" mtu:");
    HXRCLOG.print( this->mtu );

    struct ble_gap_conn_desc desc;
    uint16_t handle = this->connHandle;
    if ( handle != BLE_HS_CONN_HANDLE_NONE && ble_gap_conn_find( handle, &desc ) == 0 )
    {
        //conn_itvl is in units of 1.25ms
        HXRCLOG.print(" interval(ms*100):");
        HXRCLOG.print( desc.conn_itvl * 125 );
    }
    HXRCLOG.print(" rssi%:");
    HXRCLOG.print( this->rssiPercent );
    HXRCLOG.print(" frames:");
    HXRCLOG.print( this->framesSent );
    HXRCLOG.print(" notifyFail:");
    HXRCLOG.print( this->notifyFailures );
    HXRCLOG.print(" rxBytes:");
    HXRCLOG.print( this->bytesReceived );
    HXRCLOG.print(" rxDropped:");
    HXRCLOG.print( this->rxDropped );
    HXRCLOG.print(" lockedGs:");
    HXRCLOG.print( this->lockedGsId );
    HXRCLOG.print(" authRejects:");
    HXRCLOG.println( this->authRejects );
}

//===================================================================================
//===================================================================================
// Runs one mode cycle: connection events, RC frame, GS telemetry output, LED and S.Port.
void ModeBLEMavlink::loop(
        const HXChannels* channels,
        HC06Interface* externalBTSerial,
        Smartport* sport
    )
{
    ModeBase::loop(channels, externalBTSerial, sport);

    this->checkAuthTimeout();

    bool isConnectedNow = this->isConnected();
    if ( isConnectedNow != this->connected )
    {
        this->connected = isConnectedNow;
        this->fire( isConnectedNow ? EVENT_CONNECTED : EVENT_DISCONNECTED );
    }

    this->updateRSSI();
    this->setChannels( channels );

    if ( this->connected )
    {
        this->sendFrame();
        this->fireDataflowEvent();
    }

    this->processIncomingTelemetry( externalBTSerial );

    if ( !this->connected )
    {
        digitalWrite(LED_PIN, LOW );
    }
    else
    {
        digitalWrite(LED_PIN, ((millis() & 512) > 0 ) ? HIGH : LOW );
    }

    if ( sport != NULL )
    {
        sport->setRSSI( this->rssiPercent );
        sport->loop();
    }

    this->printStats();

    if ( haveToChangeProfile() )
    {
        rebootToRequestedProfile();
    }
}

//===================================================================================
//===================================================================================
// Returns true while an authenticated GS is connected and subscribed to RC notifications.
// Without the subscription a GS gets no RC frames, so the link is not reported as up.
bool ModeBLEMavlink::isConnected()
{
    return ( this->connHandle != BLE_HS_CONN_HANDLE_NONE ) && this->authenticated && this->subscribed;
}

//===================================================================================
//===================================================================================
// Returns BLE link quality in percent, 0 when disconnected.
uint8_t ModeBLEMavlink::getRSSIPercent()
{
    return this->rssiPercent;
}

//===================================================================================
//===================================================================================
// Returns the number of RC frames sent since start.
uint32_t ModeBLEMavlink::getFramesSent()
{
    return this->framesSent;
}

//===================================================================================
//===================================================================================
// Returns the number of GS telemetry bytes received since start.
uint32_t ModeBLEMavlink::getBytesReceived()
{
    return this->bytesReceived;
}
