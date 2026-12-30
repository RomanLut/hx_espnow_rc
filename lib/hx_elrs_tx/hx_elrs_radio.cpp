// SPDX-License-Identifier: GPL-3.0-or-later
#if defined(ESP32)

#include "hx_elrs_radio.h"

#include <MD5Builder.h>
#include <esp_wifi.h>
#include <esp_event.h>
#include <esp_netif.h>
#include <esp_timer.h>
#include <math.h>
#include <new>
#include <soc/soc.h>
#include <soc/rtc.h>
#include <soc/dport_access.h>

#define ELRS_CPU_MHZ        240
#define ELRS_IDLE_US        2500        //do not wait in a loop if there is more time before the packet

#define ELRS_TASK_CORE      0
#define ELRS_TASK_PRIORITY  19
#define ELRS_TASK_STACK     4096

//less than the task of CRSF port, more than Arduino loop()
#define ELRS_RECEIVE_TASK_CORE      1
#define ELRS_RECEIVE_TASK_PRIORITY  5
#define ELRS_RECORD_TASK_PRIORITY   15      //while recording: filter has only 40us of spare time, so other tasks have to wait
#define ELRS_RECEIVE_TASK_STACK     4096

//Receiver answers this time plus 3/4 of a symbol after the end of the packet. It was measured with SX1280 receiver at all rates.
#define TELEMETRY_DELAY_US      375
//Receiver has to answer 200us after the end of the packet, plus delays of its hardware, which are different.
//Other transmitters listen all the time. This one records only a part, so it has to find the time.
#define TELEMETRY_DELAY_MIN_US  200
#define TELEMETRY_DELAY_MAX_US  600
#define TELEMETRY_LEAD          60      //samples to record before the first sync chirp
#define TELEMETRY_TAIL          20
#define TELEMETRY_MISSED_SEARCH 4       //packets, then search around the known time
#define TELEMETRY_MISSED_MAX    12      //packets, then forget the time
#define TELEMETRY_TIMEOUT_MS    3000
//Bytes. Control is more important than telemetry: leave this memory for Wi-Fi library, tasks, and the rest of the program.
#define TELEMETRY_RESERVE_START 32768       //Wi-Fi library is not started yet
#define TELEMETRY_RESERVE       16384
#define TELEMETRY_HISTORY       25      //packets, for link quality

//Gain of the receiver, 1dB per step. With gain above 65 noise of the antenna is seen.
//Recording is overloaded at level of 80dB. RSSI = level - gain - 60.
#define GAIN_MIN        4
#define GAIN_MAX        68
#define LEVEL_TARGET    62
#define LEVEL_PLAY      6
#define LEVEL_OVERLOAD  74
#define RSSI_ZERO       60

static const uint8_t searchGains[] = { GAIN_MAX, GAIN_MAX, 41, 14 };   //most of the time - for a weak signal

//Registers of the radio. They are not documented, see ESP-IDF libphy.a.
#define REG_TONE            0x3ff460b8u     //bit 29: 12-bit mode, bit 18: enable, 17:10 minus attenuation, 9:0 frequency / 156.25kHz
#define REG_TONE_FRACTION   0x3ff450a8u     //1:0 fraction of the frequency
#define REG_TX_POWER        0x3ff46004u     //calibrated level
#define REG_CONVERTER       0x3ff460a0u     //force bits of ADC and DAC
#define TONE_ENABLE         BIT(18)

extern "C"
{
    void set_chanfreq(unsigned mhz, unsigned mode);
    void txcal_debuge_mode(unsigned);
    void ram_txcal_work_mode(void);
    void rom_set_rf_freq_offset(unsigned crystal, unsigned mhz, int offset);
    unsigned rom_chip_i2c_readReg(unsigned block, unsigned host, unsigned reg);
    void rom_chip_i2c_writeReg(unsigned block, unsigned host, unsigned reg, unsigned value);
}

//Attenuation in 0.25dB, relative to the highest calibrated level
static const struct
{
    uint8_t mw;
    int8_t backoff;
    uint8_t code;       //CRSF power code
} POWERS[] =
{
    {  1,  78, 0},
    { 10,  38, 1},
    { 25,  22, 2},
    { 50,  10, 8},
    {100,  -4, 3},
    {130, -14, 3}
};

//2 frequency steps per chip, up to SF8
#define TONE_STEPS_MAX  512
static DRAM_ATTR uint16_t toneUp[TONE_STEPS_MAX];
static DRAM_ATTR uint16_t toneDown[TONE_STEPS_MAX];

