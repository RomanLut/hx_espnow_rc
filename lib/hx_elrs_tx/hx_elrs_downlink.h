// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>

#include "hx_elrs_protocol.h"

//ExpressLRS 4.x: packets from receiver to transmitter.
//There is no hardware access in this file, so it can be tested on PC.
//
//Packet contains link statistics, or 5 bytes of a CRSF frame. On "Full" rates it is 10 bytes, and 6 more with link statistics.
//Every accepted piece of a frame is confirmed with one bit in the packets to receiver, see getAck().

#define ELRS_FRAME_SIZE_MAX     64

typedef struct
{
    int8_t rssi1;           //dBm, negative
    int8_t rssi2;           //0 - no second antenna
    uint8_t antenna;        //0, 1
    uint8_t linkQuality;    //0..100
    int8_t snr;             //dB
    bool modelMatch;
} ELRSUplinkStatistics;

//=====================================================================
//=====================================================================
class ELRSDownlink
{
private:
    ELRSUplinkStatistics statistics;
    bool haveStatistics;

    uint8_t frame[ELRS_FRAME_SIZE_MAX + 1];
    uint8_t frameSize;
    uint8_t nextPiece;
    bool finished;
    bool ack;
    int packetSize;

    void processPiece(uint8_t index, uint8_t resyncIndex, const uint8_t* data, int size);

public:
    ELRSDownlink();

    //Call before a new connection.
    //ExpressLRS receiver does not start frames again after the link was lost or this transmitter was restarted,
    //only if the size of packets is changed. Otherwise the current frame goes on. If both sides do not agree, frames stop for up to 15 seconds.
    //size: ELRS_PACKET_SIZE or ELRS_PACKET_SIZE_FULL
    void start(int size);

    //size: ELRS_PACKET_SIZE or ELRS_PACKET_SIZE_FULL
    //slot: number of the slot in which the packet was received
    static bool isValid(const uint8_t* packet, int size, uint16_t crcSeed, uint8_t slot);

    void process(const uint8_t* packet, int size);

    //has to be sent in every packet to receiver
    bool getAck() const { return this->ack; }

    //returns false if statistics were not received yet
    bool getStatistics(ELRSUplinkStatistics* result) const;

    //Copies received CRSF frame, up to ELRS_FRAME_SIZE_MAX bytes. Returns its size, or 0.
    //Receiver does not send the next frame until the current one is taken.
    int takeFrame(uint8_t* buffer);
};
