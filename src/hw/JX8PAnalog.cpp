/* SPDX-License-Identifier: MPL-2.0 */
#include "hw/JX8PAnalog.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace jx8p {

static constexpr double kPi = 3.14159265358979323846;

JX8PAnalog::JX8PAnalog() {
    reset();
}

static inline float flushDenormal(float x) noexcept {
    return (std::abs(x) < 1.0e-24f) ? 0.0f : x;
}

static inline double fastExp2(double x) noexcept {
    constexpr double kLn2 = 0.69314718055994530942;
    x = std::clamp(x, -100.0, 100.0);
    const double t = static_cast<double>(static_cast<int64_t>(x + 0.5));
    const double nD = (t > x + 0.5) ? (t - 1.0) : t;
    const double u = (x - nD) * kLn2;
    const double poly = 1.0 + u * (1.0 + u * (0.5 + u * (1.0 / 6.0 + u * (1.0 / 24.0
        + u * (1.0 / 120.0 + u * (1.0 / 720.0 + u * (1.0 / 5040.0 + u * (1.0 / 40320.0))))))));
    const uint64_t bits = static_cast<uint64_t>(static_cast<int64_t>(nD) + 1023LL) << 52;
    double scale = 1.0;
    std::memcpy(&scale, &bits, sizeof(scale));
    return poly * scale;
}

static inline float fastTanhF(float xf) noexcept {
    const double x = double(xf);
    const double a = std::abs(x);
    if (a <= 1.8) {
        const double x2 = x * x;
        return float(x * (135135.0 + x2 * (17325.0 + x2 * (378.0 + x2)))
                       / (135135.0 + x2 * (62370.0 + x2 * (3150.0 + 28.0 * x2))));
    }
    if (a >= 10.0) return x > 0.0 ? 1.0f : -1.0f;
    const double e = fastExp2(-2.88539008177792681472 * a);
    const double r = (1.0 - e) / (1.0 + e);
    return float(x > 0.0 ? r : -r);
}

static inline double fastTan(double w) noexcept {
    if (w < 0.0 || w > 1.35) return std::tan(w);
    const double h = 0.5 * w;
    const double h2 = h * h;
    const double t = h * (135135.0 + h2 * (-17325.0 + h2 * (378.0 - h2)))
                       / (135135.0 + h2 * (-62370.0 + h2 * (3150.0 - 28.0 * h2)));
    return (2.0 * t) / (1.0 - t * t);
}

void JX8PAnalog::updateCoefficients() noexcept {
    const double sr = std::clamp(sampleRate_, 8000.0, 384000.0);
    const double invSr = 1.0 / sr;
    shAlpha_ = float(1.0 - std::exp(-1.0 / (0.0008 * sr)));
    vcaRelAlpha_ = float(1.0 - std::exp(-1.0 / (0.012 * sr)));
    chorusWetAlpha_ = float(1.0 - std::exp(-1.0 / (0.015 * sr)));
    // 4th-order Butterworth pre-AA and post-reconstruction LPF for MN3009 BBD (~10.16-12.80 kHz Nyquist)
    const double bbdFc = std::min(9000.0, sr * 0.44);
    const double g = std::tan(kPi * bbdFc * invSr);
    constexpr double kQ1Inv = 1.8477590650225735; // 1 / 0.5411961
    constexpr double kQ2Inv = 0.7653668647301795; // 1 / 1.3065630
    const double a1_1 = 1.0 / (1.0 + g * (g + kQ1Inv));
    const double a1_2 = 1.0 / (1.0 + g * (g + kQ2Inv));
    bbdLpf_.a1_1 = float(a1_1);
    bbdLpf_.a2_1 = float(g * a1_1);
    bbdLpf_.a3_1 = float(g * g * a1_1);
    bbdLpf_.a1_2 = float(a1_2);
    bbdLpf_.a2_2 = float(g * a1_2);
    bbdLpf_.a3_2 = float(g * g * a1_2);
    dcR_ = float(std::exp(-2.0 * kPi * 10.0 * invSr));
    noiseSrScale_ = float(std::sqrt(sr / 44100.0));
    vcfOs_ = (sr < 60000.0) ? 4 : ((sr < 120000.0) ? 2 : 1);

    // Verified May 1985 Service Manual p. 28 IC50/IC58 RC HPF: 47 kOhm with 0.047 / 0.015 / 0.0047 uF
    static constexpr double kHpfHz[4] = { 0.0, 72.1, 225.8, 720.5 };
    hpfAlpha_[0] = 0.0f;
    for (int s = 1; s < 4; ++s) {
        hpfAlpha_[s] = float(std::exp(-2.0 * kPi * kHpfHz[s] * invSr));
    }
    // HPF step 0 Y0 shelf (Service Manual p. 28): t1 = R77*C111, t2 = R77*(C111 + C115), t3 = R80*C113
    const double kt1 = 2.0 * sr * 47e3 * 0.047e-6;
    const double kt2 = 2.0 * sr * 47e3 * 0.057e-6;
    const double kt3 = 2.0 * sr * 100e3 * 0.022e-6;
    shelfB0_   = float((1.0 + kt1) / (1.0 + kt2));
    shelfB1_   = float((1.0 - kt1) / (1.0 + kt2));
    shelfA1_   = float((1.0 - kt2) / (1.0 + kt2));
    shelfLpB_  = float(1.0 / (1.0 + kt3));
    shelfLpA1_ = float((1.0 - kt3) / (1.0 + kt3));
    for (int v = 0; v < 6; ++v) voices_[v].cachedVcfSm = -1.0f;
    for (int v = 0; v < 6; ++v) {
        voices_[v].hb1.reset();
        voices_[v].hb2.reset();
    }
}

