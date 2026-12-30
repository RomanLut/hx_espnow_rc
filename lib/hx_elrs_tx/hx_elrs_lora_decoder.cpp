// SPDX-License-Identifier: GPL-3.0-or-later
//Arduino is compiled for size, which is too slow here
#pragma GCC optimize ("O2")

#include "hx_elrs_lora_decoder.h"

#include <math.h>
#include <string.h>

typedef ELRSLoraDecoder::Complex Complex;
typedef ELRSLoraDecoder::Twiddle Twiddle;

//Order of the results is bit-reversed. Two steps of FFT are done in one (radix 4).
//=====================================================================
//=====================================================================
//x0...x3 with the factors 1, w2, w1, w3: x1 and x2 change places in the order of the results
static inline void fftStep(Complex* x0, Complex* x1, Complex* x2, Complex* x3, const Twiddle* w)
{
    const float ar = x2->r * w->c1 + x2->i * w->s1;
    const float ai = x2->i * w->c1 - x2->r * w->s1;
    const float br = x1->r * w->c2 + x1->i * w->s2;
    const float bi = x1->i * w->c2 - x1->r * w->s2;
    const float cr = x3->r * w->c3 + x3->i * w->s3;
    const float ci = x3->i * w->c3 - x3->r * w->s3;
    const float pr = x0->r + ar;
    const float pi = x0->i + ai;
    const float qr = x0->r - ar;
    const float qi = x0->i - ai;
    const float sr = br + cr;
    const float si = bi + ci;
    const float dr = br - cr;
    const float di = bi - ci;
    x0->r = pr + sr;
    x0->i = pi + si;
    x1->r = pr - sr;
    x1->i = pi - si;
    x2->r = qr + di;
    x2->i = qi - dr;
    x3->r = qr - di;
    x3->i = qi + dr;
}

//=====================================================================
//=====================================================================
void ELRSLoraDecoder::fft()
{
    const int n = 1 << this->sf;
    Complex* const x = this->buffer;
    int q = n / 4;
    int blocks = 1;

    if (this->sf & 1)
    {
        //32 and 128: one simple step first
        Complex* a = x;
        Complex* b = x + n / 2;
        for (int k = n / 2; k > 0; k--, a++, b++)
        {
            const float ar = a->r, ai = a->i, br = b->r, bi = b->i;
            a->r = ar + br;
            a->i = ai + bi;
            b->r = ar - br;
            b->i = ai - bi;
        }
        q = n / 8;
        blocks = 2;
    }

    for (; q > 0; q >>= 2, blocks <<= 2)
    {
        for (int j = 0; j < blocks; j++)
        {
            Complex* y = x + 4 * q * j;
            for (int k = 0; k < q; k++, y++)
            {
                fftStep(y, y + q, y + 2 * q, y + 3 * q, this->twiddle + j);
            }
        }
    }
}

//=====================================================================
//=====================================================================
ELRSLoraDecoder::ELRSLoraDecoder()
{
    //block j turns by half of its bit-reversed number
    for (int j = 0; j < 64; j++)
    {
        int r = 0;
        for (int b = 0; b < 6; b++) r |= ((j >> b) & 1) << (5 - b);
        const float a = (float)M_PI * r / 64;
        this->twiddle[j] = { cosf(a), sinf(a), cosf(a / 2), sinf(a / 2), cosf(a * 1.5f), sinf(a * 1.5f) };
    }
    this->init(&HX_ELRS_RATES[0], false);
}

//=====================================================================
//=====================================================================
void ELRSLoraDecoder::init(const ELRSTxRate* rate, bool inverted, int trimPpm)
{
    this->sf = rate->sf;
    this->cr = rate->cr;
    this->size = rate->size;
    this->inverted = inverted;
    this->trim = trimPpm * 1e-6f;
    this->sum = 1;
    this->second = 0;

    const int chips = 1 << this->sf;
    for (int n = 0; n < chips; n++)
    {
        const float phase = 2 * (float)M_PI * ((float)n * n / (2.0f * chips) - n * 0.5f);
        this->chirp[n] = { cosf(phase), -sinf(phase) };
        int r = 0;
        for (int b = 0; b < this->sf; b++) r |= ((n >> b) & 1) << (this->sf - 1 - b);
        this->reverse[n] = (uint8_t)r;
    }
    this->setFraction(0);
}

//=====================================================================
//=====================================================================
void ELRSLoraDecoder::setFraction(float value)
{
    const int chips = 1 << this->sf;
    const float w = -2 * (float)M_PI * value / chips;
    const float sr = cosf(w);
    const float si = sinf(w);
    float r = 1;
    float i = 0;
    this->fraction = value;
    for (int n = 0; n < chips; n++)
    {
        const float a = this->chirp[n].r;
        const float b = this->chirp[n].i;
        this->up[n] = { a * r - b * i, a * i + b * r };
        this->down[n] = { a * r + b * i, a * i - b * r };
        const float t = r * sr - i * si;
        i = r * si + i * sr;
        r = t;
    }
}

