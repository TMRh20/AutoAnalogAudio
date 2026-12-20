/*
AutoAnalogAudio streaming via DAC & ADC by TMRh20
Copyright (C) 2016  TMRh20 - tmrh20@gmail.com, github.com/TMRh20

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

/****************************************************************************/

#if defined(ARDUINO_ARCH_NRF52840) || defined(ARDUINO_ARCH_NRF52)

    #include "../AutoAnalogAudio.h"
    #include <hal/nrf_pdm.h>
    #include <hal/nrf_i2s.h>

    #if !defined __MBED__
        #define myPDM NRF_PDM0
uint16_t AutoAnalog::adcBuffer16[MAX_BUFFER_SIZE];
uint8_t AutoAnalog::adcBuffer[MAX_BUFFER_SIZE];
bool AutoAnalog::adcReady;
bool AutoAnalog::adcWhichBuf;
uint8_t AutoAnalog::adcBitsPerSample;
uint32_t AutoAnalog::aSize;
uint8_t AutoAnalog::aCtr;
uint16_t* AutoAnalog::adcBuf0;
uint16_t* AutoAnalog::adcBuf1;
void (*AutoAnalog::_onReceive)(uint16_t* buf, uint32_t buf_len);
    #endif

    #define PDM_IRQ_PRIORITY 7
    #ifndef NRF_PDM_FREQ_1280K
        #define NRF_PDM_FREQ_1280K (nrf_pdm_freq_t)(0x0A000000UL) ///< PDM_CLK= 1.280 MHz (32 MHz / 25) => Fs= 20000 Hz
    #endif
    #ifndef NRF_PDM_FREQ_2667K
        #define NRF_PDM_FREQ_2667K (nrf_pdm_freq_t)(0x15000000UL)
    #endif
    #ifndef NRF_PDM_FREQ_2000K
        #define NRF_PDM_FREQ_2000K (nrf_pdm_freq_t)(0x10000000UL)
    #endif

/******************* USER DEFINES - Configure pins etc here *****************/
    #define DEFAULT_PDM_GAIN 40

    /* I2s default config  MAX98357A Breakout also needs SD pin set HIGH
    I2S_PIN_MCK    2   // Not used with MAX98357A
    I2S_PORT_MCK   0
    I2S_PIN_SCK    3   // BCLK
    I2S_PORT_SCK   0
    I2S_PIN_LRCK   29  // LRCK
    I2S_PORT_LRCK  0
    I2S_PIN_SDOUT  5   // GPIO Pin numbers
    I2S_PORT_SDOUT 0
    */

    /* PWM Config */
    #define DEFAULT_PWM_PIN  5 // GPIO Pin number
    #define DEFAULT_PWM_PORT 0 // On XIAO port 0 is for pins 1-5 port 1 is for all higher pins
                               //#define DEFAULT_PWM_PIN2 4  //Enable a second output pin
                               //#define DEFAULT_PWM_PORT2 0

    #ifndef PIN_PDM_DIN // Arduino pin numbers
        #define PIN_PDM_DIN 35
        #define PIN_PDM_CLK 36
        #define PIN_PDM_PWR -1
    #endif

/****************************************************************************/
/* Public Functions */
/****************************************************************************/

uint8_t analogCounter = 0;
uint16_t mycounter = 0;
// int16_t sine_table[] = { 0, 0, 23170, 23170, 32767, 32767, 23170, 23170, 0, 0, -23170, -23170, -32768, -32768, -23170, -23170};

AutoAnalog::AutoAnalog()
{

    adcReady = true;
    adcBitsPerSample = 8;
    pwrPin = PIN_PDM_PWR;
    dinPin = PIN_PDM_DIN;
    clkPin = PIN_PDM_CLK;
    gain = -1;

    dacBitsPerSample = 8;
    autoAdjust = true;
    for (int i = 0; i < MAX_BUFFER_SIZE; i++) {
        dacBuffer[i] = 0;
    }

    aSize = MAX_BUFFER_SIZE;
    aCtr = 0;
    sampleCounter = 0;
    maxBufferSize = 0;
    I2S_PIN_MCK = 2;
    I2S_PORT_MCK = 0;
    I2S_PIN_SCK = 3;
    I2S_PORT_SCK = 0;
    I2S_PIN_LRCK = 29;
    I2S_PORT_LRCK = 0;
    I2S_PIN_SDOUT = 5;
    I2S_PORT_SDOUT = 0;
    I2S_PIN_SDIN = 4;
    I2S_PORT_SDIN = 0;
}

void AutoAnalog::begin(uint8_t enADC, uint8_t enDAC, uint8_t _useI2S)
{

    maxBufferSize = maxBufferSize > 0 ? maxBufferSize : MAX_BUFFER_SIZE;

    // Fix for backward compatiblity with badly thought out changes
    if (_useI2S == 1) {
        enDAC = 2;
    }
    else if (_useI2S == 2) {
        enADC = 2;
    }
    else if (_useI2S == 3) {
        enADC = 2;
        enDAC = 2;
    }
    else if (_useI2S == 4 || _useI2S == 5) {
        enADC = 3;
    }
    else if (_useI2S == 6) {
        enADC = 3;
        enDAC = 2;
    }

    enableADC = enADC;
    enableDAC = enDAC;

    if (enADC) {
        if (!adcBuffersAllocated) {
            adcBuffersAllocated = true;
            adcBuf0 = reinterpret_cast<uint16_t*>(malloc(maxBufferSize * 2));
            memset(adcBuf0, 0, maxBufferSize * 2);
            adcBuf1 = reinterpret_cast<uint16_t*>(malloc(maxBufferSize * 2));
            memset(adcBuf1, 0, maxBufferSize * 2);
        }
        adcSetup();
    }

    if (enDAC) {
        if (!dacBuffersAllocated) {
            dacBuffersAllocated = true;
            dacBuf0 = reinterpret_cast<uint16_t*>(malloc(maxBufferSize * 2));
            memset(dacBuf0, 0, maxBufferSize * 2);
            dacBuf1 = reinterpret_cast<uint16_t*>(malloc(maxBufferSize * 2));
            memset(dacBuf1, 0, maxBufferSize * 2);
        }
        dacSetup();
    }
}

