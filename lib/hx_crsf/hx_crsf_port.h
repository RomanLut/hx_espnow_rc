#pragma once

#if defined(ESP32)

#include <Arduino.h>
#include <driver/uart.h>

#include "hx_crsf_protocol.h"

//Telemetry frames waiting to be sent. The newest frame of each type is kept.
#define CRSF_SLOT_LINK_STATISTICS   0
#define CRSF_SLOT_BATTERY           1
#define CRSF_SLOT_ALTITUDE          2
#define CRSF_SLOT_FLIGHT_MODE       3
#define CRSF_SLOT_COUNT             4

#define CRSF_FAILSAFE_MS            200     //no channels
#define CRSF_LOST_MS                1000    //no frames: search for baudrate again

//=====================================================================
//=====================================================================
//CRSF connection to RC transmitter over one wire (S.Port pin of external module bay).
//Module speaks only in response to a frame from RC transmitter.
//Baudrate and polarity are detected automatically. The pin is input until RC transmitter is detected.
//
//Frames are processed in a separate task, because answer has to be sent before the next frame from RC transmitter.
class HXCRSFPort
{
private:
    typedef struct
    {
        uint8_t size;       //0 - nothing to send
        uint8_t data[CRSF_FRAME_SIZE_MAX];
    } Slot;

    uart_port_t uart;
    gpio_num_t pin;
    const char* deviceName;

    QueueHandle_t queue;
    TaskHandle_t task;
    SemaphoreHandle_t taskFinished;
    volatile bool stopRequested;

    HXCRSFParser parser;

    //shared with the task, protected by mux
    mutable portMUX_TYPE mux;
    bool connected;
    bool gotChannels;
    uint16_t channels[CRSF_CHANNELS_COUNT];
    unsigned long lastChannelsTime;
    Slot slots[CRSF_SLOT_COUNT];

    //used in the task only
    uint8_t candidate;          //index of baudrate and polarity
    uint8_t goodFrames;
    unsigned long candidateTime;
    unsigned long lastFrameTime;
    unsigned long lastDataTime;
    uint8_t lastSlot;

    static void taskEntry( void* arg );
    void run();
    void setCandidate( uint8_t index );
    void searchLoop();
    void readData();
    void processFrame();
    void answer( bool ping );
    void send( const uint8_t* data, uint8_t size );
    void setPinReceive();
    void setPinTransmit();

public:
    HXCRSFPort();

    //deviceName - shown in RC transmitter. Up to 15 characters.
    bool begin( uart_port_t uart, int gpio, const char* deviceName );
    //uart is released, pin is input
    void end();

    bool isStarted() const { return this->task != NULL; }

    //receiving frames with correct crc
    bool isConnected() const;
    //not receiving channels
    bool isFailsafe() const;

    uint32_t getBaudRate() const;
    bool isInverted() const;

    //returns false if channels were not received yet
    bool getChannels( uint16_t* channels ) const;

    void setTelemetry( uint8_t slot, const uint8_t* frame, uint8_t size );
};

#endif