//=====================================================================
//=====================================================================
static int countSymbols(int sf, int bits)
{
    //the first 8 symbols carry 2 bits less from SF7
    return sf < 7 ? (bits + sf - 1) / sf : 8 + (bits - 8 * (sf - 2) + sf - 1) / sf;
}

//=====================================================================
//=====================================================================
static int countStart(int sf)
{
    //2 up-chirps, 2.25 down-chirps, 2 fixed up-chirps below SF7
    return (17 << sf) / 2 + (sf < 7 ? 4 << sf : 0);
}

//=====================================================================
//=====================================================================
int ELRSLoraDecoder::getDataStart(const ELRSTxRate* rate)
{
    return countStart(rate->sf);
}

//=====================================================================
//=====================================================================
int ELRSLoraDecoder::getLength(const ELRSTxRate* rate)
{
    return getDataStart(rate) + countSymbols(rate->sf, rate->cr * 2 * rate->size) * (2 << rate->sf);
}

//=====================================================================
//=====================================================================
//Powers of all tones of the symbol which starts at sample t. add: add to the previous result.
//Returns the strongest tone, or -1 if the symbol is outside of the recording.
//Resolution of time is 1/2 of sample: at most 1/8 of chip off, which costs 0.7dB for the worst value.
int ELRSLoraDecoder::transformSymbol(const ELRSSamples& samples, float t, bool isUp, bool add)
{
    const int chips = 1 << this->sf;
    const int half = (int)(2 * t + 65536.5f) - 65536;       //rounded, also below 0
    const int at = half >> 1;
    if ((at < 1) || (at + 2 * chips + 1 > samples.count))
    {
        this->sum = 1;
        if (!add) memset(this->power, 0, sizeof(this->power));
        return -1;
    }

    const Complex* c = isUp ? this->up : this->down;
    int part = 0;
    for (int n = 0; n < chips;)
    {
        //chip n takes samples from first + 2n to first + 2n + 3
        const int first = at - 1;
        part = ELRSFindPart(samples, first + 2 * n, part);
        int end = chips;
        if (part + 1 < samples.partsCount)
        {
            const int m = (samples.parts[part + 1].start - first + 1) / 2;
            if (m < end) end = m;
        }
        const int16_t* x = samples.parts[part].iq + 2 * (at + 2 * n - samples.parts[part].start);
        if (half & 1)
        {
            //between two samples: -1 9 9 -1
            for (; n < end; n++, x += 4)
            {
                const float r = (9 * (x[0] + x[2]) - x[-2] - x[4]) * 0.0625f;
                const float i = (9 * (x[1] + x[3]) - x[-1] - x[5]) * 0.0625f;
                this->buffer[n] = { r * c[n].r - i * c[n].i, r * c[n].i + i * c[n].r };
            }
        }
        else
        {
            for (; n < end; n++, x += 4)
            {
                const float r = x[0];
                const float i = x[1];
                this->buffer[n] = { r * c[n].r - i * c[n].i, r * c[n].i + i * c[n].r };
            }
        }
    }

    this->fft();

    float total = 1;
    float best = -1;
    float next = 0;
    int result = 0;
    for (int k = 0; k < chips; k++)
    {
        const Complex& y = this->buffer[this->reverse[k]];
        float p = y.r * y.r + y.i * y.i;
        if (add) p += this->power[k];
        this->power[k] = p;
        total += p;
        if (p > best)
        {
            next = best;
            best = p;
            result = k;
        }
        else if (p > next)
        {
            next = p;
        }
    }
    this->sum = total;
    this->second = next;
    return result;
}

//=====================================================================
//=====================================================================
//Power of the tone relative to the average
float ELRSLoraDecoder::getClearness(int k) const
{
    return k < 0 ? 0 : this->power[k] * (1 << this->sf) / this->sum;
}

//=====================================================================
//=====================================================================
//Place of a peak between the tones, from its larger neighbour
float ELRSLoraDecoder::getPeak(int k) const
{
    const int chips = 1 << this->sf;
    const float a = sqrtf(this->power[(k - 1) & (chips - 1)]);
    const float b = sqrtf(this->power[k]);
    const float c = sqrtf(this->power[(k + 1) & (chips - 1)]);
    float x = k + (c > a ? c / (b + c + 1e-9f) : -a / (a + b + 1e-9f));
    if (x >= chips / 2) x -= chips;
    return x;
}