static bool phyStarted = false;

//=====================================================================
//=====================================================================
static inline uint32_t IRAM_ATTR cycles()
{
    uint32_t c;
    __asm__ __volatile__("rsr %0, ccount" : "=a"(c));
    return c;
}

//=====================================================================
//=====================================================================
//Returns the largest delay of a frequency step, CPU cycles.
//One step is 1/1.625MHz = 1920/13 CPU cycles.
static uint32_t IRAM_ATTR __attribute__((noinline)) playSymbols(const uint16_t* symbols, int count, uint32_t at, uint32_t toneOn, uint32_t toneOff, uint32_t steps)
{
    uint32_t remainder = 0;
    int32_t worst = 0;
    for (int i = 0; i < count; i++)
    {
        const uint32_t code = symbols[i];
        const bool down = code >= ELRS_CHIRP_DOWN;
        const uint32_t length = code == ELRS_CHIRP_QUARTER ? steps / 4 : steps;
        const uint32_t from = down ? 0 : 2 * code;
        const uint16_t* const table = down ? toneDown : toneUp;
        for (uint32_t j = 0; j < length; j++)
        {
            const uint32_t value = toneOn | table[(j + from) & (steps - 1)];
            int32_t late;
            while ((late = (int32_t)(cycles() - at)) < 0) {}
            *(volatile uint32_t*)REG_TONE = value;
            if (late > worst) worst = late;
            at += 147;
            remainder += 9;
            if (remainder >= 13)
            {
                remainder -= 13;
                at++;
            }
        }
    }
    while ((int32_t)(cycles() - at) < 0) {}
    *(volatile uint32_t*)REG_TONE = toneOff;
    __asm__ volatile("memw" ::: "memory");
    return worst;
}

//=====================================================================
//=====================================================================
//offset is in 1/1024MHz
static void tune(int mhz, int offset, int trimPpm)
{
    const int xtal = rtc_clk_xtal_freq_get();
    //error of the crystal is proportional to the frequency: with 40ppm it differs by 3kHz between the first and the last channel
    rom_set_rf_freq_offset(xtal == 26 ? 1 : xtal == 24 ? 2 : 0, mhz, offset + (int)lroundf(trimPpm * mhz * (1024 / 1e6f)));
}

//=====================================================================
//=====================================================================
static void tuneTransmitter(int frequency, int trimPpm)
{
    //Synthesizer is 2.4MHz below the channel, tone generator adds 2.4MHz
    tune(2398 + frequency, 0, trimPpm);
}

//=====================================================================
//=====================================================================
static void tuneReceiver(int frequency, int trimPpm)
{
    //4MHz (1/4 of the sampling rate) below the channel
    tune(2396 + frequency, 410, trimPpm);
}

//=====================================================================
//=====================================================================
ELRSTxRadio::ELRSTxRadio()
{
    this->task = NULL;
    this->stopRequested = false;
    this->running = false;
    this->backoff = 0;
    this->powerCode = 0;
    this->holdTx = false;
    this->trimPpm = 0;
    this->modelId = -1;
    this->mux = portMUX_INITIALIZER_UNLOCKED;
    for (int i = 0; i < ELRS_CHANNELS_COUNT; i++) this->channels[i] = 992;
    this->haveChannels = false;
    this->channelsTime = 0;
    memset(&this->stats, 0, sizeof(this->stats));
    this->telemetryEnabled = false;
    this->receiveTask = NULL;
    this->receiveTaskRunning = false;
    this->receiveBusy = false;
    this->decoder = NULL;
    memset(&this->telemetry, 0, sizeof(this->telemetry));
}

//=====================================================================
//=====================================================================
void ELRSTxRadio::uidFromPhrase(const char* phrase, uint8_t* uid)
{
    uint8_t digest[16];
    MD5Builder md5;
    md5.begin();
    md5.add(String("-DMY_BINDING_PHRASE=\"") + phrase + "\"");
    md5.calculate();
    md5.getBytes(digest);
    memcpy(uid, digest, 6);
}

