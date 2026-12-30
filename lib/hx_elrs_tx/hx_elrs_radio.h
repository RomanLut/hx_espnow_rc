// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#if defined(ESP32)

#include <Arduino.h>

#include "hx_elrs_protocol.h"
#include "hx_elrs_downlink.h"
#include "hx_elrs_lora_decoder.h"
#include "hx_elrs_recorder.h"

//Nothing is sent if channels were not updated for this time, so receiver goes to failsafe
#define ELRS_CHANNELS_TIMEOUT_MS    500

typedef struct
{
    uint32_t packets;
    uint32_t syncPackets;
    uint32_t silentSlots;       //telemetry, or no channels
    uint32_t telemetrySlots;    //recorded
    uint32_t telemetryPackets;  //correct
    uint32_t telemetrySkipped;  //not recorded, because the previous one was not processed yet
    uint32_t telemetryLost;     //recordings that were not filtered in time
    uint32_t decodeMaxUs;
    uint32_t latePackets;       //not sent, because there was no time left
    uint32_t tuneMaxUs;
    uint32_t setupMaxUs;
    uint32_t buildMaxUs;
    uint32_t endMaxUs;
    int32_t spareMinUs;         //time left before the packet
    uint32_t stepLateMaxCycles; //the largest delay of a frequency step inside of a packet
} ELRSTxRadioStats;

typedef struct
{
    bool connected;             //telemetry is being received
    bool haveUplink;
    ELRSUplinkStatistics uplink;    //measured by receiver
    int8_t downRssi;            //dBm. Not calibrated, a few dB may be wrong.
    int8_t downSnr;             //dB
    uint8_t downLinkQuality;    //0..100
    float freqOffset;           //Hz, carrier of the receiver relative to this transmitter
    float timeOffset[2];        //of telemetry packets, samples at 1.625MS/s. [1] - receiver has changed the frequency before the packet
    int gain;
    float level;                //dB
} ELRSTelemetryState;

//=====================================================================
//=====================================================================
//Original ESP32 as ExpressLRS transmitter: LoRa chirps are made with test tone generator of Wi-Fi radio.
//The radio is used directly, so Wi-Fi, ESP-NOW and Bluetooth can not be used at the same time.
//The task occupies core 0. Interrupts of core 0 are disabled while packet is being sent.
//Telemetry is recorded in the pauses between packets. The second task on core 1 decodes it.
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
    uint16_t receivedChannels[ELRS_CHANNELS_COUNT];
    ELRSTxRadioStats stats;

    uint16_t symbols[ELRS_SYMBOLS_MAX];

    //telemetry
    bool telemetryEnabled;
    TaskHandle_t receiveTask;
    volatile bool receiveTaskRunning;
    volatile bool receiveBusy;
    ELRSLoraDecoder* decoder;
    ELRSDownlink downlink;
    uint8_t receiveSlot;
    uint8_t receiveAfterHop;        //0, 1
    uint32_t receiveCycle;          //expected time of the first sync chirp
    volatile int gain;
    int missed;                     //packets in a row
    uint32_t history;               //the last packets, bit 0 - the newest one
    int historyCount;
    bool timeKnown[2];
    int timeMissed[2];
    bool freqKnown;
    uint32_t connectionTimeoutMs;
    uint32_t lastTelemetryTime;
    ELRSTelemetryState telemetry;

    static void taskProc(void* param);
    void run();
    static void receiveTaskProc(void* param);
    void receive();
    bool recordTelemetry(uint32_t slotCycle, uint32_t interval);
    static bool checkTelemetry(const uint8_t* packet, void* context);
    void updateGain(bool ok, float level);
    void buildToneTables();
    static bool startPhy();
    bool startTask();
    bool allocateReceiver(const ELRSTxRate* rate);
    void releaseReceiver();
    bool startTasks(bool useTelemetry);
    bool startReceiveTask(bool useTelemetry);
    bool isConnected() const;
    void resetConnection();

public:
    ELRSTxRadio();

    static void uidFromPhrase(const char* phrase, uint8_t* uid);

    //telemetryRatio: 0, 2, 4...128
    bool begin(const uint8_t* uid, int rateHz, uint8_t telemetryRatio, ELRSSwitchMode switchMode, int powerMw);
    void end();

    //Is there enough memory for telemetry at this rate? It can be allocated only before the first begin():
    //there is not enough free memory later. Slower rates require more memory.
    bool haveTelemetryMemory(int rateHz) const;

    //Tells connected receiver to change the rate, until isRateAnnounced(). This transmitter stays on the current rate.
    //Packets are sent only while setChannels() is called.
    bool announceRate(int rateHz);
    bool isRateAnnounced() const { return this->protocol.isAnnounced(); }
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

    //false if telemetry is off, or there is not enough memory
    bool isTelemetryEnabled() const { return this->telemetryEnabled; }
    void getTelemetry(ELRSTelemetryState* result);
    //millis() of the last correct packet. Valid if connected.
    uint32_t getLastTelemetryTime() const { return this->lastTelemetryTime; }
    //Channels as flight controller gets them from receiver, ELRS_CHANNELS_COUNT values in CRSF units.
    //Returns false if receiver does not output channels: it is not connected, or its Model ID is different. Requires telemetry.
    bool getReceivedChannels(uint16_t* result);
    //CRSF frame from flight controller, up to ELRS_FRAME_SIZE_MAX bytes. Returns its size, or 0.
    int takeTelemetryFrame(uint8_t* buffer);
};

#endif
