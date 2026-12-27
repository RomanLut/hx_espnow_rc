// SPDX-License-Identifier: GPL-3.0-or-later
#if defined(ESP32)

#include "hx_elrs_radio.h"

#include <MD5Builder.h>
#include <esp_wifi.h>
#include <esp_event.h>
#include <esp_netif.h>
#include <esp_timer.h>
#include <math.h>
#include <soc/soc.h>
#include <soc/rtc.h>
#include <soc/dport_access.h>

#define ELRS_CPU_MHZ        240

#define ELRS_TASK_CORE      0
#define ELRS_TASK_PRIORITY  19
#define ELRS_TASK_STACK     4096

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
static void tune(int frequency, int trimPpm)
{
    //Synthesizer is 2.4MHz below the channel, tone generator adds 2.4MHz
    const int xtal = rtc_clk_xtal_freq_get();
    rom_set_rf_freq_offset(xtal == 26 ? 1 : xtal == 24 ? 2 : 0, 2398 + frequency, trimPpm * 2440 * 1024 / 1000000);     //offset is in 1/1024MHz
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
    static bool started = false;
    if (started) return true;

    esp_netif_init();
    esp_event_loop_create_default();
    const wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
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

    started = true;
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
bool ELRSTxRadio::begin(const uint8_t* uid, int rateHz, uint8_t telemetryRatio, bool hybridSwitches, int powerMw)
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
    if (!found || !startPhy()) return false;

    this->protocol.init(uid, rate, telemetryRatio, hybridSwitches);
    this->protocol.setModelId(this->modelId);
    return this->startTask();
}

//=====================================================================
//=====================================================================
bool ELRSTxRadio::changeRate(int rateHz, uint8_t telemetryRatio)
{
    const ELRSTxRate* rate = ELRSTxProtocol::findRate(rateHz);
    if (!rate || !this->task) return false;
    if ((telemetryRatio == 1) || (telemetryRatio & (telemetryRatio - 1))) return false;

    this->protocol.announceRate(rate);
    const uint32_t t = millis();
    while (!this->protocol.isAnnounced() && (millis() - t < 500)) delay(1);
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

    this->stopRequested = false;
    this->running = true;
    //idle task of the core does not get time regularly
    disableCore0WDT();
    if (xTaskCreatePinnedToCore(taskProc, "elrs_tx", ELRS_TASK_STACK, this, ELRS_TASK_PRIORITY, &this->task, ELRS_TASK_CORE) != pdPASS)
    {
        this->task = NULL;
        this->running = false;
        return false;
    }
    return true;
}

//=====================================================================
//=====================================================================
void ELRSTxRadio::end()
{
    if (!this->task) return;
    this->stopRequested = true;
    while (this->running) delay(1);
    this->task = NULL;
    enableCore0WDT();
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

    int tuned = -1;
    bool txOn = false;
    uint32_t toneOn = 0;
    uint32_t at = cycles() + 2000 * ELRS_CPU_MHZ;

    while (!this->stopRequested)
    {
        const uint32_t begin = cycles();

        uint16_t values[ELRS_CHANNELS_COUNT];
        portENTER_CRITICAL(&this->mux);
        memcpy(values, this->channels, sizeof(values));
        const bool valid = this->haveChannels && (millis() - this->channelsTime < ELRS_CHANNELS_TIMEOUT_MS);
        portEXIT_CRITICAL(&this->mux);

        if (!valid || this->protocol.isTelemetrySlot())
        {
            //telemetry is not received yet
            if (txOn)
            {
                ram_txcal_work_mode();
                DPORT_REG_WRITE(REG_CONVERTER, converter);
                txOn = false;
            }
            vTaskDelay(1);
            while (!valid && ((int32_t)(at - cycles()) > 0)) vTaskDelay(1);
            portENTER_CRITICAL(&this->mux);
            this->stats.silentSlots++;
            portEXIT_CRITICAL(&this->mux);
        }
        else
        {
            const int frequency = this->protocol.getFrequency();
            if (frequency != tuned)
            {
                tune(frequency, this->trimPpm);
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

            uint8_t packet[8];
            const bool sync = this->protocol.buildPacket(packet, values, this->powerCode, false, false, millis());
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

#endif