//=====================================================================
//=====================================================================
//Wi-Fi library calibrates the radio. It does not use the radio afterwards.
bool ELRSTxRadio::startPhy()
{
    if (phyStarted) return true;

    esp_netif_init();
    esp_event_loop_create_default();
    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    //packets are not used, so save memory
    config.static_rx_buf_num = 2;
    config.dynamic_rx_buf_num = 2;
    config.tx_buf_type = 1;
    config.static_tx_buf_num = 0;
    config.dynamic_tx_buf_num = 1;
    config.cache_tx_buf_num = 0;
    config.mgmt_sbuf_num = 6;
    config.ampdu_rx_enable = 0;
    config.ampdu_tx_enable = 0;
    config.amsdu_tx_enable = 0;
    config.nvs_enable = 0;
    if (esp_wifi_init(&config) != ESP_OK) return false;
    if (esp_wifi_set_storage(WIFI_STORAGE_RAM) != ESP_OK) return false;
    if (esp_wifi_set_mode(WIFI_MODE_NULL) != ESP_OK) return false;
    if (esp_wifi_start() != ESP_OK) return false;
    esp_wifi_set_ps(WIFI_PS_NONE);
    if (esp_wifi_set_promiscuous(true) != ESP_OK) return false;
    if (esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE) != ESP_OK) return false;
    if (esp_wifi_set_promiscuous(false) != ESP_OK) return false;

    //Channel setup fixes the capacitor code of the synthesizer. Release it, otherwise it does not lock on other frequencies.
    set_chanfreq(2412, 0);
    rom_chip_i2c_writeReg(0x62, 1, 0, rom_chip_i2c_readReg(0x62, 1, 0) & ~0x80u);

    phyStarted = true;
    return true;
}

//=====================================================================
//=====================================================================
void ELRSTxRadio::buildToneTables()
{
    const int steps = 2 << this->protocol.getRate()->sf;
    const float width = this->protocol.isInverted() ? -812.5f : 812.5f;
    //rounding error is added to the next step
    float errorUp = 0;
    float errorDown = 0;
    for (int i = 0; i < steps; i++)
    {
        const float f = width * ((i + 0.5f) / steps - 0.5f);
        const float up = (2400.0f + f) / 156.25f + errorUp;
        const float down = (2400.0f - f) / 156.25f + errorDown;
        const int u = (int)floorf(up + 0.5f);
        const int d = (int)floorf(down + 0.5f);
        errorUp = up - u;
        errorDown = down - d;
        toneUp[i] = u & 1023;
        toneDown[i] = d & 1023;
    }
}

//=====================================================================
//=====================================================================
bool ELRSTxRadio::begin(const uint8_t* uid, int rateHz, uint8_t telemetryRatio, ELRSSwitchMode switchMode, int powerMw)
{
    this->end();

    const ELRSTxRate* rate = ELRSTxProtocol::findRate(rateHz);
    if (!rate || (getCpuFrequencyMhz() != ELRS_CPU_MHZ)) return false;
    if ((telemetryRatio == 1) || (telemetryRatio & (telemetryRatio - 1))) return false;

    bool found = false;
    for (const auto& p : POWERS)
    {
        if (p.mw != powerMw) continue;
        this->backoff = p.backoff;
        this->powerCode = p.code;
        found = true;
    }
    if (!found) return false;

    //before Wi-Fi is started: there is not enough free memory later
    if (telemetryRatio) this->allocateReceiver(rate);

    if (!startPhy()) return false;

    this->protocol.init(uid, rate, telemetryRatio, switchMode);
    this->protocol.setModelId(this->modelId);
    return this->startTask();
}

//=====================================================================
//=====================================================================
static int getRecordingSize(const ELRSTxRate* rate)
{
    return TELEMETRY_LEAD + ELRSLoraDecoder::getLength(rate) + TELEMETRY_TAIL;
}

//=====================================================================
//=====================================================================
bool ELRSTxRadio::haveTelemetryMemory(int rateHz) const
{
    const ELRSTxRate* rate = ELRSTxProtocol::findRate(rateHz);
    return rate && this->decoder && (ELRSRecorder::getSize() >= getRecordingSize(rate));
}

//=====================================================================
//=====================================================================
bool ELRSTxRadio::allocateReceiver(const ELRSTxRate* rate)
{
    //Decoder needs one block, but the recording can be split, so it is the last one.
    if (ELRSRecorder::allocateCapture())
    {
        if (!this->decoder) this->decoder = new (std::nothrow) ELRSLoraDecoder();
        if (this->decoder && ELRSRecorder::allocate(getRecordingSize(rate), phyStarted ? TELEMETRY_RESERVE : TELEMETRY_RESERVE_START)) return true;
    }
    this->releaseReceiver();
    return false;
}

//=====================================================================
//=====================================================================
void ELRSTxRadio::releaseReceiver()
{
    ELRSRecorder::release();
    delete this->decoder;
    this->decoder = NULL;
}

