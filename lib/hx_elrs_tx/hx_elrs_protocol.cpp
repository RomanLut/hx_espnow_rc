// SPDX-License-Identifier: GPL-3.0-or-later
#include "hx_elrs_protocol.h"

#include <string.h>

#define ELRS_VERSION            4
#define ELRS_PACKET_RC          0
#define ELRS_PACKET_SYNC        2

#define ELRS_SYNC_MS_DISCONNECTED   1000
#define ELRS_SYNC_MS_CONNECTED      5000
#define ELRS_ANNOUNCE_COUNT         8       //receiver which misses all of them is lost until power off

//Only rates with 8 bytes packets
const ELRSTxRate HX_ELRS_RATES[ELRS_RATES_COUNT] =
{
    {250,  4000, 27, 6, 8, 14, 8, 4},
    {150,  6666, 24, 7, 8, 12, 8, 4},
    { 50, 20000, 21, 8, 8, 12, 8, 2},
    {500,  2000, 29, 5, 8, 12, 6, 4}
};

//=====================================================================
//=====================================================================
static int limit(int v, int low, int high)
{
    return v < low ? low : v > high ? high : v;
}

//=====================================================================
//=====================================================================
ELRSTxProtocol::ELRSTxProtocol()
{
    const uint8_t zero[6] = {0};
    this->init(zero, &HX_ELRS_RATES[0], 64, false);
}

//=====================================================================
//=====================================================================
void ELRSTxProtocol::init(const uint8_t* uid, const ELRSTxRate* rate, uint8_t telemetryRatio, bool hybridSwitches)
{
    this->rate = rate;
    this->nextRate = rate;
    this->announceCount = 0;
    this->announcement = false;
    memmove(this->uid, uid, 6);
    this->telemetryRatio = telemetryRatio;
    this->hybridSwitches = hybridSwitches;
    this->modelMask = 0;
    this->crcSeed = (((uint16_t)uid[4] << 8) | uid[5]) ^ (ELRS_VERSION << 8);

    this->slot = 0;
    this->hopIndex = 0;
    this->syncSlot = 0;
    this->nextSwitch = 0;
    this->lastSyncTime = 0;
    this->syncSent = false;

    //Each block of 80 hops starts with the SYNC frequency, the others are shuffled
    for (int i = 0; i < ELRS_HOPS_COUNT; i++)
    {
        int k = i % ELRS_FREQ_COUNT;
        this->hops[i] = k == 0 ? ELRS_FREQ_SYNC : k == ELRS_FREQ_SYNC ? 0 : k;
    }

    uint32_t random = ((uint32_t)uid[2] << 24) | ((uint32_t)uid[3] << 16) | ((uint32_t)uid[4] << 8) | (uint8_t)(uid[5] ^ ELRS_VERSION);
    for (int i = 0; i < ELRS_HOPS_COUNT; i++)
    {
        if (i % ELRS_FREQ_COUNT == 0) continue;
        random = (214013u * random + 2531011u) & 0x7fffffffu;
        int k = (i / ELRS_FREQ_COUNT) * ELRS_FREQ_COUNT + (random >> 16) % (ELRS_FREQ_COUNT - 1) + 1;
        uint8_t t = this->hops[i];
        this->hops[i] = this->hops[k];
        this->hops[k] = t;
    }
}

//=====================================================================
//=====================================================================
const ELRSTxRate* ELRSTxProtocol::findRate(int hz)
{
    for (int i = 0; i < ELRS_RATES_COUNT; i++)
    {
        if (HX_ELRS_RATES[i].hz == hz) return &HX_ELRS_RATES[i];
    }
    return NULL;
}

//=====================================================================
//=====================================================================
void ELRSTxProtocol::announceRate(const ELRSTxRate* rate)
{
    this->nextRate = rate;
    this->announceCount = ELRS_ANNOUNCE_COUNT;
}

