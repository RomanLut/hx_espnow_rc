// SPDX-License-Identifier: GPL-3.0-or-later
#if defined(ESP32)

//Arduino is compiled for size, which is too slow here
#pragma GCC optimize ("O2")

#include "hx_elrs_recorder.h"

#include <esp_heap_caps.h>
#include <esp_intr_alloc.h>
#include <esp_rom_sys.h>
#include <soc/dport_access.h>
#include <soc/dport_reg.h>
#include <soc/soc.h>
#include <xtensa/core-macros.h>
#include <xtensa/hal.h>

//Registers of the radio. They are not documented, see ESP-IDF librftest.a: adctrig, mac_init.
#define REG_DUMP_CTRL       0x60033d90u     //14:0 count of samples, bit 16: 16MS/s, bit 19: start, bit 31: enable
#define REG_DUMP_STATUS     0x60033d94u     //14:0 write position
#define REG_DUMP_BYTES      0x60033dc4u
#define REG_RX_GAIN         0x3ff5c02cu     //bit 23: manual, 31:24 gain
#define REG_CONVERTER       0x3ff460a0u
#define ADC_FORCE_ON        (BIT(9) | BIT(8))

#define DUMP_MODE           (BIT(16) | BIT(31))
#define DUMP_START          BIT(19)

#define CAPTURE_ADDRESS     0x3ffe8000u     //the radio can write only here
#define CAPTURE_SIZE        0x10000u
#define CAPTURE_HALF_WORDS  8192
#define CAPTURE_MARGIN      0x4000u         //free memory starts up to 15kb before the capture memory

#define PART_MIN            512             //samples. filter() uses the beginning of the first part before the recording
#define SAMPLE_SIZE         (2 * sizeof(int16_t))

#define HALF_SAMPLES        8188
#define HALVES_MAX          24
#define ISR_EARLY_CYCLES    1500
#define CYCLES_PER_SAMPLE   15              //of 16MS/s

#define FILTER_TAPS         16
#define FILTER_PHASES       13
#define FILTER_CENTER       17              //result 0 is at this sample of 16MS/s
#define FILTER_SHIFT        16

extern "C"
{
    void rom_pbus_workmode(void);
    void rom_pbus_xpd_rx_on(int);
    void rom_pbus_xpd_tx_off(void);
    void rom_set_rxclk_en(int);
}

typedef int16_t FilterTable[FILTER_PHASES][FILTER_TAPS];

//The second stage of the filter: 8MS/s => 1.625MS/s, 16 taps, 13 phases.
//The first stage is in filterHalf(). There are two stages, because both cores together can not read the memory fast enough for one long filter.
static DRAM_ATTR const int8_t filterAdvance[FILTER_PHASES] = {5, 5, 5, 5, 5, 5, 5, 5, 5, 4, 5, 5, 5};
static DRAM_ATTR const int32_t filterBias[FILTER_PHASES] = {28672, 22528, 14336, 2048, -6144, -18432, -30720, -34816, -47104, -55296, 59392, 53248, 38912};
static DRAM_ATTR __attribute__((aligned(4))) const FilterTable filterTable =
{
    {-1819, 2369, -1615, -1280, 6710, -13431, 19967, -24168, 24797, -21665, 15777, -9131, 3327, 217, -1614, 1545},
    {-1787, 2269, -1419, -1578, 7076, -13800, 20252, -24298, 24734, -21429, 15425, -8753, 2995, 451, -1746, 1597},
    {-1751, 2163, -1216, -1882, 7445, -14167, 20529, -24417, 24659, -21183, 15069, -8377, 2670, 678, -1872, 1645},
    {-1711, 2051, -1006, -2193, 7816, -14530, 20797, -24523, 24571, -20928, 14711, -8002, 2350, 899, -1993, 1690},
    {-1668, 1933, -789, -2509, 8189, -14891, 21056, -24617, 24471, -20664, 14349, -7630, 2037, 1112, -2107, 1731},
    {-1621, 1810, -566, -2832, 8565, -15248, 21307, -24698, 24359, -20392, 13984, -7260, 1729, 1319, -2216, 1769},
    {-1571, 1681, -335, -3160, 8942, -15601, 21548, -24767, 24235, -20110, 13616, -6893, 1428, 1518, -2320, 1804},
    {-1517, 1546, -98, -3494, 9321, -15951, 21780, -24824, 24098, -19821, 13245, -6528, 1133, 1710, -2417, 1834},
    {-1460, 1406, 146, -3834, 9702, -16297, 22003, -24869, 23949, -19522, 12871, -6166, 845, 1896, -2509, 1862},
    {-1400, 1260, 397, -4180, 10085, -16640, 22217, -24901, 23788, -19216, 12495, -5806, 563, 2074, -2595, 1886},
    {-1896, 2636, -2160, -424, 5627, -12305, 19059, -23703, 24912, -22321, 16810, -10276, 4354, -525, -1185, 1368},
    {-1874, 2553, -1986, -703, 5985, -12683, 19370, -23870, 24886, -22111, 16469, -9893, 4006, -271, -1334, 1430},
    {-1849, 2464, -1804, -988, 6346, -13058, 19673, -24025, 24848, -21893, 16125, -9511, 3664, -23, -1477, 1489}
};