//=====================================================================
//=====================================================================
bool ELRSTxRadio::announceRate(int rateHz)
{
    const ELRSTxRate* rate = ELRSTxProtocol::findRate(rateHz);
    if (!rate || !this->task) return false;

    this->protocol.announceRate(rate);
    return true;
}

//=====================================================================
//=====================================================================
bool ELRSTxRadio::changeRate(int rateHz, uint8_t telemetryRatio)
{
    if ((telemetryRatio == 1) || (telemetryRatio & (telemetryRatio - 1))) return false;
    if (!this->announceRate(rateHz)) return false;
    const uint32_t t = millis();
    while (!this->isRateAnnounced() && (millis() - t < 500)) delay(1);
    this->end();
    this->protocol.changeRate(telemetryRatio);
    return this->startTask();
}

//=====================================================================
//=====================================================================
bool ELRSTxRadio::startTask()
{
    this->buildToneTables();
    this->getStats(NULL, true);

    if (this->startTasks(true)) return true;
    if (!this->decoder) return false;

    //There is no memory for the tasks. Control is more important than telemetry.
    this->releaseReceiver();
    return this->startTasks(false);
}

//=====================================================================
//=====================================================================
bool ELRSTxRadio::startTasks(bool useTelemetry)
{
    this->stopRequested = false;
    if (!this->startReceiveTask(useTelemetry)) return false;

    this->running = true;
    if (xTaskCreatePinnedToCore(taskProc, "elrs_tx", ELRS_TASK_STACK, this, ELRS_TASK_PRIORITY, &this->task, ELRS_TASK_CORE) != pdPASS)
    {
        this->task = NULL;
        this->running = false;
        this->end();
        return false;
    }
    //idle task of the core does not get time regularly
    disableCore0WDT();
    return true;
}

//=====================================================================
//=====================================================================
bool ELRSTxRadio::startReceiveTask(bool useTelemetry)
{
    const ELRSTxRate* rate = this->protocol.getRate();
    const int ratio = this->protocol.getTelemetryRatio();

    this->receiveBusy = false;
    this->downlink.start(rate->size);
    memset(&this->telemetry, 0, sizeof(this->telemetry));
    memset(this->receivedChannels, 0, sizeof(this->receivedChannels));
    this->gain = searchGains[0];
    this->missed = 0;
    this->history = 0;
    this->historyCount = 0;
    for (int i = 0; i < 2; i++)
    {
        this->timeKnown[i] = false;
        this->timeMissed[i] = 0;
    }
    this->freqKnown = false;
    this->connectionTimeoutMs = max(TELEMETRY_TIMEOUT_MS, 6 * ratio * rate->interval / 1000);

    this->telemetryEnabled = useTelemetry && ratio && this->allocateReceiver(rate);
    if (!this->telemetryEnabled) return true;

    this->decoder->init(rate, this->protocol.isInverted(), this->trimPpm);
    ELRSRecorder::setInverted(this->protocol.isInverted());

    this->receiveTaskRunning = true;
    if (xTaskCreatePinnedToCore(receiveTaskProc, "elrs_rx", ELRS_RECEIVE_TASK_STACK, this, ELRS_RECORD_TASK_PRIORITY, &this->receiveTask, ELRS_RECEIVE_TASK_CORE) != pdPASS)
    {
        this->receiveTask = NULL;
        this->receiveTaskRunning = false;
        return false;
    }
    return true;
}

//=====================================================================
//=====================================================================
void ELRSTxRadio::end()
{
    this->stopRequested = true;
    if (this->task)
    {
        while (this->running) delay(1);
        this->task = NULL;
        enableCore0WDT();
    }
    if (this->receiveTask)
    {
        //The task deletes itself after it is notified, so wait for the last packet before.
        while (this->receiveBusy) delay(1);
        xTaskNotifyGive(this->receiveTask);
        while (this->receiveTaskRunning) delay(1);
        this->receiveTask = NULL;
    }
}

//=====================================================================
//=====================================================================
void ELRSTxRadio::setChannels(const uint16_t* channels)
{
    portENTER_CRITICAL(&this->mux);
    memcpy(this->channels, channels, sizeof(this->channels));
    this->haveChannels = true;
    this->channelsTime = millis();
    portEXIT_CRITICAL(&this->mux);
}

//=====================================================================
//=====================================================================
void ELRSTxRadio::clearChannels()
{
    portENTER_CRITICAL(&this->mux);
    this->haveChannels = false;
    portEXIT_CRITICAL(&this->mux);
}