void JX8PAnalog::reset() {
    for (int c = 0; c < 4; ++c) {
        for (int ch = 0; ch < 3; ++ch) {
            pit_[c][ch] = PitChannel{};
        }
    }
    i8155Cmd_     = 0;
    i8155PortA_   = 0x88;
    i8155PortB_   = 0x42; // XMOD=OFF(02), HPF=0, CHORUS=OFF(40)
    i8155PortC_   = 0x2D; // DCO1=5, DCO2=5
    i8155TimerLo_ = 0x66; // 102 = nominal center
    i8155TimerHi_ = 0xC0;

    lastDac12_ = 0x800;
    muxSel_    = 0xE6;
    shSample_  = false;
    sh_.fill(0);
    for (int v = 0; v < 6; ++v) {
        sh_[0xC0 + v] = 0x800;
        sh_[0xC8 + v] = 0x800;
        sh_[0xD0 + v] = 0x800;
        sh_[0xD8 + v] = 0x800;
        sh_[0xE0 + v] = 0x000;
    }
    sh_[0xD6] = 0x800;
    sh_[0xD7] = 0x000;
    sh_[0xE6] = 0x800;
    sh_[0xE7] = 0x200;

    mix1Sm_   = 0.5f;
    resSm_    = 0.0f;
    masterSm_ = 0.5f;
    vcaLvlSm_ = 0.8f;

    // Subtle per-voice analog component spread (IR3R05 OTA tolerance)
    static constexpr float kCutoffSpread[6] = { 0.996f, 1.005f, 0.992f, 1.007f, 0.998f, 1.003f };
    static constexpr float kGainSpread[6]   = { 1.000f, 0.994f, 1.005f, 0.997f, 1.003f, 0.996f };
    for (int v = 0; v < 6; ++v) {
        voices_[v] = VoiceState{};
        voices_[v].lfsr = 0x13579BDFu ^ uint32_t((v + 1) * 0x2468ACE1u);
        voices_[v].lfsr2 = 0x9E3779B9u ^ uint32_t((v + 1) * 0x85EBCA6Bu);
        voices_[v].phase1 = double(v) * 0.167;
        voices_[v].phase2 = double(v) * 0.231;
        voices_[v].cutoffTrim = kCutoffSpread[v];
        voices_[v].gainTrim   = kGainSpread[v];
    }

    std::memset(chorusBuf_, 0, sizeof(chorusBuf_));
    chorusWritePos_ = 0;
    chorusLfoPhase_ = 0.0;
    chorusWetSm_    = 0.0f;
    chorusPreLpf_.reset();
    chorusPostLpfL_.reset();
    chorusPostLpfR_.reset();
    hpfPrevIn_ = hpfPrevOut_ = 0.0f;
    shelfZ_ = shelfLpZ_ = 0.0f;
    dcInL_ = dcOutL_ = dcInR_ = dcOutR_ = 0.0f;
    std::memset(scopeBuf_, 0, sizeof(scopeBuf_));
    scopeWritePos_ = 0;
    updateCoefficients();
}

void JX8PAnalog::setSampleRate(double sr) {
    if (sr <= 8000.0 || sr > 384000.0) return;
    sampleRate_ = sr;
    updateCoefficients();
}

void JX8PAnalog::write8155(uint8_t reg, uint8_t val) {
    switch (reg & 0x07) {
        case 0: i8155Cmd_ = val; return;
        case 1: i8155PortA_ = val; return;
        case 2: i8155PortB_ = val; return;
        case 3: i8155PortC_ = val; return;
        case 4: i8155TimerLo_ = val; return;
        case 5: i8155TimerHi_ = val; return;
        default: return;
    }
}

uint8_t JX8PAnalog::read8155(uint8_t reg) const {
    switch (reg & 0x07) {
        case 0: return i8155Cmd_;
        case 1: return i8155PortA_;
        case 2: return i8155PortB_;
        case 3: return i8155PortC_;
        case 4: return i8155TimerLo_;
        case 5: return i8155TimerHi_;
        default: return 0xFF;
    }
}

