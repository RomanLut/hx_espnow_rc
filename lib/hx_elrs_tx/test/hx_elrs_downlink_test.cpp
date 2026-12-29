// SPDX-License-Identifier: GPL-3.0-or-later
//Test on PC. This folder is not compiled by PlatformIO.
//g++ -O2 -Wall -I.. hx_elrs_downlink_test.cpp ../hx_elrs_protocol.cpp ../hx_elrs_downlink.cpp ../hx_elrs_lora_decoder.cpp -o test && ./test

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <random>
#include <vector>

#include "hx_elrs_protocol.h"
#include "hx_elrs_downlink.h"
#include "hx_elrs_lora_decoder.h"

static const uint8_t uid[6] = { 1, 2, 3, 44, 55, 66 };
static const uint16_t crcSeed = ((55 << 8) | 66) ^ 0x0400;

static int checks = 0;
static int errors = 0;
static std::mt19937 generator(1);

//=====================================================================
//=====================================================================
static void check(bool ok, const char* text)
{
    checks++;
    if (ok) return;
    errors++;
    printf("FAILED: %s\n", text);
}

//=====================================================================
//=====================================================================
static float gauss()
{
    static std::normal_distribution<float> d(0, 1);
    return d(generator);
}

//=====================================================================
//=====================================================================
static void finishPacket(uint8_t* packet, uint8_t slot)
{
    packet[0] &= 3;
    const uint16_t crc = ELRSTxProtocol::crc14(packet, 7, crcSeed ^ slot);
    packet[0] |= (crc >> 8) << 2;
    packet[7] = (uint8_t)crc;
}

//=====================================================================
//=====================================================================
//Packet as I/Q at 1.625MS/s, starting from preamble. The first sync chirp starts at sample *t.
static std::vector<int16_t> makeSignal(const ELRSTxRate* rate, const uint8_t* packet, float freqOffset, float delay, float level, float noise, float* t)
{
    ELRSTxProtocol protocol;
    protocol.init(uid, rate, 64, false);
    uint16_t symbols[ELRS_SYMBOLS_MAX];
    const int count = protocol.encode(packet, symbols);

    const int chips = 1 << rate->sf;
    const double speed = 1 + freqOffset / 2440e6;       //one crystal makes carrier and chips
    const int samples = 2 * chips * (count + 2);
    std::vector<int16_t> iq(2 * samples);

    double phase = 0;
    const int fine = 8;
    for (int n = 0; n < samples; n++)
    {
        bool on = false;
        for (int k = 0; k < fine; k++)
        {
            double chip = (n + (k + 0.5) / fine - delay) / 2 * speed;
            double f = 0;
            on = false;
            for (int s = 0; (s < count) && (chip >= 0); s++)
            {
                const double length = symbols[s] == ELRS_CHIRP_QUARTER ? chips / 4 : chips;
                if (chip < length)
                {
                    const bool down = symbols[s] >= ELRS_CHIRP_DOWN;
                    const double place = down ? chip : fmod(chip + symbols[s], chips);
                    f = (place / chips - 0.5) * (down ? -1 : 1);
                    on = true;
                    break;
                }
                chip -= length;
            }
            phase += 2 * M_PI * (f + freqOffset / 812500.0) / 2 / fine;
        }
        const float a = on ? level : 0;
        iq[2 * n] = (int16_t)lrintf(a * cos(phase) + noise * gauss());
        iq[2 * n + 1] = (int16_t)lrintf(a * sin(phase) + noise * gauss());
    }
    *t = delay + rate->preamble * 2 * chips / speed;
    return iq;
}

//=====================================================================
//=====================================================================
static uint8_t expectedSlot;
static bool checkPacket(const uint8_t* packet, void* context)
{
    return ELRSDownlink::isValid(packet, crcSeed, *(uint8_t*)context);
}

//=====================================================================
//=====================================================================
static void testDecoder(ELRSLoraDecoder* decoder, const ELRSTxRate* rate)
{
    decoder->init(rate, false);

    //noise is in the whole band of 1.625MHz
    static const struct { float snr; int count; int least; } cases[] =
    {
        { 40, 60, 60 },
        { 5, 60, 60 },
        { 0, 60, 54 }
    };
    for (const auto& c : cases)
    {
        int good = 0;
        for (int i = 0; i < c.count; i++)
        {
            uint8_t packet[8];
            for (int k = 0; k < 7; k++) packet[k] = generator();
            packet[0] &= 1;
            expectedSlot = generator();
            finishPacket(packet, expectedSlot);

            const float freqOffset = (int)(generator() % 200000) - 100000;
            const float delay = 3 + (generator() % 1000) / 100.0f;
            const float level = 800;
            const float noise = level / powf(10, c.snr / 20) / sqrtf(2);
            float t;
            const std::vector<int16_t> iq = makeSignal(rate, packet, freqOffset, delay, level, noise, &t);

            ELRSLoraResult result;
            const bool known = i & 1;
            const float error = (int)(generator() % 13) - 6;
            const bool ok = decoder->decode(iq.data(), iq.size() / 2, t + error, 40, known ? freqOffset + 500 : 0, known, checkPacket, &expectedSlot, &result) &&
                checkPacket(result.packet, &expectedSlot) && ELRSLoraDecoder::isSure(result);
            if (!ok) continue;
            good++;
            check(memcmp(result.packet, packet, 8) == 0, "packet is not the same");
            check(fabsf(result.time - t) < 2, "time");
            check(fabsf(result.freqOffset - freqOffset) < 0.3f * 812500 / (1 << rate->sf), "frequency offset");
        }
        printf("%d Hz, SNR %.0f dB: %d of %d\n", rate->hz, c.snr, good, c.count);
        check(good >= c.least, "too many packets are lost");
    }

    //noise only
    int wrong = 0;
    for (int i = 0; i < 300; i++)
    {
        std::vector<int16_t> iq(2 * (ELRSLoraDecoder::getLength(rate) + 100));
        for (auto& v : iq) v = (int16_t)(300 * gauss());
        ELRSLoraResult result;
        expectedSlot = i;
        wrong += decoder->decode(iq.data(), iq.size() / 2, 40, 40, 0, false, checkPacket, &expectedSlot, &result) && checkPacket(result.packet, &expectedSlot) && ELRSLoraDecoder::isSure(result);
    }
    check(wrong == 0, "packet in noise");
}