/****************************************************************************/
/* Sample rate helpers */

    #ifndef AAA_PDM_CLK_MIN
        #define AAA_PDM_CLK_MIN 1000000UL // Lowest PDM clock (Hz) to generate
    #endif
    #ifndef AAA_PDM_CLK_MAX
        #define AAA_PDM_CLK_MAX 2750000UL // Highest PDM clock (Hz), covers the old 2667K setting
    #endif
    #define AAA_DEFAULT_SAMPLE_RATE 16000

// Manual I2S: BCLK and WS are generated by PWM0 and PWM1 at 50% duty
static uint16_t bclk_seq[] = {4};
static uint16_t ws_seq[] = {256};

// PDMCLKCTRL is a fractional divider of the 32MHz clock:
// reg = 4096 * floor(f * 2^20 / (32MHz + f / 2))
static uint32_t pdmClockReg(uint32_t pdmClk)
{
    return 4096UL * (uint32_t)(((uint64_t)pdmClk << 20) / (32000000UL + pdmClk / 2));
}

// fs = PDM_CLK / RATIO: use RATIO 80 when the clock allows it, else 64
static void pdmSettings(uint32_t sampRate, uint32_t* clkReg, uint32_t* ratioReg)
{
    uint32_t ratio = (sampRate * 80 <= AAA_PDM_CLK_MAX) ? 80 : 64;
    uint32_t clk = sampRate * ratio;
    if (clk < AAA_PDM_CLK_MIN) {
        clk = AAA_PDM_CLK_MIN;
    }
    if (clk > AAA_PDM_CLK_MAX) {
        clk = AAA_PDM_CLK_MAX;
    }
    *clkReg = pdmClockReg(clk);
    *ratioReg = (ratio == 80) ? PDM_RATIO_RATIO_Ratio80 : PDM_RATIO_RATIO_Ratio64;
}

// I2S master: LRCK = 32MHz / MCK divider / RATIO. Search for the closest rate.
struct I2sMck
{
    uint32_t reg;
    uint8_t div;
};

// Some nRF52 cores leave out the higher MCK settings: use Nordic's register values
    #ifndef I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV2
        #define I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV2 (0x80000000UL) // 32MHz / 2 = 16.0MHz
    #endif
    #ifndef I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV3
        #define I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV3 (0x50000000UL) // 32MHz / 3 = 10.67MHz
    #endif
    #ifndef I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV4
        #define I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV4 (0x40000000UL) // 32MHz / 4 = 8.0MHz
    #endif
    #ifndef I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV5
        #define I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV5 (0x30000000UL) // 32MHz / 5 = 6.4MHz
    #endif
    #ifndef I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV6
        #define I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV6 (0x28000000UL) // 32MHz / 6 = 5.33MHz
    #endif

static const I2sMck i2sMckTable[] = {
    {I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV2, 2},   {I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV3, 3},   {I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV4, 4},
    {I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV5, 5},   {I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV6, 6},   {I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV8, 8},
    {I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV10, 10}, {I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV11, 11}, {I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV15, 15},
    {I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV16, 16}, {I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV21, 21}, {I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV23, 23},
    {I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV30, 30}, {I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV31, 31}, {I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV32, 32},
    {I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV42, 42}, {I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV63, 63}, {I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV125, 125},
};

// Index == CONFIG.RATIO register value (32X .. 512X)
static const uint16_t i2sRatioTable[] = {32, 48, 64, 96, 128, 192, 256, 384, 512};

static void i2sSettings(uint32_t sampRate, uint8_t swidthBits, uint32_t* mckReg, uint32_t* ratioReg)
{
    uint32_t bestErr = 0xFFFFFFFF;
    uint16_t bestRatio = 0;
    for (const I2sMck& mck : i2sMckTable) {
        for (uint32_t r = 0; r < sizeof(i2sRatioTable) / sizeof(i2sRatioTable[0]); r++) {
            uint16_t ratio = i2sRatioTable[r];
            if (ratio % (2 * swidthBits)) {
                continue; // RATIO must be a multiple of 2 * SWIDTH
            }
            uint32_t fs = 32000000UL / ((uint32_t)mck.div * ratio);
            uint32_t err = fs > sampRate ? fs - sampRate : sampRate - fs;
            // On a tie, prefer the larger ratio (higher MCK)
            if (err < bestErr || (err == bestErr && ratio > bestRatio)) {
                bestErr = err;
                bestRatio = ratio;
                *mckReg = mck.reg;
                *ratioReg = r;
            }
        }
    }
}

static uint32_t i2sSampleRate = AAA_DEFAULT_SAMPLE_RATE; // Last rate passed to setSampleRate()

// Set MCKFREQ and RATIO for the stored rate and the current SWIDTH.
// Call again whenever SWIDTH changes: a valid RATIO depends on the sample width.
static void i2sApplyRate()
{
    uint8_t swidthBits = 8 * (NRF_I2S->CONFIG.SWIDTH + 1); // 0 = 8bit, 1 = 16bit, 2 = 24bit
    uint32_t mckReg, ratioReg;
    i2sSettings(i2sSampleRate, swidthBits, &mckReg, &ratioReg);
    NRF_I2S->CONFIG.MCKFREQ = mckReg << I2S_CONFIG_MCKFREQ_MCKFREQ_Pos;
    NRF_I2S->CONFIG.RATIO = ratioReg << I2S_CONFIG_RATIO_RATIO_Pos;
}

/****************************************************************************/

