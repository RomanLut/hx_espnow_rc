// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#if defined(ESP32)

#include <Arduino.h>

#include "hx_elrs_protocol.h"

//Nothing is sent if channels were not updated for this time, so receiver goes to failsafe
#define ELRS_CHANNELS_TIMEOUT_MS    500

typedef struct
{
    uint32_t packets;
    uint32_t syncPackets;
    uint32_t silentSlots;       //telemetry, or no channels
    uint32_t latePackets;       //not sent, because there was no time left
    uint32_t tuneMaxUs;
    uint32_t setupMaxUs;
    uint32_t buildMaxUs;
    uint32_t endMaxUs;
    int32_t spareMinUs;         //time left before the packet
    uint32_t stepLateMaxCycles; //the largest delay of a frequency step inside of a packet
} ELRSTxRadioStats;

//=====================================================================
//=====================================================================
//Original ESP32 as ExpressLRS transmitter: LoRa chirps are made with test tone generator of Wi-Fi radio.
//The radio is used directly, so Wi-Fi, ESP-NOW and Bluetooth can not be used at the same time.
//The task occupies core 0. Interrupts of core 0 are disabled while packet is being sent.
class ELRSTxRadio
{
private:
    ELRSTxProtocol protocol;
    TaskHandle_t task;
    volatile bool stopRequested;
    volatile bool running;
    int8_t backoff;
    uint8_t powerCode;
    bool holdTx;
    int trimPpm;
    int modelId;

    portMUX_TYPE mux;
    uint16_t channels[ELRS_CHANNELS_COUNT];
    bool haveChannels;
    uint32_t channelsTime;
    ELRSTxRadioStats stats;

    uint16_t symbols[ELRS_SYMBOLS_MAX];

    static void taskProc(void* param);
    void run();
    void buildToneTables();
    static bool startPhy();
    bool startTask();

public:
    ELRSTxRadio();

    static void uidFromPhrase(const char* phrase, uint8_t* uid);

    //telemetryRatio: 0, 2, 4...128
    bool begin(const uint8_t* uid, int rateHz, uint8_t telemetryRatio, bool hybridSwitches, int powerMw);
    void end();

    //Moves connected receiver to another rate. Blocks for up to 0.5s.
    bool changeRate(int rateHz, uint8_t telemetryRatio);
    bool isRunning() const { return this->running; }

    //CRSF units. Nothing is sent until the first call.
    void setChannels(const uint16_t* channels);

    //Stop sending until the next setChannels()
    void clearChannels();

    //Test: do not switch the transmitter off between packets
    void setHoldTx(bool hold) { this->holdTx = hold; }

    //Correction of the crystal, frequency and packet rate. Call before begin().
    void setTrim(int ppm) { this->trimPpm = ppm; }

    //0...63, -1: model match is disabled. Call before begin().
    void setModelId(int id) { this->modelId = id; }

    static bool isPowerSupported(int mw);

    void getStats(ELRSTxRadioStats* result, bool reset);
};

#endif
