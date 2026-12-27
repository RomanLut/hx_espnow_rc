// SPDX-License-Identifier: GPL-3.0-or-later
#include "hx_elrs_downlink.h"

#include <string.h>

#define ELRS_PACKET_LINK_STATISTICS     0
#define ELRS_PACKET_DATA                1

#define ELRS_PIECE_SIZE                 5
#define ELRS_PIECE_LAST                 0
#define ELRS_PIECE_RESYNC               127

//=====================================================================
//=====================================================================
ELRSDownlink::ELRSDownlink()
{
    this->reset();
}

//=====================================================================
//=====================================================================
void ELRSDownlink::reset()
{
    memset(&this->statistics, 0, sizeof(this->statistics));
    this->haveStatistics = false;
    this->frameSize = 0;
    this->nextPiece = 1;
    this->finished = false;
    this->ack = false;
}

//=====================================================================
//=====================================================================
bool ELRSDownlink::isValid(const uint8_t* packet, uint16_t crcSeed, uint8_t slot)
{
    uint8_t data[ELRS_PACKET_SIZE - 1];
    memcpy(data, packet, sizeof(data));
    data[0] &= 3;
    const uint16_t crc = ((uint16_t)(packet[0] >> 2) << 8) | packet[7];
    return ELRSTxProtocol::crc14(data, sizeof(data), crcSeed ^ slot) == crc;
}

//=====================================================================
//=====================================================================
void ELRSDownlink::process(const uint8_t* packet)
{
    const uint8_t index = packet[1] & 127;
    switch (packet[0] & 3)
    {
    case ELRS_PACKET_LINK_STATISTICS:
        this->statistics.rssi1 = -(int8_t)(packet[2] & 127);
        this->statistics.antenna = packet[2] >> 7;
        this->statistics.rssi2 = -(int8_t)(packet[3] & 127);
        this->statistics.modelMatch = (packet[3] & 128) != 0;
        this->statistics.linkQuality = packet[4] & 127;
        this->statistics.snr = (int8_t)packet[5] / 4;
        this->haveStatistics = true;
        this->processPiece(index, packet + 6, 1);
        break;

    case ELRS_PACKET_DATA:
        this->processPiece(index, packet + 2, ELRS_PIECE_SIZE);
        break;
    }
}

//=====================================================================
//=====================================================================
void ELRSDownlink::processPiece(uint8_t index, const uint8_t* data, int size)
{
    if (index == ELRS_PIECE_RESYNC)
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