void AutoAnalog::setSampleRate(uint32_t sampRate, bool stereo)
{
    if (sampRate == 0) {
        sampRate = AAA_DEFAULT_SAMPLE_RATE;
    }

    if (enableDAC == 1) {
        NRF_PWM0->TASKS_STOP = 1;
        uint32_t timer = millis();
        while (NRF_PWM0->EVENTS_STOPPED == 0) {
            if (millis() - timer > 1000) {
                break;
            }
        }

        NRF_PWM0->COUNTERTOP = (((uint16_t)((16000000 / sampRate))) << PWM_COUNTERTOP_COUNTERTOP_Pos);
        NRF_PWM0->TASKS_SEQSTART[0] = 1;
    }

    if (enableDAC == 2 || enableADC == 2) {
        NRF_I2S->CONFIG.CHANNELS = (stereo ? I2S_CONFIG_CHANNELS_CHANNELS_STEREO : I2S_CONFIG_CHANNELS_CHANNELS_LEFT) << I2S_CONFIG_CHANNELS_CHANNELS_Pos;

        i2sSampleRate = sampRate;
        if (manualI2S == false) {
            i2sApplyRate();
        }
        else {
            // 64 BCLKs per WS frame: fs = 16MHz / (64 * bclkTop)
            uint32_t bclkTop = (250000 + sampRate / 2) / sampRate;
            if (bclkTop < 2) {
                bclkTop = 2;
            }
            if (bclkTop > 511) {
                bclkTop = 511;
            }
            bclk_seq[0] = bclkTop / 2;
            ws_seq[0] = bclkTop * 32;
            NRF_PWM0->COUNTERTOP = bclkTop;
            NRF_PWM1->COUNTERTOP = bclkTop * 64;
            NRF_PWM0->TASKS_SEQSTART[0] = 1;
            NRF_PWM1->TASKS_SEQSTART[0] = 1;
        }
    }

    if (enableADC == 1) {
        uint32_t clkReg, ratioReg;
        pdmSettings(sampRate, &clkReg, &ratioReg);
        NRF_PDM->RATIO = ((ratioReg << PDM_RATIO_RATIO_Pos) & PDM_RATIO_RATIO_Msk);
        NRF_PDM->PDMCLKCTRL = clkReg;
    }

    if (enableADC == 3) {
        NRF_SAADC->SAMPLERATE = 16000000 / sampRate / 2 | SAADC_SAMPLERATE_MODE_Timers << SAADC_SAMPLERATE_MODE_Pos;
    }
}

/****************************************************************************/

void AutoAnalog::triggerADC()
{
}

/****************************************************************************/

void AutoAnalog::enableAdcChannel(uint8_t pinAx)
{
    #if defined __MBED__
    nrf_pdm_enable();
    #else
    nrf_pdm_enable(myPDM);
    #endif
}

/****************************************************************************/

void AutoAnalog::disableAdcChannel(uint8_t pinAx)
{
    #if defined __MBED__
    nrf_pdm_disable();
    #else
    nrf_pdm_disable(myPDM);
    #endif
}

/****************************************************************************/

void AutoAnalog::getADC(uint32_t samples)
{

    if (enableADC == 2) {

        bool started = false;
        if (NRF_I2S->ENABLE == 0) {
            NRF_I2S->ENABLE = 1;
            started = true;
        }
        else {
            uint32_t timeout = millis() + 1000;
            while (NRF_I2S->EVENTS_RXPTRUPD == 0) {
                if (millis() > timeout) {
                    return;
                }
            }
        }

        if (adcWhichBuf == 0) {
            NRF_I2S->RXD.PTR = (uint32_t)&adcBuf0[0];
        }
        else {
            NRF_I2S->RXD.PTR = (uint32_t)&adcBuf1[0];
        }
        uint8_t divider = 2;
        if (adcBitsPerSample == 24) {
            divider = 1;
        }
        else if (adcBitsPerSample == 8) {
            divider = 4;
        }

        if (enableDAC != 2) { // Only update MAXCNT if I2S output is disabled
            NRF_I2S->RXTXD.MAXCNT = samples / divider;
        }

        NRF_I2S->EVENTS_RXPTRUPD = 0;

        if (adcBitsPerSample == 24) {
            if (NRF_I2S->CONFIG.SWIDTH != I2S_CONFIG_SWIDTH_SWIDTH_24BIT << I2S_CONFIG_SWIDTH_SWIDTH_Pos) {
                NRF_I2S->CONFIG.SWIDTH = I2S_CONFIG_SWIDTH_SWIDTH_24BIT << I2S_CONFIG_SWIDTH_SWIDTH_Pos;
                if (manualI2S == false) {
                    i2sApplyRate();
                }
            }
            if (adcWhichBuf == 0) {
                memcpy(adcBuffer16, adcBuf0, samples * 4);
            }
            else {
                memcpy(adcBuffer16, adcBuf1, samples * 4);
            }
        }
        else if (adcBitsPerSample == 16) {
            if (adcWhichBuf == 0) {
                memcpy(adcBuffer16, adcBuf0, samples * 2);
            }
            else {
                memcpy(adcBuffer16, adcBuf1, samples * 2);
            }
        }
        else if (adcBitsPerSample == 8) {
            if (adcWhichBuf == 0) {
                memcpy(adcBuffer, adcBuf0, samples);
            }
            else {
                memcpy(adcBuffer, adcBuf1, samples);
            }
        }

        adcWhichBuf = !adcWhichBuf;
        if (started) {
            NRF_I2S->TASKS_START = 1;
        }
    }
    else if (enableADC == 1) {
        while (!adcReady) {
            __WFE();
        };
        aSize = samples;
        adcReady = false;
    }
    else if (enableADC == 3) {
        while (!adcReady) {
        }
        aSize = samples;
    }
}

/****************************************************************************/

