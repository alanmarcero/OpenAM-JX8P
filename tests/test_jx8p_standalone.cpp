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

    // 9) Regression JX8P-004: Dynamics 1/2/3 match hardware CPU B ROM velocity curves
    {
        auto measureVelPeak = [&](int dynStep, int vel) -> float {
            eng.setSampleRate(48000.0);
            eng.reset();
            auto t = JX8PSysex::makeInitTone();
            t[15] = 0; t[22] = 0; t[26] = 0; // DCO env/dyn off
            t[30] = 0; t[31] = 0;            // Mix env/dyn off
            t[34] = 127; t[35] = 0; t[36] = 0; t[37] = 0; t[38] = 0; t[39] = 0; // VCF wide open, dyn off
            t[41] = 127;                     // VCA level max
            t[42] = uint8_t(dynStep << 5);   // VCA dynamics step 0..3
            t[43] = 0;                       // Chorus off (linear dry path)
            t[52] = 0; t[53] = 0; t[54] = 127; t[55] = 0; // ENV2 instant sustain = 1.0
            t[58] = 96;                      // VCA mode = ENV2
            eng.loadTone59(t, 2, 0);
            eng.noteOn(60, vel);
            std::vector<float> bufL(4096), bufR(4096);
            eng.processAudio(bufL.data(), bufR.data(), 4096, 1.0f);
            float pk = 0.0f;
            for (size_t k = 2048; k < 4096; ++k) pk = std::max(pk, std::abs(bufL[k]));
            return pk;
        };
        const float d0_1   = measureVelPeak(0, 1);
        const float d0_127 = measureVelPeak(0, 127);
        const float d1_96  = measureVelPeak(1, 96);
        const float d1_127 = measureVelPeak(1, 127);
        const float d2_1   = measureVelPeak(2, 1);
        const float d2_127 = measureVelPeak(2, 127);
        const float d3_63  = measureVelPeak(3, 63);
        const float d3_111 = measureVelPeak(3, 111);
        const float d3_127 = measureVelPeak(3, 127);
        const float r0_1   = d0_1 / std::max(1e-6f, d0_127);
        const float r1_96  = d1_96 / std::max(1e-6f, d1_127);
        const float r2_1   = d2_1 / std::max(1e-6f, d2_127);
        const float r3_63  = d3_63 / std::max(1e-6f, d3_127);
        const float r3_111 = d3_111 / std::max(1e-6f, d3_127);
        std::printf("  Velocity ratios: D0(1)=%.3f D1(96)=%.3f D2(1)=%.3f D3(63)=%.3f D3(111)=%.3f\n",
                    r0_1, r1_96, r2_1, r3_63, r3_111);
        check(std::abs(r0_1 - 1.0f) < 0.02f &&
              std::abs(r1_96 - 0.753f) < 0.03f &&
              r2_1 < 0.05f &&
              std::abs(r3_63 - 0.251f) < 0.03f &&
              std::abs(r3_111 - 0.635f) < 0.03f,
              "Dynamics OFF/1/2/3 track hardware velocity curves accurately");
    }

    // 10) DCO2 at DCO1's range and tune plays at DCO1's pitch through the 8155 pulse swallow (Service Manual p. 28)
    {
        eng.setSampleRate(48000.0);
        eng.reset();
        auto t = JX8PSysex::makeInitTone();
        t[16] = t[11]; t[19] = t[13];               // DCO2 range and tune = DCO1
        t[14] = 0; t[15] = 0; t[21] = 0; t[22] = 0; // no LFO or ENV pitch mod
        t[20] = 64;                                 // DCO2 fine tune center: +0.39 cents
        eng.loadTone59(t, 2, 0);
        eng.noteOn(69, 100);
        std::vector<float> bufL(512), bufR(512);
        eng.processAudio(bufL.data(), bufR.data(), 512, 1.0f);
        const double f1 = eng.analog().getVoiceFreqHz(0, 0);
        const double f2 = eng.analog().getVoiceFreqHz(0, 1);
        const double cents = 1200.0 * std::log2(f2 / f1);
        std::printf("  DCO1=%.3f Hz DCO2=%.3f Hz (%+.2f cents)\n", f1, f2, cents);
        check(f1 > 0.0 && std::abs(cents - 0.39) < 2.0, "DCO2 fine tune center plays within 2 cents of DCO1");
    }

    // 11) Regression JX8P-011: the host block size must not change the output
    {
        auto render = [&](int blockSize) {
            JX8PStandaloneEngine e;
            e.setSampleRate(48000.0);
            e.loadTone59(allTones[12], 2, 12);
            e.noteOn(60, 100);
            std::vector<float> l(24000), r(24000);
            for (int p = 0; p < 24000; p += blockSize) e.processAudio(l.data() + p, r.data() + p, std::min(blockSize, 24000 - p), 1.0f);
            return l;
        };
        const auto ref = render(512);
        float peak = 0.0f, maxDiff = 0.0f;
        for (float x : ref) peak = std::max(peak, std::abs(x));
        for (int bs : { 1, 37, 100 }) {
            const auto out = render(bs);
            for (size_t i = 0; i < ref.size(); ++i) maxDiff = std::max(maxDiff, std::abs(out[i] - ref[i]));
        }
        std::printf("  Block size 1/37/100 vs 512: peak=%.4f max diff=%.6f\n", peak, maxDiff);
        check(peak > 0.01f && maxDiff == 0.0f, "Standalone output does not depend on the host block size");
    }

    // 12) Regression JX8P-013: a note at an off-grid sample starts at that sample, for any block size
    {
        auto tone = allTones[0];
        tone[52] = 0;   // ENV2 attack: fastest
        tone[54] = 127; // ENV2 sustain: full
        tone[58] = 127; // VCA follows ENV2
        auto render = [&](int blockSize) {
            JX8PStandaloneEngine e;
            e.setSampleRate(48000.0);
            e.loadTone59(tone, 2, 0);
            std::vector<float> l(8000), r(8000);
            auto run = [&](int from, int to) {
                for (int p = from; p < to; p += blockSize) e.processAudio(l.data() + p, r.data() + p, std::min(blockSize, to - p), 1.0f);
            };
            run(0, 4013);
            e.noteOn(60, 100);
            run(4013, 8000);
            return l;
        };
        const auto ref = render(512);
        int onset = 0;
        while (onset < 8000 && std::abs(ref[size_t(onset)]) < 1.0e-6f) ++onset;
        float maxDiff = 0.0f;
        for (int bs : { 1, 37 }) {
            const auto out = render(bs);
            for (size_t i = 0; i < ref.size(); ++i) maxDiff = std::max(maxDiff, std::abs(out[i] - ref[i]));
        }
        std::printf("  Note-on at sample 4013: output starts at %d, block size 1/37 vs 512 max diff=%.6f\n", onset, maxDiff);
        check(onset >= 4013 && onset <= 4015 && maxDiff == 0.0f, "A note starts at its own sample for any block size");
    }

    // 13) Regression JX8P-014: TUNE and FINE play the v2.1 firmware pitch (values from a firmware sweep)
    {
        auto pitchCents = [](int byte, int value, int note) {
            auto tone = JX8PSysex::makeInitTone();
            tone[size_t(byte)] = uint8_t(value);
            JX8PStandaloneEngine e;
            e.setSampleRate(48000.0);
            e.loadTone59(tone, 2, 0);
            e.noteOn(note, 100);
            std::vector<float> l(64), r(64);
            e.processAudio(l.data(), r.data(), 64, 1.0f);
            const double f1 = 1.0e6 / e.analog().getPitDivider(0, 0);
            const double f2 = 1.0e6 / e.analog().getPitDivider(0, 1) * (1.0 - 1.0 / 102.0);
            if (byte == 20) return 1200.0 * std::log2(f2 / f1);
            return 1200.0 * std::log2(f1 / (440.0 * std::pow(2.0, (note - 69) / 12.0)));
        };
        const int tuneVals[] = { 0, 7, 8, 24, 31, 56, 64, 71, 72, 96, 103, 120, 127 };
        const int tuneSemi[] = { -12, -12, -11, -7, -7, 0, 0, 0, 1, 7, 7, 12, 12 };
        const int fineVals[] = { 0, 44, 47, 48, 64, 76, 80, 124, 127 };
        const double fineCents[] = { -51.15, -16.26, -13.88, -0.67, -0.67, -0.67, 11.50, 45.69, 48.04 };
        double worst = 0.0;
        for (size_t i = 0; i < 13; ++i) worst = std::max(worst, std::abs(pitchCents(13, tuneVals[i], 60) - 100.0 * tuneSemi[i]));
        for (size_t i = 0; i < 9; ++i) worst = std::max(worst, std::abs(pitchCents(20, fineVals[i], 36) - fineCents[i]));
        std::printf("  TUNE/FINE vs firmware at detent edges: worst error %.2f cents\n", worst);
        check(worst < 0.5, "DCO TUNE and FINE match the v2.1 firmware at every detent edge");
    }

    // 14) Smooth 10 ms RMS release tail in both GATE (byte 58 = 0) and ENV-2 (byte 58 = 96) VCA modes
    {
        const uint8_t modes[2] = { 0, 96 };
        std::vector<float> wl(480), wr(480);
        int mi = 0;
        while (mi < 2) {
            auto tone = JX8PSysex::makeInitTone();
            tone[34] = 115;
            tone[43] = 0;
            tone[52] = 0;
            tone[54] = 127;
            tone[55] = 13;
            tone[58] = modes[mi];
            JX8PStandaloneEngine e;
            e.setSampleRate(48000.0);
            e.loadTone59(tone, 2, 0);
            e.noteOn(60, 110);
            int hold = 0;
            while (hold < 15) {
                e.processAudio(wl.data(), wr.data(), 480, 1.0f);
                ++hold;
            }
            e.noteOff(60);
            double firstRms = 0.0, lastRms = 0.0, prevRms = -1.0, maxDropDb = 0.0;
            int quietWins = 0;
            bool cliff = false;
            int w = 0;
            while (w < 120) {
                e.processAudio(wl.data(), wr.data(), 480, 1.0f);
                double sq = 0.0;
                int s = 0;
                while (s < 480) {
                    sq += 0.5 * (double(wl[size_t(s)]) * wl[size_t(s)] + double(wr[size_t(s)]) * wr[size_t(s)]);
                    ++s;
                }
                const double wrms = std::sqrt(sq / 480.0);
                if (w == 0) firstRms = wrms;
                lastRms = wrms;
                if (wrms > 1.5e-6 && wrms < 5.0e-4) ++quietWins;
                if (prevRms > 0.0126 && wrms < 1.5e-5) cliff = true;
                if (prevRms > 0.0 && wrms > 1.5e-5)
                    maxDropDb = std::max(maxDropDb, 20.0 * std::log10(prevRms / wrms));
                prevRms = wrms;
                ++w;
            }
            std::printf("  Standalone release (mode=%u): first=%.4f last=%.7f maxDrop=%.2f dB quietWins=%d\n",
                        modes[mi], firstRms, lastRms, maxDropDb, quietWins);
            check(firstRms > 0.03 && !cliff && maxDropDb < 12.0 && quietWins >= 2 && lastRms < 1.0e-6,
                  "JX-8P standalone release fades smoothly through <-66 dB tail to silence");
            ++mi;
        }
    }

    // 15) ENV-2 at 96 matches the v2.1 firmware probe: attack reaches 90% in 4.64 s, release falls 20 dB in 8.24 s
    {
        auto tone = JX8PSysex::makeInitTone();
        tone[52] = 96;
        tone[54] = 127;
        tone[55] = 96;
        tone[58] = 96;
        JX8PStandaloneEngine e;
        e.setSampleRate(48000.0);
        e.loadTone59(tone, 2, 0);
        std::vector<float> wl(480), wr(480);
        std::vector<double> vca;
        e.noteOn(36, 127);
        for (int w = 0; w < 2000; ++w) {
            if (w == 800) e.noteOff(36);
            e.processAudio(wl.data(), wr.data(), 480, 1.0f);
            vca.push_back(double(e.analog().getShChannel(0xE0)));
        }
        const double held = vca[799];
        const double t90 = double(std::find_if(vca.begin(), vca.end(), [held](double c) { return c >= 0.9 * held; }) - vca.begin() + 1) * 0.01;
        const double t20 = double(std::find_if(vca.begin() + 800, vca.end(), [held](double c) { return c <= 0.1 * held; }) - vca.begin() - 799) * 0.01;
        std::printf("  ENV-2 at 96: attack 90%% in %.2f s, release -20 dB in %.2f s\n", t90, t20);
        check(held > 0.0 && std::abs(t90 - 4.64) < 0.25 * 4.64 && std::abs(t20 - 8.24) < 0.25 * 8.24,
              "ENV-2 attack and release times match the v2.1 firmware within 25%");
    }

    // 16) Standalone VCF DAC matches CPU B: FREQ 54 (internal 70) writes DAC 2240 at KEY 0, and KEY 83 (internal 107) adds ~320 codes/octave above C2
    {
        auto tone = JX8PSysex::makeInitTone();
        tone[34] = 70;
        tone[36] = 0;
        tone[37] = 0;
        tone[38] = 0;
        JX8PStandaloneEngine e;
        e.setSampleRate(48000.0);
        e.loadTone59(tone, 2, 0);
        e.noteOn(69, 100);
        std::vector<float> wl(512), wr(512);
        e.processAudio(wl.data(), wr.data(), 512, 1.0f);
        const uint16_t dacFreq54 = e.analog().getShChannel(0xD8);

        tone[38] = 107;
        e.reset();
        e.loadTone59(tone, 2, 0);
        e.noteOn(36, 100);
        e.processAudio(wl.data(), wr.data(), 512, 1.0f);
        const uint16_t dacC2 = e.analog().getShChannel(0xD8);
        e.reset();
        e.loadTone59(tone, 2, 0);
        e.noteOn(48, 100);
        e.processAudio(wl.data(), wr.data(), 512, 1.0f);
        const uint16_t dacC3 = e.analog().getShChannel(0xD8);
        std::printf("  Standalone VCF DAC: FREQ 54=%u, KEY 83 C2=%u C3=%u (delta=%d)\n",
                    dacFreq54, dacC2, dacC3, int(dacC3) - int(dacC2));
        check(dacFreq54 == 2240 && dacC2 == 2240 && std::abs(int(dacC3) - int(dacC2) - 320) <= 2,
              "Standalone VCF DAC matches CPU B FREQ 54 = 2240 and 320 codes/octave key follow from C2");
    }

    // 17) 24-voice polyphony in Standalone Silicon: 24 simultaneous notes with zero stealing,
    //     finite non-silent audio, unchanged single-voice loudness, and 12-note Unison (24 voices)
    {
        auto tone = JX8PSysex::makeInitTone();
        tone[34] = 110; // VCF open
        tone[43] = 0;   // Chorus off for exact single-voice reference check
        tone[52] = 0;   // ENV2 instant attack
        tone[54] = 127; // ENV2 full sustain
        tone[55] = 12;  // ENV2 short release
        tone[58] = 96;  // VCA follows ENV2

        JX8PStandaloneEngine poly24;
        poly24.setSampleRate(48000.0);
        poly24.loadTone59(tone, 2, 0);
        poly24.setKeyAssignMode(0); // Poly 1

        // Single-voice reference peak on bank 0 while banks 1..3 stay idle
        poly24.noteOn(60, 110);
        bool fin1 = true;
        const float singlePeak = renderPeakAndVerifyFinite(poly24, 1024, fin1);
        const bool extraBanksIdle = !poly24.analogBank(1).hasActiveOutput()
                                 && !poly24.analogBank(2).hasActiveOutput()
                                 && !poly24.analogBank(3).hasActiveOutput();
        poly24.allNotesOff();
        poly24.reset();
        poly24.loadTone59(tone, 2, 0);

        // Hold 24 distinct chromatic notes simultaneously (MIDI 48..71)
        for (int i = 0; i < 24; ++i) poly24.noteOn(48 + i, 100);
        bool fin24 = true;
        const float chordPeak = renderPeakAndVerifyFinite(poly24, 2048, fin24);
        int activeTelem = 0;
        int distinctFreqs = 0;
        double prevHz = 0.0;
        for (int v = 0; v < 24; ++v) {
            const auto vt = poly24.getVoiceTelemetry(v);
            if (vt.active && vt.vcaCv > 0.5f) ++activeTelem;
            if (vt.freq1Hz > prevHz * 1.02) {
                ++distinctFreqs;
                prevHz = vt.freq1Hz;
            }
        }
        const int reportedActive = poly24.activeVoiceCount();
        for (int i = 0; i < 24; ++i) poly24.noteOff(48 + i);
        bool finRel = true;
        (void)renderPeakAndVerifyFinite(poly24, 48000, finRel);
        const int afterRelActive = poly24.activeVoiceCount();
        std::printf("  24-voice poly: singlePk=%.4f chordPk=%.4f active=%d/%d distinct=%d afterRel=%d\n",
                    singlePeak, chordPeak, reportedActive, activeTelem, distinctFreqs, afterRelActive);
        check(fin1 && singlePeak > 0.05f && extraBanksIdle,
              "Single voice plays at full loudness on bank 0 while banks 1..3 remain idle");
        check(fin24 && finRel && chordPeak > 0.1f && chordPeak <= 1.0001f
                  && reportedActive == 24 && activeTelem == 24 && distinctFreqs == 24 && afterRelActive == 0,
              "24 simultaneous polyphonic notes sound across all 4 banks without stealing and release cleanly");

        // Unison 1: 12 simultaneous notes use all 24 voices (2 detuned voices per note)
        poly24.reset();
        poly24.loadTone59(tone, 2, 0);
        poly24.setKeyAssignMode(1); // Unison 1
        for (int i = 0; i < 12; ++i) poly24.noteOn(48 + i, 100);
        bool finUni = true;
        const float uniPeak = renderPeakAndVerifyFinite(poly24, 1024, finUni);
        check(finUni && uniPeak > 0.1f && poly24.activeVoiceCount() == 24,
              "Unison 1 supports 12 simultaneous detuned note pairs (24 active voices)");
    }

    std::printf("=== test_jx8p_standalone: %s (%d failures) ===\n", gFails == 0 ? "PASS" : "FAIL", gFails);
    return gFails == 0 ? 0 : 1;
}