void JX8PAnalog::write8253(int chip, uint8_t reg, uint8_t val) {
    if (chip < 0 || chip >= 4) return;
    const uint8_t r = reg & 0x03;
    if (r == 3) {
        const int ch = (val >> 6) & 0x03;
        if (ch < 3 && (val & 0x30u) != 0u) {
            pit_[chip][ch].mode = val;
            pit_[chip][ch].expectMsb = false;
        }
        return;
    }
    auto& c = pit_[chip][r];
    const uint8_t rw = (c.mode >> 4) & 0x03;
    uint32_t div = 0;
    if (rw == 1) {
        // Intel 8253/8254: 16-bit down-counter with LSB-only zero-extends MSB to 0, so 0 -> 65536 (MAME pit8253.cpp).
        div = (val == 0) ? 65536u : uint32_t(val);
    } else if (rw == 2) {
        div = (val == 0) ? 65536u : (uint32_t(val) << 8);
    } else {
        if (!c.expectMsb) {
            c.lsbTemp = val;
            c.expectMsb = true;
            return;
        }
        const uint16_t raw16 = uint16_t((uint16_t(val) << 8) | c.lsbTemp);
        div = (raw16 == 0) ? 65536u : uint32_t(raw16);
        c.expectMsb = false;
    }
    if (div >= 2) c.latch = div;
}

uint8_t JX8PAnalog::read8253(int chip, uint8_t reg) const {
    if (chip < 0 || chip >= 4) return 0xFF;
    const uint8_t r = reg & 0x03;
    if (r >= 3) return 0xFF;
    return uint8_t(pit_[chip][r].latch & 0xFF);
}

void JX8PAnalog::writeDac12(uint8_t addrLow, uint8_t dataHigh) {
    lastDac12_ = uint16_t(((uint16_t(dataHigh) << 8) | addrLow) >> 4) & 0x0FFFu;
    if (shSample_) sh_[muxSel_] = lastDac12_;
}

void JX8PAnalog::writeMuxSelect(uint8_t p1) {
    muxSel_ = p1;
    if (shSample_) sh_[muxSel_] = lastDac12_;
}

void JX8PAnalog::writeShStrobe(bool sampleEnable) {
    shSample_ = sampleEnable;
    if (shSample_) sh_[muxSel_] = lastDac12_;
}

uint32_t JX8PAnalog::getPitDivider(int voice, int dco) const {
    if (voice < 0 || voice >= 6) return 3805;
    const int chip = (dco == 0 ? 0 : 2) + (voice >= 3 ? 1 : 0);
    const int ch   = voice % 3;
    return pit_[chip][ch].latch;
}

static double portAOctaveDivisor(uint8_t nibble) {
    switch (nibble & 0x0E) {
        case 0x00: return 8.0; // 16'
        case 0x08: return 4.0; // 8'
        case 0x0C: return 2.0; // 4'
        case 0x0E: return 1.0; // 2'
        default:   return 4.0;
    }
}

float JX8PAnalog::getVoiceFreqHz(int voice, int dco) const {
    const uint32_t div = getPitDivider(voice, dco);
    if (div < 2) return 0.0f;
    double clk = kDcoMasterClockHz * (masterTuneHz_ / 440.0);
    const uint8_t rangeNib = (dco == 0) ? (i8155PortA_ & 0x0F) : ((i8155PortA_ >> 4) & 0x0F);
    clk /= portAOctaveDivisor(rangeNib);
    if (dco == 1) {
        const int tDiv = int(i8155TimerLo_) | (int(i8155TimerHi_ & 0x3F) << 8);
        if (tDiv >= 32 && tDiv <= 512) {
            // IC32a drops 1 IC33 prescaler pulse per 8155 timer count (Service Manual p. 28)
            clk *= (1.0 - 1.0 / double(tDiv));
        }
    }
    return float(clk / double(div));
}

JX8PAnalog::Wave JX8PAnalog::getDcoWave(int dco) const {
    const uint8_t bits = (dco == 0) ? (i8155PortC_ & 0x07) : ((i8155PortC_ >> 3) & 0x07);
    if (bits == 0) return Wave::Noise;
    if (bits == 6) return Wave::Square;
    const int base = (dco == 0) ? 0xC0 : 0xC8;
    for (int v = 0; v < 6; ++v) {
        if (sh_[base + v] != 0x800) return Wave::Saw;
    }
    return Wave::Pulse;
}

JX8PAnalog::XMod JX8PAnalog::getXModMode() const {
    switch (i8155PortB_ & 0x03) {
        case 0x03: return XMod::Sync1;
        case 0x01: return XMod::Sync2;
        case 0x00: return XMod::CrossMod;
        default:   return XMod::Off;
    }
}

int JX8PAnalog::getHpfStep() const {
    return (i8155PortB_ >> 4) & 0x03;
}

JX8PAnalog::ChorusMode JX8PAnalog::getChorusMode() const {
    const uint8_t c = i8155PortB_ & 0xC0;
    if (c == 0x00) return ChorusMode::Chorus1;
    if (c == 0x80) return ChorusMode::Chorus2;
    return ChorusMode::Off;
}

JX8PAnalog::VoiceTelemetry JX8PAnalog::getVoiceTelemetry(int voice) const {
    VoiceTelemetry t;
    if (voice < 0 || voice >= 6) return t;
    t.freq1Hz = getVoiceFreqHz(voice, 0);
    t.freq2Hz = getVoiceFreqHz(voice, 1);
    t.mix2Cv  = float(sh_[0xD0 + voice]) / 4095.0f;
    t.vcfCv   = float(sh_[0xD8 + voice]) / 4095.0f;
    t.vcaCv   = float(sh_[0xE0 + voice]) / 4095.0f;
    t.active  = t.vcaCv > 0.008f;
    return t;
}