//=====================================================================
//=====================================================================
bool ELRSTxRadio::isPowerSupported(int mw)
{
    for (const auto& p : POWERS)
    {
        if (p.mw == mw) return true;
    }
    return false;
}

//=====================================================================
//=====================================================================
void ELRSTxRadio::getStats(ELRSTxRadioStats* result, bool reset)
{
    portENTER_CRITICAL(&this->mux);
    if (result) *result = this->stats;
    if (reset)
    {
        memset(&this->stats, 0, sizeof(this->stats));
        this->stats.spareMinUs = INT32_MAX;
    }
    portEXIT_CRITICAL(&this->mux);
}

//=====================================================================
//=====================================================================
void ELRSTxRadio::taskProc(void* param)
{
    ELRSTxRadio* radio = (ELRSTxRadio*)param;
    radio->run();
    radio->running = false;
    vTaskDelete(NULL);
}

//=====================================================================
//=====================================================================
void ELRSTxRadio::run()
{
    const int32_t cyclesPerSlot = this->protocol.getRate()->interval * ELRS_CPU_MHZ;
    const uint32_t interval = cyclesPerSlot - (int32_t)((int64_t)cyclesPerSlot * this->trimPpm / 1000000);
    const uint32_t steps = 2u << this->protocol.getRate()->sf;
    const uint32_t converter = DPORT_REG_READ(REG_CONVERTER);
    const uint32_t fraction = REG_READ(REG_TONE_FRACTION);
    const uint32_t toneOff = DPORT_REG_READ(REG_TONE) & ~TONE_ENABLE;

    if (this->telemetryEnabled && !ELRSRecorder::installInterrupt()) this->telemetryEnabled = false;

    int tuned = -1;
    bool txOn = false;
    bool wasConnected = false;
    uint32_t toneOn = 0;
    uint32_t at = cycles() + 2000 * ELRS_CPU_MHZ;

    while (!this->stopRequested)
    {
        const bool telemetrySlot = this->protocol.isTelemetrySlot();

        //the packet is built just before it is sent, so channels are not outdated
        while (!telemetrySlot && ((int32_t)(at - cycles()) > ELRS_IDLE_US * ELRS_CPU_MHZ)) vTaskDelay(1);

        const uint32_t begin = cycles();

        uint16_t values[ELRS_CHANNELS_COUNT];
        portENTER_CRITICAL(&this->mux);
        memcpy(values, this->channels, sizeof(values));
        const bool valid = this->haveChannels && (millis() - this->channelsTime < ELRS_CHANNELS_TIMEOUT_MS);
        portEXIT_CRITICAL(&this->mux);

        const bool connected = this->isConnected();
        if (wasConnected && !connected) this->resetConnection();
        wasConnected = connected;

        if (!valid || telemetrySlot)
        {
            if (txOn)
            {
                ram_txcal_work_mode();
                DPORT_REG_WRITE(REG_CONVERTER, converter);
                txOn = false;
            }
            if (valid && this->telemetryEnabled)
            {
                this->recordTelemetry(at, interval);
                tuned = -1;
            }
            else
            {
                vTaskDelay(1);
                while (!valid && ((int32_t)(at - cycles()) > 0)) vTaskDelay(1);
            }
            portENTER_CRITICAL(&this->mux);
            this->stats.silentSlots++;
            portEXIT_CRITICAL(&this->mux);
        }
        else
        {
            const int frequency = this->protocol.getFrequency();
            if (frequency != tuned)
            {
                tuneTransmitter(frequency, this->trimPpm);
                tuned = frequency;
            }
            const uint32_t tuneEnd = cycles();

            if (!txOn)
            {
                txcal_debuge_mode(0);
                const int attenuation = constrain(43 + this->backoff - (int8_t)DPORT_REG_READ(REG_TX_POWER), 0, 127);
                REG_WRITE(REG_TONE_FRACTION, fraction & ~3u);
                toneOn = (toneOff & 0xf0000000u) | TONE_ENABLE | (((unsigned)-attenuation & 255) << 10);
                txOn = true;
            }
            const uint32_t setupEnd = cycles();

            uint8_t packet[ELRS_PACKET_SIZE_MAX];
            const bool sync = this->protocol.buildPacket(packet, values, this->powerCode, this->downlink.getAck(), connected, millis());
            const int count = this->protocol.encode(packet, this->symbols);
            const uint32_t buildEnd = cycles();

            const int32_t spare = (int32_t)(at - buildEnd) / ELRS_CPU_MHZ;
            uint32_t late = 0;
            bool sent = false;
            uint32_t endUs = 0;

            portDISABLE_INTERRUPTS();
            if ((int32_t)(at - cycles()) > 2 * ELRS_CPU_MHZ)
            {
                late = playSymbols(this->symbols, count, at, toneOn, toneOff, steps);
                sent = true;
            }
            portENABLE_INTERRUPTS();
            if (sent) this->protocol.packetSent();

            if (!this->holdTx)
            {
                const uint32_t t = cycles();
                REG_WRITE(REG_TONE_FRACTION, fraction);
                ram_txcal_work_mode();
                DPORT_REG_WRITE(REG_CONVERTER, converter);
                txOn = false;
                endUs = (cycles() - t) / ELRS_CPU_MHZ;
            }

            portENTER_CRITICAL(&this->mux);
            if (sent && !sync) this->protocol.unpackChannels(packet, this->receivedChannels);
            ELRSTxRadioStats& s = this->stats;
            if (sent) s.packets++; else s.latePackets++;
            if (sync) s.syncPackets++;
            s.tuneMaxUs = max(s.tuneMaxUs, (tuneEnd - begin) / ELRS_CPU_MHZ);
            s.setupMaxUs = max(s.setupMaxUs, (setupEnd - tuneEnd) / ELRS_CPU_MHZ);
            s.buildMaxUs = max(s.buildMaxUs, (buildEnd - setupEnd) / ELRS_CPU_MHZ);
            s.endMaxUs = max(s.endMaxUs, endUs);
            s.spareMinUs = min(s.spareMinUs, spare);
            s.stepLateMaxCycles = max(s.stepLateMaxCycles, late);
            portEXIT_CRITICAL(&this->mux);
        }

        this->protocol.nextSlot();
        at += interval;
    }

    if (txOn) ram_txcal_work_mode();
    REG_WRITE(REG_TONE_FRACTION, fraction);
    DPORT_REG_WRITE(REG_CONVERTER, converter);
}