static uint32_t* const capture = (uint32_t*)CAPTURE_ADDRESS;
static uint8_t* captureBlock = NULL;                                    //with the margin before the capture memory
static ELRSSamples results;
static int resultsMax = 0;
static const FilterTable* tables[2] = { &filterTable, &filterTable };   //each core has its own copy, otherwise they wait for each other
static uint32_t seam[FILTER_TAPS + 2];                                  //values of 8MS/s that both cores need
static bool inverted = false;

static struct
{
    int count;                  //results
    int halves;
    int tail;                   //samples in the last half
    int alone;                  //from this half on core 1 filters without core 0
    uint32_t owner;
    uint32_t ctrl;
    uint32_t ctrlTail;
    volatile bool on;
    volatile int done;          //recorded halves
    uint32_t start[HALVES_MAX]; //CPU cycle
    volatile int prepared;
    volatile int filtered;      //by core 0
    volatile bool failed;       //recording was stopped, do not wait for it
    volatile int late;          //halves that were not filtered before the recorder came back
} rec;

static ELRSRecorderStats stats;

//=====================================================================
//=====================================================================
static inline void __attribute__((always_inline)) barrier()
{
    __asm__ volatile("memw" ::: "memory");
}

//=====================================================================
//=====================================================================
//Gives a half of the memory to the radio. 0 - CPU has both.
static inline void __attribute__((always_inline)) setOwner(uint32_t half)
{
    *(volatile uint32_t*)DPORT_IRAM_DRAM_AHB_SEL_REG = rec.owner | (half << DPORT_MAC_DUMP_MODE_S);
    barrier();
}

//=====================================================================
//=====================================================================
//Starts the half and notes when its first sample came
static inline void __attribute__((always_inline)) startHalf(int k, uint32_t ctrl)
{
    REG_WRITE(REG_DUMP_CTRL, ctrl);
    barrier();
    const uint32_t c = XTHAL_GET_CCOUNT();
    REG_WRITE(REG_DUMP_CTRL, ctrl | DUMP_START);
    REG_WRITE(REG_DUMP_CTRL, ctrl);
    rec.start[k] = c;

    //The converter begins 40 to 60 cycles later, not always after the same time.
    //The moments when write position moves give the time of the samples to 3 cycles. A pause between two readings only makes it larger.
    int least = 1000000;
    for (int i = 0; i < 24; i++)
    {
        const int position = REG_READ(REG_DUMP_STATUS) & 0x7fff;
        const int t = (int)(XTHAL_GET_CCOUNT() - c) - CYCLES_PER_SAMPLE * position;
        if ((position < 1) || (position > 1000)) continue;
        if (t < least) least = t;
    }
    if (least < 1000000) rec.start[k] += (uint32_t)(least - 1);
}