void JX8PAnalog::copyScopeSamples(float* dst, int count) const {
    if (!dst || count <= 0) return;
    const int n = std::min(count, kScopeSize);
    const int start = (scopeWritePos_ - n + kScopeSize) % kScopeSize;
    for (int i = 0; i < n; ++i) {
        dst[i] = scopeBuf_[(start + i) % kScopeSize];
    }
}

float JX8PAnalog::polyBlep(double t, double dt) {
    if (dt <= 0.0) return 0.0f;
    if (t < dt) {
        const double x = t / dt;
        return float(x + x - x * x - 1.0);
    }
    if (t > 1.0 - dt) {
        const double x = (t - 1.0) / dt;
        return float(x * x + x + x + 1.0);
    }
    return 0.0f;
}

float JX8PAnalog::renderOscRaw(double phase, Wave wf) noexcept {
    switch (wf) {
        case Wave::Saw:    return float(2.0 * phase - 1.0);
        case Wave::Square: return (phase < 0.5) ? 0.92f : -0.92f;
        case Wave::Pulse:  return ((phase < 0.20 ? 1.0f : -1.0f) + 0.60f) * 0.85f;
        case Wave::Noise:  return 0.0f;
    }
    return 0.0f;
}

float JX8PAnalog::renderOsc(double phase, double dt, Wave wf, uint32_t& lfsr,
                            bool skipZeroPostBlep, double maxLookaheadDt) {
    auto edgeBlep = [&](double edge) noexcept -> float {
        if (dt <= 1e-12) return 0.0f;
        double t = phase - edge;
        if (t < 0.0) t += 1.0;
        if (t < dt) {
            if (skipZeroPostBlep && edge == 0.0) return 0.0f;
            const double x = t / dt;
            return float(x + x - x * x - 1.0);
        }
        if (t > 1.0 - dt) {
            const double ahead = (1.0 - t) / dt;
            if (ahead > maxLookaheadDt) return 0.0f;
            const double x = -ahead;
            return float(x * x + x + x + 1.0);
        }
        return 0.0f;
    };
    switch (wf) {
        case Wave::Saw:
            return float(2.0 * phase - 1.0) - edgeBlep(0.0);
        case Wave::Square: {
            float s = (phase < 0.5) ? 1.0f : -1.0f;
            s += edgeBlep(0.0) - edgeBlep(0.5);
            return s * 0.92f;
        }
        case Wave::Pulse: {
            constexpr double kPw = 0.20;
            float s = (phase < kPw) ? 1.0f : -1.0f;
            s += edgeBlep(0.0) - edgeBlep(kPw);
            return (s + float(1.0 - 2.0 * kPw)) * 0.85f;
        }
        case Wave::Noise: {
            // Xorshift32 produces uncorrelated white noise at every sample rate.
            lfsr ^= lfsr << 13;
            lfsr ^= lfsr >> 17;
            lfsr ^= lfsr << 5;
            return (float(int32_t(lfsr)) * (1.0f / 2147483648.0f)) * 0.85f * noiseSrScale_;
        }
    }
    return 0.0f;
}

float JX8PAnalog::stepBbdLpf4(BbdLpf4& st, float x) const noexcept {
    const float v3_1 = x - st.s2;
    const float v1_1 = bbdLpf_.a1_1 * st.s1 + bbdLpf_.a2_1 * v3_1;
    const float v2_1 = st.s2 + bbdLpf_.a2_1 * st.s1 + bbdLpf_.a3_1 * v3_1;
    st.s1 = flushDenormal(2.0f * v1_1 - st.s1);
    st.s2 = flushDenormal(2.0f * v2_1 - st.s2);

    const float v3_2 = v2_1 - st.s4;
    const float v1_2 = bbdLpf_.a1_2 * st.s3 + bbdLpf_.a2_2 * v3_2;
    const float v2_2 = st.s4 + bbdLpf_.a2_2 * st.s3 + bbdLpf_.a3_2 * v3_2;
    st.s3 = flushDenormal(2.0f * v1_2 - st.s3);
    st.s4 = flushDenormal(2.0f * v2_2 - st.s4);
    return v2_2;
}