//=====================================================================
//=====================================================================
//slotCycle: start of telemetry slot. Receiver has started its packet earlier: right after the previous packet.
bool ELRSTxRadio::recordTelemetry(uint32_t slotCycle, uint32_t interval)
{
    if (this->receiveBusy)
    {
        portENTER_CRITICAL(&this->mux);
        this->stats.telemetrySkipped++;
        portEXIT_CRITICAL(&this->mux);
        return false;
    }

    const ELRSTxRate* rate = this->protocol.getRate();
    const int preamble = rate->preamble * (2 << rate->sf);
    const int length = ELRSLoraDecoder::getLength(rate);
    this->receiveAfterHop = this->protocol.isFirstOnFrequency() ? 1 : 0;
    //the packet, 3/4 of a symbol, and preamble of the answer
    const float samples = 2 * preamble + length + (3 << rate->sf) / 2 + this->telemetry.timeOffset[this->receiveAfterHop];

    tuneReceiver(this->protocol.getFrequency(), this->trimPpm);
    ELRSRecorder::startReceiver(this->gain);

    this->receiveSlot = this->protocol.getSlot();
    this->receiveCycle = slotCycle - interval + TELEMETRY_DELAY_US * ELRS_CPU_MHZ + (int32_t)(samples * ELRS_RECORDER_CYCLES_PER_SAMPLE);

    this->receiveBusy = true;
    ELRSRecorder::prepare(TELEMETRY_LEAD + length + TELEMETRY_TAIL);
    xTaskNotifyGive(this->receiveTask);
    return ELRSRecorder::record(this->receiveCycle - (int32_t)(TELEMETRY_LEAD * ELRS_RECORDER_CYCLES_PER_SAMPLE));
}

//=====================================================================
//=====================================================================
void ELRSTxRadio::receiveTaskProc(void* param)
{
    ELRSTxRadio* radio = (ELRSTxRadio*)param;
    while (true)
    {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (radio->receiveBusy)
        {
            radio->receive();
            radio->receiveBusy = false;
            vTaskPrioritySet(NULL, ELRS_RECORD_TASK_PRIORITY);
        }
        else if (radio->stopRequested) break;
    }
    radio->receiveTaskRunning = false;
    vTaskDelete(NULL);
}