void AutoAnalog::feedDAC(uint8_t dacChannel, uint32_t samples, bool startInterrupts)
{

    if (enableDAC == 2) {

        bool started = false;
        if (NRF_I2S->ENABLE == 0) {
            NRF_I2S->ENABLE = 1;
            started = true;
        }
        else {
            uint32_t timeout = millis() + 1000;
            while (NRF_I2S->EVENTS_TXPTRUPD == 0) {
                if (millis() > timeout) {
                    return;
                }
            }
        }

        if (dacBitsPerSample == 8) {
            if (whichBuf) {
                for (uint32_t i = 0; i < samples; i++) {
                    dacBuf0[i] = dacBuffer[i] << 7;
                }
                NRF_I2S->TXD.PTR = (uint32_t)&dacBuf0[0];
            }
            else {
                for (uint32_t i = 0; i < samples; i++) {
                    dacBuf1[i] = dacBuffer[i] << 7;
                }
                NRF_I2S->TXD.PTR = (uint32_t)&dacBuf1[0];
            }
        }
        else if (dacBitsPerSample == 16) {
            if (whichBuf) {
                memcpy(dacBuf0, dacBuffer16, samples * 2);
                NRF_I2S->TXD.PTR = (uint32_t)&dacBuf0[0];
            }
            else {
                memcpy(dacBuf1, dacBuffer16, samples * 2);
                NRF_I2S->TXD.PTR = (uint32_t)&dacBuf1[0];
            }
        }
        else if (dacBitsPerSample == 24) {
            if (NRF_I2S->CONFIG.SWIDTH != I2S_CONFIG_SWIDTH_SWIDTH_24BIT << I2S_CONFIG_SWIDTH_SWIDTH_Pos) {
                NRF_I2S->CONFIG.SWIDTH = I2S_CONFIG_SWIDTH_SWIDTH_24BIT << I2S_CONFIG_SWIDTH_SWIDTH_Pos;
                if (manualI2S == false) {
                    i2sApplyRate();
                }
            }
            if (whichBuf) {
                memcpy(dacBuf0, dacBuffer16, samples * 4);
                NRF_I2S->TXD.PTR = (uint32_t)&dacBuf0[0];
            }
            else {
                memcpy(dacBuf1, dacBuffer16, samples * 4);
                NRF_I2S->TXD.PTR = (uint32_t)&dacBuf1[0];
            }
        }

        whichBuf = !whichBuf;

        uint8_t divider = 2;
        if (dacBitsPerSample == 16) {
            divider = 2;
        }
        else if (dacBitsPerSample == 24) {
            divider = 1;
        }

        NRF_I2S->RXTXD.MAXCNT = samples / divider;
        NRF_I2S->EVENTS_TXPTRUPD = 0;

        if (started) {
            NRF_I2S->TASKS_START = 1;
        }
    }
    else if (enableDAC == 1) {
        uint32_t timer = millis() + 1000;
        while (NRF_PWM0->EVENTS_SEQEND[0] == 0) {
            if (millis() > timer) {
                NRF_PWM0->TASKS_SEQSTART[0] = 1;
                return;
            }
        }
        NRF_PWM0->EVENTS_SEQEND[0] = 0;

        if (dacBitsPerSample > 8) {
            if (whichBuf) {
                memcpy(dacBuf0, dacBuffer16, samples * 2);
            }
            else {
                memcpy(dacBuf1, dacBuffer16, samples * 2);
            }
        }
        else {
            if (whichBuf) {
                for (uint32_t i = 0; i < samples; i++) {
                    dacBuf0[i] = (uint16_t)(dacBuffer[i] << 1);
                }
            }
            else {
                for (uint32_t i = 0; i < samples; i++) {
                    dacBuf1[i] = (uint16_t)(dacBuffer[i] << 1);
                }
            }
        }
        if (whichBuf) {
            NRF_PWM0->SEQ[0].PTR = ((uint32_t)(&dacBuf0[0]) << PWM_SEQ_PTR_PTR_Pos);
        }
        else {
            NRF_PWM0->SEQ[0].PTR = ((uint32_t)(&dacBuf1[0]) << PWM_SEQ_PTR_PTR_Pos);
        }
        whichBuf = !whichBuf;

        NRF_PWM0->SEQ[0].CNT = (samples << PWM_SEQ_CNT_CNT_Pos);
        NRF_PWM0->TASKS_SEQSTART[0] = 1;
    }
}

/****************************************************************************/
/* Private Functions */
/****************************************************************************/

void AutoAnalog::dacBufferStereo(uint8_t dacChannel)
{
}

/****************************************************************************/

uint32_t AutoAnalog::frequencyToTimerCount(uint32_t frequency)
{

    return 1;
}

/****************************************************************************/

void AutoAnalog::startPwmI2sTimers()
{
            // 1. Setup BCLK (WS * 64)
            NRF_PWM0->PSEL.OUT[0] = I2S_PIN_SCK | I2S_PORT_SCK << 5;
            NRF_PWM0->ENABLE = 1;
            NRF_PWM0->MODE = PWM_MODE_UPDOWN_Up;
            NRF_PWM0->PRESCALER = PWM_PRESCALER_PRESCALER_DIV_1; // 16MHz
            NRF_PWM0->COUNTERTOP = 8;                            // 16MHz / 8 = 2MHz
            bclk_seq[0] = 4;                                     // 50% duty cycle
            NRF_PWM0->DECODER = PWM_DECODER_LOAD_Common;
            NRF_PWM0->SEQ[0].PTR = (uint32_t)bclk_seq;
            NRF_PWM0->SEQ[0].CNT = 1;
            NRF_PWM0->TASKS_SEQSTART[0] = 1;

            // 2. Setup WS (31.25kHz)
            NRF_PWM1->PSEL.OUT[0] = I2S_PIN_LRCK | I2S_PORT_LRCK << 5;
            NRF_PWM1->ENABLE = 1;
            NRF_PWM1->MODE = PWM_MODE_UPDOWN_Up;
            NRF_PWM1->PRESCALER = PWM_PRESCALER_PRESCALER_DIV_1;
            NRF_PWM1->COUNTERTOP = 512;       // 16MHz / 512 = 31.25kHz
            ws_seq[0] = 256;                  // 50% duty cycle
            NRF_PWM1->DECODER = PWM_DECODER_LOAD_Common;
            NRF_PWM1->SEQ[0].PTR = (uint32_t)ws_seq;
            NRF_PWM1->SEQ[0].CNT = 1;
            NRF_PWM1->TASKS_SEQSTART[0] = 1;
}

/****************************************************************************/