//=====================================================================
//=====================================================================
static void IRAM_ATTR __attribute__((noinline)) recorderIsr(void*)
{
    if (!rec.on)
    {
        XTHAL_SET_CCOMPARE(1, XTHAL_GET_CCOUNT() - 1);
        return;
    }

    const uint32_t c = XTHAL_GET_CCOUNT();
    const int k = rec.done + 1;
    const uint32_t count = k == rec.halves ? rec.tail : HALF_SAMPLES;
    while (((REG_READ(REG_DUMP_STATUS) & 0x7fff) < count) && (XTHAL_GET_CCOUNT() - c < 24000)) {}
    REG_WRITE(REG_DUMP_CTRL, 0);

    if (k < rec.halves)
    {
        const bool last = k == rec.halves - 1;
        setOwner(k & 1 ? 1 : 2);
        startHalf(k, last ? rec.ctrlTail : rec.ctrl);
        XTHAL_SET_CCOMPARE(1, rec.start[k] + CYCLES_PER_SAMPLE * (last ? rec.tail : HALF_SAMPLES) - ISR_EARLY_CYCLES);
    }
    else
    {
        setOwner(0);
        rec.on = false;
        XTHAL_SET_CCOMPARE(1, c - 1);
    }
    barrier();
    rec.done = k;
}

//=====================================================================
//=====================================================================
//The first stage, 16MS/s => 8MS/s: y[m] = x[2m] - 3j x[2m+1] - 3 x[2m+2] + j x[2m+3], the conjugate, one half word each, for m in [from, to).
//Sample: I in bits 0 to 9, -Q in bits 10 to 19.
//
//This function and filterRun() are not in IRAM: each core has its own flash cache, but both would wait for each other at one block of IRAM.
static void __attribute__((noinline)) filterHalf(const uint32_t* w, int from, int to, uint32_t* y)
{
    uint32_t flip = 0x02000200u;
    uint32_t high = 0x03ff0000u;
    __asm__("" : "+r"(flip), "+r"(high));       //keep in registers

    const uint32_t* r = w + 2 * from;
#define FILTER_IN(v)                ((((v) << 6 & high) | ((v) & 1023)) ^ flip)
#define FILTER_OUT(a, b, c, e, k)   { const uint32_t d = 3 * b - e; y[k] = a - 3 * c + (d << 16) - (d >> 16); }
    uint32_t a = FILTER_IN(r[0]);
    uint32_t b = FILTER_IN(r[1]);
    uint32_t c, e;
    r += 2;
    int n = to - from;
    for (; n > 1; n -= 2)
    {
        c = r[0];
        e = r[1];
        c = FILTER_IN(c);
        e = FILTER_IN(e);
        FILTER_OUT(a, b, c, e, 0)
        a = r[2];
        b = r[3];
        a = FILTER_IN(a);
        b = FILTER_IN(b);
        r += 4;
        FILTER_OUT(c, e, a, b, 1)
        y += 2;
    }
    if (n > 0)
    {
        c = FILTER_IN(r[0]);
        e = FILTER_IN(r[1]);
        FILTER_OUT(a, b, c, e, 0)
    }
#undef FILTER_IN
#undef FILTER_OUT
}

//=====================================================================
//=====================================================================
//Sum of 16 products with the multiplier unit of ESP32
#define FILTER_MAC(half) \
    __asm__ volatile( \
        "wsr.acclo %4\n wsr.acchi %4\n addi %1, %1, -4\n addi %2, %2, -4\n" \
        "ldinc m0, %1\n ldinc m1, %1\n ldinc m2, %2\n ldinc m3, %2\n" \
        "loopnez %3, 1f\n" \
        " mula.dd." half "l.ldinc m0, %1, m0, m2\n mula.dd." half "h.ldinc m1, %1, m1, m2\n ldinc m2, %2\n" \
        " mula.dd." half "l.ldinc m0, %1, m0, m3\n mula.dd." half "h.ldinc m1, %1, m1, m3\n ldinc m3, %2\n" \
        "1:\n rsr.acclo %0\n" \
        : "=a"(a), "+a"(y), "+a"(c) : "a"(FILTER_TAPS / 4), "a"(0) : "memory", "acc")