//=====================================================================
//=====================================================================
void ELRSTxProtocol::packetSent()
{
    if (this->announcement && this->announceCount) this->announceCount--;
    this->announcement = false;
}

//=====================================================================
//=====================================================================
void ELRSTxProtocol::changeRate(uint8_t telemetryRatio)
{
    const uint8_t mask = this->modelMask;
    this->init(this->uid, this->nextRate, telemetryRatio, this->hybridSwitches);
    this->modelMask = mask;
}

//=====================================================================
//=====================================================================
uint16_t ELRSTxProtocol::crc14(const uint8_t* data, int size, uint16_t crc)
{
    crc &= 0x3fff;
    for (int i = 0; i < size; i++)
    {
        crc ^= (uint16_t)data[i] << 6;
        for (int b = 0; b < 8; b++)
        {
            crc = crc & 0x2000 ? (crc << 1) ^ 0x2E57 : crc << 1;
        }
        crc &= 0x3fff;
    }
    return crc;
}

//=====================================================================
//=====================================================================
void ELRSTxProtocol::finishPacket(uint8_t* packet, bool sync) const
{
    //receiver finds the slot number of any other packet with crc
    uint16_t crc = crc14(packet, 7, this->crcSeed ^ (sync ? 0 : this->slot));
    packet[0] |= (crc >> 8) << 2;
    packet[7] = (uint8_t)crc;
}

//=====================================================================
//=====================================================================
bool ELRSTxProtocol::buildPacket(uint8_t* packet, const uint16_t* channels, uint8_t powerCode, bool ack, bool connected, uint32_t timeMs)
{
    memset(packet, 0, 8);

    uint32_t interval = connected ? ELRS_SYNC_MS_CONNECTED : ELRS_SYNC_MS_DISCONNECTED;

    //SYNC packet is sent on one frequency only. Position in the hop is changed, so it does not hit telemetry slot every time.
    //New rate is announced on any frequency.
    const int position = this->slot % this->rate->hop;
    const bool announce = this->announceCount && ((position == 1) || (position == 2));
    this->announcement = announce;
    if (announce ||
        ((this->getFrequency() == ELRS_FREQ_SYNC) &&
        (this->syncSlot / 2 <= position) &&
        (!this->syncSent || (timeMs - this->lastSyncTime > interval))))
    {
        this->syncSent = true;
        this->lastSyncTime = timeMs;
        this->syncSlot = (this->syncSlot + 1) % (this->rate->hop * 2);

        //1:2 - 7, 1:4 - 6 ... 1:128 - 1
        uint8_t ratioCode = 0;
        if (this->telemetryRatio)
        {
            while ((256 >> ratioCode) != this->telemetryRatio) ratioCode++;
        }

        packet[0] = ELRS_PACKET_SYNC;
        packet[1] = this->hopIndex;
        packet[2] = this->slot;
        packet[3] = announce ? this->nextRate->code : this->rate->code;
        packet[4] = (this->hybridSwitches ? 1 : 0) | (ratioCode << 1);
        packet[5] = this->uid[4];
        packet[6] = this->uid[5] ^ this->modelMask;
        this->finishPacket(packet, true);
        return true;
    }

    packet[0] = ELRS_PACKET_RC;

    uint64_t bits = 0;
    for (int i = 0; i < 4; i++)
    {
        int v = limit(channels[i], 172, 1811);
        bits |= (uint64_t)(((v - 172) * 1023 * 2 / (1811 - 172) + 1) / 2) << (10 * i);
    }
    for (int i = 0; i < 5; i++)
    {
        packet[1 + i] = (uint8_t)(bits >> (8 * i));
    }

    uint8_t switches;
    if (this->hybridSwitches)
    {
        //3 bits: number of the switch, 3 bits: position. The last one has 4 bits.
        int v = channels[5 + this->nextSwitch];
        if (this->nextSwitch == 6)
        {
            switches = (6 << 3) | (limit(v - 191, 0, 1792 - 191) * 16 / (1792 - 191 + 1));
        }
        else
        {
            int position = 7;       //middle
            if ((v < 992 - 60) || (v > 992 + 60)) position = limit(((v - 191) * 10 / (1792 - 191) + 1) / 2, 0, 5);
            switches = (this->nextSwitch << 3) | position;
        }
        this->nextSwitch = (this->nextSwitch + 1) % 7;
    }
    else
    {
        int k = ((this->slot & 7) + ((this->slot >> 3) & 1)) & 7;
        switches = k == 7 ? powerCode & 63 : limit(channels[5 + k] - 191, 0, 1792 - 191) * 64 / (1792 - 191 + 1);
    }
    packet[6] = switches | (ack ? 0x40 : 0) | (channels[4] > 992 ? 0x80 : 0);

    this->finishPacket(packet, false);
    return false;
}

