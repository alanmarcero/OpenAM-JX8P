/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

namespace jx8p {

/**
 * Hardware-level emulation of the JX-8P 6-voice analog synthesizer board:
 *   - 4x Intel 8253 PITs (12 DCO counters, 4.0 MHz master clock + 8155 timer DCO2 pulse swallow)
 *   - uPD8155H Port A/B/C digital control latches & fine-tune timer
 *   - 12-bit DAC + 5x CD4051 Sample-and-Hold analog multiplexers (36 hold capacitors)
 *   - 6x Dual-DCO analog waveshapers (Saw, Square, Narrow Pulse, Noise, Sync 1/2, XMOD)
 *   - 6x IR3R05 24 dB/oct ZDF OTA Low-Pass Filter + VCA, then a 4-step RC High-Pass Filter on the voice sum
 *   - MN3009 + MN3101 Stereo BBD Analog Chorus (Off / I / II)
 */
class JX8PAnalog {
public:
    // 8253 PITs run at 4.0 MHz master clock; uPD8155 Port A controls the 3-stage
    // hardware binary octave divider (16'=/8, 8'=/4 -> 1.0 MHz, 4'=/2, 2'=/1).
    static constexpr double kDcoMasterClockHz = 4000000.0;

    enum class Wave : uint8_t { Noise = 0, Square = 1, Pulse = 2, Saw = 3 };
    enum class XMod : uint8_t { Off = 0, Sync1 = 1, Sync2 = 2, CrossMod = 3 };
    enum class ChorusMode : uint8_t { Off = 0, Chorus1 = 1, Chorus2 = 2 };

    struct VoiceTelemetry {
        float freq1Hz   = 0.0f;
        float freq2Hz   = 0.0f;
        float vcfCv     = 0.0f; // 0..1
        float vcaCv     = 0.0f; // 0..1
        float mix2Cv    = 0.0f; // 0..1
        bool  active    = false;
    };

    JX8PAnalog();

    void reset();
    void setSampleRate(double sr);
    void setMasterTuneHz(double hz) noexcept { masterTuneHz_ = std::clamp(hz, 415.0, 466.0); }
    double getMasterTuneHz() const noexcept { return masterTuneHz_; }

    // ---- Hardware bus interface driven by CPU B (Intel 8031) ----
    // P2 = 0x01: uPD8155H I/O & Timer
    void write8155(uint8_t reg, uint8_t val);
    uint8_t read8155(uint8_t reg) const;

    // P2 = 0x02..0x05: 4x Intel 8253 PITs (chip 0..3, reg 0..3)
    void write8253(int chip, uint8_t reg, uint8_t val);
    uint8_t read8253(int chip, uint8_t reg) const;

    // P2 = 0x06: 12-bit DAC (A = upper 8 bits, addrLow = lower 4 bits in bits 7..4)
    void writeDac12(uint8_t addrLow, uint8_t dataHigh);

    // P1: S&H MUX channel select (0xC0..0xE7)
    void writeMuxSelect(uint8_t p1);

    // P3.2: S&H DEMUX strobe/enable (1 = sample DAC onto selected hold capacitor)
    void writeShStrobe(bool sampleEnable);

    // P3.3: DCO calibration analog comparator (at 0xEDD0 low-C test note, nominal R2=0x80 produces DAC=0x085)
    bool readCalibrationComparator() const { return lastDac12_ > 0x085; }

    // ---- Audio rendering ----
    void renderSample(float& outL, float& outR);
    float renderVoiceSum();
    void renderPostMix(float voiceSum, float& outL, float& outR);

    bool hasActiveOutput() const noexcept;
    void syncGlobalsFrom(const JX8PAnalog& src) noexcept;
    void snapGlobalSmoothing() noexcept;
    void seedBankVariance(int bankIndex) noexcept;

    // ---- Hardware inspection / telemetry ----
    uint16_t getShChannel(uint8_t p1Chan) const { return sh_[p1Chan]; }
    uint32_t getPitDivider(int voice, int dco) const;
    float    getVoiceFreqHz(int voice, int dco) const;
    Wave     getDcoWave(int dco) const;
    XMod     getXModMode() const;
    int      getHpfStep() const;
    ChorusMode getChorusMode() const;
    VoiceTelemetry getVoiceTelemetry(int voice) const;

    // Last 256 mono samples for oscilloscope display
    void copyScopeSamples(float* dst, int count) const;

private:
    struct PitChannel {
        uint8_t  mode = 0x36;
        uint32_t latch = 3805; // 8253 reload 0 represents 65536
        uint8_t  lsbTemp = 0;
        bool     expectMsb = false;
    };

    struct VoiceState {
        double phase1 = 0.0;
        double phase2 = 0.0;
        uint32_t lfsr = 0x12345678u;
        uint32_t lfsr2 = 0x9E3779B9u;

        // Smoothed S&H voltages (0..1)
        float mix2Sm = 0.0f;
        float vcfSm  = 0.5f;
        float vcaSm  = 0.0f;

