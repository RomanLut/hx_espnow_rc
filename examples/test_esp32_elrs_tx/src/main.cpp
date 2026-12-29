#include <Arduino.h>
#include <hx_elrs_radio.h>

//Commands, 115200 baud, one per line:
//BIND phrase       binding phrase, is not stored
//SET rate telemetry_ratio switch_mode(0..2, see ELRSSwitchMode) power_mw hold(0,1) trim_ppm channel_1
//START, STOP
//RATE rate telemetry_ratio     move connected receiver to another rate
//STAT              prints and resets counters, prints telemetry of the receiver
//TIME              microseconds since start, to compare the crystal with a clock of PC
//Channel 1 is moved slowly if channel_1 is 0, the other channels are fixed.

static ELRSTxRadio radio;
static uint8_t uid[6];
static bool bound = false;
static int rate = 250;
static int ratio = 64;
static int switchMode = 0;
static int power = 10;
static int hold = 0;
static int trim = 0;
static int fixed = 0;

static uint32_t frames = 0;
static uint32_t frameTypes[8];      //bit mask of received CRSF frame types

static uint32_t loops = 0;
static uint32_t loopMaxUs = 0;

//=====================================================================
//=====================================================================
static void printStats()
{
    static uint32_t last = 0;
    ELRSTxRadioStats s;
    radio.getStats(&s, true);
    uint32_t t = millis();
    Serial.printf("OK STAT ms=%u packets=%u sync=%u silent=%u late=%u tune=%uus setup=%uus build=%uus end=%uus spare>=%dus step late<=%u cycles, core 1: loops=%u longest=%uus, temperature=%.0fC heap=%u\n",
        t - last, s.packets, s.syncPackets, s.silentSlots, s.latePackets, s.tuneMaxUs, s.setupMaxUs, s.buildMaxUs, s.endMaxUs, s.spareMinUs, s.stepLateMaxCycles,
        loops, loopMaxUs, temperatureRead(), ESP.getFreeHeap());

    ELRSTelemetryState r;
    ELRSRecorderStats rec;
    radio.getTelemetry(&r);
    ELRSRecorder::getStats(&rec, true);
    Serial.printf("  telemetry enabled=%d connected=%d slots=%u ok=%u skipped=%u decode=%uus | up: %d dBm LQ=%u SNR=%d model=%d | down: %d dBm LQ=%u SNR=%d | gain=%d level=%.0fdB freq=%.0fHz time=%.1f,%.1f\n",
        radio.isTelemetryEnabled(), r.connected, s.telemetrySlots, s.telemetryPackets, s.telemetrySkipped, s.decodeMaxUs,
        r.uplink.rssi1, r.uplink.linkQuality, r.uplink.snr, r.uplink.modelMatch, r.downRssi, r.downLinkQuality, r.downSnr, r.gain, r.level, r.freqOffset, r.timeOffset[0], r.timeOffset[1]);
    Serial.printf("  recordings ok=%u late=%u failed=%u filter=%u,%uus | frames=%u types:", rec.good, rec.late, rec.failed, rec.filterMaxUs[0], rec.filterMaxUs[1], frames);
    for (int i = 0; i < 256; i++)
    {
        if (frameTypes[i >> 5] & (1u << (i & 31))) Serial.printf(" %02X", i);
    }
    Serial.println();
    memset(frameTypes, 0, sizeof(frameTypes));
    frames = 0;

    last = t;
    loops = 0;
    loopMaxUs = 0;
}

//=====================================================================
//=====================================================================
static void processCommand(char* line)
{
    if (!strncmp(line, "BIND ", 5))
    {
        ELRSTxRadio::uidFromPhrase(line + 5, uid);
        bound = true;
        Serial.println("OK BIND");
    }
    else if (!strncmp(line, "SET ", 4))
    {
        sscanf(line + 4, "%d %d %d %d %d %d %d", &rate, &ratio, &switchMode, &power, &hold, &trim, &fixed);
        Serial.printf("OK SET %d Hz 1:%d switches=%d %d mW hold=%d trim=%d\n", rate, ratio, switchMode, power, hold, trim);
    }
    else if (!strcmp(line, "START"))
    {
        radio.setHoldTx(hold);
        radio.setTrim(trim);
        bool ok = bound && radio.begin(uid, rate, ratio, (ELRSSwitchMode)constrain(switchMode, 0, 2), power);
        Serial.println(ok ? "OK START" : "ERR START");
    }
    else if (!strncmp(line, "RATE ", 5))
    {
        sscanf(line + 5, "%d %d", &rate, &ratio);
        Serial.println(radio.changeRate(rate, ratio) ? "OK RATE" : "ERR RATE");
    }
    else if (!strcmp(line, "STOP"))
    {
        radio.end();
        Serial.println("OK STOP");
    }
    else if (!strcmp(line, "STAT"))
    {
        printStats();
    }
    else if (!strcmp(line, "TIME"))
    {
        Serial.printf("T %lld\n", esp_timer_get_time());
    }
    else
    {
        Serial.println("ERR command");
    }
}

//=====================================================================
//=====================================================================
void setup()
{
    Serial.begin(115200);
    Serial.println("\nELRS transmitter test");
}

//=====================================================================
//=====================================================================
void loop()
{
    static uint32_t last = micros();
    static uint32_t channelsTime = 0;
    uint32_t t = micros();
    loopMaxUs = max(loopMaxUs, t - last);
    last = t;
    loops++;

    if (millis() - channelsTime >= 4)
    {
        channelsTime = millis();
        uint16_t channels[ELRS_CHANNELS_COUNT];
        int saw = (channelsTime / 4) % 1640;
        channels[0] = fixed ? fixed : 172 + saw;
        for (int i = 1; i < ELRS_CHANNELS_COUNT; i++) channels[i] = 191 + 100 * i;
        channels[4] = 191;      //not armed
        radio.setChannels(channels);
    }

    uint8_t frame[ELRS_FRAME_SIZE_MAX];
    if (radio.takeTelemetryFrame(frame) > 0)
    {
        frames++;
        frameTypes[frame[2] >> 5] |= 1u << (frame[2] & 31);
    }

    static char line[100];
    static unsigned count = 0;
    while (Serial.available())
    {
        char c = Serial.read();
        if (c == '\r') continue;
        if (c != '\n')
        {
            if (count < sizeof(line) - 1) line[count++] = c;
            continue;
        }
        line[count] = 0;
        count = 0;
        if (line[0]) processCommand(line);
        last = micros();
    }
}