//=====================================================================
//=====================================================================
static float wrap(float value, int range)
{
    while (value < -range / 2) value += range;
    while (value > range / 2) value -= range;
    return value;
}

//=====================================================================
//=====================================================================
//Two sync chirps and two down-chirps, expected at sample t with frequency offset (tones). Corrects both.
//Returns how clear they are: noise gives about half of sf, a signal much more.
float ELRSLoraDecoder::findStart(const ELRSSamples& samples, float* t, float* offset)
{
    const int chips = 1 << this->sf;
    const int length = 2 * chips;
    const int whole = (int)floorf(*offset + 0.5f);
    if (fabsf(*offset - whole - this->fraction) > 0.05f) this->setFraction(*offset - whole);

    //values of sync chirps are 8 and 16
    this->transformSymbol(samples, *t, true, false);
    memcpy(this->upPower, this->power, sizeof(float) * chips);
    const float firstSum = this->sum;
    this->transformSymbol(samples, *t + length, true, false);
    int upTone = 0;
    float best = 0;
    for (int k = 0; k < chips; k++)
    {
        const int first = (k - 8) & (chips - 1);
        this->upPower[first] += this->power[k];
        if (this->upPower[first] > best)
        {
            best = this->upPower[first];
            upTone = k;
        }
    }
    for (int k = 0; k < chips; k++) this->power[k] = this->upPower[(k - 8) & (chips - 1)];
    this->sum += firstSum;
    const float upClear = this->getClearness(upTone);
    const float upOffset = wrap(this->getPeak(upTone) - 16 - whole, chips);

    this->transformSymbol(samples, *t + 2 * length, false, false);
    const int downTone = this->transformSymbol(samples, *t + 3 * length, false, true);
    if (downTone < 0) return 0;
    const float downClear = this->getClearness(downTone);
    const float downOffset = wrap(this->getPeak(downTone) - whole, chips);

    //Window that begins too late raises the tone of up-chirp and lowers that of down-chirp. Frequency offset raises both.
    *t -= upOffset - downOffset;
    *offset = whole + this->fraction + (upOffset + downOffset) / 2;
    return upClear < downClear ? upClear : downClear;
}

//=====================================================================
//=====================================================================
//The best message for soft bits. Returns the number of bits which are different in it.
int ELRSLoraDecoder::correct(int planes, uint8_t* packet) const
{
    //bits 0...3 of codeword are its number
    static const uint8_t codewords[16] =
    {
        0x00, 0xd1, 0x72, 0xa3, 0xb4, 0x65, 0xc6, 0x17, 0xe8, 0x39, 0x9a, 0x4b, 0x5c, 0x8d, 0x2e, 0xff
    };

    int wrong = 0;
    memset(packet, 0, this->size);
    for (int k = 0; k < 2 * this->size; k++)
    {
        unsigned hard = 0;
        for (int i = 0; i < planes; i++) hard |= (unsigned)(this->soft[i][k] > 0) << i;

        int code = hard & 15;
        //if it is already a codeword, no other can score higher
        if (hard != (codewords[code] & ((1u << planes) - 1)))
        {
            float best = -1e9f;
            for (int n = 0; n < 16; n++)
            {
                float a = 0;
                for (int i = 0; i < planes; i++) a += (codewords[n] >> i) & 1 ? this->soft[i][k] : -this->soft[i][k];
                if (a > best)
                {
                    best = a;
                    code = n;
                }
            }
            for (int i = 0; i < planes; i++)
            {
                wrong += (this->soft[i][k] != 0) && ((this->soft[i][k] > 0) != ((codewords[code] >> i) & 1));
            }
        }
        packet[k / 2] |= (uint8_t)(code << (k & 1 ? 4 : 0));
    }

    uint8_t white = 255;
    for (int i = 0; i < this->size; i++)
    {
        packet[i] ^= white;
        white = (uint8_t)((white << 1) | (((white >> 7) ^ (white >> 5) ^ (white >> 4) ^ (white >> 3)) & 1));
    }
    return wrong;
}