        // IR3R05 4-pole ZDF OTA ladder filter states
        float s1 = 0.0f, s2 = 0.0f, s3 = 0.0f, s4 = 0.0f;

        // Subtle per-voice analog component spread
        float cutoffTrim = 1.0f;
        float gainTrim   = 1.0f;

        // Cached IR3R05 TPT gain G (invalidated when vcfSm changes or sampleRate updates)
        float cachedVcfSm = -1.0f;
        float cachedG     = 0.0f;

        // 2x/4x oversampling half-band stages for the VCF and drive/output tanh stages
        struct HalfBand {
            float u0[5] = {}, u1[5] = {}, d0[5] = {}, d1[5] = {}, dp = 0.0f;
            void reset() noexcept { *this = HalfBand{}; }
        };
        HalfBand hb1{}, hb2{};
    };

    double sampleRate_ = 48000.0;
    double masterTuneHz_ = 440.0;

    // 4x 8253 PIT chips (3 channels each)
    PitChannel pit_[4][3]{};

    // uPD8155H registers
    uint8_t i8155Cmd_ = 0;
    uint8_t i8155PortA_ = 0x88;
    uint8_t i8155PortB_ = 0x40; // Chorus OFF
    uint8_t i8155PortC_ = 0x2D; // Saw/Saw
    uint8_t i8155TimerLo_ = 0x66; // 102 nominal
    uint8_t i8155TimerHi_ = 0xC0;

    // 12-bit DAC + S&H capacitor bank (indexed directly by P1 value 0x00..0xFF)
    uint16_t lastDac12_ = 0x800;
    uint8_t  muxSel_ = 0xE6;
    bool     shSample_ = false;
    std::array<uint16_t, 256> sh_{};

    // Global smoothed S&H voltages
    float mix1Sm_   = 0.5f;
    float resSm_    = 0.0f;
    float masterSm_ = 0.8f;
    float vcaLvlSm_ = 0.8f;

    // 6 analog voices
    VoiceState voices_[6]{};

    // MN3009 + MN3101 Stereo BBD Chorus state (4096 samples covers up to 384 kHz)
    static constexpr int kChorusBufSize = 4096;
    struct BbdLpf4 {
        float s1 = 0.0f, s2 = 0.0f;
        float s3 = 0.0f, s4 = 0.0f;
        void reset() noexcept { s1 = s2 = s3 = s4 = 0.0f; }
    };
    struct BbdLpf4Coeffs {
        float a1_1 = 0.0f, a2_1 = 0.0f, a3_1 = 0.0f;
        float a1_2 = 0.0f, a2_2 = 0.0f, a3_2 = 0.0f;
    };
    float chorusBuf_[kChorusBufSize]{};
    int   chorusWritePos_ = 0;
    double chorusLfoPhase_ = 0.0;
    float chorusWetSm_ = 0.0f;
    BbdLpf4 chorusPreLpf_{};
    BbdLpf4 chorusPostLpfL_{};
    BbdLpf4 chorusPostLpfR_{};
    BbdLpf4Coeffs bbdLpf_{};

    // Precomputed sample-rate filter coefficients (zero per-sample std::exp)
    float shAlpha_ = 0.025f;
    float vcaRelAlpha_ = 0.0017f;
    float chorusWetAlpha_ = 0.0014f;
    float dcR_ = 0.9987f;
    float noiseSrScale_ = 1.0f;
    int   vcfOs_ = 4;
    float hpfAlpha_[4]{ 0.0f, 0.990f, 0.971f, 0.914f };

    void updateCoefficients() noexcept;
    float stepBbdLpf4(BbdLpf4& st, float x) const noexcept;

    // IC50/IC58 1-pole RC HPF state on the summed voice output
    float hpfPrevIn_ = 0.0f, hpfPrevOut_ = 0.0f;
    // HPF step 0 Y0 shelf: two 1-pole bilinear sections and their states
    float shelfB0_ = 1.0f, shelfB1_ = 0.0f, shelfA1_ = 0.0f, shelfLpB_ = 0.0f, shelfLpA1_ = 0.0f;
    float shelfZ_ = 0.0f, shelfLpZ_ = 0.0f;

    // Output DC blocker
    float dcInL_ = 0.0f, dcOutL_ = 0.0f;
    float dcInR_ = 0.0f, dcOutR_ = 0.0f;

    // Oscilloscope ring buffer (1024 samples = ~21 ms @ 48 kHz for rich multi-cycle waveform)
    static constexpr int kScopeSize = 1024;
    float scopeBuf_[kScopeSize]{};
    int   scopeWritePos_ = 0;

    static float polyBlep(double t, double dt);
    static float renderOscRaw(double phase, Wave wf) noexcept;
    float renderOsc(double phase, double dt, Wave wf, uint32_t& lfsr,
                    bool skipZeroPostBlep = false, double maxLookaheadDt = 1.0);
};

} // namespace jx8p
