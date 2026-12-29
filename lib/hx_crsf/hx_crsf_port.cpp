#if defined(ESP32)

#include "hx_crsf_port.h"

#include <driver/gpio.h>
#include <esp_rom_gpio.h>
#include <soc/gpio_sig_map.h>

#define CRSF_FRAMES_TO_CONNECT      3
#define CRSF_SEARCH_MS              80      //time for each candidate. RC transmitter sends frame every 16ms at 115200, 4ms at 400000.
#define CRSF_FRAME_GAP_MS           2       //incomplete frame is dropped after a pause

#define TASK_PRIORITY               10      //higher than Arduino loop() task
#define TASK_CORE                   1       //Wifi and bluetooth are on core 0

//constant level instead of the pin on UART input
#define MATRIX_IN_LOW               0x30
#define MATRIX_IN_HIGH              0x38

typedef struct
{
    uint32_t baudRate;
    bool inverted;
} Candidate;

//The most RC transmitters output inverted signal on S.Port pin. 400000 is default baudrate in EdgeTX.
static const Candidate candidates[] =
{
    {  400000, true }, {  400000, false },
    {  115200, true }, {  115200, false },
    {  921600, true }, {  921600, false },
    { 1870000, true }, { 1870000, false },
};
#define CANDIDATES_COUNT    ( sizeof( candidates ) / sizeof( candidates[0] ) )

static const uint8_t uartRxSignal[] = { U0RXD_IN_IDX, U1RXD_IN_IDX, U2RXD_IN_IDX };
static const uint8_t uartTxSignal[] = { U0TXD_OUT_IDX, U1TXD_OUT_IDX, U2TXD_OUT_IDX };

//=====================================================================
//=====================================================================
HXCRSFPort::HXCRSFPort()
{
    this->task = NULL;
    this->queue = NULL;
    this->taskFinished = NULL;
    this->candidate = 0;
    this->connected = false;
    this->gotChannels = false;
    memset( &this->stats, 0, sizeof( this->stats ) );
    portMUX_INITIALIZE( &this->mux );
}

//=====================================================================
//=====================================================================
bool HXCRSFPort::begin( uart_port_t uart, int gpio, const char* deviceName, uint32_t deviceVersion )
{
    if ( this->task ) return true;

    this->uart = uart;
    this->pin = (gpio_num_t)gpio;
    this->deviceName = deviceName;
    this->deviceVersion = deviceVersion;

    this->connected = false;
    this->gotChannels = false;
    this->stopRequested = false;
    this->lastSlot = 0;
    this->head = this->pending = this->parameterCount = this->response.size = 0;
    this->elrsMenu = false;
    this->lastDataTime = millis();
    memset( this->slots, 0, sizeof( this->slots ) );

    if ( !this->taskFinished ) this->taskFinished = xSemaphoreCreateBinary();
    if ( !this->taskFinished ) return false;

    if ( uart_driver_install( this->uart, 512, 0, 16, &this->queue, 0 ) != ESP_OK ) return false;

    uart_config_t config = {};
    config.baud_rate = candidates[this->candidate].baudRate;
    config.data_bits = UART_DATA_8_BITS;
    config.parity = UART_PARITY_DISABLE;
    config.stop_bits = UART_STOP_BITS_1;
    config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    config.source_clk = UART_SCLK_APB;
    uart_param_config( this->uart, &config );
    uart_set_rx_timeout( this->uart, 2 );   //frame is reported 2 bytes after its end

    gpio_reset_pin( this->pin );
    this->setCandidate( this->candidate );  //last working one is the first to try

    if ( xTaskCreatePinnedToCore( &taskEntry, "crsf", 3072, this, TASK_PRIORITY, &this->task, TASK_CORE ) != pdPASS )
    {
        this->task = NULL;
        uart_driver_delete( this->uart );
        return false;
    }
    return true;
}

//=====================================================================
//=====================================================================
void HXCRSFPort::end()
{
    if ( !this->task ) return;

    this->stopRequested = true;
    xSemaphoreTake( this->taskFinished, portMAX_DELAY );
    this->task = NULL;

    uart_driver_delete( this->uart );
    gpio_reset_pin( this->pin );
    gpio_set_direction( this->pin, GPIO_MODE_INPUT );
    gpio_set_pull_mode( this->pin, GPIO_FLOATING );

    this->connected = false;
}

//=====================================================================
//=====================================================================
void HXCRSFPort::taskEntry( void* arg )
{
    HXCRSFPort* port = (HXCRSFPort*)arg;
    port->run();
    xSemaphoreGive( port->taskFinished );
    vTaskDelete( NULL );
}

//=====================================================================
//=====================================================================
void HXCRSFPort::run()
{
    while ( !this->stopRequested )
    {
        uart_event_t event;
        if ( xQueueReceive( this->queue, &event, pdMS_TO_TICKS( 5 ) ) == pdTRUE )
        {
            if ( event.type == UART_FIFO_OVF || event.type == UART_BUFFER_FULL )
            {
                uart_flush_input( this->uart );
                xQueueReset( this->queue );
                this->parser.reset();
                this->stats.overflows++;
            }
            else if ( event.type == UART_DATA )
            {
                this->readData();
            }
        }

        this->searchLoop();
    }
}