float JX8PAnalog::renderVoiceSum() {
    const double invSr = 1.0 / sampleRate_;
    const float shAlpha = shAlpha_;

    const float mix1Target   = float(sh_[0xD6]) / 4095.0f;
    const float resTarget    = float(sh_[0xD7]) / 4095.0f;
    const float vcaLvlTarget = float(4095 - sh_[0xE7]) / 4095.0f;

    mix1Sm_   += (mix1Target   - mix1Sm_)   * shAlpha;
    resSm_    += (resTarget    - resSm_)    * shAlpha;
    vcaLvlSm_ += (vcaLvlTarget - vcaLvlSm_) * shAlpha;

    const Wave wf1 = getDcoWave(0);
    const Wave wf2 = getDcoWave(1);
    const XMod xmod = getXModMode();

    const float kRes = resSm_ * resSm_ * 3.92f;
    const float bassComp = 1.0f + 0.30f * (kRes * 0.25f);

    const double tunedClk = kDcoMasterClockHz * (masterTuneHz_ / 440.0);
    const double dco1Clk = tunedClk / portAOctaveDivisor(i8155PortA_ & 0x0F);
    double dco2Clk = tunedClk / portAOctaveDivisor((i8155PortA_ >> 4) & 0x0F);
    const int tDiv = int(i8155TimerLo_) | (int(i8155TimerHi_ & 0x3F) << 8);
    if (tDiv >= 32 && tDiv <= 512) {
        // IC32a drops 1 IC33 prescaler pulse per 8155 timer count (Service Manual p. 28)
        dco2Clk *= (1.0 - 1.0 / double(tDiv));
    }

    float voiceSum = 0.0f;

    for (int v = 0; v < 6; ++v) {
        auto& vs = voices_[v];

        constexpr float kInv4095 = 1.0f / 4095.0f;
        const float mix2T = float(sh_[0xD0 + v]) * kInv4095;
        const float vcfT  = float(sh_[0xD8 + v]) * kInv4095;
        const float rawVca = float(sh_[0xE0 + v]) * kInv4095;
        // Sub-2% IR3R05 OTA turn-off toe + S&H RC release smooths 8031 8-bit steps and gate-off drops.
        constexpr float kVcaToe = 0.02f;
        float vcaT = rawVca;
        if (rawVca < kVcaToe) {
            const float u = rawVca * (1.0f / kVcaToe);
            vcaT = rawVca * u * (2.0f - u);
        }
        const float vcaAlpha = (vcaT >= vs.vcaSm) ? shAlpha : vcaRelAlpha_;

        vs.mix2Sm += (mix2T - vs.mix2Sm) * shAlpha;
        vs.vcfSm  += (vcfT  - vs.vcfSm)  * shAlpha;
        vs.vcaSm   = flushDenormal(vs.vcaSm + (vcaT - vs.vcaSm) * vcaAlpha);
        if (vcaT == 0.0f && vs.vcaSm < 1.0e-7f) vs.vcaSm = 0.0f;

        const uint32_t div1 = getPitDivider(v, 0);
        const uint32_t div2 = getPitDivider(v, 1);
        double f1 = (div1 >= 2) ? (dco1Clk / double(div1)) : 0.0;
        double f2 = (div2 >= 2) ? (dco2Clk / double(div2)) : 0.0;
        f1 = std::min(f1, sampleRate_ * 0.45);
        f2 = std::min(f2, sampleRate_ * 0.45);

        const double dt1 = f1 * invSr;
        const double dt2 = f2 * invSr;

        vs.phase1 += dt1;
        bool dco1Wrapped = false;
        double wrapFrac = 0.0;
        if (vs.phase1 >= 1.0) {
            vs.phase1 -= 1.0;
            dco1Wrapped = true;
            wrapFrac = (dt1 > 1e-9) ? (vs.phase1 / dt1) : 0.0;
        }

        const bool syncOn = (xmod == XMod::Sync1 || xmod == XMod::Sync2);
        const bool synced = syncOn && dco1Wrapped;
        const double prevPhase2 = vs.phase2;
        if (synced) {
            vs.phase2 = wrapFrac * dt2;
            if (vs.phase2 >= 1.0) vs.phase2 -= std::floor(vs.phase2);
        } else {
            vs.phase2 += dt2;
            if (vs.phase2 >= 1.0) vs.phase2 -= 1.0;
        }

        const float osc1 = renderOsc(vs.phase1, dt1, wf1, vs.lfsr);
        float syncCorr = 0.0f;
        double maxLook2 = 1.0;
        if (syncOn && wf2 != Wave::Noise) {
            if (synced) {
                const double dBefore = 1.0 - wrapFrac;
                const double prePhRaw = prevPhase2 + dBefore * dt2;
                double prePh = prePhRaw;
                if (wf2 == Wave::Square || wf2 == Wave::Pulse) {
                    const double pw = (wf2 == Wave::Square) ? 0.5 : 0.20;
                    const float fallJump = (wf2 == Wave::Square) ? -1.84f : -1.70f;
                    if (dt2 > 1e-12 && prevPhase2 < pw && prePhRaw >= pw) {
                        const double tFall = (pw - prevPhase2) / dt2;
                        syncCorr -= 0.5f * fallJump * float(tFall * tFall);
                    }
                    if (dt2 > 1e-12 && prePhRaw >= 1.0 + pw) {
                        const double tFall2 = (1.0 + pw - prevPhase2) / dt2;
                        syncCorr -= 0.5f * fallJump * float(tFall2 * tFall2);
                    }
                }
                if (prePh >= 1.0) {
                    if (dt2 > 1e-12 && prevPhase2 < 1.0) {
                        const double tWrap = (1.0 - prevPhase2) / dt2;
                        const float natJump = (wf2 == Wave::Saw) ? -2.0f : (wf2 == Wave::Square ? 1.84f : 1.70f);
                        syncCorr -= 0.5f * natJump * float(tWrap * tWrap);
                    }
                    prePh -= std::floor(prePh);
                }
                const float jump = renderOscRaw(0.0, wf2) - renderOscRaw(prePh, wf2);
                syncCorr -= 0.5f * jump * float(dBefore * dBefore);
            }
            if (dt1 > 1e-9 && vs.phase1 + dt1 >= 1.0) {
                const double dNext = std::clamp((1.0 - vs.phase1) / dt1, 0.0, 1.0);
                const double wNext = 1.0 - dNext;
                maxLook2 = dNext;
                double preNext = vs.phase2 + dNext * dt2;
                if (preNext >= 1.0) preNext -= std::floor(preNext);
                const float jumpNext = renderOscRaw(0.0, wf2) - renderOscRaw(preNext, wf2);
                syncCorr += 0.5f * jumpNext * float(wNext * wNext);
            }
        }
        float osc2 = renderOsc(vs.phase2, dt2, wf2, vs.lfsr2, synced && wf2 != Wave::Noise, maxLook2) + syncCorr;

        // Verified Manual p. 15 & Service Manual p. 28: SYNC 2 engages SYNC + METAL (XMOD) together
        // Unipolar positive-half AM preserves the DCO-2 carrier alongside AM sidebands.
        if (xmod == XMod::Sync2 || xmod == XMod::CrossMod) {
            const float mod = std::clamp(osc1, 0.0f, 1.0f);
            osc2 = fastTanhF(osc2 * mod);
        }

        const float mixed = (osc1 * mix1Sm_ + osc2 * vs.mix2Sm) * 0.46f;

        // IR3R05 24 dB/oct 4-pole ZDF OTA low-pass filter, oversampled to 176.4-192 kHz with both tanh stages.
        const int os = vcfOs_;
        const double fos = sampleRate_ * double(os);
        if (vs.vcfSm != vs.cachedVcfSm) {
            vs.cachedVcfSm = vs.vcfSm;
            // 320 codes per octave: the firmware adds 320 per octave at VCF KEY 83 (= 100%, owner's manual p. 17).
            // The Service Manual p. 10 test tone calibrates FREQ 54 (2240) to A4.
            double fc = 440.0 * fastExp2((4095.0 * double(vs.vcfSm) - 2240.0) / 320.0) * double(vs.cutoffTrim);
            fc = std::clamp(fc, 16.0, fos * 0.44);
            const float g = float(fastTan(kPi * fc / fos));
            vs.cachedG = g / (1.0f + g);
        }
        const float G = vs.cachedG;
        const float G2 = G * G;
        const float G3 = G2 * G;
        const float G4 = G2 * G2;
        const float driveIn = mixed * bassComp;

        static constexpr float kHbA0[4] = { 0.0472898531f, 0.3385179585f, 0.6552730688f, 0.8745126132f };
        static constexpr float kHbA1[4] = { 0.1727806110f, 0.5069776792f, 0.7764899192f, 0.9589457184f };
        auto hbAp4 = [](float x, float* t, const float* a) noexcept -> float {
            const float y0 = a[0] * (x - t[1]) + t[0];
            const float y1 = a[1] * (y0 - t[2]) + t[1];
            const float y2 = a[2] * (y1 - t[3]) + t[2];
            const float y3 = a[3] * (y2 - t[4]) + t[3];
            t[0] = x; t[1] = y0; t[2] = y1; t[3] = y2; t[4] = y3;
            return y3;
        };
        auto hbDown = [&](VoiceState::HalfBand& h, float a, float b) noexcept -> float {
            const float y = 0.5f * (hbAp4(a, h.d0, kHbA0) + hbAp4(h.dp, h.d1, kHbA1));
            h.dp = b;
            return y;
        };
        auto stepVcf = [&](float in) noexcept -> float {
            float u;
            if (kRes <= 1.0e-4f) {
                u = fastTanhF(in);
            } else {
                const float S = (1.0f - G) * (G3 * vs.s1 + G2 * vs.s2 + G * vs.s3 + vs.s4);
                float y4Est = (G4 * in + S) / (1.0f + kRes * G4);
                bool converged = false;
                float th = 0.0f;
                for (int it = 0; it < 2; ++it) {
                    th = fastTanhF(in - kRes * y4Est);
                    const float err = y4Est - G4 * th - S;
                    if (std::abs(err) < 1.0e-6f) { converged = true; break; }
                    const float dth = 1.0f - th * th;
                    y4Est -= err / (1.0f + kRes * G4 * dth);
                }
                u = converged ? th : fastTanhF(in - kRes * y4Est);
            }
            const float v1 = (u - vs.s1) * G;
            const float y1 = v1 + vs.s1;
            vs.s1 = y1 + v1;
            const float v2 = (y1 - vs.s2) * G;
            const float y2 = v2 + vs.s2;
            vs.s2 = y2 + v2;
            const float v3 = (y2 - vs.s3) * G;
            const float y3 = v3 + vs.s3;
            vs.s3 = y3 + v3;
            const float v4 = (y3 - vs.s4) * G;
            const float y4 = v4 + vs.s4;
            vs.s4 = y4 + v4;
            return fastTanhF(y4 * 1.15f);
        };

        float yOut = 0.0f;
        if (os == 1) {
            yOut = stepVcf(driveIn);
        } else if (os == 2) {
            const float u0 = hbAp4(driveIn, vs.hb1.u0, kHbA0);
            const float u1 = hbAp4(driveIn, vs.hb1.u1, kHbA1);
            yOut = hbDown(vs.hb1, stepVcf(u0), stepVcf(u1));
        } else {
            const float m0 = hbAp4(driveIn, vs.hb1.u0, kHbA0);
            const float m1 = hbAp4(driveIn, vs.hb1.u1, kHbA1);
            const float x0 = hbAp4(m0, vs.hb2.u0, kHbA0);
            const float x1 = hbAp4(m0, vs.hb2.u1, kHbA1);
            const float x2 = hbAp4(m1, vs.hb2.u0, kHbA0);
            const float x3 = hbAp4(m1, vs.hb2.u1, kHbA1);
            const float d0 = hbDown(vs.hb2, stepVcf(x0), stepVcf(x1));
            const float d1 = hbDown(vs.hb2, stepVcf(x2), stepVcf(x3));
            yOut = hbDown(vs.hb1, d0, d1);
        }
        if (os >= 2) {
            for (int i = 0; i < 5; ++i) {
                vs.hb1.u0[i] = flushDenormal(vs.hb1.u0[i]);
                vs.hb1.u1[i] = flushDenormal(vs.hb1.u1[i]);
                vs.hb1.d0[i] = flushDenormal(vs.hb1.d0[i]);
                vs.hb1.d1[i] = flushDenormal(vs.hb1.d1[i]);
            }
            vs.hb1.dp = flushDenormal(vs.hb1.dp);
        }
        if (os == 4) {
            for (int i = 0; i < 5; ++i) {
                vs.hb2.u0[i] = flushDenormal(vs.hb2.u0[i]);
                vs.hb2.u1[i] = flushDenormal(vs.hb2.u1[i]);
                vs.hb2.d0[i] = flushDenormal(vs.hb2.d0[i]);
                vs.hb2.d1[i] = flushDenormal(vs.hb2.d1[i]);
            }
            vs.hb2.dp = flushDenormal(vs.hb2.dp);
        }

        vs.s1 = flushDenormal(vs.s1);
        vs.s2 = flushDenormal(vs.s2);
        vs.s3 = flushDenormal(vs.s3);
        vs.s4 = flushDenormal(vs.s4);
        const float vcaGain = vs.vcaSm * vcaLvlSm_ * vs.gainTrim;
        voiceSum += yOut * vcaGain;
    }

    return voiceSum;
}