//=====================================================================
//=====================================================================
bool ELRSLoraDecoder::decode(const ELRSSamples& samples, float t, float window, float freqOffset, bool known, ELRSPacketCheck check, void* context, ELRSLoraResult* result)
{
    const int sf = this->sf;
    const int chips = 1 << sf;
    const int nibbles = 2 * this->size;
    const int total = this->cr * nibbles;
    const int messageSymbols = countSymbols(sf, 4 * nibbles);
    const int symbols = countSymbols(sf, total);
    const float unit = 812500.0f / chips;       //Hz per tone
    const float expected = t;
    float offset = freqOffset / unit;

    memset(result, 0, sizeof(ELRSLoraResult));

    float clear = this->findStart(samples, &t, &offset);
    if ((fabsf(t - expected) > window + 4) || (fabsf(offset * unit) > ELRS_FREQ_OFFSET_MAX)) return false;
    if ((fabsf(t - expected) > 2) || !known)
    {
        clear = this->findStart(samples, &t, &offset);
        if ((fabsf(t - expected) > window + 4) || (fabsf(offset * unit) > ELRS_FREQ_OFFSET_MAX)) return false;
    }
    if (clear < 0.7f * sf) return false;

    result->time = t;
    result->freqOffset = offset * unit;

    //One packet gives the offset to about 0.15 tones, so it moves known value only a part of the way
    if (known) offset = freqOffset / unit + (offset - freqOffset / unit) * (sf < 7 ? 0.15f : 0.4f);
    const int whole = (int)floorf(offset + 0.5f);
    if (fabsf(offset - whole - this->fraction) > 0.04f) this->setFraction(offset - whole);

    //One crystal makes the carrier and the chips: symbols are shorter by the same fraction as the carrier is higher
    const float ppm = (this->inverted ? -result->freqOffset : result->freqOffset) / 2440e6f + this->trim;
    const float symbolLength = 2 * chips * (1 - ppm);
    const float dataStart = t + countStart(sf) * (1 - ppm);

    memset(this->soft, 0, sizeof(this->soft));
    bool sure = check != NULL;
    int bit = 0;
    int used = 0;
    float score = 0;
    for (int j = 0; j < symbols; j++)
    {
        if ((j == messageSymbols) && sure && (this->correct(4, result->packet) == 0) && check(result->packet, context))
        {
            result->spare = -1;
            result->score = score / used;
            return true;
        }

        const int k = this->transformSymbol(samples, dataStart + j * symbolLength, true, false);
        if (k < 0) break;
        const float top = this->power[k];
        score += this->getClearness(k);
        used++;

        const int width = (sf >= 7) && (j < 8) ? sf - 2 : sf;       //bits in this symbol
        const int shift = whole + 1;                                //value 0 is sent as 1

        //A tone that lies between two places is strong in both. Then compare with all others.
        bool clearTone = top > 6 * this->second;
        if (sure && !clearTone && (top > 2.5f * this->second))
        {
            float m = 0;
            for (int i = 2; i < chips - 1; i++)
            {
                const float p = this->power[(k + i) & (chips - 1)];
                if (p > m) m = p;
            }
            clearTone = top > 6 * m;
        }

        if (sure && clearTone)
        {
            //beyond doubt: bits of this one value
            int z = (k - shift) & (chips - 1);
            z ^= z >> 1;
            if (width < sf) z >>= 2;
            const float v = sqrtf(top / this->sum);
            for (int b = 0; b < width; b++)
            {
                int i = bit + b;
                if (i >= total) i -= total - 1;
                this->soft[i / nibbles][i % nibbles] += (z >> b) & 1 ? v : -v;
            }
        }
        else
        {
            sure = false;
            //powers in the order of transmitted (Gray coded) values
            float* const v = (float*)this->buffer;
            const int values = 1 << width;
            for (int g = 0; g < values; g++)
            {
                int z = width < sf ? (g << 2) | ((__builtin_popcount((unsigned)g) & 1) << 1) : g;
                z ^= z >> 1;
                z ^= z >> 2;
                z ^= z >> 4;
                v[g] = this->power[(z + shift) & (chips - 1)];
            }
            const float scale = 1 / sqrtf(this->sum);
            for (int b = 0, l = values; b < width; b++, l >>= 1)
            {
                //the strongest tone with this bit 0 and 1, then merge pairs for the next bit
                float m0 = 0;
                float m1 = 0;
                for (int n = 0; n < l; n += 2)
                {
                    const float x = v[n];
                    const float y = v[n + 1];
                    if (x > m0) m0 = x;
                    if (y > m1) m1 = y;
                    v[n / 2] = x > y ? x : y;
                }
                int i = bit + b;
                if (i >= total) i -= total - 1;
                this->soft[i / nibbles][i % nibbles] += (sqrtf(m1) - sqrtf(m0)) * scale;
            }
        }
        bit += width;
    }

    result->wrong = this->correct(this->cr, result->packet);
    result->spare = (bit < total ? bit : total) - 4 * nibbles;
    result->score = used ? score / used : 0;
    return used >= messageSymbols;
}

//=====================================================================
//=====================================================================
bool ELRSLoraDecoder::isSure(const ELRSLoraResult& result)
{
    return (result.spare < 0) || ((result.spare >= 16) && (5 * result.wrong <= result.spare));
}