static inline int32_t __attribute__((always_inline)) filterLow(const uint32_t* y, const int16_t* c)
{
    int32_t a;
    FILTER_MAC("l");
    return a;
}

static inline int32_t __attribute__((always_inline)) filterHigh(const uint32_t* y, const int16_t* c)
{
    int32_t a;
    FILTER_MAC("h");
    return a;
}

//=====================================================================
//=====================================================================
//x: center of a result less FILTER_CENTER, in 1/13 of sample, even. Returns the first of its values of 8MS/s.
static inline int __attribute__((always_inline)) filterPlace(int x, int* phase)
{
    const int s = (x + 19 + 26 * 4) / 26 - 4;
    const int e = (26 * s - x) / 2;
    if (phase) *phase = e < 0 ? e + 13 : e;
    return s;
}

//=====================================================================
//=====================================================================
//The second stage: count results from y, whose first word is value y0 of 8MS/s. The first result is at x.
//quarter: turn by -90 degrees that many times
static void __attribute__((noinline)) filterRun(const uint32_t* y, int y0, int x, int count, int quarter, const FilterTable& table, int16_t* dst)
{
    int phase;
    const int s = filterPlace(x, &phase);
    y += s - y0;
    quarter &= 3;
    const int swap = quarter & 1;
    //every second value of 8MS/s has the wrong sign
    const int nr = s ^ ((quarter == 1) || (quarter == 2));
    const int ni = s ^ (quarter < 2) ^ (inverted ? 1 : 0);
    int turn = 0;
    for (; count > 0; count--)
    {
        int a = (filterLow(y, table[phase]) - filterBias[phase]) >> FILTER_SHIFT;
        int b = filterHigh(y, table[phase]) >> FILTER_SHIFT;
        if (swap)
        {
            const int t = a;
            a = b;
            b = t;
        }
        const int u = -((nr ^ turn) & 1);
        const int v = -((ni ^ turn) & 1);
        dst[0] = (int16_t)((a ^ u) - u);
        dst[1] = (int16_t)((b ^ v) - v);
        dst += 2;
        y += filterAdvance[phase];
        turn += filterAdvance[phase];
        if (++phase == FILTER_PHASES) phase = 0;
    }
}

//=====================================================================
//=====================================================================
//Start of the half in 1/13 of sample
static inline int __attribute__((always_inline)) getShift(int k)
{
    return (int)((rec.start[k] - rec.start[0]) * 13 / CYCLES_PER_SAMPLE + 1) & ~1;
}

//=====================================================================
//=====================================================================
//Mixer of the filter, -90 degrees per sample, goes on from the first half
static inline int __attribute__((always_inline)) getQuarter(int k)
{
    return (int)((rec.start[k] - rec.start[0] + CYCLES_PER_SAMPLE / 2) / CYCLES_PER_SAMPLE & 3);
}

//=====================================================================
//=====================================================================
static inline int __attribute__((always_inline)) getHalfSize(int k)
{
    return k == rec.halves - 1 ? rec.tail : HALF_SAMPLES;
}

//=====================================================================
//=====================================================================
//Results that lie completely in the half: from *a up to and without *b
static void IRAM_ATTR __attribute__((noinline)) getSpan(int k, int* a, int* b)
{
    const int shift = getShift(k);
    const int values = getHalfSize(k) / 2 - 1;
    const int first = shift - 18;
    const int last = 26 * (values - FILTER_TAPS) + 6 + shift;
    *a = first <= 0 ? 0 : (first + 127) / 128;
    *b = last < 0 ? 0 : last / 128 + 1;
    if (*b > rec.count) *b = rec.count;
    if (*a > *b) *a = *b;
}