//=====================================================================
//=====================================================================
bool ELRSTxRadio::checkTelemetry(const uint8_t* packet, void* context)
{
    const ELRSTxRadio* radio = (const ELRSTxRadio*)context;
    return ELRSDownlink::isValid(packet, radio->protocol.getRate()->size, radio->protocol.getCrcSeed(), radio->receiveSlot);
}

//=====================================================================
//=====================================================================
//Core 1. Decodes one telemetry packet while it is being recorded.
void ELRSTxRadio::receive()
{
    const int count = ELRSRecorder::filter();
    vTaskPrioritySet(NULL, ELRS_RECEIVE_TASK_PRIORITY);
    const uint32_t begin = micros();
    const ELRSTxRate* rate = this->protocol.getRate();
    const ELRSSamples& samples = ELRSRecorder::getSamples();

    ELRSLoraResult result;
    bool ok = false;
    float level = 0;
    float expected = 0;
    if (count > 0)
    {
        expected = (int32_t)(this->receiveCycle - ELRSRecorder::getStartCycle()) / ELRS_RECORDER_CYCLES_PER_SAMPLE;

        const bool known = this->timeKnown[this->receiveAfterHop] && (this->timeMissed[this->receiveAfterHop] < TELEMETRY_MISSED_SEARCH);
        //Receiver answers by its own timer. After connection the timer is adjusted, and the answer moves by up to 1/3 of a symbol.
        const float window = known ? (3 << rate->sf) / 4 : 1 << rate->sf;
        //Time error above one half of a symbol can not be distinguished from frequency offset, so try several times.
        const float step = known ? 0 : 0.75f * (1 << rate->sf);
        for (int i = 0; (i < (known ? 1 : 3)) && !ok; i++)
        {
            const float t = expected + (i == 1 ? -step : i == 2 ? step : 0);
            ok = this->decoder->decode(samples, t, window, this->telemetry.freqOffset, (i == 0) && this->freqKnown && this->timeKnown[this->receiveAfterHop], checkTelemetry, this, &result) &&
                checkTelemetry(result.packet, this) && ELRSLoraDecoder::isSure(result);
        }

        //power of the beginning of the packet
        const int from = max(0, (int)expected);
        const int to = min(count, from + ELRSLoraDecoder::getDataStart(rate));
        float sum = 1;
        int n = 1;
        for (int i = from, part = 0; i < to; i += 5, n++)
        {
            part = ELRSFindPart(samples, i, part);
            const int16_t* iq = samples.parts[part].iq + 2 * (i - samples.parts[part].start);
            const float a = iq[0];
            const float b = iq[1];
            sum += a * a + b * b;
        }
        level = 10 * log10f(sum / n);
    }

    const int usedGain = this->gain;
    const uint32_t us = micros() - begin;

    portENTER_CRITICAL(&this->mux);
    this->stats.telemetrySlots++;
    if (count <= 0) this->stats.telemetryLost++;
    if (count > 0)
    {
        this->history = (this->history << 1) | (ok ? 1 : 0);
        if (this->historyCount < TELEMETRY_HISTORY) this->historyCount++;
    }
    this->stats.decodeMaxUs = max(this->stats.decodeMaxUs, us);
    this->telemetry.level = level;
    this->telemetry.gain = usedGain;
    if (ok)
    {
        this->stats.telemetryPackets++;
        this->downlink.process(result.packet, rate->size);
        this->lastTelemetryTime = millis();
        this->telemetry.connected = true;
        this->telemetry.downRssi = constrain((int)lrintf(level) - usedGain - RSSI_ZERO, -120, -5);
        this->telemetry.timeOffset[this->receiveAfterHop] += (result.time - expected) * (this->timeKnown[this->receiveAfterHop] && (this->timeMissed[this->receiveAfterHop] < TELEMETRY_MISSED_SEARCH) ? 0.25f : 1.0f);
        this->telemetry.freqOffset += (result.freqOffset - this->telemetry.freqOffset) * (this->freqKnown ? 0.125f : 1.0f);
        this->timeKnown[this->receiveAfterHop] = true;
        this->timeMissed[this->receiveAfterHop] = 0;
        this->freqKnown = true;
    }
    else if ((count > 0) && (++this->timeMissed[this->receiveAfterHop] >= TELEMETRY_MISSED_MAX))
    {
        const int other = 1 - this->receiveAfterHop;
        this->timeMissed[this->receiveAfterHop] = 0;
        this->timeKnown[this->receiveAfterHop] = false;
        this->telemetry.timeOffset[this->receiveAfterHop] = this->timeKnown[other] ? this->telemetry.timeOffset[other] : 0;
    }
    if (!ok && (count > 0) && !this->timeKnown[0] && !this->timeKnown[1])
    {
        //Search: the usual time, then all others from the earliest one, 1.5 symbols apart. Each with all gains.
        const float step = 3 << rate->sf;
        const float range = (TELEMETRY_DELAY_MAX_US - TELEMETRY_DELAY_MIN_US) * ELRS_SAMPLES_PER_US;
        const int place = (this->missed + 1) / sizeof(searchGains) % (2 + (int)ceilf(range / step));
        const float offset = place == 0 ? 0 : (TELEMETRY_DELAY_MIN_US - TELEMETRY_DELAY_US) * ELRS_SAMPLES_PER_US - step / 2 + (place - 1) * step;
        this->telemetry.timeOffset[0] = offset;
        this->telemetry.timeOffset[1] = offset;
    }
    portEXIT_CRITICAL(&this->mux);

    if (ok)
    {
        const float chips = 1 << rate->sf;
        const float snr = result.score > 1.01f ? 10 * log10f((result.score - 1) / (chips - result.score + 1)) : -20;
        this->telemetry.downSnr = constrain((int)lrintf(snr), -20, 20);
    }

    if (count > 0) this->updateGain(ok, level);
}