void JX8PAnalog::renderPostMix(float voiceSum, float& outL, float& outR) {
    const double invSr = 1.0 / sampleRate_;
    const float masterTarget = float(sh_[0xE6]) / 4095.0f;
    masterSm_ += (masterTarget - masterSm_) * shAlpha_;

    const int hpfStep = getHpfStep();
    const float hpfAlpha = hpfAlpha_[hpfStep & 3];

    // Service Manual p. 28: the HPF filters the IC64 voice mix, after the VCAs
    if (hpfStep == 0) {
        hpfPrevIn_ = 0.0f;
        hpfPrevOut_ = 0.0f;
        // Y0 shelf: T0(s) = R87/R79 + (R87/R86) * h1(s) * (1 + (R80/R81) / (1 + s*t3))
        const float h1 = shelfB0_ * voiceSum + shelfZ_;
        shelfZ_ = flushDenormal(shelfB1_ * voiceSum - shelfA1_ * h1);
        const float lp = shelfLpB_ * h1 + shelfLpZ_;
        shelfLpZ_ = flushDenormal(shelfLpB_ * h1 - shelfLpA1_ * lp);
        voiceSum += 0.47f * (h1 + (100.0f / 47.0f) * lp);
    }
    if (hpfStep > 0) {
        shelfZ_ = 0.0f;
        shelfLpZ_ = 0.0f;
        // Input gain (1 + alpha) / 2 gives the unity passband of R87/R83 and R87/R85
        const float hp = hpfAlpha * hpfPrevOut_ + 0.5f * (1.0f + hpfAlpha) * (voiceSum - hpfPrevIn_);
        hpfPrevIn_  = voiceSum;
        hpfPrevOut_ = flushDenormal(hp);
        voiceSum = hp;
    }
    // Normalize by T0(inf) = 1 + 0.47 * (47 / 57) so HPF 0 treble stays at unity and presets do not clip.
    constexpr float kHpf0TrebleTrim = float(57.0 / 79.09);
    voiceSum *= kHpf0TrebleTrim;

    const float dryMono = voiceSum * (masterSm_ * 0.72f);

    // MN3009 (256-stage BBD) + MN3101 (clock driver) Stereo Analog Chorus
    const ChorusMode cm = getChorusMode();
    const float targetWet = (cm == ChorusMode::Off) ? 0.0f : (cm == ChorusMode::Chorus1 ? 0.52f : 0.60f);
    chorusWetSm_ += (targetWet - chorusWetSm_) * chorusWetAlpha_;

    // Dedicated chorus-only input limiter (no compander on JX-8P) + pre-BBD anti-aliasing LPF
    const float chorusIn = fastTanhF(dryMono);
    chorusBuf_[chorusWritePos_] = stepBbdLpf4(chorusPreLpf_, chorusIn);

    // Anti-phase triangle LFO (IC26/IC65). The R58/R57 Schmitt trigger and the R60/R61/C62 integrator
    // give 1.14 Hz. Chorus I turns Q11 on, which shorts R63 and slows the LFO to 0.72 Hz.
    const double lfoHz = (cm == ChorusMode::Chorus2) ? 1.14 : 0.72;
    chorusLfoPhase_ += lfoHz * invSr;
    if (chorusLfoPhase_ >= 1.0) chorusLfoPhase_ -= 1.0;

    float wetOutL = 0.0f;
    float wetOutR = 0.0f;
    if (cm != ChorusMode::Off || chorusWetSm_ > 1.0e-6f) {
        const double tri = (chorusLfoPhase_ < 0.5) ? (chorusLfoPhase_ * 4.0 - 1.0) : (3.0 - chorusLfoPhase_ * 4.0);
        const double depthMs  = (cm == ChorusMode::Chorus2) ? 2.45 : 1.75;
        const double centerMs = (cm == ChorusMode::Chorus2) ? 3.85 : 3.25;
        constexpr int kChorusMask = kChorusBufSize - 1;
        auto readDelay = [&](double delayMs) -> float {
            const double delaySamps = std::clamp(delayMs * 0.001 * sampleRate_, 2.0, double(kChorusBufSize - 4));
            double readPos = double(chorusWritePos_) - delaySamps;
            while (readPos < 0.0) readPos += double(kChorusBufSize);
            const int ip = int(readPos);
            const float t = float(readPos - double(ip));
            const float y0 = chorusBuf_[(ip - 1) & kChorusMask];
            const float y1 = chorusBuf_[ip & kChorusMask];
            const float y2 = chorusBuf_[(ip + 1) & kChorusMask];
            const float y3 = chorusBuf_[(ip + 2) & kChorusMask];
            const float c1 = 0.5f * (y2 - y0);
            const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
            const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            return ((c3 * t + c2) * t + c1) * t + y1;
        };
        wetOutL = stepBbdLpf4(chorusPostLpfL_, readDelay(centerMs + depthMs * tri));
        wetOutR = stepBbdLpf4(chorusPostLpfR_, readDelay(centerMs - depthMs * tri));
    } else {
        chorusPostLpfL_.reset();
        chorusPostLpfR_.reset();
    }

    chorusWritePos_ = (chorusWritePos_ + 1) & (kChorusBufSize - 1);

    const float dryGain = 1.0f - chorusWetSm_ * 0.25f;
    const float l = dryMono * dryGain + wetOutL * chorusWetSm_;
    const float r = dryMono * dryGain + wetOutR * chorusWetSm_;

    const float yL = l - dcInL_ + dcR_ * dcOutL_;
    dcInL_ = l; dcOutL_ = flushDenormal(yL);
    const float yR = r - dcInR_ + dcR_ * dcOutR_;
    dcInR_ = r; dcOutR_ = flushDenormal(yR);

    outL = std::clamp(yL, -1.0f, 1.0f);
    outR = std::clamp(yR, -1.0f, 1.0f);

    scopeBuf_[scopeWritePos_] = 0.5f * (outL + outR);
    scopeWritePos_ = (scopeWritePos_ + 1) & (kScopeSize - 1);
}