//=====================================================================
//=====================================================================
//Results from a up to and without b, see filterRun(). shift: the time of result 0 before the half
static void IRAM_ATTR __attribute__((noinline)) filterResults(const uint32_t* y, int y0, int shift, int a, int b, int quarter, const FilterTable& table)
{
    int part = 0;
    while (a < b)
    {
        part = ELRSFindPart(results, a, part);
        const int end = part + 1 < results.partsCount ? min(b, results.parts[part + 1].start) : b;
        filterRun(y, y0, 128 * a - shift, end - a, quarter, table, results.parts[part].iq + 2 * (a - results.parts[part].start));
        a = end;
    }
}

//=====================================================================
//=====================================================================
//One core's part of the half: core 0 the first results, core 1 the others, or all of them if it is alone
static void IRAM_ATTR __attribute__((noinline)) filterPart(int k, int core, bool alone)
{
    const uint32_t begin = XTHAL_GET_CCOUNT();
    uint32_t* const w = capture + (k & 1 ? CAPTURE_HALF_WORDS : 0);
    const int values = getHalfSize(k) / 2 - 1;
    const int shift = getShift(k);
    const int quarter = getQuarter(k);
    const FilterTable& table = *tables[core];
    int a, b;
    getSpan(k, &a, &b);

    if ((core == 0) || alone)
    {
        //results over the gap
        int c;
        int d = 0;
        if (k) getSpan(k - 1, &c, &d);
        for (int i = d, part = 0; i < a; i++)
        {
            part = ELRSFindPart(results, i, part);
            int16_t* const iq = results.parts[part].iq + 2 * (i - results.parts[part].start);
            iq[0] = 0;
            iq[1] = 0;
        }
    }

    if (alone)
    {
        filterHalf(w, 0, values, w);
        filterResults(w, 0, shift, a, b, quarter, table);
    }
    else
    {
        //Core 1 also serves interrupts, so it gets less
        const int middle = (a + b) / 2 + (b - a) / 64;
        const int m = filterPlace(128 * middle - shift, NULL);
        if (core == 0)
        {
            filterHalf(w, m, m + FILTER_TAPS + 2, seam);
            barrier();
            rec.prepared = k + 1;       //core 1 can overwrite it now
            filterHalf(w, 0, m, w);
            for (int i = 0; i < FILTER_TAPS + 2; i++) w[m + i] = seam[i];
            filterResults(w, 0, shift, a, middle, quarter, table);
        }
        else
        {
            while (rec.prepared <= k)
            {
                if (rec.failed) return;
            }
            filterHalf(w, m, values, w + 2 * m);
            filterResults(w + 2 * m, m, shift, middle, b, quarter, table);
        }
    }

    if (!alone)
    {
        const uint32_t us = (XTHAL_GET_CCOUNT() - begin) / 240;
        if (us > stats.filterMaxUs[core]) stats.filterMaxUs[core] = us;
    }
    if ((rec.done >= k + 2) && (rec.halves > k + 2)) rec.late++;
    barrier();
    if (core == 0) rec.filtered = k + 1;
}

//=====================================================================
//=====================================================================
int ELRSRecorder::getSize()
{
    return resultsMax;
}

//=====================================================================
//=====================================================================
static void freeResults()
{
    for (int i = 0; i < results.partsCount; i++)
    {
        if ((uint8_t*)results.parts[i].iq != captureBlock) heap_caps_free(results.parts[i].iq);
    }
    results.partsCount = 0;
    resultsMax = 0;
}

//=====================================================================
//=====================================================================
static bool allocateResults(int size)
{
    //The first part is the margin before the capture memory. It is allocated anyway.
    int count = 0;
    const int margin = (int)((CAPTURE_ADDRESS - (uint32_t)captureBlock) / SAMPLE_SIZE) - ELRS_SAMPLES_GUARD;
    if (margin >= PART_MIN)
    {
        results.parts[0] = { 0, (int16_t*)captureBlock };
        results.partsCount = 1;
        count = min(margin, size);
    }

    //One more part. If there is no free block for it, several smaller ones.
    while (count < size)
    {
        if (results.partsCount == ELRS_SAMPLES_PARTS_MAX) return false;
        const int left = size - count + ELRS_SAMPLES_GUARD;
        const int n = min(left, (int)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / SAMPLE_SIZE));
        if ((n < left) && (n < PART_MIN)) return false;
        int16_t* iq = (int16_t*)heap_caps_malloc(n * SAMPLE_SIZE, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (!iq) return false;
        results.parts[results.partsCount++] = { count, iq };
        count += n - ELRS_SAMPLES_GUARD;
    }
    resultsMax = size;
    return true;
}