//=====================================================================
//=====================================================================
void ELRSTxRadio::updateGain(bool ok, float level)
{
    int value = this->gain;
    if (ok)
    {
        this->missed = 0;
        const int error = (int)lrintf(level) - LEVEL_TARGET;
        if (abs(error) > LEVEL_PLAY) value -= error;
    }
    else
    {
        this->missed++;
        if (!this->isConnected())
        {
            value = searchGains[this->missed % sizeof(searchGains)];
        }
        else if (level > LEVEL_OVERLOAD)
        {
            value -= 20;
        }
        else if (this->missed % (level < LEVEL_TARGET - LEVEL_PLAY ? 3 : 6) == 0)
        {
            value += 6;
        }
    }
    this->gain = constrain(value, GAIN_MIN, GAIN_MAX);
}

//=====================================================================
//=====================================================================
bool ELRSTxRadio::isConnected() const
{
    return this->telemetry.connected && (millis() - this->lastTelemetryTime < this->connectionTimeoutMs);
}

//=====================================================================
//=====================================================================
void ELRSTxRadio::resetConnection()
{
    portENTER_CRITICAL(&this->mux);
    this->downlink.start(this->protocol.getRate()->size);
    this->telemetry.connected = false;
    this->telemetry.freqOffset = 0;
    for (int i = 0; i < 2; i++)
    {
        this->telemetry.timeOffset[i] = 0;
        this->timeKnown[i] = false;
        this->timeMissed[i] = 0;
    }
    this->freqKnown = false;
    this->history = 0;
    this->historyCount = 0;
    portEXIT_CRITICAL(&this->mux);
}

//=====================================================================
//=====================================================================
void ELRSTxRadio::getTelemetry(ELRSTelemetryState* result)
{
    portENTER_CRITICAL(&this->mux);
    *result = this->telemetry;
    if (this->protocol.isInverted()) result->freqOffset = -result->freqOffset;
    result->connected = this->isConnected();
    result->haveUplink = this->downlink.getStatistics(&result->uplink);
    const uint32_t mask = (1u << TELEMETRY_HISTORY) - 1;
    result->downLinkQuality = this->historyCount ? 100 * __builtin_popcount(this->history & mask) / this->historyCount : 0;
    portEXIT_CRITICAL(&this->mux);
}

//=====================================================================
//=====================================================================
bool ELRSTxRadio::getReceivedChannels(uint16_t* result)
{
    ELRSUplinkStatistics uplink;
    portENTER_CRITICAL(&this->mux);
    const bool ok = this->isConnected() && this->downlink.getStatistics(&uplink) && uplink.modelMatch;
    memcpy(result, this->receivedChannels, sizeof(this->receivedChannels));
    portEXIT_CRITICAL(&this->mux);

    if (ok) this->protocol.setSignalChannels(result, uplink.linkQuality, uplink.antenna ? uplink.rssi2 : uplink.rssi1);
    return ok;
}

//=====================================================================
//=====================================================================
int ELRSTxRadio::takeTelemetryFrame(uint8_t* buffer)
{
    portENTER_CRITICAL(&this->mux);
    const int size = this->downlink.takeFrame(buffer);
    portEXIT_CRITICAL(&this->mux);
    return size;
}

#endif
