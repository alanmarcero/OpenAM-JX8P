/* SPDX-License-Identifier: MPL-2.0 */
#include "JX8PParams.h"
#include <cstdio>
#include <set>
#include <string>

using namespace jx8p;

namespace {

int gFails = 0;

void check(bool cond, const char* msg) {
    std::printf("  [%s] %s\n", cond ? " OK " : "FAIL", msg);
    if (!cond) ++gFails;
}

} // namespace

int main() {
    std::printf("=== test_jx8p_params ===\n");
    const auto& specs = toneParamSpecs();
    check(specs.size() == 44, "Catalog contains all 44 active JX-8P / PG-800 tone parameters");

    int sliders = 0;
    int knobs = 0;
    int sw4 = 0;
    int sw3 = 0;
    int sw2 = 0;
    std::set<std::string> ids;
    std::set<uint8_t> paramIndices;
    std::set<uint8_t> editCodes;

    for (const auto& sp : specs) {
        ids.insert(sp.apvtsId);
        paramIndices.insert(sp.paramIndex);
        editCodes.insert(sp.editCode);
        if (sp.kind == Pg800ControlKind::Slider) ++sliders;
        if (sp.kind == Pg800ControlKind::RotaryKnob) ++knobs;
        if (sp.kind == Pg800ControlKind::Switch4) ++sw4;
        if (sp.kind == Pg800ControlKind::Switch3) ++sw3;
        if (sp.kind == Pg800ControlKind::Switch2) ++sw2;
    }

    check(ids.size() == 44 && paramIndices.size() == 44 && editCodes.size() == 44,
          "All 44 APVTS IDs, param indices, and edit codes are unique");
    check(sliders == 23, "Exact May 1985 PG-800 count: 23 continuous 30 mm sliders");
    check(knobs == 3,    "Exact May 1985 PG-800 count: 3 rotary knobs (DCO1 Tune, DCO2 Tune, DCO2 Fine)");
    check(sw4 == 15 && sw3 == 2 && sw2 == 1,
          "Exact May 1985 PG-800 count: 18 click switches (15x 4-pos, 2x 3-pos, 1x 2-pos VCA MODE)");

    // Verify all 9 previously missing PG-800 parameters are present
    static constexpr uint8_t kPreviouslyMissing[9] = { 15, 16, 20, 21, 28, 29, 31, 40, 45 };
    bool allNineFound = true;
    for (uint8_t pid : kPreviouslyMissing) {
        if (findToneSpecIndexByParam(pid) < 0) allNineFound = false;
    }
    check(allNineFound, "All 9 previously missing Tone parameters (p15/16/20/21/28/29/31/40/45) present");

    // Verify Manual p. 30 Erratum #1: DCO Wave 0-31=NOIS, 32-63=SQUR, 64-95=PULS, 96-127=SAWT
    const auto& dco1Wave = specs[size_t(findToneSpecIndexByParam(1))];
    check(formatToneParamValue(dco1Wave, 0) == "NOIS"
              && formatToneParamValue(dco1Wave, 31) == "NOIS"
              && formatToneParamValue(dco1Wave, 32) == "SQUR"
              && formatToneParamValue(dco1Wave, 63) == "SQUR"
              && formatToneParamValue(dco1Wave, 64) == "PULS"
              && formatToneParamValue(dco1Wave, 95) == "PULS"
              && formatToneParamValue(dco1Wave, 96) == "SAWT"
              && formatToneParamValue(dco1Wave, 127) == "SAWT",
          "DCO Wave matches verified 1985 Owner's Manual p. 30 erratum");

    // Verify Manual p. 30 Erratum #2: byte 22 (paramIndex 11) == 27 DCO-2 ENV MOD DEPTH
    const int dco2EnvIdx = findToneSpecIndexByParam(11);
    check(dco2EnvIdx >= 0 && specs[size_t(dco2EnvIdx)].editCode == 27,
          "paramIndex 11 (APR byte 22) maps to editCode 27 DCO-2 ENV DEPTH");

    // Verify genuine 2-pos VCA MODE & 3-pos CHORUS / LFO WAVE step round-trips
    const auto& vcaMode = specs[size_t(findToneSpecIndexByParam(47))];
    check(vcaMode.numSteps == 2
              && formatToneParamValue(vcaMode, encodeDiscreteStep(vcaMode, 0)) == "GATE"
              && formatToneParamValue(vcaMode, encodeDiscreteStep(vcaMode, 1)) == "ENV2",
          "VCA MODE is a genuine 2-position switch (GATE / ENV2)");

    const auto& chorus = specs[size_t(findToneSpecIndexByParam(32))];
    check(chorus.numSteps == 3
              && formatToneParamValue(chorus, encodeDiscreteStep(chorus, 0)) == "OFF"
              && formatToneParamValue(chorus, encodeDiscreteStep(chorus, 1)) == "I"
              && formatToneParamValue(chorus, encodeDiscreteStep(chorus, 2)) == "II",
          "CHORUS is a genuine 3-position switch (OFF / I / II)");

    const auto& lfoWave = specs[size_t(findToneSpecIndexByParam(33))];
    check(lfoWave.numSteps == 3
              && formatToneParamValue(lfoWave, encodeDiscreteStep(lfoWave, 0)) == "RND"
              && formatToneParamValue(lfoWave, encodeDiscreteStep(lfoWave, 1)) == "SQR"
              && formatToneParamValue(lfoWave, encodeDiscreteStep(lfoWave, 2)) == "SIN",
          "LFO WAVE is a genuine 3-position switch (RND / SQR / SIN)");

    // Verify Level 2 helpers
    check(bendRangeSemitones(0) == 2 && bendRangeSemitones(1) == 3
              && bendRangeSemitones(2) == 4 && bendRangeSemitones(3) == 7,
          "Bend Range maps 0..3 -> 2/3/4/7 semitones");
    check(keyAssignHwCodeToIndex(keyAssignIndexToHwCode(5)) == 5,
          "Key Assign mode index <-> firmware code round-trips cleanly");

    std::printf("=== test_jx8p_params: %s (%d failures) ===\n", gFails == 0 ? "PASS" : "FAIL", gFails);
    return gFails == 0 ? 0 : 1;
}