void AutoAnalog::adcSetup(void)
{

    if (enableADC == 2) {
        NRF_I2S->TASKS_STOP = 1;
        NRF_I2S->ENABLE = 0;

        NRF_I2S->CONFIG.RXEN = (I2S_CONFIG_RXEN_RXEN_ENABLE << I2S_CONFIG_RXEN_RXEN_Pos);

        if (enableDAC != 2) {
            NRF_I2S->CONFIG.TXEN = (I2S_CONFIG_TXEN_TXEN_DISABLE << I2S_CONFIG_TXEN_TXEN_Pos);
        }

        if (manualI2S) {
            // Slave mode, 16Bit, left aligned
            NRF_I2S->CONFIG.MODE = I2S_CONFIG_MODE_MODE_SLAVE << I2S_CONFIG_MODE_MODE_Pos;
            NRF_I2S->CONFIG.SWIDTH = I2S_CONFIG_SWIDTH_SWIDTH_24BIT << I2S_CONFIG_SWIDTH_SWIDTH_Pos;
            NRF_I2S->CONFIG.FORMAT = I2S_CONFIG_FORMAT_FORMAT_I2S << I2S_CONFIG_FORMAT_FORMAT_Pos;
            NRF_I2S->CONFIG.ALIGN = I2S_CONFIG_ALIGN_ALIGN_RIGHT << I2S_CONFIG_ALIGN_ALIGN_Pos;
            startPwmI2sTimers();
        }
        else {
            NRF_I2S->CONFIG.MODE = I2S_CONFIG_MODE_MODE_MASTER << I2S_CONFIG_MODE_MODE_Pos;
            NRF_I2S->CONFIG.SWIDTH = I2S_CONFIG_SWIDTH_SWIDTH_16BIT << I2S_CONFIG_SWIDTH_SWIDTH_Pos;
            NRF_I2S->CONFIG.FORMAT = I2S_CONFIG_FORMAT_FORMAT_I2S << I2S_CONFIG_FORMAT_FORMAT_Pos;
            NRF_I2S->CONFIG.ALIGN = I2S_CONFIG_ALIGN_ALIGN_LEFT << I2S_CONFIG_ALIGN_ALIGN_Pos;
            NRF_I2S->CONFIG.MCKEN = (I2S_CONFIG_MCKEN_MCKEN_ENABLE << I2S_CONFIG_MCKEN_MCKEN_Pos);
            NRF_I2S->CONFIG.MCKFREQ = I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV16 << I2S_CONFIG_MCKFREQ_MCKFREQ_Pos;
            NRF_I2S->CONFIG.RATIO = I2S_CONFIG_RATIO_RATIO_128X << I2S_CONFIG_RATIO_RATIO_Pos;
        }

        NRF_I2S->CONFIG.CHANNELS = I2S_CONFIG_CHANNELS_CHANNELS_LEFT << I2S_CONFIG_CHANNELS_CHANNELS_Pos;

        // Configure pins
        NRF_I2S->PSEL.MCK = (I2S_PIN_MCK << I2S_PSEL_MCK_PIN_Pos) | (I2S_PSEL_MCK_CONNECT_Connected << I2S_PSEL_MCK_CONNECT_Pos) | (I2S_PORT_MCK << I2S_PSEL_MCK_PORT_Pos);
        NRF_I2S->PSEL.SCK = (I2S_PIN_SCK << I2S_PSEL_SCK_PIN_Pos) | (I2S_PSEL_SCK_CONNECT_Connected << I2S_PSEL_SCK_CONNECT_Pos) | (I2S_PORT_SCK << I2S_PSEL_SCK_PORT_Pos);
        NRF_I2S->PSEL.LRCK = (I2S_PIN_LRCK << I2S_PSEL_LRCK_PIN_Pos) | (I2S_PSEL_LRCK_CONNECT_Connected << I2S_PSEL_LRCK_CONNECT_Pos) | (I2S_PORT_LRCK << I2S_PSEL_LRCK_PORT_Pos);
        NRF_I2S->PSEL.SDIN = (I2S_PIN_SDIN << I2S_PSEL_SDIN_PIN_Pos) | (I2S_PSEL_SDIN_CONNECT_Connected << I2S_PSEL_SDIN_CONNECT_Pos) | (I2S_PORT_SDIN << I2S_PSEL_SDIN_PORT_Pos);

        // Configure data pointer
        NRF_I2S->RXD.PTR = (uint32_t)adcBuf0;
        NRF_I2S->RXTXD.MAXCNT = 16; // / sizeof(uint32_t);
    }
    else if (enableADC == 1) {

        set_callback(adcCallback);

        // Enable high frequency oscillator if not already enabled
        if (NRF_CLOCK->EVENTS_HFCLKSTARTED == 0) {
            NRF_CLOCK->TASKS_HFCLKSTART = 1;
            while (NRF_CLOCK->EVENTS_HFCLKSTARTED == 0) {
            }
        }

        // Set default 16khz sample rate
        NRF_PDM->RATIO = ((PDM_RATIO_RATIO_Ratio80 << PDM_RATIO_RATIO_Pos) & PDM_RATIO_RATIO_Msk);

    #if defined __MBED__

        nrf_pdm_clock_set(NRF_PDM_FREQ_1280K);
        // Set default channel mono
        nrf_pdm_mode_set(NRF_PDM_MODE_MONO, NRF_PDM_EDGE_LEFTFALLING);
        if (gain == -1) {
            gain = DEFAULT_PDM_GAIN;
        }
        nrf_pdm_gain_set(gain, gain);

        pinMode(clkPin, OUTPUT);
        digitalWrite(clkPin, LOW);

        pinMode(dinPin, INPUT);

        nrf_pdm_psel_connect(digitalPinToPinName(clkPin), digitalPinToPinName(dinPin));

        // Enable PDM interrupts and clear events
        nrf_pdm_event_clear(NRF_PDM_EVENT_STARTED);
        nrf_pdm_event_clear(NRF_PDM_EVENT_END);
        nrf_pdm_event_clear(NRF_PDM_EVENT_STOPPED);
        nrf_pdm_int_enable(NRF_PDM_INT_STARTED | NRF_PDM_INT_STOPPED);

        // Turn on the mic
        if (pwrPin > -1) {
            pinMode(pwrPin, OUTPUT);
            digitalWrite(pwrPin, HIGH);
        }
        else {
        }

        // set the PDM IRQ priority and enable
        NVIC_SetPriority(PDM_IRQn, PDM_IRQ_PRIORITY);
        NVIC_ClearPendingIRQ(PDM_IRQn);
        NVIC_EnableIRQ(PDM_IRQn);

        // enable and trigger start task
        nrf_pdm_enable();
        nrf_pdm_event_clear(NRF_PDM_EVENT_STARTED);
        nrf_pdm_task_trigger(NRF_PDM_TASK_START);

    #else // MBED / Non-Mbed

        nrf_pdm_clock_set(myPDM, NRF_PDM_FREQ_1280K);

        // Set default channel mono
        nrf_pdm_mode_set(myPDM, NRF_PDM_MODE_MONO, NRF_PDM_EDGE_LEFTFALLING);
        if (gain == -1) {
            gain = DEFAULT_PDM_GAIN;
        }
        nrf_pdm_gain_set(myPDM, gain, gain);

        pinMode(clkPin, OUTPUT);
        digitalWrite(clkPin, LOW);

        pinMode(dinPin, INPUT);

        nrf_pdm_psel_connect(myPDM, digitalPinToPinName(clkPin), digitalPinToPinName(dinPin));

        // Enable PDM interrupts and clear events
        nrf_pdm_event_clear(myPDM, NRF_PDM_EVENT_STARTED);
        nrf_pdm_event_clear(myPDM, NRF_PDM_EVENT_END);
        nrf_pdm_event_clear(myPDM, NRF_PDM_EVENT_STOPPED);
        nrf_pdm_int_enable(myPDM, NRF_PDM_INT_STARTED | NRF_PDM_INT_STOPPED);

        // Turn on the mic
        if (pwrPin > -1) {
            pinMode(pwrPin, OUTPUT);
            digitalWrite(pwrPin, HIGH);
        }
        else {
        }

        // set the PDM IRQ priority and enable
        NVIC_SetPriority(PDM_IRQn, PDM_IRQ_PRIORITY);
        NVIC_ClearPendingIRQ(PDM_IRQn);
        NVIC_EnableIRQ(PDM_IRQn);

        // enable and trigger start task
        nrf_pdm_enable(myPDM);
        nrf_pdm_event_clear(myPDM, NRF_PDM_EVENT_STARTED);
        nrf_pdm_task_trigger(myPDM, NRF_PDM_TASK_START);

    #endif
    }
    else if (enableADC == 3) {

        NRF_SAADC->CH[0].PSELP = dinPin << SAADC_CH_PSELP_PSELP_Pos;
        NRF_SAADC->CH[0].PSELN = dinPin << SAADC_CH_PSELN_PSELN_Pos;
        NRF_SAADC->CH[0].CONFIG = (SAADC_CH_CONFIG_RESP_VDD1_2 << SAADC_CH_CONFIG_RESP_Pos) | SAADC_CH_CONFIG_GAIN_Gain4 << SAADC_CH_CONFIG_GAIN_Pos | SAADC_CH_CONFIG_REFSEL_Internal << SAADC_CH_CONFIG_REFSEL_Pos | SAADC_CH_CONFIG_TACQ_5us << SAADC_CH_CONFIG_TACQ_Pos | SAADC_CH_CONFIG_MODE_Diff << SAADC_CH_CONFIG_MODE_Pos | SAADC_CH_CONFIG_BURST_Disabled << SAADC_CH_CONFIG_BURST_Pos;
        NRF_SAADC->RESOLUTION = SAADC_RESOLUTION_VAL_14bit << SAADC_RESOLUTION_VAL_Pos;
        NRF_SAADC->OVERSAMPLE = SAADC_OVERSAMPLE_OVERSAMPLE_Over2x << SAADC_OVERSAMPLE_OVERSAMPLE_Pos;
        NRF_SAADC->SAMPLERATE = 16000000 / 16000 / 2 | SAADC_SAMPLERATE_MODE_Timers << SAADC_SAMPLERATE_MODE_Pos;
        NRF_SAADC->RESULT.PTR = (uint32_t)adcBuf0;
        NRF_SAADC->RESULT.MAXCNT = 16;
        NRF_SAADC->ENABLE = true;

        NRF_SAADC->TASKS_CALIBRATEOFFSET = true;
        while (!NRF_SAADC->EVENTS_CALIBRATEDONE) {
        }

        NRF_SAADC->EVENTS_STARTED = 0;
        NRF_SAADC->TASKS_START = 1;
        while (!NRF_SAADC->EVENTS_STARTED) {
        };
        while (NRF_SAADC->STATUS == (SAADC_STATUS_STATUS_Busy << SAADC_STATUS_STATUS_Pos))
            ;

        NRF_SAADC->INTENSET = SAADC_INTENSET_END_Msk | SAADC_INTENSET_STARTED_Msk;
        NVIC_SetPriority(SAADC_IRQn, 7);
        NVIC_ClearPendingIRQ(SAADC_IRQn);
        NVIC_EnableIRQ(SAADC_IRQn);

        NRF_SAADC->TASKS_SAMPLE = 1;
    } // USE_I2S
}

