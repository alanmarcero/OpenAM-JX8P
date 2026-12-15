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
    // Default DCO saw DACs to midscale, VCA level to nominal, master vol to mid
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
}

void JX8PAnalog::setSampleRate(double sr) {
    if (sr > 8000.0 && sr < 384000.0) {
        sampleRate_ = sr;
    }
}

void JX8PAnalog::write8155(uint8_t reg, uint8_t val) {
    switch (reg & 0x07) {
        case 0: i8155Cmd_ = val; break;
        case 1: i8155PortA_ = val; break;
        case 2: i8155PortB_ = val; break;
        case 3: i8155PortC_ = val; break;
        case 4: i8155TimerLo_ = val; break;
        case 5: i8155TimerHi_ = val; break;
        default: break;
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
    uint8_t r = reg & 0x03;
    if (r == 3) {
        int ch = (val >> 6) & 0x03;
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
    } else {
        uint16_t div = uint16_t((uint16_t(val) << 8) | c.lsbTemp);
        if (div >= 2) c.latch = div;
        c.expectMsb = false;
    }
}

uint8_t JX8PAnalog::read8253(int chip, uint8_t reg) const {
    if (chip < 0 || chip >= 4) return 0xFF;
    uint8_t r = reg & 0x03;
    if (r >= 3) return 0xFF;
    return uint8_t(pit_[chip][r].latch & 0xFF);
}

void JX8PAnalog::writeDac12(uint8_t addrLow, uint8_t dataHigh) {
    lastDac12_ = uint16_t(((uint16_t(dataHigh) << 8) | addrLow) >> 4) & 0x0FFFu;
    if (shSample_) {
        sh_[muxSel_] = lastDac12_;
    }
}

void JX8PAnalog::writeMuxSelect(uint8_t p1) {
    muxSel_ = p1;
    if (shSample_) {
        sh_[muxSel_] = lastDac12_;
    }
}

void JX8PAnalog::writeShStrobe(bool sampleEnable) {
    shSample_ = sampleEnable;
    if (shSample_) {
        sh_[muxSel_] = lastDac12_;
    }
}

uint16_t JX8PAnalog::getPitDivider(int voice, int dco) const {
    if (voice < 0 || voice >= 6) return 3805;
    int chip = (dco == 0 ? 0 : 2) + (voice >= 3 ? 1 : 0);
    int ch   = voice % 3;
    return pit_[chip][ch].latch;
}

static double portAOctaveDivisor(uint8_t nibble) {
    // uPD8155 Port A lookup table 0x1E21:
    // 0x0 (16') -> /8, 0x8 (8') -> /4, 0xC (4') -> /2, 0xE (2') -> /1
    switch (nibble & 0x0E) {
        case 0x00: return 8.0; // 16'
        case 0x08: return 4.0; // 8'
        case 0x0C: return 2.0; // 4'
        case 0x0E: return 1.0; // 2'
        default:   return 4.0;
    }
}

float JX8PAnalog::getVoiceFreqHz(int voice, int dco) const {
    uint16_t div = getPitDivider(voice, dco);
    if (div < 2) return 0.0f;
    double clk = kDcoMasterClockHz;
    uint8_t rangeNib = (dco == 0) ? (i8155PortA_ & 0x0F) : ((i8155PortA_ >> 4) & 0x0F);
    clk /= portAOctaveDivisor(rangeNib);
    if (dco == 1) {
        // Real JX-8P DCO2 PLL fine-tune derived from uPD8155 Timer divider (0x66 = 102 nominal)
        int tDiv = int(i8155TimerLo_) | (int(i8155TimerHi_ & 0x3F) << 8);
        if (tDiv >= 32 && tDiv <= 512) {
            double detuneFrac = 1.25 * (1.0 / 102.0 - 1.0 / double(tDiv));
            clk *= (1.0 + detuneFrac);
        }
    }
    return float(clk / double(div));
}

JX8PAnalog::Wave JX8PAnalog::getDcoWave(int dco) const {
    uint8_t bits = (dco == 0) ? (i8155PortC_ & 0x07) : ((i8155PortC_ >> 3) & 0x07);
    if (bits == 0) return Wave::Noise;
    if (bits == 6) return Wave::Square;
    // Port C == 5 selects the Saw/Pulse waveshaper:
    // CPU B outputs fixed 0x800 (saturating ramp -> narrow Pulse) when wf==PULS,
    // and frequency-compensated charging current (!= 0x800, e.g. 0x085..0x650) when wf==SAWT!
    int base = (dco == 0) ? 0xC0 : 0xC8;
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
    uint8_t c = i8155PortB_ & 0xC0;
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
    int n = std::min(count, kScopeSize);
    int start = (scopeWritePos_ - n + kScopeSize) % kScopeSize;
    for (int i = 0; i < n; ++i) {
        dst[i] = scopeBuf_[(start + i) % kScopeSize];
    }
}

float JX8PAnalog::polyBlep(double t, double dt) {
    if (dt <= 0.0) return 0.0f;
    if (t < dt) {
        double x = t / dt;
        return float(x + x - x * x - 1.0);
    }
    if (t > 1.0 - dt) {
        double x = (t - 1.0) / dt;
        return float(x * x + x + x + 1.0);
    }
    return 0.0f;
}

float JX8PAnalog::renderOsc(double phase, double dt, Wave wf, uint32_t& lfsr) {
    switch (wf) {
        case Wave::Saw: {
            float s = float(2.0 * phase - 1.0) - polyBlep(phase, dt);
            return s;
        }
        case Wave::Square: {
            float s = (phase < 0.5) ? 1.0f : -1.0f;
            s += polyBlep(phase, dt);
            double p2 = phase + 0.5;
            if (p2 >= 1.0) p2 -= 1.0;
            s -= polyBlep(p2, dt);
            return s * 0.92f;
        }
        case Wave::Pulse: {
            // Iconic Roland JX-8P crisp ~20% narrow pulse (DC-compensated)
            constexpr double kPw = 0.20;
            float s = (phase < kPw) ? 1.0f : -1.0f;
            s += polyBlep(phase, dt);
            double p2 = phase + (1.0 - kPw);
            if (p2 >= 1.0) p2 -= 1.0;
            s -= polyBlep(p2, dt);
            return (s + float(1.0 - 2.0 * kPw)) * 0.85f;
        }
        case Wave::Noise: {
            // 32-bit Galois LFSR white noise
            uint32_t bit = lfsr & 1u;
            lfsr >>= 1;
            if (bit) lfsr ^= 0xB4BCD35Cu;
            return (float(int32_t(lfsr)) * (1.0f / 2147483648.0f)) * 0.85f;
        }
    }
    return 0.0f;
}

void JX8PAnalog::renderSample(float& outL, float& outR) {
    const double invSr = 1.0 / sampleRate_;

    // S&H capacitor smoothing (~0.8 ms RC time constant matching real op-amp buffers)
    const float shAlpha = float(1.0 - std::exp(-1.0 / (0.0008 * sampleRate_)));

    const float mix1Target   = float(sh_[0xD6]) / 4095.0f;
    const float resTarget    = float(sh_[0xD7]) / 4095.0f;
    const float masterTarget = float(sh_[0xE6]) / 4095.0f;
    const float vcaLvlTarget = float(4095 - sh_[0xE7]) / 4095.0f; // active-low (0x03F6: CPL A)

    mix1Sm_   += (mix1Target   - mix1Sm_)   * shAlpha;
    resSm_    += (resTarget    - resSm_)    * shAlpha;
    masterSm_ += (masterTarget - masterSm_) * shAlpha;
    vcaLvlSm_ += (vcaLvlTarget - vcaLvlSm_) * shAlpha;

    const Wave wf1 = getDcoWave(0);
    const Wave wf2 = getDcoWave(1);
    const XMod xmod = getXModMode();
    const int  hpfStep = getHpfStep();

    // 4-step analog RC HPF cutoff frequencies (Off / 110 / 280 / 750 Hz)
    static constexpr float kHpfHz[4] = { 0.0f, 110.0f, 280.0f, 750.0f };
    float hpfAlpha = 0.0f;
    if (hpfStep > 0) {
        double rc = 1.0 / (2.0 * kPi * double(kHpfHz[hpfStep]));
        hpfAlpha = float(rc / (rc + invSr));
    }

    // Resonance feedback k in [0..3.92] (warm Roland IR3R05 musical self-oscillation at max)
    const float kRes = resSm_ * resSm_ * 3.92f;
    const float bassComp = 1.0f + 0.30f * (kRes * 0.25f);

    // Hardware 8155 Port A binary octave dividers for DCO1 & DCO2 + DCO2 PLL fine-tune
    const double dco1Clk = kDcoMasterClockHz / portAOctaveDivisor(i8155PortA_ & 0x0F);
    double dco2Clk = kDcoMasterClockHz / portAOctaveDivisor((i8155PortA_ >> 4) & 0x0F);
    {
        int tDiv = int(i8155TimerLo_) | (int(i8155TimerHi_ & 0x3F) << 8);
        if (tDiv >= 32 && tDiv <= 512) {
            dco2Clk *= (1.0 + 1.25 * (1.0 / 102.0 - 1.0 / double(tDiv)));
        }
    }

    float voiceSum = 0.0f;

    for (int v = 0; v < 6; ++v) {
        auto& vs = voices_[v];

        // Smooth per-voice S&H CVs
        const float mix2T = float(sh_[0xD0 + v]) / 4095.0f;
        const float vcfT  = float(sh_[0xD8 + v]) / 4095.0f;
        const float vcaT  = float(sh_[0xE0 + v]) / 4095.0f;

        vs.mix2Sm += (mix2T - vs.mix2Sm) * shAlpha;
        vs.vcfSm  += (vcfT  - vs.vcfSm)  * shAlpha;
        vs.vcaSm  += (vcaT  - vs.vcaSm)  * shAlpha;

        // Advance DCO1 & DCO2 phases from exact 8253 PIT dividers & 8155 Port A octave dividers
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
        if (vs.phase2 >= 1.0) {
            vs.phase2 -= 1.0;
        }

        // Hard Sync (SYNC1 / SYNC2): DCO1 master resets DCO2 slave phase with sub-sample accuracy
        if ((xmod == XMod::Sync1 || xmod == XMod::Sync2) && dco1Wrapped) {
            vs.phase2 = wrapFrac * dt2;
            if (vs.phase2 >= 1.0) vs.phase2 -= 1.0;
        }

        // Skip expensive filter math if voice is completely silent and filter settled
        if (vs.vcaSm < 1e-5f && std::abs(vs.s4) < 1e-6f && kRes < 3.5f) {
            continue;
        }

        float osc1 = renderOsc(vs.phase1, dt1, wf1, vs.lfsr);
        float osc2 = renderOsc(vs.phase2, dt2, wf2, vs.lfsr);

        if (xmod == XMod::Sync2) {
            // SYNC2 emphasizes odd-harmonic sync bite via soft polarity gating from DCO1
            osc2 = (vs.phase1 < 0.5) ? osc2 : -osc2 * 0.65f;
        } else if (xmod == XMod::CrossMod) {
            // Authentic Roland JX-8P analog Cross-Modulation (metallic ring/AM cross-mod on DCO2)
            float ring = osc1 * osc2 * 1.45f;
            osc2 = std::tanh(ring + osc2 * 0.18f);
        }

        // Analog DCO Mixer (DCO1 global mix CV + DCO2 per-voice modulated mix CV)
        float mixed = (osc1 * mix1Sm_ + osc2 * vs.mix2Sm) * 0.46f;

        // 4-step RC High-Pass Filter before IR3R05
        if (hpfStep > 0) {
            float hp = hpfAlpha * (vs.hpfPrevOut + mixed - vs.hpfPrevIn);
            vs.hpfPrevIn  = mixed;
            vs.hpfPrevOut = hp;
            mixed = hp;
        }

        // IR3R05 24 dB/oct Analog Low-Pass Filter (4-pole ZDF OTA ladder)
        // Exponential 1V/oct mapping: 0.0 -> ~18 Hz, 1.0 -> ~18.4 kHz
        double fc = 18.0 * std::pow(2.0, 10.0 * double(vs.vcfSm)) * double(vs.cutoffTrim);
        fc = std::clamp(fc, 16.0, sampleRate_ * 0.44);
        const float g = float(std::tan(kPi * fc * invSr));
        const float G = g / (1.0f + g);
        const float G2 = G * G;
        const float G3 = G2 * G;
        const float G4 = G2 * G2;

        // Zero-delay feedback solution for 4-pole ladder
        const float S = G3 * vs.s1 + G2 * vs.s2 + G * vs.s3 + vs.s4;
        const float u = std::tanh((mixed * bassComp - kRes * S) / (1.0f + kRes * G4));

        // 4 cascaded 1-pole OTA stages with gentle analog saturation
        float v1 = (u - vs.s1) * G;
        float y1 = v1 + vs.s1;
        vs.s1 = y1 + v1;

        float v2 = (y1 - vs.s2) * G;
        float y2 = v2 + vs.s2;
        vs.s2 = y2 + v2;

        float v3 = (y2 - vs.s3) * G;
        float y3 = v3 + vs.s3;
        vs.s3 = y3 + v3;

        float v4 = (y3 - vs.s4) * G;
        float y4 = v4 + vs.s4;
        vs.s4 = y4 + v4;

        // Warm OTA output clip + IR3R05 VCA (per-voice ENV CV * global VCA level)
        float vcaGain = vs.vcaSm * vcaLvlSm_ * vs.gainTrim;
        voiceSum += std::tanh(y4 * 1.15f) * vcaGain;
    }

    // Master Volume × Aftertouch Volume CV + analog headroom gain staging
    // Note: on JX-8P, default MIDI Volume (CC 07 = 127 -> 0xFF) & Aftertouch=0 gives sh[0xE6] = 0x800 (0.5)
    // and Aftertouch Vol=max pushes sh[0xE6] up to 0xFFF (1.0), so normalize around 0.5 -> unity.
    float mono = std::tanh(voiceSum * (masterSm_ * 0.72f));

    // ---- Roland MN3009 / MN3011 Stereo BBD Analog Chorus ----
    const ChorusMode cm = getChorusMode();
    const float targetWet = (cm == ChorusMode::Off) ? 0.0f : (cm == ChorusMode::Chorus1 ? 0.52f : 0.60f);
    chorusWetSm_ += (targetWet - chorusWetSm_) * float(1.0 - std::exp(-1.0 / (0.015 * sampleRate_)));

    chorusBuf_[chorusWritePos_] = mono;

    // Triangle LFO (iconic Roland BBD sweep: Chorus I ~0.46 Hz, Chorus II ~0.86 Hz)
    const double lfoHz = (cm == ChorusMode::Chorus2) ? 0.86 : 0.46;
    chorusLfoPhase_ += lfoHz * invSr;
    if (chorusLfoPhase_ >= 1.0) chorusLfoPhase_ -= 1.0;

    double tri = (chorusLfoPhase_ < 0.5) ? (chorusLfoPhase_ * 4.0 - 1.0) : (3.0 - chorusLfoPhase_ * 4.0);
    const double depthMs  = (cm == ChorusMode::Chorus2) ? 2.45 : 1.75;
    const double centerMs = (cm == ChorusMode::Chorus2) ? 3.85 : 3.25;

    auto readDelay = [&](double delayMs) -> float {
        double delaySamps = std::clamp(delayMs * 0.001 * sampleRate_, 1.0, double(kChorusBufSize - 3));
        double readPos = double(chorusWritePos_) - delaySamps;
        while (readPos < 0.0) readPos += double(kChorusBufSize);
        int i0 = int(readPos) % kChorusBufSize;
        int i1 = (i0 + 1) % kChorusBufSize;
        float frac = float(readPos - std::floor(readPos));
        return chorusBuf_[i0] + frac * (chorusBuf_[i1] - chorusBuf_[i0]);
    };

    float wetL = readDelay(centerMs + depthMs * tri);
    float wetR = readDelay(centerMs - depthMs * tri);

    // BBD anti-aliasing warm low-pass (~10.5 kHz)
    const float bbdAlpha = float(1.0 - std::exp(-2.0 * kPi * 10500.0 * invSr));
    chorusLpL_ += (wetL - chorusLpL_) * bbdAlpha;
    chorusLpR_ += (wetR - chorusLpR_) * bbdAlpha;

    chorusWritePos_ = (chorusWritePos_ + 1) % kChorusBufSize;

    float dryGain = 1.0f - chorusWetSm_ * 0.25f;
    float l = mono * dryGain + chorusLpL_ * chorusWetSm_;
    float r = mono * dryGain + chorusLpR_ * chorusWetSm_;

    // Gentle DC blocker (~10 Hz)
    const float dcR = float(1.0 - (2.0 * kPi * 10.0 * invSr));
    float yL = l - dcInL_ + dcR * dcOutL_;
    dcInL_ = l; dcOutL_ = yL;
    float yR = r - dcInR_ + dcR * dcOutR_;
    dcInR_ = r; dcOutR_ = yR;

    outL = std::clamp(yL, -1.0f, 1.0f);
    outR = std::clamp(yR, -1.0f, 1.0f);

    scopeBuf_[scopeWritePos_] = 0.5f * (outL + outR);
    scopeWritePos_ = (scopeWritePos_ + 1) % kScopeSize;
}

} // namespace jx8p