//=====================================================================
//=====================================================================
void HXCRSFPort::setCandidate( uint8_t index )
{
    this->candidate = index;
    this->goodFrames = 0;
    this->candidateTime = millis();
    this->lastFrameTime = this->candidateTime;

    uart_set_baudrate( this->uart, candidates[index].baudRate );
    uart_set_line_inverse( this->uart, candidates[index].inverted ? UART_SIGNAL_RXD_INV | UART_SIGNAL_TXD_INV : UART_SIGNAL_INV_DISABLE );
    this->setPinReceive();
    uart_flush_input( this->uart );
    this->parser.reset();
}

//=====================================================================
//=====================================================================
//Try the next baudrate and polarity if there are no correct frames
void HXCRSFPort::searchLoop()
{
    unsigned long t = millis();

    if ( this->connected )
    {
        if ( t - this->lastFrameTime < CRSF_LOST_MS ) return;

        portENTER_CRITICAL( &this->mux );
        this->connected = false;
        this->pending = this->response.size = 0;
        portEXIT_CRITICAL( &this->mux );

        //start with the same candidate
        this->setCandidate( this->candidate );
        return;
    }

    //candidate with at least one correct frame gets more time
    unsigned long since = this->goodFrames > 0 ? this->lastFrameTime : this->candidateTime;
    if ( t - since >= CRSF_SEARCH_MS )
    {
        this->setCandidate( ( this->candidate + 1 ) % CANDIDATES_COUNT );
    }
}

//=====================================================================
//=====================================================================
void HXCRSFPort::readData()
{
    unsigned long t = millis();
    if ( t - this->lastDataTime > CRSF_FRAME_GAP_MS ) this->parser.reset();
    this->lastDataTime = t;

    int frames = 0;
    bool gotPing = false;

    uint8_t buffer[64];
    int count;
    while ( ( count = uart_read_bytes( this->uart, buffer, sizeof( buffer ), 0 ) ) > 0 )
    {
        for ( int i = 0; i < count; i++ )
        {
            if ( this->parser.push( buffer[i] ) )
            {
                frames++;
                gotPing |= this->parser.isPing();
                this->processFrame();
            }
        }
    }

    //RC transmitter listens after its frame.
    //If this task was delayed and the next frame is already here, it is too late for an answer.
    if ( ( frames == 1 ) && this->connected ) this->answer( gotPing );
    if ( frames > 1 ) this->stats.lateFrames += frames - 1;
    this->stats.frames += frames;
    this->stats.badBytes = this->parser.getBadBytes();
}

//=====================================================================
//=====================================================================
void HXCRSFPort::processFrame()
{
    unsigned long t = millis();
    this->lastFrameTime = t;
    if ( this->goodFrames < CRSF_FRAMES_TO_CONNECT ) this->goodFrames++;

    uint16_t values[CRSF_CHANNELS_COUNT];
    bool haveChannels = this->parser.getChannels( values );
    HXCRSFRequest request;
    bool haveRequest = this->parser.getRequest( request );

    portENTER_CRITICAL( &this->mux );
    if ( this->goodFrames >= CRSF_FRAMES_TO_CONNECT ) this->connected = true;
    if ( haveRequest && this->parameterCount && this->pending < 4 )
    {
        this->requests[( this->head + this->pending ) % 4] = request;
        this->pending++;
    }
    if ( haveChannels )
    {
        memcpy( this->channels, values, sizeof( values ) );
        this->lastChannelsTime = t;
        this->gotChannels = true;
    }
    portEXIT_CRITICAL( &this->mux );
}

//=====================================================================
//=====================================================================
//One frame in response to each frame from RC transmitter
void HXCRSFPort::answer( bool ping )
{
    Slot out;
    out.size = 0;

    if ( ping )
    {
        portENTER_CRITICAL( &this->mux );
        uint8_t count = this->parameterCount;
        bool elrs = this->elrsMenu;
        portEXIT_CRITICAL( &this->mux );
        out.size = HXCRSFBuildDeviceInfo( out.data, this->deviceName, this->deviceVersion, count, elrs );
    }
    else
    {
        portENTER_CRITICAL( &this->mux );
        if ( this->response.size )
        {
            out = this->response;
            this->response.size = 0;
        }
        for ( int i = 1; !out.size && i <= CRSF_SLOT_COUNT; i++ )
        {
            uint8_t index = ( this->lastSlot + i ) % CRSF_SLOT_COUNT;
            if ( this->slots[index].size > 0 )
            {
                out = this->slots[index];
                this->slots[index].size = 0;
                this->lastSlot = index;
                break;
            }
        }
        portEXIT_CRITICAL( &this->mux );
    }

    if ( out.size > 0 )
    {
        this->send( out.data, out.size );
        this->stats.answers++;
    }
}