/****************************************************************************/

void AutoAnalog::adcInterrupts(bool enabled)
{
}

/****************************************************************************/

void AutoAnalog::dacSetup(void)
{

    if (enableDAC == 2) {
        NRF_I2S->TASKS_STOP = 1;
        NRF_I2S->ENABLE = 0;
        // Enable transmission

        if (enableADC != 2) {
            NRF_I2S->CONFIG.RXEN = (I2S_CONFIG_RXEN_RXEN_DISABLE << I2S_CONFIG_RXEN_RXEN_Pos);
            NRF_PWM0->TASKS_STOP = 1;
            NRF_PWM1->TASKS_STOP = 1;
        }
        NRF_I2S->CONFIG.TXEN = (I2S_CONFIG_TXEN_TXEN_ENABLE << I2S_CONFIG_TXEN_TXEN_Pos);

        
        if (manualI2S) {
            // Slave mode, 16Bit, left aligned
            NRF_I2S->CONFIG.MODE = I2S_CONFIG_MODE_MODE_SLAVE << I2S_CONFIG_MODE_MODE_Pos;
            NRF_I2S->CONFIG.SWIDTH = I2S_CONFIG_SWIDTH_SWIDTH_24BIT << I2S_CONFIG_SWIDTH_SWIDTH_Pos;
            NRF_I2S->CONFIG.FORMAT = I2S_CONFIG_FORMAT_FORMAT_I2S << I2S_CONFIG_FORMAT_FORMAT_Pos;
            NRF_I2S->CONFIG.ALIGN = I2S_CONFIG_ALIGN_ALIGN_RIGHT << I2S_CONFIG_ALIGN_ALIGN_Pos;
            startPwmI2sTimers();

        }else{
            // Enable MCK generator
            NRF_I2S->CONFIG.MCKEN = (I2S_CONFIG_MCKEN_MCKEN_ENABLE << I2S_CONFIG_MCKEN_MCKEN_Pos);

            // Master mode, 16Bit, left aligned
            NRF_I2S->CONFIG.MODE = I2S_CONFIG_MODE_MODE_MASTER << I2S_CONFIG_MODE_MODE_Pos;

            NRF_I2S->CONFIG.SWIDTH = I2S_CONFIG_SWIDTH_SWIDTH_16BIT << I2S_CONFIG_SWIDTH_SWIDTH_Pos;
            NRF_I2S->CONFIG.MCKFREQ = I2S_CONFIG_MCKFREQ_MCKFREQ_32MDIV16 << I2S_CONFIG_MCKFREQ_MCKFREQ_Pos;
            NRF_I2S->CONFIG.RATIO = I2S_CONFIG_RATIO_RATIO_128X << I2S_CONFIG_RATIO_RATIO_Pos;
            NRF_I2S->CONFIG.ALIGN = I2S_CONFIG_ALIGN_ALIGN_LEFT << I2S_CONFIG_ALIGN_ALIGN_Pos;
            // Format = I2S
            NRF_I2S->CONFIG.FORMAT = I2S_CONFIG_FORMAT_FORMAT_I2S << I2S_CONFIG_FORMAT_FORMAT_Pos;
        }


            // Use left channel
            NRF_I2S->CONFIG.CHANNELS = I2S_CONFIG_CHANNELS_CHANNELS_LEFT << I2S_CONFIG_CHANNELS_CHANNELS_Pos;

        // Configure pins
        NRF_I2S->PSEL.MCK = (I2S_PIN_MCK << I2S_PSEL_MCK_PIN_Pos) | (I2S_PSEL_MCK_CONNECT_Connected << I2S_PSEL_MCK_CONNECT_Pos) | (I2S_PORT_MCK << I2S_PSEL_MCK_PORT_Pos);
        NRF_I2S->PSEL.SCK = (I2S_PIN_SCK << I2S_PSEL_SCK_PIN_Pos) | (I2S_PSEL_SCK_CONNECT_Connected << I2S_PSEL_SCK_CONNECT_Pos) | (I2S_PORT_SCK << I2S_PSEL_SCK_PORT_Pos);
        NRF_I2S->PSEL.LRCK = (I2S_PIN_LRCK << I2S_PSEL_LRCK_PIN_Pos) | (I2S_PSEL_LRCK_CONNECT_Connected << I2S_PSEL_LRCK_CONNECT_Pos) | (I2S_PORT_LRCK << I2S_PSEL_LRCK_PORT_Pos);
        NRF_I2S->PSEL.SDOUT = (I2S_PIN_SDOUT << I2S_PSEL_SDOUT_PIN_Pos) | (I2S_PSEL_SDOUT_CONNECT_Connected << I2S_PSEL_SDOUT_CONNECT_Pos) | (I2S_PORT_SDOUT << I2S_PSEL_SDOUT_PORT_Pos);

        // NRF_I2S->INTENSET = I2S_INTEN_TXPTRUPD_Enabled << I2S_INTEN_TXPTRUPD_Pos;
        // NVIC_EnableIRQ(I2S_IRQn);

        // Configure data pointer
        NRF_I2S->TXD.PTR = (uint32_t)&dacBuf0[0];
        //NRF_I2S->RXD.PTR = (uint32_t)dacBuf1;
        NRF_I2S->RXTXD.MAXCNT = 16; // / sizeof(uint32_t);
    }
    else if (enableDAC == 1) {

        NRF_PWM0->PSEL.OUT[0] = (DEFAULT_PWM_PIN << PWM_PSEL_OUT_PIN_Pos) | (PWM_PSEL_OUT_CONNECT_Connected << PWM_PSEL_OUT_CONNECT_Pos | DEFAULT_PWM_PORT << PWM_PSEL_OUT_PORT_Pos);
    #if defined DEFAULT_PWM_PIN2
        NRF_PWM0->PSEL.OUT[1] = (DEFAULT_PWM_PIN2 << PWM_PSEL_OUT_PIN_Pos) | (PWM_PSEL_OUT_CONNECT_Connected << PWM_PSEL_OUT_CONNECT_Pos | DEFAULT_PWM_PORT2 << PWM_PSEL_OUT_PORT_Pos);
    #endif
        NRF_PWM0->ENABLE = (PWM_ENABLE_ENABLE_Enabled << PWM_ENABLE_ENABLE_Pos);
        NRF_PWM0->MODE = (PWM_MODE_UPDOWN_Up << PWM_MODE_UPDOWN_Pos);
        NRF_PWM0->PRESCALER = (PWM_PRESCALER_PRESCALER_DIV_1 << PWM_PRESCALER_PRESCALER_Pos);
        NRF_PWM0->COUNTERTOP = (((uint16_t)((16000000 / DEFAULT_FREQUENCY))) << PWM_COUNTERTOP_COUNTERTOP_Pos); // 1 msec
        NRF_PWM0->LOOP = (0 << PWM_LOOP_CNT_Pos);
        NRF_PWM0->DECODER = (PWM_DECODER_LOAD_Common << PWM_DECODER_LOAD_Pos) | (PWM_DECODER_MODE_RefreshCount << PWM_DECODER_MODE_Pos);
        NRF_PWM0->SEQ[0].PTR = ((uint32_t)(&dacBuf0[0]) << PWM_SEQ_PTR_PTR_Pos);
        NRF_PWM0->SEQ[0].CNT = 1 << PWM_SEQ_CNT_CNT_Pos; //((sizeof(dacBuf0) / sizeof(uint16_t)) << PWM_SEQ_CNT_CNT_Pos);
        NRF_PWM0->SEQ[0].REFRESH = 0;
        NRF_PWM0->SEQ[0].ENDDELAY = 0;

        // NRF_PWM0->INTENSET = PWM_INTENSET_SEQEND0_Enabled << PWM_INTENSET_SEQEND0_Pos;
        // NVIC_EnableIRQ(PWM0_IRQn);
        NRF_PWM0->TASKS_SEQSTART[0] = 1;
    }
}

