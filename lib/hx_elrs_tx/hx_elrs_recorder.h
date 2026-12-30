// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#if defined(ESP32)

#include <Arduino.h>

#include "hx_elrs_protocol.h"
#include "hx_elrs_lora_decoder.h"

//Records output of the receiver of ESP32: I/Q at 1.625MS/s.
//
//The radio writes 16MS/s to a fixed 64kb block of memory, which holds 1ms only. So it is used as two halves:
//one half is recorded, while both cores filter the other half to 1.625MS/s. Timer interrupt on core 0 comes a little
//before a half is full, waits for its end and starts the other one. 10 to 16 samples of 16MS/s are missing in between.
//The filter can not run over such a gap, so 5 of 832 results per half are set to zero.
//All halves lie on one time scale: the interrupt notes the CPU cycle of every start, and there are exactly 15 cycles per sample.

#define ELRS_RECORDER_CYCLES_PER_SAMPLE     (240.0f / 1.625f)

typedef struct
{
    uint32_t good;
    uint32_t late;          //filter was too slow
    uint32_t failed;
    uint32_t filterMaxUs[2];    //for one half (512us), core 0 and core 1
} ELRSRecorderStats;

//There is only one receiver, so everything is static
//=====================================================================
//=====================================================================
class ELRSRecorder
{
public:
    //Call before Wi-Fi is started: there is not enough free memory later.
    //The fixed block of memory for the radio. Allocate it first: other objects could take a part of it.
    static bool allocateCapture();
    //size: maximum number of samples in a recording
    //reserve: free memory to leave, bytes. If less would be left, nothing is allocated.
    static bool allocate(int size, int reserve);
    //Frees everything, also the block for the radio. Recorder must not be in use.
    static void release();
    //Maximum number of samples in a recording, 0 - not allocated
    static int getSize();
    //Call on core 0
    static bool installInterrupt();

    static void setInverted(bool inverted);

    //Core 0. Gain: about 1dB per step.
    static void startReceiver(int gain);

    //Core 0: 1) prepare(), 2) tell core 1 to call filter(), 3) record().
    static void prepare(int count);
    //Records from the given CPU cycle on. Returns when recording is finished, while core 1 may still be filtering the end of it.
    static bool record(uint32_t startCycle);
    //Core 1. Returns number of samples, 0 if recording has failed.
    static int filter();

    //Valid until the next recording
    static const ELRSSamples& getSamples();
    //CPU cycle (core 0) of sample 0
    static uint32_t getStartCycle();

    static void getStats(ELRSRecorderStats* stats, bool reset);
};

#endif