//=====================================================================
//=====================================================================
void HXCRSFPort::send( const uint8_t* data, uint8_t size )
{
    this->setPinTransmit();
    uart_write_bytes( this->uart, (const char*)data, size );
    uart_wait_tx_done( this->uart, pdMS_TO_TICKS( 20 ) );
    this->setPinReceive();
}

//=====================================================================
//=====================================================================
void HXCRSFPort::setPinReceive()
{
    gpio_set_direction( this->pin, GPIO_MODE_INPUT );
    gpio_set_pull_mode( this->pin, candidates[this->candidate].inverted ? GPIO_PULLDOWN_ONLY : GPIO_PULLUP_ONLY );
    esp_rom_gpio_connect_in_signal( this->pin, uartRxSignal[this->uart], false );
}

//=====================================================================
//=====================================================================
void HXCRSFPort::setPinTransmit()
{
    bool inverted = candidates[this->candidate].inverted;

    //do not receive own data
    esp_rom_gpio_connect_in_signal( inverted ? MATRIX_IN_LOW : MATRIX_IN_HIGH, uartRxSignal[this->uart], false );

    //UART output is idle at the moment, so there is no pulse
    gpio_set_pull_mode( this->pin, GPIO_FLOATING );
    gpio_set_level( this->pin, inverted ? 0 : 1 );
    gpio_set_direction( this->pin, GPIO_MODE_OUTPUT );
    esp_rom_gpio_connect_out_signal( this->pin, uartTxSignal[this->uart], false, false );
}

//=====================================================================
//=====================================================================
bool HXCRSFPort::isConnected() const
{
    return this->connected;
}

//=====================================================================
//=====================================================================
bool HXCRSFPort::isFailsafe() const
{
    portENTER_CRITICAL( &this->mux );
    bool res = !this->connected || !this->gotChannels || ( millis() - this->lastChannelsTime >= CRSF_FAILSAFE_MS );
    portEXIT_CRITICAL( &this->mux );
    return res;
}

//=====================================================================
//=====================================================================
uint32_t HXCRSFPort::getBaudRate() const
{
    return candidates[this->candidate].baudRate;
}

//=====================================================================
//=====================================================================
bool HXCRSFPort::isInverted() const
{
    return candidates[this->candidate].inverted;
}

//=====================================================================
//=====================================================================
bool HXCRSFPort::getChannels( uint16_t* channels ) const
{
    portENTER_CRITICAL( &this->mux );
    bool res = this->gotChannels;
    if ( res ) memcpy( channels, this->channels, sizeof( this->channels ) );
    portEXIT_CRITICAL( &this->mux );
    return res;
}

//=====================================================================
//=====================================================================
HXCRSFPort::Stats HXCRSFPort::getStats() const
{
    return this->stats;
}

void HXCRSFPort::setMenu( uint8_t count, bool elrs )
{
    //An early EdgeTX ping can arrive before CH16 selects a profile. Announce the
    //actual field count once it is known, even if Lua has stopped pinging.
    Slot info = {};
    if ( count ) info.size = HXCRSFBuildDeviceInfo( info.data, deviceName, deviceVersion, count, elrs );
    portENTER_CRITICAL( &mux );
    parameterCount = count;
    elrsMenu = elrs;
    response = info;
    pending = 0;
    portEXIT_CRITICAL( &mux );
}

bool HXCRSFPort::takeRequest( HXCRSFRequest& request )
{
    portENTER_CRITICAL( &mux );
    bool ready = pending && !response.size;
    if ( ready )
    {
        request = requests[head];
        head = ( head + 1 ) % 4;
        pending--;
    }
    portEXIT_CRITICAL( &mux );
    return ready;
}

void HXCRSFPort::setResponse( const uint8_t* frame, uint8_t size )
{
    if ( !size || size > CRSF_FRAME_SIZE_MAX ) return;
    portENTER_CRITICAL( &mux );
    memcpy( response.data, frame, size );
    response.size = size;
    portEXIT_CRITICAL( &mux );
}

//=====================================================================
//=====================================================================
void HXCRSFPort::setTelemetry( const uint8_t* frame, uint8_t size )
{
    if ( size < 4 || size > CRSF_FRAME_SIZE_MAX ) return;

    portENTER_CRITICAL( &this->mux );
    int slot = -1;
    for ( int i = 0; i < CRSF_SLOT_COUNT; i++ )
    {
        if ( this->slots[i].size == 0 )
        {
            if ( slot < 0 ) slot = i;
        }
        else if ( this->slots[i].data[2] == frame[2] )
        {
            slot = i;
            break;
        }
    }
    if ( slot >= 0 )
    {
        memcpy( this->slots[slot].data, frame, size );
        this->slots[slot].size = size;
    }
    portEXIT_CRITICAL( &this->mux );
}

#endif