/****************************************************************************/

void AutoAnalog::disableDAC(bool withinTask)
{
    if (enableDAC == 2) {
        NRF_I2S->TASKS_STOP = 1;
        NRF_I2S->ENABLE = 0;
    }
    else if (enableDAC == 1) {
        NRF_PWM0->TASKS_STOP = 1;
    }
}

/****************************************************************************/

void AutoAnalog::dacHandler(void)
{
}

/****************************************************************************/

void AutoAnalog::tcSetup(uint32_t sampRate)
{
}

/****************************************************************************/

void AutoAnalog::tc2Setup(uint32_t sampRate)
{
}
extern "C" {
__attribute__((__used__)) void I2S_IRQHandler_v(void)
{
}
}

extern "C" {
__attribute__((__used__)) void SAADC_IRQHandler(void)
{

    uint32_t samples = AutoAnalog::aSize;

    if (NRF_SAADC->EVENTS_END)
    {
        if (!AutoAnalog::adcWhichBuf) {
            NRF_SAADC->RESULT.PTR = (uint32_t)AutoAnalog::adcBuf1;
        }
        else {
            NRF_SAADC->RESULT.PTR = (uint32_t)AutoAnalog::adcBuf0;
        }
        NRF_SAADC->RESULT.MAXCNT = samples;
        NRF_SAADC->EVENTS_END = 0;
        NRF_SAADC->TASKS_START = 1;

        if (AutoAnalog::adcBitsPerSample == 16) {
            if (!AutoAnalog::adcWhichBuf) {
                for (uint32_t i = 0; i < samples; i++) {
                    AutoAnalog::adcBuffer16[i] = AutoAnalog::adcBuf0[i] << 2;
                }
            }
            else {
                for (uint32_t i = 0; i < samples; i++) {
                    AutoAnalog::adcBuffer16[i] = AutoAnalog::adcBuf1[i] << 2;
                }
            }
        }
        else if (AutoAnalog::adcBitsPerSample == 8) {
            if (!AutoAnalog::adcWhichBuf) {
                for (uint32_t i = 0; i < samples; i++) {
                    AutoAnalog::adcBuffer[i] = AutoAnalog::adcBuf0[i] >> 6;
                }
            }
            else {
                for (uint32_t i = 0; i < samples; i++) {
                    AutoAnalog::adcBuffer[i] = AutoAnalog::adcBuf1[i] >> 6;
                }
            }
        }
        AutoAnalog::adcWhichBuf = !AutoAnalog::adcWhichBuf;
        AutoAnalog::adcReady = true;
    }

    if (NRF_SAADC->EVENTS_STARTED)
    {
        NRF_SAADC->EVENTS_STARTED = 0;
    }
}
}

    /****************************************************************************/
    #if defined __MBED__
