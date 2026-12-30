// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>
#include <string.h>

#include "hx_elrs_protocol.h"

//Decoder for ExpressLRS LoRa packets: SF5 to SF8, 812.5kHz, 8 or 13 bytes, long interleaver.
//There is no hardware access in this file, so it can be tested on PC.
//
//Input: I/Q samples at 1.625MS/s, two samples per chip, from the two sync chirps on.
//Exact time and frequency offset are found from two sync chirps and two down-chirps after them.
//Then every symbol is one Fourier transform with one sample per chip, taken between the samples if required.
//Every symbol gives soft bits, and every codeword takes the best of its 16 candidates.

#define ELRS_SAMPLES_PER_US     1.625f
#define ELRS_SYMBOL_MAX         256         //chips
#define ELRS_FREQ_OFFSET_MAX    170000      //Hz. The next channel, 1 MHz away, would show up at +-187500

#define ELRS_SAMPLES_PARTS_MAX  4
#define ELRS_SAMPLES_GUARD      3

//Recording, I/Q pairs. It can lie in several parts of memory, because there is no large free block in most cases.
//Every part goes on for ELRS_SAMPLES_GUARD samples of the next one, so 4 samples in a row can be read from the part of the first one.
typedef struct
{
    int count;              //samples
    int partsCount;
    struct
    {
        int start;          //number of the first sample
        int16_t* iq;
    } parts[ELRS_SAMPLES_PARTS_MAX];
} ELRSSamples;

//=====================================================================
//=====================================================================
//Part which holds the sample. from: this part or a later one
static inline int ELRSFindPart(const ELRSSamples& samples, int index, int from = 0)
{
    while ((from + 1 < samples.partsCount) && (samples.parts[from + 1].start <= index)) from++;
    return from;
}

//=====================================================================
//=====================================================================
//Call after all parts are written
static inline void ELRSCopyGuards(const ELRSSamples& samples)
{
    //from the end: a part can be shorter than the guard
    for (int i = samples.partsCount - 2; i >= 0; i--)
    {
        const int size = samples.parts[i + 1].start - samples.parts[i].start;
        memcpy(samples.parts[i].iq + 2 * size, samples.parts[i + 1].iq, ELRS_SAMPLES_GUARD * 2 * sizeof(int16_t));
    }
}

typedef struct
{
    float time;             //sample where the first sync chirp starts
    float freqOffset;       //Hz, of the spectrum as recorded: with the opposite sign if inverted
    float score;            //power of the strongest tone relative to the average
    int spare;              //bits of redundancy, -1: none was needed
    int wrong;              //bits changed by correction
    uint8_t packet[ELRS_PACKET_SIZE_MAX];
} ELRSLoraResult;

//Checksum of the packet
typedef bool (*ELRSPacketCheck)(const uint8_t* packet, void* context);

//=====================================================================
//=====================================================================
//The object takes 12kb, allocate it only if required.
class ELRSLoraDecoder
{
public:
    typedef struct { float r, i; } Complex;
    typedef struct { float c1, s1, c2, s2, c3, s3; } Twiddle;       //factors of FFT block: w, its root, and the product of both

private:
    int sf;
    int cr;
    int size;       //packet, bytes
    bool inverted;
    float trim;

    Twiddle twiddle[64];
    Complex chirp[ELRS_SYMBOL_MAX];
    Complex up[ELRS_SYMBOL_MAX];        //turns up-chirp into a tone, and removes fraction of frequency offset between two tones
    Complex down[ELRS_SYMBOL_MAX];
    Complex buffer[ELRS_SYMBOL_MAX];
    float power[ELRS_SYMBOL_MAX];
    float upPower[ELRS_SYMBOL_MAX];
    uint8_t reverse[ELRS_SYMBOL_MAX];
    float soft[8][2 * ELRS_PACKET_SIZE_MAX];

    float fraction;
    float sum;
    float second;       //the second strongest power

    void fft();
    void setFraction(float value);
    int transformSymbol(const ELRSSamples& samples, float t, bool isUp, bool add);
    float getClearness(int k) const;
    float getPeak(int k) const;
    float findStart(const ELRSSamples& samples, float* t, float* offset);
    int correct(int planes, uint8_t* packet) const;

public:
    ELRSLoraDecoder();

    //trimPpm: correction of carrier frequency which was applied to this receiver. Its sampling clock is not corrected.
    void init(const ELRSTxRate* rate, bool inverted, int trimPpm = 0);

    //Samples from the first sync chirp to the end of the packet
    static int getLength(const ELRSTxRate* rate);
    //Samples from the first sync chirp to the first data symbol
    static int getDataStart(const ELRSTxRate* rate);

    //The first sync chirp is expected at sample t, up to window samples away.
    //freqOffset: expected offset, Hz. known - it is an average of the previous packets.
    //If the message itself is received without any doubt and checksum is correct, redundancy is not decoded.
    //Returns false if there is no packet. Checksum has to be checked in the result!
    bool decode(const ELRSSamples& samples, float t, float window, float freqOffset, bool known, ELRSPacketCheck check, void* context, ELRSLoraResult* result);

    //Is the packet confirmed by more than its checksum? Noise leaves a third or more of the redundant bits wrong.
    static bool isSure(const ELRSLoraResult& result);
};
