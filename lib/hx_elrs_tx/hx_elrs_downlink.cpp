// SPDX-License-Identifier: GPL-3.0-or-later
#include "hx_elrs_downlink.h"

#include <string.h>

#define ELRS_PACKET_LINK_STATISTICS     0
#define ELRS_PACKET_DATA                1

#define ELRS_PIECE_SIZE                 5
#define ELRS_PIECE_LAST                 0
#define ELRS_PIECE_RESYNC               127

//Full rates
#define ELRS_PIECE_SIZE_FULL            10
#define ELRS_PIECE_RESYNC_FULL          31

#define ELRS_STATISTICS_SIZE            4

//=====================================================================
//=====================================================================
ELRSDownlink::ELRSDownlink()
{
    this->packetSize = 0;
    this->start(ELRS_PACKET_SIZE);
}

//=====================================================================
//=====================================================================
void ELRSDownlink::start(int size)
{
    memset(&this->statistics, 0, sizeof(this->statistics));
    this->haveStatistics = false;
    if (size == this->packetSize) return;

    this->packetSize = size;
    this->frameSize = 0;
    this->nextPiece = 1;
    this->finished = false;
    this->ack = false;
}

//=====================================================================
//=====================================================================
bool ELRSDownlink::isValid(const uint8_t* packet, int size, uint16_t crcSeed, uint8_t slot)
{
    const uint16_t crc = size == ELRS_PACKET_SIZE_FULL ?
        packet[11] | ((uint16_t)packet[12] << 8) :
        ((uint16_t)(packet[0] >> 2) << 8) | packet[7];
    return ELRSTxProtocol::getChecksum(packet, size, crcSeed ^ slot) == crc;
}

//=====================================================================
//=====================================================================
void ELRSDownlink::process(const uint8_t* packet, int size)
{
    const bool full = size == ELRS_PACKET_SIZE_FULL;
    const uint8_t index = full ? packet[0] >> 3 : packet[1] & 127;
    const uint8_t resyncIndex = full ? ELRS_PIECE_RESYNC_FULL : ELRS_PIECE_RESYNC;
    const int pieceSize = full ? ELRS_PIECE_SIZE_FULL : ELRS_PIECE_SIZE;
    const uint8_t* const data = packet + (full ? 1 : 2);
    switch (packet[0] & 3)
    {
    case ELRS_PACKET_LINK_STATISTICS:
        this->statistics.rssi1 = -(int8_t)(data[0] & 127);
        this->statistics.antenna = data[0] >> 7;
        this->statistics.rssi2 = -(int8_t)(data[1] & 127);
        this->statistics.modelMatch = (data[1] & 128) != 0;
        this->statistics.linkQuality = data[2] & 127;
        this->statistics.snr = (int8_t)data[3] / 4;
        this->haveStatistics = true;
        this->processPiece(index, resyncIndex, data + ELRS_STATISTICS_SIZE, pieceSize - ELRS_STATISTICS_SIZE);
        break;

    case ELRS_PACKET_DATA:
        this->processPiece(index, resyncIndex, data, pieceSize);
        break;
    }
}

//=====================================================================
//=====================================================================
void ELRSDownlink::processPiece(uint8_t index, uint8_t resyncIndex, const uint8_t* data, int size)
{
    if (index == resyncIndex)
    {
        this->ack = !this->ack;
        this->nextPiece = 1;
        this->frameSize = 0;
        this->finished = false;
        return;
    }

    //previous frame was not taken
    if (this->finished) return;

    if ((index == ELRS_PIECE_LAST) && (this->nextPiece > 1))
    {
        this->finished = true;
    }
    else if ((index == 1) && (this->nextPiece > 1))
    {
        //receiver has started again
        this->nextPiece = 1;
        this->frameSize = 0;
    }
    else if (index != this->nextPiece)
    {
        return;
    }

    if (size > (int)sizeof(this->frame) - this->frameSize) size = sizeof(this->frame) - this->frameSize;
    memcpy(this->frame + this->frameSize, data, size);
    this->frameSize += size;
    this->nextPiece++;
    this->ack = !this->ack;
}

//=====================================================================
//=====================================================================
bool ELRSDownlink::getStatistics(ELRSUplinkStatistics* result) const
{
    *result = this->statistics;
    return this->haveStatistics;
}

//=====================================================================
//=====================================================================
int ELRSDownlink::takeFrame(uint8_t* buffer)
{
    if (!this->finished) return 0;

    //<address> <length> <type> <payload> <crc8>. The last piece is filled up with zeros.
    const int size = this->frame[1] + 2;
    const bool ok = (size >= 4) && (size <= ELRS_FRAME_SIZE_MAX) && (size <= this->frameSize);
    if (ok) memcpy(buffer, this->frame, size);

    this->nextPiece = 1;
    this->frameSize = 0;
    this->finished = false;
    return ok ? size : 0;
}
