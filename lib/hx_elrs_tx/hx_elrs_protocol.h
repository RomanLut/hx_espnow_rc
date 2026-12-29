// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>

//ExpressLRS 4.x, 2.4GHz LoRa, 812.5kHz: packets, frequency hopping and LoRa encoding on the transmitter side.
//There is no hardware access in this file, so it can be tested on PC.

#define ELRS_CHANNELS_COUNT     16
#define ELRS_FREQ_COUNT         80      //2400.4MHz + 1MHz * n
#define ELRS_FREQ_SYNC          40
#define ELRS_HOPS_COUNT         240
#define ELRS_PACKET_SIZE        8

//Symbols of the packet: value of up-chirp, or one of these
#define ELRS_CHIRP_DOWN         1000
#define ELRS_CHIRP_QUARTER      1001    //1/4 of down-chirp
#define ELRS_SYMBOLS_MAX        64

typedef struct
{
    uint16_t hz;
    uint16_t interval;      //us
    uint8_t code;           //number of the rate in SYNC packet
    uint8_t sf;             //spreading factor
    uint8_t size;           //packet size, bytes
    uint8_t preamble;       //symbols
    uint8_t cr;             //coding rate 4/cr
    uint8_t hop;            //packets on one frequency
} ELRSTxRate;

#define ELRS_RATES_COUNT 4
extern const ELRSTxRate HX_ELRS_RATES[ELRS_RATES_COUNT];

//=====================================================================
//=====================================================================
class ELRSTxProtocol
{
private:
    const ELRSTxRate* rate;
    uint8_t uid[6];
    uint8_t hops[ELRS_HOPS_COUNT];
    uint16_t crcSeed;

    uint8_t telemetryRatio;     //0 - no telemetry, otherwise power of 2, 2...128
    bool hybridSwitches;
    uint8_t modelMask;

    uint8_t slot;               //"nonce" in ExpressLRS
    uint8_t hopIndex;
    uint8_t syncSlot;
    uint8_t nextSwitch;
    uint32_t lastSyncTime;
    bool syncSent;

    const ELRSTxRate* nextRate;
    volatile uint8_t announceCount;
    bool announcement;          //the last built packet announces new rate

    void finishPacket(uint8_t* packet, bool sync) const;

public:
    ELRSTxProtocol();

    void init(const uint8_t* uid, const ELRSTxRate* rate, uint8_t telemetryRatio, bool hybridSwitches);
    static const ELRSTxRate* findRate(int hz);

    //0...63: only receiver with the same number outputs channels, -1: disabled. Call after init().
    void setModelId(int id) { this->modelMask = id < 0 ? 0 : ~id & 63; }

    //Receiver stays on the rate of its first connection until power off, unless the transmitter announces another one.
    //Call announceRate(), send packets until isAnnounced() returns true, then call changeRate().
    //packetSent() has to be called for each packet which was really sent.
    void announceRate(const ELRSTxRate* rate);
    bool isAnnounced() const { return this->announceCount == 0; }
    void packetSent();
    void changeRate(uint8_t telemetryRatio);

    const ELRSTxRate* getRate() const { return this->rate; }
    uint8_t getTelemetryRatio() const { return this->telemetryRatio; }

    //Current slot
    uint8_t getSlot() const { return this->slot; }
    uint16_t getCrcSeed() const { return this->crcSeed; }
    bool isFirstOnFrequency() const { return this->slot % this->rate->hop == 0; }
    uint8_t getFrequency() const { return this->hops[this->hopIndex]; }
    bool isTelemetrySlot() const { return this->telemetryRatio && ((this->slot & (this->telemetryRatio - 1)) == 0); }

    //Packet for the current slot. Channels are in CRSF units, 172...1811. Returns true for SYNC packet.
    bool buildPacket(uint8_t* packet, const uint16_t* channels, uint8_t powerCode, bool ack, bool connected, uint32_t timeMs);

    void nextSlot();

    //Returns number of symbols
    int encode(const uint8_t* packet, uint16_t* symbols) const;

    //ExpressLRS sends chirps in opposite direction for half of UIDs
    bool isInverted() const { return (this->uid[5] & 1) == 0; }

    static uint16_t crc14(const uint8_t* data, int size, uint16_t crc);
};