//=====================================================================
//=====================================================================
void ELRSTxProtocol::nextSlot()
{
    this->slot++;
    if (this->slot % this->rate->hop == 0)
    {
        this->hopIndex = (this->hopIndex + 1) % ELRS_HOPS_COUNT;
    }
}

//=====================================================================
//=====================================================================
int ELRSTxProtocol::encode(const uint8_t* packet, uint16_t* symbols) const
{
    const int sf = this->rate->sf;
    const int cr = this->rate->cr;
    int n = 0;

    for (int i = 0; i < this->rate->preamble; i++) symbols[n++] = 0;
    symbols[n++] = 8;
    symbols[n++] = 16;
    symbols[n++] = ELRS_CHIRP_DOWN;
    symbols[n++] = ELRS_CHIRP_DOWN;
    symbols[n++] = ELRS_CHIRP_QUARTER;
    if (sf < 7)
    {
        symbols[n++] = 1;
        symbols[n++] = 1;
    }

    //whitening and Hamming code, one bit plane for each bit of code word
    const int nibbles = 2 * this->rate->size;
    uint32_t plane[8] = {0};
    uint8_t white = 255;
    for (int i = 0; i < this->rate->size; i++)
    {
        uint8_t b = packet[i] ^ white;
        white = (uint8_t)((white << 1) | (((white >> 7) ^ (white >> 5) ^ (white >> 4) ^ (white >> 3)) & 1));
        for (int k = 0; k < 4; k++)
        {
            plane[k] |= (uint32_t)(((b >> k) & 1) | (((b >> (k + 4)) & 1) << 1)) << (2 * i);
        }
    }
    plane[4] = plane[0] ^ plane[1] ^ plane[2];
    plane[5] = plane[1] ^ plane[2] ^ plane[3];
    plane[6] = plane[0] ^ plane[1] ^ plane[3];
    plane[7] = plane[0] ^ plane[2] ^ plane[3];

    //long interleaver
    const int total = nibbles * cr;
    const int count = sf < 7 ? (total + sf - 1) / sf : (total + 16 + sf - 1) / sf;
    int row = 0;
    int col = 0;
    for (int i = 0; i < count; i++)
    {
        const int bits = (sf >= 7) && (i < 8) ? sf - 2 : sf;      //the first 8 symbols carry 2 bits less
        uint32_t g = 0;
        for (int k = 0; k < bits; k++)
        {
            g |= ((plane[row] >> col) & 1) << k;
            if (++col == nibbles)
            {
                col = 0;
                if (++row == cr)
                {
                    row = 0;
                    col = 1;
                }
            }
        }
        if (bits < sf)
        {
            g = (g << 2) | ((uint32_t)(__builtin_popcount(g) & 1) << 1);
        }
        //Gray code
        g ^= g >> 1;
        g ^= g >> 2;
        g ^= g >> 4;
        symbols[n++] = (g + 1) & ((1u << sf) - 1);
    }
    return n;
}
