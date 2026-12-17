/* SPDX-License-Identifier: MPL-2.0 */
#include "hw/JX8PStandaloneEngine.h"
#include "hw/JX8PSysex.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using namespace jx8p;

namespace {

int gFails = 0;

void check(bool cond, const char* msg) {
    std::printf("  [%s] %s\n", cond ? " OK " : "FAIL", msg);
    if (!cond) ++gFails;
}

std::vector<uint8_t> readFileBytes(const std::string& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return {};
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(ifs), {});
}

float renderPeakAndVerifyFinite(JX8PStandaloneEngine& eng, int samples, bool& allFinite) {
    std::vector<float> l(size_t(samples), 0.0f);
    std::vector<float> r(size_t(samples), 0.0f);
    eng.processAudio(l.data(), r.data(), samples, 1.0f);
    float pk = 0.0f;
    for (int i = 0; i < samples; ++i) {
        if (!std::isfinite(l[size_t(i)]) || !std::isfinite(r[size_t(i)])) allFinite = false;
        pk = std::max(pk, std::max(std::abs(l[size_t(i)]), std::abs(r[size_t(i)])));
    }
    return pk;
}

} // namespace

int main() {
    std::printf("=== test_jx8p_standalone ===\n");
    const std::string dir(JX8P_PRESETS_DIR);
    const char* kFiles[6] = {
        "jx8p_factory_preset_a.syx",
        "jx8p_factory_preset_b.syx",
        "jx8p_factory_internal.syx",
        "jx8p_mschreier_collection.syx",
        "jx8p_rcl9_vintage_collection.syx",
        "Alan_M_JX8P_Bank_A.syx"
    };

    std::vector<Tone59> allTones;
    for (const char* f : kFiles) {
        const auto bytes = readFileBytes(dir + "/" + f);
        const auto parsed = JX8PSysex::parseBuffer(bytes.data(), bytes.size(), true);
        allTones.insert(allTones.end(), parsed.tones.begin(), parsed.tones.end());
    }
    check(allTones.size() == 664, "Loaded all 664 bundled presets for silicon sweep");

    // 1) Sweep ALL 664 presets across 44.1 / 48 / 96 kHz: zero NaN/Inf, peak <= 1.0f, audible sound!
    JX8PStandaloneEngine eng;
    bool allFinite = true;
    float maxPeak = 0.0f;
    int audibleCount = 0;
    const double rates[3] = { 44100.0, 48000.0, 96000.0 };

    for (size_t i = 0; i < allTones.size(); ++i) {
        const double sr = rates[i % 3];
        eng.setSampleRate(sr);
        eng.loadTone59(allTones[i], 2, uint8_t(i & 31));
        eng.noteOn(60, 108);
        const float pk = renderPeakAndVerifyFinite(eng, 1024, allFinite);
        eng.noteOff(60);
        maxPeak = std::max(maxPeak, pk);
        if (pk > 0.005f) ++audibleCount;
    }
    check(allFinite, "Zero NaNs/Infs across all 664 tones at 44.1 / 48 / 96 kHz");
    check(maxPeak <= 1.0001f, "Peak output bounded <= 0.0 dBFS across all 664 tones");
    check(audibleCount >= 600, "Overwhelming majority (>= 600/664) of tones produce audible output");

    // 2) Authentic 16-char VFD readout for Factory Preset A slot 17 ("  P17 SOUNDTRACK")
    eng.setSampleRate(48000.0);
    eng.loadTone59(allTones[16], 2, 16);
    const std::string vfd = eng.getVfdText();
    check(vfd.size() == 16 && vfd.substr(0, 6) == "  P17 ",
          "VFD formats Factory Preset A slot 17 cleanly as 16-char '  P17 ...'");

    // 3) All 6 Key Assign modes (Poly 1/2, Unison 1/2, Solo 1/2) using fast-attack Init Tone
    bool allModesWork = true;
    const auto initTone = JX8PSysex::makeInitTone();
    for (int m = 0; m < 6; ++m) {
        eng.reset();
        eng.loadTone59(initTone, 2, 0);
        eng.setKeyAssignMode(m);
        eng.noteOn(60, 100);
        eng.noteOn(64, 100);
        const float pk = renderPeakAndVerifyFinite(eng, 1024, allFinite);
        const auto leds = eng.getPanelLeds();
        const bool expectedPoly = (m == 0 || m == 3);
        const bool expectedUni  = (m == 1 || m == 4);
        const bool expectedSolo = (m == 2 || m == 5);
        if (pk <= 0.01f || leds.poly != expectedPoly || leds.unison != expectedUni || leds.solo != expectedSolo) {
            allModesWork = false;
        }
    }
    check(allModesWork, "All 6 Key Assign modes render audio and drive exact exclusive KEY MODE LEDs");

    // 4) Mutually-exclusive Aftertouch (Manual p. 8)
    eng.setAftertouchMode(1);
    const auto l1 = eng.getPanelLeds();
    eng.setAftertouchMode(2);
    const auto l2 = eng.getPanelLeds();
    eng.setAftertouchMode(3);
    const auto l3 = eng.getPanelLeds();
    check((l1.atVibrato && !l1.atBrilliance && !l1.atVolume)
              && (!l2.atVibrato && l2.atBrilliance && !l2.atVolume)
              && (!l3.atVibrato && !l3.atBrilliance && l3.atVolume),
          "Aftertouch destinations (Vibrato / Brilliance / Volume) are strictly mutually exclusive");

    // 5) SYNC 2 = SYNC 1 + XMOD (Manual p. 15 / Service Manual p. 28)
    eng.reset();
    eng.setToneParam(7, 80); // step 2 = SYNC 2
    check(eng.analog().getXModMode() == JX8PAnalog::XMod::Sync2,
          "SYNC 2 sets JX8PAnalog::XMod::Sync2 (both SYNC and METAL active)");

    // 6) ENV Key Follow 1/2/3 shortens high-note decay relative to low-note
    auto measureTailRms = [&](int midiNote, uint8_t kfVal) -> float {
        eng.reset();
        auto t = JX8PSysex::makeInitTone();
        t[11 + 41] = 0;   // ENV2 attack 0
        t[11 + 42] = 72;  // ENV2 decay medium
        t[11 + 43] = 0;   // ENV2 sustain 0
        t[11 + 45] = kfVal;
        t[11 + 47] = 96;  // VCA mode = ENV2
        eng.loadTone59(t, 2, 0);
        eng.noteOn(midiNote, 120);
        std::vector<float> bufL(8192), bufR(8192);
        eng.processAudio(bufL.data(), bufR.data(), 8192, 1.0f);
        double acc = 0.0;
        for (size_t k = 4096; k < 8192; ++k) acc += double(bufL[k]) * double(bufL[k]);
        return float(std::sqrt(acc / 4096.0));
    };
    const float tailLow = measureTailRms(42, 112);  // KF 3, low note
    const float tailHigh = measureTailRms(84, 112); // KF 3, high note
    check(tailHigh < tailLow * 0.75f, "ENV Key Follow 3 shortens high-note decay envelope vs low-note");

    // 7) HPF step 0 reset + 384 kHz kChorusBufSize = 4096 stress safety
    eng.setSampleRate(384000.0);
    eng.reset();
    eng.setToneParam(22, 112); // HPF step 3
    eng.setToneParam(32, 96);  // Chorus II
    eng.noteOn(60, 110);
    bool sr384Finite = true;
    const float pk384 = renderPeakAndVerifyFinite(eng, 4096, sr384Finite);
    eng.setToneParam(22, 16);  // Back to HPF step 0 (resets HPF state)
    const float pkHpf0 = renderPeakAndVerifyFinite(eng, 2048, sr384Finite);
    check(sr384Finite && pk384 > 0.01f && pkHpf0 > 0.01f && eng.analog().getHpfStep() == 0,
          "384 kHz Chorus II (4096 buffer) & HPF step-0 state reset run finite and clean");

    // 8) MIDI channel pressure drives aftertouch modulation even when the panel slider is at 0,
    //    and the panel slider still works independently when channel pressure is 0.
    {
        auto measureAtVolPeak = [&](float slider, float pressure) -> float {
            eng.setSampleRate(44100.0);
            eng.reset();
            auto t = JX8PSysex::makeInitTone();
            eng.loadTone59(t, 0, 0);
            eng.setAftertouchMode(3); // Volume destination (0.5 + 0.5 * atIntensity)
            eng.setAftertouchSlider(slider);
            eng.setChannelPressure(pressure);
            eng.noteOn(60, 100);
            bool fin = true;
            return renderPeakAndVerifyFinite(eng, 4096, fin);
        };
        const float pkNone   = measureAtVolPeak(0.0f, 0.0f);
        const float pkMidi   = measureAtVolPeak(0.0f, 1.0f);
        const float pkSlider = measureAtVolPeak(1.0f, 0.0f);
        check(pkNone > 0.01f && pkMidi > pkNone * 1.4f && pkSlider > pkNone * 1.4f,
              "Aftertouch Volume responds to MIDI channel pressure (slider=0) and panel slider (pressure=0)");
    }

    std::printf("=== test_jx8p_standalone: %s (%d failures) ===\n", gFails == 0 ? "PASS" : "FAIL", gFails);
    return gFails == 0 ? 0 : 1;
}
