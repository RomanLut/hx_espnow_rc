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
static void finishPacket(uint8_t* packet, int size, uint8_t slot)
{
    if (size == ELRS_PACKET_SIZE_FULL)
    {
        const uint16_t crc = ELRSTxProtocol::crc16(packet, 11, crcSeed ^ slot);
        packet[11] = (uint8_t)crc;
        packet[12] = crc >> 8;
        return;
    }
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
    protocol.init(uid, rate, 64, ELRS_SWITCHES_WIDE);
    uint16_t symbols[ELRS_SYMBOLS_MAX];
    const int count = protocol.encode(packet, symbols);
    check(count <= ELRS_SYMBOLS_MAX, "too many symbols");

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
static int expectedSize;
static bool checkPacket(const uint8_t* packet, void* context)
{
    return ELRSDownlink::isValid(packet, expectedSize, crcSeed, *(uint8_t*)context);
}

//=====================================================================
//=====================================================================
static void testDecoder(ELRSLoraDecoder* decoder, const ELRSTxRate* rate)
{
    decoder->init(rate, false);
    expectedSize = rate->size;

    //noise is in the whole band of 1.625MHz
    //SF5 loses about 1% of packets at 5dB and 4% at 0dB. The limits hold for any seed of the generator.
    static const struct { float snr; int count; int least; float tones; float samples; } cases[] =
    {
        { 40, 60, 60, 0.3f, 2 },
        { 5, 60, 54, 0.6f, 2 },
        { 0, 60, 48, 1.2f, 4 }
    };
    for (const auto& c : cases)
    {
        int good = 0;
        for (int i = 0; i < c.count; i++)
        {
            uint8_t packet[ELRS_PACKET_SIZE_MAX];
            for (int k = 0; k < rate->size; k++) packet[k] = generator();
            packet[0] &= 1;
            expectedSlot = generator();
            finishPacket(packet, rate->size, expectedSlot);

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
            check(memcmp(result.packet, packet, rate->size) == 0, "packet is not the same");
            check(fabsf(result.time - t) < c.samples, "time");
            check(fabsf(result.freqOffset - freqOffset) < c.tones * 812500 / (1 << rate->sf), "frequency offset");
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
static void testFrames(int size, int lossPercent)
{
    const bool full = size == ELRS_PACKET_SIZE_FULL;
    const int payload = full ? 1 : 2;       //place in the packet
    ELRSDownlink downlink;
    downlink.reset();

    bool expectedAck = true;
    int got = 0;
    for (int n = 0; n < 200; n++)
    {
        uint8_t frame[64];
        const int frameSize = 4 + generator() % 61;
        frame[0] = 0xc8;
        frame[1] = frameSize - 2;
        for (int i = 2; i < frameSize; i++) frame[i] = generator();

        int offset = 0;
        int piece = 1;
        bool done = false;
        uint8_t result[ELRS_FRAME_SIZE_MAX];
        int received = 0;
        for (int step = 0; !done && (step < 10000); step++)
        {
            //every third packet is link statistics, which carries one byte, or 6
            const bool statistics = step % 3 == 0;
            const int room = (full ? 10 : 5) - (statistics ? 4 : 0);
            const int length = frameSize - offset < room ? frameSize - offset : room;
            const bool last = (piece > 1) && (offset + length >= frameSize);
            uint8_t packet[ELRS_PACKET_SIZE_MAX] = { 0 };
            packet[0] = statistics ? 0 : 1;
            if (full) packet[0] |= (last ? 0 : piece) << 3; else packet[1] = last ? 0 : piece;
            memcpy(packet + payload + (statistics ? 4 : 0), frame + offset, length);
            if (statistics)
            {
                packet[payload] = 77;
                packet[payload + 1] = 128;
                packet[payload + 2] = 99;
                packet[payload + 3] = (uint8_t)-20;
            }
            const uint8_t slot = generator();
            finishPacket(packet, size, slot);

            if ((int)(generator() % 100) >= lossPercent)
            {
                check(ELRSDownlink::isValid(packet, size, crcSeed, slot), "crc");
                check(!ELRSDownlink::isValid(packet, size, crcSeed, slot + 1), "crc of another slot");
                downlink.process(packet, size);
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
        if (received == frameSize && !memcmp(result, frame, frameSize)) got++;
    }
    printf("frames in packets of %d bytes, %d%% of packets lost: %d of 200\n", size, lossPercent, got);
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
    protocol.init(uid, rate, ratio, ELRS_SWITCHES_WIDE);
    uint16_t channels[ELRS_CHANNELS_COUNT];
    for (auto& c : channels) c = 992;
    protocol.announceRate(next);
    int heard = 0;
    int slot = 0;
    for (; !protocol.isAnnounced() && (slot < 1000); slot++, protocol.nextSlot())
    {
        if (protocol.isTelemetrySlot()) continue;
        uint8_t packet[ELRS_PACKET_SIZE_MAX];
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
static int unpack10(const uint8_t* data, int k)
{
    uint64_t bits = 0;
    for (int i = 0; i < 5; i++) bits |= (uint64_t)data[i] << (8 * i);
    return (bits >> (10 * k)) & 1023;
}

//=====================================================================
//=====================================================================
//Channels in packets of "Full" rates, as receiver finds them
static void testFull(const ELRSTxRate* rate, ELRSSwitchMode mode)
{
    ELRSTxProtocol protocol;
    protocol.init(uid, rate, 2, mode);
    uint16_t channels[ELRS_CHANNELS_COUNT];
    for (int i = 0; i < ELRS_CHANNELS_COUNT; i++) channels[i] = 172 + 109 * i;      //channel 16: 1807
    channels[1] = 1811;

    int received[ELRS_CHANNELS_COUNT];
    for (int& v : received) v = -1;
    int syncs = 0;
    for (int n = 0; n < 2000; n++, protocol.nextSlot())
    {
        if (protocol.isTelemetrySlot()) continue;
        const uint8_t power = n % 9;
        const bool ack = (n & 2) != 0;
        channels[4] = n & 4 ? 1811 : 172;
        uint8_t packet[ELRS_PACKET_SIZE_MAX];
        const bool sync = protocol.buildPacket(packet, channels, power, ack, true, n * rate->interval / 1000);
        const uint16_t crc = packet[11] | (packet[12] << 8);
        check(crc == ELRSTxProtocol::crc16(packet, 11, crcSeed ^ (sync ? 0 : protocol.getSlot())), "full: crc");
        if (sync)
        {
            syncs++;
            check((packet[0] == 2) && (packet[2] == protocol.getSlot()) && (packet[3] == rate->code) && (packet[5] == uid[4]) && (packet[6] == uid[5]), "full: sync");
            check(packet[4] == ((mode == ELRS_SWITCHES_16CH ? 1 : 0) | (7 << 1)), "full: mode in sync");
            continue;
        }
        const bool high = packet[0] & 0x40;
        check((packet[0] & 3) == 0, "full: type");
        check(((packet[0] >> 2) & 1) == ack, "full: ack");
        check(((packet[0] >> 3) & 7) == (power ? power - 1 : 0), "full: power");
        check((packet[0] >> 7) == (channels[4] > 992), "full: armed");
        check(!high || (mode != ELRS_SWITCHES_8CH), "full: 8 channels");
        const int first = high && (mode == ELRS_SWITCHES_16CH) ? 8 : 0;
        const int second = !high ? 4 : mode == ELRS_SWITCHES_16CH ? 12 : 8;
        for (int i = 0; i < 4; i++)
        {
            received[first + i] = unpack10(packet + 1, i);
            received[second + i] = unpack10(packet + 6, i);
            check(received[first + i] == channels[first + i] / 2, "full: channel");
            check(received[second + i] == channels[second + i] / 2, "full: channel");
        }
    }
    check(syncs > 0, "full: no sync");
    const int count = mode == ELRS_SWITCHES_8CH ? 8 : mode == ELRS_SWITCHES_12CH ? 12 : 16;
    for (int i = 0; i < ELRS_CHANNELS_COUNT; i++) check((received[i] >= 0) == (i < count), "full: number of channels");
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

    for (int hz : { 100, 333 })
    {
        const ELRSTxRate* rate = ELRSTxProtocol::findRate(hz);
        check(rate && ELRSTxProtocol::isFull(rate), "full rate");
        testFull(rate, ELRS_SWITCHES_8CH);
        testFull(rate, ELRS_SWITCHES_12CH);
        testFull(rate, ELRS_SWITCHES_16CH);
    }

    for (int size : { ELRS_PACKET_SIZE, ELRS_PACKET_SIZE_FULL })
    {
        testFrames(size, 0);
        testFrames(size, 30);
    }

    printf("%d checks, %d errors\n", checks, errors);
    return errors ? 1 : 0;
}