//=====================================================================
//=====================================================================
bool ELRSRecorder::allocateCapture()
{
    if (captureBlock) return true;

    //A block which contains the required addresses. Allocator offers other parts of memory first.
    void* wrong[8];
    int count = 0;
    while (count < 8)
    {
        uint8_t* p = (uint8_t*)heap_caps_malloc(CAPTURE_MARGIN + CAPTURE_SIZE + sizeof(FilterTable), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (!p) break;
        if (((uint32_t)p <= CAPTURE_ADDRESS) && ((uint32_t)p + CAPTURE_MARGIN >= CAPTURE_ADDRESS))
        {
            captureBlock = p;
            break;
        }
        wrong[count++] = p;
    }
    while (count > 0) heap_caps_free(wrong[--count]);
    if (!captureBlock) return false;

    FilterTable* copy = (FilterTable*)(CAPTURE_ADDRESS + CAPTURE_SIZE);
    memcpy(copy, &filterTable, sizeof(FilterTable));
    tables[1] = copy;
    return true;
}

//=====================================================================
//=====================================================================
bool ELRSRecorder::allocate(int size, int reserve)
{
    if (!allocateCapture()) return false;
    if (resultsMax >= size) return true;

    freeResults();
    if (allocateResults(size) && ((int)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) >= reserve)) return true;
    freeResults();
    return false;
}

//=====================================================================
//=====================================================================
void ELRSRecorder::release()
{
    freeResults();
    heap_caps_free(captureBlock);
    captureBlock = NULL;
    tables[1] = &filterTable;
}

//=====================================================================
//=====================================================================
bool ELRSRecorder::installInterrupt()
{
    static intr_handle_t handle = NULL;
    if (handle) return true;
    return esp_intr_alloc(ETS_INTERNAL_TIMER1_INTR_SOURCE, ESP_INTR_FLAG_LEVEL3 | ESP_INTR_FLAG_IRAM, recorderIsr, NULL, &handle) == ESP_OK;
}

//=====================================================================
//=====================================================================
void ELRSRecorder::setInverted(bool value)
{
    inverted = value;
}

//=====================================================================
//=====================================================================
void ELRSRecorder::startReceiver(int gain)
{
    rom_pbus_workmode();
    rom_pbus_xpd_tx_off();
    rom_pbus_xpd_rx_on(1);
    rom_set_rxclk_en(1);
    REG_WRITE(REG_RX_GAIN, (REG_READ(REG_RX_GAIN) & 0x7fffff) | ((uint32_t)gain << 24) | BIT(23));
}

//=====================================================================
//=====================================================================
void ELRSRecorder::prepare(int count)
{
    if (count > resultsMax) count = resultsMax;

    //samples; every gap brings about 10 for free
    int left = 128 * count / 13 + 2 * FILTER_TAPS + 12;
    int k = 0;
    while (left > HALF_SAMPLES)
    {
        left -= HALF_SAMPLES + 9;
        k++;
    }
    if (left < 400) left = 400;

    rec.count = count;
    rec.halves = k + 1;
    rec.tail = min((left + 3) & ~3, HALF_SAMPLES);
    //Core 0 has to prepare the next packet when the recording ends, so core 1 filters the last half alone.
    //Filtering takes nearly as long as the recording. If the last half is shorter, core 1 filters the one before alone, too.
    rec.alone = (rec.halves > 1) && (rec.tail < HALF_SAMPLES - 200) ? rec.halves - 2 : rec.halves - 1;
    rec.done = 0;
    rec.late = 0;
    rec.prepared = 0;
    rec.filtered = 0;
    rec.failed = false;
    barrier();
}