//=====================================================================
//=====================================================================
//The sender side as in ExpressLRS receiver: a piece is repeated until it is confirmed
static void testFrames(int lossPercent)
{
    ELRSDownlink downlink;
    downlink.reset();

    bool expectedAck = true;
    int got = 0;
    for (int n = 0; n < 200; n++)
    {
        uint8_t frame[64];
        const int size = 4 + generator() % 61;
        frame[0] = 0xc8;
        frame[1] = size - 2;
        for (int i = 2; i < size; i++) frame[i] = generator();

        int offset = 0;
        int piece = 1;
        bool done = false;
        uint8_t result[ELRS_FRAME_SIZE_MAX];
        int received = 0;
        for (int step = 0; !done && (step < 10000); step++)
        {
            //every third packet is link statistics, which carries one byte
            const bool statistics = step % 3 == 0;
            const int room = statistics ? 1 : 5;
            const int length = size - offset < room ? size - offset : room;
            const bool last = (piece > 1) && (offset + length >= size);
            uint8_t packet[8] = { 0 };
            packet[0] = statistics ? 0 : 1;
            packet[1] = last ? 0 : piece;
            memcpy(packet + (statistics ? 6 : 2), frame + offset, length);
            if (statistics)
            {
                packet[2] = 77;
                packet[3] = 128;
                packet[4] = 99;
                packet[5] = (uint8_t)-20;
            }
            const uint8_t slot = generator();
            finishPacket(packet, slot);

            if ((int)(generator() % 100) >= lossPercent)
            {
                check(ELRSDownlink::isValid(packet, crcSeed, slot), "crc");
                check(!ELRSDownlink::isValid(packet, crcSeed, slot + 1), "crc of another slot");
                downlink.process(packet);
            }
            if (!received) received = downlink.takeFrame(result);

            //confirmation is sent in every packet, so it is never lost
            if (downlink.getAck() == expectedAck)
            {
                offset += length;
                piece++;
                expectedAck = !expectedAck;
                done = last;
            }
        }
        if (received == size && !memcmp(result, frame, size)) got++;
    }
    printf("frames, %d%% of packets lost: %d of 200\n", lossPercent, got);
    check(got == 200, "frames are lost");

    ELRSUplinkStatistics s;
    check(downlink.getStatistics(&s) && (s.rssi1 == -77) && (s.antenna == 0) && (s.rssi2 == 0) && s.modelMatch && (s.linkQuality == 99) && (s.snr == -5), "statistics");
}

//=====================================================================
//=====================================================================
//New rate is announced in packets which are really sent, also if the transmitter was late for a while
static void testAnnounce(const ELRSTxRate* rate, const ELRSTxRate* next, int ratio, int late)
{
    ELRSTxProtocol protocol;
    protocol.init(uid, rate, ratio, false);
    uint16_t channels[ELRS_CHANNELS_COUNT];
    for (auto& c : channels) c = 992;
    protocol.announceRate(next);
    int heard = 0;
    int slot = 0;
    for (; !protocol.isAnnounced() && (slot < 1000); slot++, protocol.nextSlot())
    {
        if (protocol.isTelemetrySlot()) continue;
        uint8_t packet[8];
        const bool sync = protocol.buildPacket(packet, channels, 0, false, true, slot * rate->interval / 1000);
        if (slot < late) continue;
        protocol.packetSent();
        if (sync && (packet[3] == next->code)) heard++;
    }
    check(protocol.isAnnounced(), "rate is not announced");
    check(heard >= 8, "announcements were not sent");
    check((slot - late) * rate->interval < 900000, "announcement is too long");
    protocol.changeRate(ratio);
    check(protocol.getRate() == next, "rate");
}

//=====================================================================
//=====================================================================
int main()
{
    ELRSLoraDecoder* decoder = new ELRSLoraDecoder();
    for (int i = 0; i < ELRS_RATES_COUNT; i++) testDecoder(decoder, &HX_ELRS_RATES[i]);
    delete decoder;

    for (int i = 0; i < ELRS_RATES_COUNT; i++)
    {
        for (int k = 0; k < ELRS_RATES_COUNT; k++)
        {
            for (int ratio : { 0, 2, 4, 64 })
            {
                if (i == k) continue;
                testAnnounce(&HX_ELRS_RATES[i], &HX_ELRS_RATES[k], ratio, 0);
                testAnnounce(&HX_ELRS_RATES[i], &HX_ELRS_RATES[k], ratio, 50);
            }
        }
    }

    testFrames(0);
    testFrames(30);

    printf("%d checks, %d errors\n", checks, errors);
    return errors ? 1 : 0;
}
