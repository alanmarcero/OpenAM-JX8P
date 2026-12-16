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

void JX8PAnalog::updateCoefficients() noexcept {
    const double sr = std::clamp(sampleRate_, 8000.0, 384000.0);
    const double invSr = 1.0 / sr;
    shAlpha_ = float(1.0 - std::exp(-1.0 / (0.0008 * sr)));
    chorusWetAlpha_ = float(1.0 - std::exp(-1.0 / (0.015 * sr)));
    bbdAlpha_ = float(1.0 - std::exp(-2.0 * kPi * 10500.0 * invSr));
    dcR_ = float(1.0 - (2.0 * kPi * 10.0 * invSr));

    // Verified May 1985 Service Manual p. 28 IC50/IC58 RC HPF: 47 kOhm with 0.047 / 0.015 / 0.0047 uF
    static constexpr double kHpfHz[4] = { 0.0, 72.1, 225.8, 720.5 };
    hpfAlpha_[0] = 0.0f;
    for (int s = 1; s < 4; ++s) {
        const double rc = 1.0 / (2.0 * kPi * kHpfHz[s]);
        hpfAlpha_[s] = float(rc / (rc + invSr));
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
        voices_[v].phase1 = double(v) * 0.167;
        voices_[v].phase2 = double(v) * 0.231;
        voices_[v].cutoffTrim = kCutoffSpread[v];
        voices_[v].gainTrim   = kGainSpread[v];
    }

    std::memset(chorusBuf_, 0, sizeof(chorusBuf_));
    chorusWritePos_ = 0;
    chorusLfoPhase_ = 0.0;
    chorusWetSm_    = 0.0f;
    chorusLpL_ = chorusLpR_ = 0.0f;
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
        if (ch < 3) {
            pit_[chip][ch].mode = val;
            pit_[chip][ch].expectMsb = false;
        }
        return;
    }
    auto& c = pit_[chip][r];
    if (!c.expectMsb) {
        c.lsbTemp = val;
        c.expectMsb = true;
        return;
    }
    const uint16_t div = uint16_t((uint16_t(val) << 8) | c.lsbTemp);
    if (div >= 2) c.latch = div;
    c.expectMsb = false;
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