extern "C" {
__attribute__((__used__)) void PDM_IRQHandler_v(void)
{
    if (nrf_pdm_event_check(NRF_PDM_EVENT_STARTED)) {
        nrf_pdm_event_clear(NRF_PDM_EVENT_STARTED);

        // switch to fill

        if (AutoAnalog::aCtr) {
            nrf_pdm_buffer_set((uint32_t*)(AutoAnalog::adcBuf0), AutoAnalog::aSize);
            if (AutoAnalog::_onReceive) {
                NVIC_DisableIRQ(PDM_IRQn);
                AutoAnalog::_onReceive(AutoAnalog::adcBuf1, AutoAnalog::aSize);
                NVIC_EnableIRQ(PDM_IRQn);
            }
        }
        else {
            nrf_pdm_buffer_set((uint32_t*)(AutoAnalog::adcBuf1), AutoAnalog::aSize);
            if (AutoAnalog::_onReceive) {
                NVIC_DisableIRQ(PDM_IRQn);
                AutoAnalog::_onReceive(AutoAnalog::adcBuf0, AutoAnalog::aSize);
                NVIC_EnableIRQ(PDM_IRQn);
            }
        }

        // Flip to next buffer
        AutoAnalog::aCtr = (AutoAnalog::aCtr + 1) % 2;
    }
    else if (nrf_pdm_event_check(NRF_PDM_EVENT_STOPPED)) {
        nrf_pdm_event_clear(NRF_PDM_EVENT_STOPPED);
    }
    else if (nrf_pdm_event_check(NRF_PDM_EVENT_END)) {
        nrf_pdm_event_clear(NRF_PDM_EVENT_END);
    }
}
}

    #elif !defined MBED

extern "C" {
__attribute__((__used__)) void PDM_IRQHandler(void)
{
    if (nrf_pdm_event_check(myPDM, NRF_PDM_EVENT_STARTED)) {
        nrf_pdm_event_clear(myPDM, NRF_PDM_EVENT_STARTED);

        // switch to fill

        if (AutoAnalog::aCtr) {
            nrf_pdm_buffer_set(myPDM, (uint32_t*)(AutoAnalog::adcBuf0), AutoAnalog::aSize);
            if (AutoAnalog::_onReceive) {
                NVIC_DisableIRQ(PDM_IRQn);
                AutoAnalog::_onReceive(AutoAnalog::adcBuf1, AutoAnalog::aSize);
                NVIC_EnableIRQ(PDM_IRQn);
            }
        }
        else {
            nrf_pdm_buffer_set(myPDM, (uint32_t*)(AutoAnalog::adcBuf1), AutoAnalog::aSize);
            if (AutoAnalog::_onReceive) {
                NVIC_DisableIRQ(PDM_IRQn);
                AutoAnalog::_onReceive(AutoAnalog::adcBuf0, AutoAnalog::aSize);
                NVIC_EnableIRQ(PDM_IRQn);
            }
        }

        // Flip to next buffer
        AutoAnalog::aCtr = (AutoAnalog::aCtr + 1) % 2;
    }
    else if (nrf_pdm_event_check(myPDM, NRF_PDM_EVENT_STOPPED)) {
        nrf_pdm_event_clear(myPDM, NRF_PDM_EVENT_STOPPED);
    }
    else if (nrf_pdm_event_check(myPDM, NRF_PDM_EVENT_END)) {
        nrf_pdm_event_clear(myPDM, NRF_PDM_EVENT_END);
    }
}
}

extern "C" {
__attribute__((__used__)) void PWM0_IRQHandler(void)
{

    // AutoAnalog::sampleCounter++;
}
}
    #endif // defined __MBED__

void AutoAnalog::set_callback(void (*function)(uint16_t* buf, uint32_t buf_len))
{
    _onReceive = function;
}

void AutoAnalog::adcCallback(uint16_t* buf, uint32_t buf_len)
{

    memcpy(adcBuffer16, buf, buf_len * 2);
    adcReady = true;
}

#endif //#if defined (ARDUINO_ARCH_SAM)