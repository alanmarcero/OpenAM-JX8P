/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace jx8p {

enum class Pg800ControlKind : uint8_t {
    Slider = 0,     // 23x 30 mm continuous slide pot (0..127)
    RotaryKnob = 1, // 3x fluted rotary knob (DCO1 Tune, DCO2 Tune, DCO2 Fine)
    Switch4 = 2,    // 15x 4-position 15 mm click slide switch
    Switch3 = 3,    // 2x 3-position 15 mm click slide switch (Chorus, LFO Wave)
    Switch2 = 4     // 1x 2-position 15 mm click slide switch (VCA Mode)
};

enum class Pg800Module : uint8_t {
    Dco1 = 0,
    Dco2 = 1,
    DcoMod = 2,
    Mixer = 3,
    Vcf = 4,
    Vca = 5,
    Lfo = 6,
    Env1 = 7,
    Env2 = 8,
    Chorus = 9
};

struct ToneParamSpec {
    uint8_t paramIndex; // 0..47 -> workRam[$870B + paramIndex] == APR byte [11 + paramIndex]
    uint8_t editCode;   // 11..95 printed in 1985 JX-8P EDIT MAP
    const char* apvtsId;
    const char* fullName;
    const char* shortLabel;
    const char* vfdTag;
    Pg800Module module;
    Pg800ControlKind kind;
    int defaultVal7;    // 0..127
    int numSteps;       // 0 for continuous, 2 / 3 / 4 for click switches
    std::array<const char*, 4> stepLabels;
};

static constexpr size_t kToneParamCount = 44;

inline const std::array<ToneParamSpec, kToneParamCount>& toneParamSpecs() noexcept {
    static constexpr std::array<ToneParamSpec, kToneParamCount> kSpecs = {{
        // DCO-1 (5 params; verified Manual p. 30 erratum: 0-31=Noise, 32-63=Square, 64-95=Pulse, 96-127=Saw)
        {  0, 11, "pg_00", "DCO-1 Range",       "RANGE",   "11 DCO1 RANG", Pg800Module::Dco1,   Pg800ControlKind::Switch4,    48, 4, { "16'",  "8'",   "4'",   "2'"   } },
        {  1, 12, "pg_01", "DCO-1 Waveform",    "WAVE",    "12 DCO1 WF  ", Pg800Module::Dco1,   Pg800ControlKind::Switch4,   112, 4, { "NOIS", "SQUR", "PULS", "SAWT" } },
        {  2, 13, "pg_02", "DCO-1 Tune",        "TUNE",    "13 DCO1 TUNE", Pg800Module::Dco1,   Pg800ControlKind::RotaryKnob, 64, 0, {} },
        {  3, 14, "pg_03", "DCO-1 LFO Depth",   "LFO",     "14 DCO1 LFO ", Pg800Module::Dco1,   Pg800ControlKind::Slider,      0, 0, {} },
        {  4, 15, "pg_04", "DCO-1 Env Depth",   "ENV",     "15 DCO1 ENV ", Pg800Module::Dco1,   Pg800ControlKind::Slider,      0, 0, {} },

        // DCO-2 (7 params; verified Manual p. 30 erratum: byte 22 / paramIndex 11 = 27 DCO-2 ENV)
        {  5, 21, "pg_05", "DCO-2 Range",       "RANGE",   "21 DCO2 RANG", Pg800Module::Dco2,   Pg800ControlKind::Switch4,    48, 4, { "16'",  "8'",   "4'",   "2'"   } },
        {  6, 22, "pg_06", "DCO-2 Waveform",    "WAVE",    "22 DCO2 WF  ", Pg800Module::Dco2,   Pg800ControlKind::Switch4,   112, 4, { "NOIS", "SQUR", "PULS", "SAWT" } },
        {  7, 23, "pg_07", "DCO-2 Cross Mod",   "CROSS",   "23 DCO XMOD ", Pg800Module::Dco2,   Pg800ControlKind::Switch4,    16, 4, { "OFF",  "SNC1", "SNC2", "XMOD" } },
        {  8, 24, "pg_08", "DCO-2 Tune",        "TUNE",    "24 DCO2 TUNE", Pg800Module::Dco2,   Pg800ControlKind::RotaryKnob, 64, 0, {} },
        {  9, 25, "pg_09", "DCO-2 Fine Tune",   "FINE",    "25 DCO2 FTUN", Pg800Module::Dco2,   Pg800ControlKind::RotaryKnob, 64, 0, {} },
        { 10, 26, "pg_10", "DCO-2 LFO Depth",   "LFO",     "26 DCO2 LFO ", Pg800Module::Dco2,   Pg800ControlKind::Slider,      0, 0, {} },
        { 11, 27, "pg_11", "DCO-2 Env Depth",   "ENV",     "27 DCO2 ENV ", Pg800Module::Dco2,   Pg800ControlKind::Slider,      0, 0, {} },

        // DCO-MOD (2 params: previously missing p15/p16)
        { 15, 31, "pg_15", "DCO Dynamics",      "DYNA",    "31 DCO DYNA ", Pg800Module::DcoMod, Pg800ControlKind::Switch4,    16, 4, { "OFF",  "1",    "2",    "3"    } },
        { 16, 32, "pg_16", "DCO Env Mode",      "MODE",    "32 DCO MODE ", Pg800Module::DcoMod, Pg800ControlKind::Switch4,   112, 4, { "E2-",  "E2+",  "E1-",  "E1+"  } },

        // MIXER (5 params: previously missing p20/p21)
        { 17, 41, "pg_17", "Mixer DCO-1",       "DCO-1",   "41 MIX DCO1 ", Pg800Module::Mixer,  Pg800ControlKind::Slider,    100, 0, {} },
        { 18, 42, "pg_18", "Mixer DCO-2",       "DCO-2",   "42 MIX DCO2 ", Pg800Module::Mixer,  Pg800ControlKind::Slider,    100, 0, {} },
        { 19, 43, "pg_19", "Mixer Env Depth",   "ENV",     "43 MIX ENV  ", Pg800Module::Mixer,  Pg800ControlKind::Slider,      0, 0, {} },
        { 20, 44, "pg_20", "Mixer Dynamics",    "DYNA",    "44 MIX DYNA ", Pg800Module::Mixer,  Pg800ControlKind::Switch4,    16, 4, { "OFF",  "1",    "2",    "3"    } },
        { 21, 45, "pg_21", "Mixer Env Mode",    "MODE",    "45 MIX MODE ", Pg800Module::Mixer,  Pg800ControlKind::Switch4,   112, 4, { "E2-",  "E2+",  "E1-",  "E1+"  } },

        // VCF (8 params: HPF + 5 sliders + previously missing p28/p29)
        { 22, 51, "pg_22", "HPF Cutoff",        "HPF",     "51 HPF      ", Pg800Module::Vcf,    Pg800ControlKind::Switch4,    16, 4, { "0",    "1",    "2",    "3"    } },
        { 23, 52, "pg_23", "VCF Cutoff Freq",   "FREQ",    "52 VCF FREQ ", Pg800Module::Vcf,    Pg800ControlKind::Slider,     96, 0, {} },
        { 24, 53, "pg_24", "VCF Resonance",     "RES",     "53 VCF RES  ", Pg800Module::Vcf,    Pg800ControlKind::Slider,     24, 0, {} },
        { 25, 54, "pg_25", "VCF LFO Depth",     "LFO",     "54 VCF LFO  ", Pg800Module::Vcf,    Pg800ControlKind::Slider,      0, 0, {} },
        { 26, 55, "pg_26", "VCF Env Depth",     "ENV",     "55 VCF ENV  ", Pg800Module::Vcf,    Pg800ControlKind::Slider,     80, 0, {} },
        { 27, 56, "pg_27", "VCF Key Follow",    "KEYF",    "56 VCF KEYF ", Pg800Module::Vcf,    Pg800ControlKind::Slider,     64, 0, {} },
        { 28, 57, "pg_28", "VCF Dynamics",      "DYNA",    "57 VCF DYNA ", Pg800Module::Vcf,    Pg800ControlKind::Switch4,    48, 4, { "OFF",  "1",    "2",    "3"    } },
        { 29, 58, "pg_29", "VCF Env Mode",      "MODE",    "58 VCF MODE ", Pg800Module::Vcf,    Pg800ControlKind::Switch4,   112, 4, { "E2-",  "E2+",  "E1-",  "E1+"  } },

        // VCA (3 params: Level + 2-pos Mode + previously missing p31 Dynamics)
        { 30, 61, "pg_30", "VCA Level",         "LEVEL",   "61 VCA LVL  ", Pg800Module::Vca,    Pg800ControlKind::Slider,    110, 0, {} },
        { 47, 62, "pg_47", "VCA Env Mode",      "MODE",    "62 VCA MODE ", Pg800Module::Vca,    Pg800ControlKind::Switch2,    96, 2, { "GATE", "ENV2", "",     ""     } },
        { 31, 63, "pg_31", "VCA Dynamics",      "DYNA",    "63 VCA DYNA ", Pg800Module::Vca,    Pg800ControlKind::Switch4,    48, 4, { "OFF",  "1",    "2",    "3"    } },

        // CHORUS (1 param: genuine 3-position switch)
        { 32, 64, "pg_32", "Chorus Mode",       "MODE",    "64 CHORUS   ", Pg800Module::Chorus, Pg800ControlKind::Switch3,    48, 3, { "OFF",  "I",    "II",   ""     } },

        // LFO (3 params: genuine 3-position waveform + Delay + Rate)
        { 33, 71, "pg_33", "LFO Waveform",      "WAVE",    "71 LFO WF   ", Pg800Module::Lfo,    Pg800ControlKind::Switch3,    96, 3, { "RND",  "SQR",  "SIN",  ""     } },
        { 34, 72, "pg_34", "LFO Delay Time",    "DELAY",   "72 LFO DLY  ", Pg800Module::Lfo,    Pg800ControlKind::Slider,     16, 0, {} },
        { 35, 73, "pg_35", "LFO Rate",          "RATE",    "73 LFO RATE ", Pg800Module::Lfo,    Pg800ControlKind::Slider,     48, 0, {} },

        // ENV-1 (5 params: ADSR + previously missing p40 Key Follow)
        { 36, 81, "pg_36", "ENV-1 Attack",      "ATTACK",  "81 ENV1 ATT ", Pg800Module::Env1,   Pg800ControlKind::Slider,      8, 0, {} },
        { 37, 82, "pg_37", "ENV-1 Decay",       "DECAY",   "82 ENV1 DEC ", Pg800Module::Env1,   Pg800ControlKind::Slider,     48, 0, {} },
        { 38, 83, "pg_38", "ENV-1 Sustain",     "SUSTAIN", "83 ENV1 SUS ", Pg800Module::Env1,   Pg800ControlKind::Slider,     96, 0, {} },
        { 39, 84, "pg_39", "ENV-1 Release",     "RELEASE", "84 ENV1 REL ", Pg800Module::Env1,   Pg800ControlKind::Slider,     32, 0, {} },
        { 40, 85, "pg_40", "ENV-1 Key Follow",  "KEYF",    "85 ENV1 KEYF", Pg800Module::Env1,   Pg800ControlKind::Switch4,    16, 4, { "OFF",  "1",    "2",    "3"    } },

        // ENV-2 (5 params: ADSR + previously missing p45 Key Follow)
        { 41, 91, "pg_41", "ENV-2 Attack",      "ATTACK",  "91 ENV2 ATT ", Pg800Module::Env2,   Pg800ControlKind::Slider,      4, 0, {} },
        { 42, 92, "pg_42", "ENV-2 Decay",       "DECAY",   "92 ENV2 DEC ", Pg800Module::Env2,   Pg800ControlKind::Slider,     48, 0, {} },
        { 43, 93, "pg_43", "ENV-2 Sustain",     "SUSTAIN", "93 ENV2 SUS ", Pg800Module::Env2,   Pg800ControlKind::Slider,    104, 0, {} },
        { 44, 94, "pg_44", "ENV-2 Release",     "RELEASE", "94 ENV2 REL ", Pg800Module::Env2,   Pg800ControlKind::Slider,     36, 0, {} },
        { 45, 95, "pg_45", "ENV-2 Key Follow",  "KEYF",    "95 ENV2 KEYF", Pg800Module::Env2,   Pg800ControlKind::Switch4,    16, 4, { "OFF",  "1",    "2",    "3"    } }
    }};
    return kSpecs;
}

inline int findToneSpecIndexByParam(uint8_t paramIndex) noexcept {
    const auto& specs = toneParamSpecs();
    for (size_t i = 0; i < specs.size(); ++i) {
        if (specs[i].paramIndex == paramIndex) return int(i);
    }
    return -1;
}

inline int findToneSpecIndexByEditCode(uint8_t editCode) noexcept {
    const auto& specs = toneParamSpecs();
    for (size_t i = 0; i < specs.size(); ++i) {
        if (specs[i].editCode == editCode) return int(i);
    }
    return -1;
}

inline int decodeDiscreteStep(const ToneParamSpec& sp, int val7) noexcept {
    const int v = std::clamp(val7, 0, 127);
    if (sp.kind == Pg800ControlKind::Switch2) {
        return (v >= 64) ? 1 : 0;
    }
    if (sp.kind == Pg800ControlKind::Switch3) {
        if (v < 32) return 0;
        if (v < 64) return 1;
        return 2;
    }
    if (sp.kind == Pg800ControlKind::Switch4) {
        return std::clamp(v >> 5, 0, 3);
    }
    return v;
}

inline uint8_t encodeDiscreteStep(const ToneParamSpec& sp, int step) noexcept {
    if (sp.kind == Pg800ControlKind::Switch2) {
        return (step > 0) ? uint8_t(96) : uint8_t(16);
    }
    if (sp.kind == Pg800ControlKind::Switch3) {
        static constexpr uint8_t kMap3[3] = { 16, 48, 96 };
        return kMap3[std::clamp(step, 0, 2)];
    }
    if (sp.kind == Pg800ControlKind::Switch4) {
        return uint8_t(std::clamp(step, 0, 3) * 32 + 16);
    }
    return uint8_t(std::clamp(step, 0, 127));
}

// Formats a 7-bit JX-8P parameter value identically to the 1985 Owner's Manual display table.
inline std::string formatToneParamValue(const ToneParamSpec& sp, int val7) {
    const int v = std::clamp(val7, 0, 127);
    if (sp.numSteps >= 2) {
        const int st = decodeDiscreteStep(sp, v);
        return std::string(sp.stepLabels[size_t(st)]);
    }
    // DCO-1 Tune (param 2) & DCO-2 Tune (param 8): -12..+12 semitones
    if (sp.paramIndex == 2 || sp.paramIndex == 8) {
        const int semi = std::clamp(int(std::lround((double(v) / 127.0) * 24.0 - 12.0)), -12, 12);
        char buf[16];
        if (semi > 0) std::snprintf(buf, sizeof(buf), "+%02d", semi);
        if (semi == 0) std::snprintf(buf, sizeof(buf), "00");
        if (semi < 0) std::snprintf(buf, sizeof(buf), "-%02d", -semi);
        return std::string(buf);
    }
    // DCO-2 Fine Tune (param 9): -50..+50 cents
    if (sp.paramIndex == 9) {
        const int cents = std::clamp(int(std::lround((double(v) / 127.0) * 100.0 - 50.0)), -50, 50);
        char buf[16];
        if (cents > 0) std::snprintf(buf, sizeof(buf), "+%02d", cents);
        if (cents == 0) std::snprintf(buf, sizeof(buf), "00");
        if (cents < 0) std::snprintf(buf, sizeof(buf), "-%02d", -cents);
        return std::string(buf);
    }
    // Standard JX-8P 00..99 scaling: (val7 * 100) >> 7
    const int disp = std::clamp((v * 100) >> 7, 0, 99);
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%02d", disp);
    return std::string(buf);
}

inline int bendRangeSemitones(int bendRangeIdx0to3) noexcept {
    static constexpr int kSemi[4] = { 2, 3, 4, 7 };
    return kSemi[std::clamp(bendRangeIdx0to3, 0, 3)];
}

inline const char* keyAssignModeLabel(int mode0to5) noexcept {
    static constexpr const char* kLabels[6] = {
        "POLY 1", "UNISON 1", "SOLO 1", "POLY 2", "UNISON 2", "SOLO 2"
    };
    return kLabels[std::clamp(mode0to5, 0, 5)];
}

inline uint8_t keyAssignIndexToHwCode(int mode0to5) noexcept {
    static constexpr uint8_t kCodes[6] = { 0, 1, 2, 4, 5, 6 };
    return kCodes[std::clamp(mode0to5, 0, 5)];
}

inline int keyAssignHwCodeToIndex(uint8_t hwCode) noexcept {
    switch (hwCode) {
        case 0: return 0;
        case 1: return 1;
        case 2: return 2;
        case 4: return 3;
        case 5: return 4;
        case 6: return 5;
        default: return 0;
    }
}

inline const char* aftertouchModeLabel(int mode0to3) noexcept {
    static constexpr const char* kLabels[4] = { "OFF", "VIBRATO", "BRILLIANCE", "VOLUME" };
    return kLabels[std::clamp(mode0to3, 0, 3)];
}

} // namespace jx8p