void JX8PAnalog::renderSample(float& outL, float& outR) {
    renderPostMix(renderVoiceSum(), outL, outR);
}

bool JX8PAnalog::hasActiveOutput() const noexcept {
    for (int v = 0; v < 6; ++v) {
        if (sh_[0xE0 + v] > 0 || voices_[v].vcaSm > 0.0f) return true;
    }
    return false;
}

void JX8PAnalog::syncGlobalsFrom(const JX8PAnalog& src) noexcept {
    mix1Sm_   = src.mix1Sm_;
    resSm_    = src.resSm_;
    vcaLvlSm_ = src.vcaLvlSm_;
}

void JX8PAnalog::snapGlobalSmoothing() noexcept {
    mix1Sm_   = float(sh_[0xD6]) / 4095.0f;
    resSm_    = float(sh_[0xD7]) / 4095.0f;
    vcaLvlSm_ = float(4095 - sh_[0xE7]) / 4095.0f;
}

void JX8PAnalog::seedBankVariance(int bankIndex) noexcept {
    if (bankIndex <= 0) return;
    const uint32_t salt = uint32_t(bankIndex) * 0x9E3779B1u;
    for (int v = 0; v < 6; ++v) {
        voices_[v].lfsr  ^= salt ^ uint32_t((v + 1) * 0x45D9F3Bu);
        voices_[v].lfsr2 ^= (salt << 3) ^ uint32_t((v + 1) * 0x27D4EB2Du);
        if (voices_[v].lfsr == 0u) voices_[v].lfsr = 0x13579BDFu;
        if (voices_[v].lfsr2 == 0u) voices_[v].lfsr2 = 0x9E3779B9u;
        voices_[v].phase1 = std::fmod(voices_[v].phase1 + double(bankIndex) * 0.137, 1.0);
        voices_[v].phase2 = std::fmod(voices_[v].phase2 + double(bankIndex) * 0.293, 1.0);
    }
}

} // namespace jx8p