uint16_t JX8PAnalog::getPitDivider(int voice, int dco) const {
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
    const uint16_t div = getPitDivider(voice, dco);
    if (div < 2) return 0.0f;
    double clk = kDcoMasterClockHz;
    const uint8_t rangeNib = (dco == 0) ? (i8155PortA_ & 0x0F) : ((i8155PortA_ >> 4) & 0x0F);
    clk /= portAOctaveDivisor(rangeNib);
    if (dco == 1) {
        const int tDiv = int(i8155TimerLo_) | (int(i8155TimerHi_ & 0x3F) << 8);
        if (tDiv >= 32 && tDiv <= 512) {
            const double detuneFrac = 1.25 * (1.0 / 102.0 - 1.0 / double(tDiv));
            clk *= (1.0 + detuneFrac);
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

float JX8PAnalog::renderOsc(double phase, double dt, Wave wf, uint32_t& lfsr) {
    switch (wf) {
        case Wave::Saw:
            return float(2.0 * phase - 1.0) - polyBlep(phase, dt);
        case Wave::Square: {
            float s = (phase < 0.5) ? 1.0f : -1.0f;
            s += polyBlep(phase, dt);
            double p2 = phase + 0.5;
            if (p2 >= 1.0) p2 -= 1.0;
            s -= polyBlep(p2, dt);
            return s * 0.92f;
        }
        case Wave::Pulse: {
            constexpr double kPw = 0.20;
            float s = (phase < kPw) ? 1.0f : -1.0f;
            s += polyBlep(phase, dt);
            double p2 = phase + (1.0 - kPw);
            if (p2 >= 1.0) p2 -= 1.0;
            s -= polyBlep(p2, dt);
            return (s + float(1.0 - 2.0 * kPw)) * 0.85f;
        }
        case Wave::Noise: {
            const uint32_t bit = lfsr & 1u;
            lfsr >>= 1;
            if (bit != 0u) lfsr ^= 0xB4BCD35Cu;
            return (float(int32_t(lfsr)) * (1.0f / 2147483648.0f)) * 0.85f;
        }
    }
    return 0.0f;
}

void JX8PAnalog::renderSample(float& outL, float& outR) {
    const double invSr = 1.0 / sampleRate_;
    const float shAlpha = shAlpha_;

    const float mix1Target   = float(sh_[0xD6]) / 4095.0f;
    const float resTarget    = float(sh_[0xD7]) / 4095.0f;
    const float masterTarget = float(sh_[0xE6]) / 4095.0f;
    const float vcaLvlTarget = float(4095 - sh_[0xE7]) / 4095.0f;

    mix1Sm_   += (mix1Target   - mix1Sm_)   * shAlpha;
    resSm_    += (resTarget    - resSm_)    * shAlpha;
    masterSm_ += (masterTarget - masterSm_) * shAlpha;
    vcaLvlSm_ += (vcaLvlTarget - vcaLvlSm_) * shAlpha;

    const Wave wf1 = getDcoWave(0);
    const Wave wf2 = getDcoWave(1);
    const XMod xmod = getXModMode();
    const int  hpfStep = getHpfStep();
    const float hpfAlpha = hpfAlpha_[hpfStep & 3];

    const float kRes = resSm_ * resSm_ * 3.92f;
    const float bassComp = 1.0f + 0.30f * (kRes * 0.25f);

    const double dco1Clk = kDcoMasterClockHz / portAOctaveDivisor(i8155PortA_ & 0x0F);
    double dco2Clk = kDcoMasterClockHz / portAOctaveDivisor((i8155PortA_ >> 4) & 0x0F);
    const int tDiv = int(i8155TimerLo_) | (int(i8155TimerHi_ & 0x3F) << 8);
    if (tDiv >= 32 && tDiv <= 512) {
        dco2Clk *= (1.0 + 1.25 * (1.0 / 102.0 - 1.0 / double(tDiv)));
    }

    float voiceSum = 0.0f;

    for (int v = 0; v < 6; ++v) {
        auto& vs = voices_[v];

        const float mix2T = float(sh_[0xD0 + v]) / 4095.0f;
        const float vcfT  = float(sh_[0xD8 + v]) / 4095.0f;
        const float vcaT  = float(sh_[0xE0 + v]) / 4095.0f;

        vs.mix2Sm += (mix2T - vs.mix2Sm) * shAlpha;
        vs.vcfSm  += (vcfT  - vs.vcfSm)  * shAlpha;
        vs.vcaSm  += (vcaT  - vs.vcaSm)  * shAlpha;

        const uint16_t div1 = getPitDivider(v, 0);
        const uint16_t div2 = getPitDivider(v, 1);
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

        vs.phase2 += dt2;
        if (vs.phase2 >= 1.0) vs.phase2 -= 1.0;

        // Hard Sync (SYNC 1 and SYNC 2): DCO-1 master resets DCO-2 slave phase
        if ((xmod == XMod::Sync1 || xmod == XMod::Sync2) && dco1Wrapped) {
            vs.phase2 = wrapFrac * dt2;
            if (vs.phase2 >= 1.0) vs.phase2 -= 1.0;
        }

        if (vs.vcaSm < 1e-5f && std::abs(vs.s4) < 1e-6f && kRes < 3.5f) {
            continue;
        }

        const float osc1 = renderOsc(vs.phase1, dt1, wf1, vs.lfsr);
        float osc2 = renderOsc(vs.phase2, dt2, wf2, vs.lfsr);

        // Verified Manual p. 15 & Service Manual p. 28: SYNC 2 engages SYNC + METAL (XMOD) together
        if (xmod == XMod::Sync2 || xmod == XMod::CrossMod) {
            const float ring = osc1 * osc2 * 1.45f;
            osc2 = std::tanh(ring + osc2 * 0.18f);
        }

        float mixed = (osc1 * mix1Sm_ + osc2 * vs.mix2Sm) * 0.46f;

        if (hpfStep == 0) {
            vs.hpfPrevIn = 0.0f;
            vs.hpfPrevOut = 0.0f;
        }
        if (hpfStep > 0) {
            const float hp = hpfAlpha * (vs.hpfPrevOut + mixed - vs.hpfPrevIn);
            vs.hpfPrevIn  = mixed;
            vs.hpfPrevOut = hp;
            mixed = hp;
        }

        // IR3R05 24 dB/oct 4-pole ZDF OTA low-pass filter
        double fc = 18.0 * std::pow(2.0, 10.0 * double(vs.vcfSm)) * double(vs.cutoffTrim);
        fc = std::clamp(fc, 16.0, sampleRate_ * 0.44);
        const float g = float(std::tan(kPi * fc * invSr));
        const float G = g / (1.0f + g);
        const float G2 = G * G;
        const float G3 = G2 * G;
        const float G4 = G2 * G2;

        const float S = G3 * vs.s1 + G2 * vs.s2 + G * vs.s3 + vs.s4;
        const float u = std::tanh((mixed * bassComp - kRes * S) / (1.0f + kRes * G4));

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

        const float vcaGain = vs.vcaSm * vcaLvlSm_ * vs.gainTrim;
        voiceSum += std::tanh(y4 * 1.15f) * vcaGain;
    }

    const float mono = std::tanh(voiceSum * (masterSm_ * 0.72f));

    // Roland MN3009 (256-stage BBD) + MN3101 (clock driver) Stereo Analog Chorus
    const ChorusMode cm = getChorusMode();
    const float targetWet = (cm == ChorusMode::Off) ? 0.0f : (cm == ChorusMode::Chorus1 ? 0.52f : 0.60f);
    chorusWetSm_ += (targetWet - chorusWetSm_) * chorusWetAlpha_;

    chorusBuf_[chorusWritePos_] = mono;

    // Anti-phase triangle LFO (IC26/IC65: Chorus I ~0.48 Hz, Chorus II ~0.88 Hz)
    const double lfoHz = (cm == ChorusMode::Chorus2) ? 0.88 : 0.48;
    chorusLfoPhase_ += lfoHz * invSr;
    if (chorusLfoPhase_ >= 1.0) chorusLfoPhase_ -= 1.0;

    const double tri = (chorusLfoPhase_ < 0.5) ? (chorusLfoPhase_ * 4.0 - 1.0) : (3.0 - chorusLfoPhase_ * 4.0);
    const double depthMs  = (cm == ChorusMode::Chorus2) ? 2.45 : 1.75;
    const double centerMs = (cm == ChorusMode::Chorus2) ? 3.85 : 3.25;

    auto readDelay = [&](double delayMs) -> float {
        const double delaySamps = std::clamp(delayMs * 0.001 * sampleRate_, 1.0, double(kChorusBufSize - 3));
        double readPos = double(chorusWritePos_) - delaySamps;
        while (readPos < 0.0) readPos += double(kChorusBufSize);
        const int i0 = int(readPos) % kChorusBufSize;
        const int i1 = (i0 + 1) % kChorusBufSize;
        const float frac = float(readPos - std::floor(readPos));
        return chorusBuf_[i0] + frac * (chorusBuf_[i1] - chorusBuf_[i0]);
    };

    const float wetL = readDelay(centerMs + depthMs * tri);
    const float wetR = readDelay(centerMs - depthMs * tri);

    chorusLpL_ += (wetL - chorusLpL_) * bbdAlpha_;
    chorusLpR_ += (wetR - chorusLpR_) * bbdAlpha_;

    chorusWritePos_ = (chorusWritePos_ + 1) % kChorusBufSize;

    const float dryGain = 1.0f - chorusWetSm_ * 0.25f;
    const float l = mono * dryGain + chorusLpL_ * chorusWetSm_;
    const float r = mono * dryGain + chorusLpR_ * chorusWetSm_;

    const float yL = l - dcInL_ + dcR_ * dcOutL_;
    dcInL_ = l; dcOutL_ = yL;
    const float yR = r - dcInR_ + dcR_ * dcOutR_;
    dcInR_ = r; dcOutR_ = yR;

    outL = std::clamp(yL, -1.0f, 1.0f);
    outR = std::clamp(yR, -1.0f, 1.0f);

    scopeBuf_[scopeWritePos_] = 0.5f * (outL + outR);
    scopeWritePos_ = (scopeWritePos_ + 1) % kScopeSize;
}

} // namespace jx8p