//=====================================================================
//=====================================================================
bool ELRSRecorder::record(uint32_t startCycle)
{
    static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

    REG_WRITE(REG_DUMP_CTRL, 0);
    const uint32_t converter = DPORT_REG_READ(REG_CONVERTER);
    DPORT_REG_WRITE(REG_CONVERTER, converter | ADC_FORCE_ON);
    esp_rom_delay_us(2);
    const uint32_t bytes = REG_READ(REG_DUMP_BYTES);
    rec.owner = DPORT_REG_READ(DPORT_IRAM_DRAM_AHB_SEL_REG) & ~DPORT_MAC_DUMP_MODE_M;
    setOwner(2);
    REG_WRITE(REG_DUMP_BYTES, 0x03020100);
    rec.ctrl = HALF_SAMPLES | DUMP_MODE;
    rec.ctrlTail = rec.tail | DUMP_MODE;

    while ((int32_t)(XTHAL_GET_CCOUNT() - startCycle) < 0) {}

    portENTER_CRITICAL(&mux);
    startHalf(0, rec.halves == 1 ? rec.ctrlTail : rec.ctrl);
    rec.on = true;
    XTHAL_SET_CCOMPARE(1, rec.start[0] + CYCLES_PER_SAMPLE * getHalfSize(0) - ISR_EARLY_CYCLES);
    portEXIT_CRITICAL(&mux);

    bool ok = true;
    for (int k = 0; (k < rec.halves) && ok; k++)
    {
        const uint32_t c = XTHAL_GET_CCOUNT();
        while (rec.done <= k)
        {
            if (XTHAL_GET_CCOUNT() - c > 240 * 3000)
            {
                ok = false;
                break;
            }
        }
        if (ok && (k < rec.alone)) filterPart(k, 0, false);
    }

    if (!ok)
    {
        rec.on = false;
        REG_WRITE(REG_DUMP_CTRL, 0);
        setOwner(0);
        stats.failed++;
        rec.failed = true;
    }

    REG_WRITE(REG_DUMP_BYTES, bytes);
    DPORT_REG_WRITE(REG_CONVERTER, converter);
    return ok;
}

//=====================================================================
//=====================================================================
int ELRSRecorder::filter()
{
    //There is nothing to do until the first half is recorded. Load the code into the cache of this core:
    //the first half would take 30us longer otherwise, which is too long. Results are written again later.
    for (int quarter = 0; quarter < 2; quarter++)
    {
        int16_t* const iq = results.parts[0].iq;
        filterRun((const uint32_t*)iq, 0, 128 * FILTER_PHASES, 4 * FILTER_PHASES, quarter, *tables[1], iq);
    }

    for (int k = 0; k < rec.halves; k++)
    {
        const uint32_t c = XTHAL_GET_CCOUNT();
        while (rec.done <= k)
        {
            if (rec.failed || (XTHAL_GET_CCOUNT() - c > 240 * 20000)) return 0;
        }
        filterPart(k, 1, k >= rec.alone);
    }
    while (rec.filtered < rec.alone)
    {
        if (rec.failed) return 0;
    }
    if (rec.late)
    {
        stats.late++;
        return 0;
    }
    stats.good++;

    ELRSCopyGuards(results);
    results.count = rec.count;
    return rec.count;
}

//=====================================================================
//=====================================================================
const ELRSSamples& ELRSRecorder::getSamples()
{
    return results;
}

//=====================================================================
//=====================================================================
uint32_t ELRSRecorder::getStartCycle()
{
    return rec.start[0] + FILTER_CENTER * CYCLES_PER_SAMPLE;
}

//=====================================================================
//=====================================================================
void ELRSRecorder::getStats(ELRSRecorderStats* result, bool reset)
{
    *result = stats;
    if (reset) memset(&stats, 0, sizeof(stats));
}

#endif
