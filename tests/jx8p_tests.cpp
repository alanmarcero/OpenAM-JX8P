/* SPDX-License-Identifier: MPL-2.0 */
#include "hw/JX8PBoard.h"
#include "hw/JX8PStandaloneEngine.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

static int gFails = 0;

static void check(bool ok, const char* msg) {
    std::printf("  [%s] %s\n", ok ? " OK " : "FAIL", msg);
    if (!ok) ++gFails;
}

static bool loadFile(const std::string& path, std::vector<uint8_t>& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    f.seekg(0, std::ios::end);
    auto sz = f.tellg();
    if (sz <= 0) return false;
    out.resize(size_t(sz));
    f.seekg(0, std::ios::beg);
    f.read(reinterpret_cast<char*>(out.data()), sz);
    return f.good();
}

int main(int argc, char** argv) {
    std::printf("=== OpenJX8P Dual-CPU & Analog Hardware Test Suite ===\n");

    if (argc < 3) {
        std::printf("Usage: jx8p_tests <jx8p21a.rom> <jx8-21b.rom>\n");
        return 1;
    }

    std::vector<uint8_t> romA, romB;
    check(loadFile(argv[1], romA) && romA.size() == 16384, "Loaded 16 KB CPU A ROM (jx8p21a.rom)");
    check(loadFile(argv[2], romB) && romB.size() == 8192,  "Loaded 8 KB CPU B ROM (jx8-21b.rom)");
    if (gFails > 0) return 1;

    jx8p::JX8PBoard board;
    board.setSampleRate(48000.0);

    // 1. Test raw power-on banner (cold boot without fastBoot)
    bool loaded = board.loadRoms(romA.data(), romA.size(), romB.data(), romB.size());
    check(loaded, "JX8PBoard validated and booted both ROMs");
    check(board.cpuA().trapCount == 0, "CPU A (HD6303R) executed with 0 illegal traps");
    check(board.cpuB().illegalCount == 0, "CPU B (Intel 8031) executed with 0 illegal opcodes");

    std::string vfdBoot = board.getVfdText();
    std::printf("  VFD after boot:   [%s]\n", vfdBoot.c_str());
    check(vfdBoot.find("KLAVER1") != std::string::npos, "Booted to factory Preset A #1 'KLAVER1'");
    check(board.getPanelLeds().poly, "POLY LED illuminated after boot");

    // 2. Test Easter Egg / Version Banner (hold Tone 1 on power-on -> ' 2.1   DEC 04/84')
    {
        jx8p::JX8PBoard verBoard;
        verBoard.loadRoms(romA.data(), romA.size(), romB.data(), romB.size());
        verBoard.reset(false, 0x01); // Hold button 1 on $4000
        verBoard.runMilliseconds(180.0);
        std::string verVfd = verBoard.getVfdText();
        std::printf("  VFD version mode: [%s]\n", verVfd.c_str());
        check(verVfd.find("2.1") != std::string::npos && verVfd.find("DEC 04/84") != std::string::npos,
              "Authentic firmware version banner ' 2.1   DEC 04/84' displayed");
    }

    // 3. Test Front Panel Switch Matrix: select Tone 17 ('SOUNDTRACK'!)
    board.tapButton(jx8p::JX8PBoard::Button::Tone17, 40.0);
    board.runMilliseconds(120.0);
    std::string vfdSoundtrack = board.getVfdText();
    std::printf("  VFD after Tone17: [%s]\n", vfdSoundtrack.c_str());
    check(vfdSoundtrack.find("SOUNDTRACK") != std::string::npos, "Front-panel Tone 17 selected 'SOUNDTRACK'");
    check(board.analog().getChorusMode() == jx8p::JX8PAnalog::ChorusMode::Chorus1,
          "CPU B 8155 Port B latched CHORUS I for SOUNDTRACK");
    check(board.analog().getDcoWave(0) == jx8p::JX8PAnalog::Wave::Saw &&
          board.analog().getDcoWave(1) == jx8p::JX8PAnalog::Wave::Saw,
          "CPU B 8155 Port C + Saw DAC selected Dual Sawtooth for SOUNDTRACK");

    // 4. Test exact A=440 Hz tuning on 8253 PIT!
    // Switch to Preset A #24 'SQUARELEAD' (8'/4' square with tune=0, ftun near 0) or #26 'POLY BRASS'
    board.tapButton(jx8p::JX8PBoard::Button::Tone26, 40.0);
    board.runMilliseconds(120.0);
    std::printf("  VFD after Tone26: [%s]\n", board.getVfdText().c_str());
    check(board.getVfdText().find("POLY BRASS") != std::string::npos, "Front-panel Tone 26 selected 'POLY BRASS'");

    // Play A4 (MIDI 69) via MIDI IN! Note POLY BRASS has DCO1 16' (-1 oct) -> 220 Hz
    board.sendMidiNoteOn(0, 69, 110);
    std::vector<float> bufL(4096), bufR(4096);
    board.processAudio(bufL.data(), bufR.data(), 4096, 1.0f);

    float voiceFreq = 0.0f;
    float maxVca = 0.0f;
    for (int v = 0; v < 6; ++v) {
        auto t = board.analog().getVoiceTelemetry(v);
        if (t.vcaCv > maxVca) {
            maxVca = t.vcaCv;
            voiceFreq = t.freq1Hz;
        }
    }
    std::printf("  A4 on POLY BRASS (16'): DCO1=%.2f Hz (expected ~220 Hz), VCA CV=%.3f\n", voiceFreq, maxVca);
    check(voiceFreq > 212.0f && voiceFreq < 228.0f, "8253 PIT pitch accurate to A=440 Hz (16' = ~220 Hz)");
    check(maxVca > 0.25f, "CPU B ENV2 DAC S&H opened voice VCA");

    // Check stereo audio output energy & stereo chorus width
    float peakL = 0.0f, peakR = 0.0f, diffSum = 0.0f;
    for (int i = 0; i < 4096; ++i) {
        peakL = std::max(peakL, std::abs(bufL[i]));
        peakR = std::max(peakR, std::abs(bufR[i]));
        diffSum += std::abs(bufL[i] - bufR[i]);
    }
    std::printf("  Audio peak L=%.4f R=%.4f, stereo chorus delta=%.2f\n", peakL, peakR, diffSum);
    check(peakL > 0.05f && peakR > 0.05f && peakL <= 1.0f, "Audio output clean and audible");
    check(diffSum > 1.0f, "MN3009 BBD Stereo Chorus produces true L/R stereo spread");

    // 5. Release MIDI note and verify envelope decays
    board.sendMidiNoteOff(0, 69);
    for (int b = 0; b < 16; ++b) {
        board.processAudio(bufL.data(), bufR.data(), 4096, 1.0f);
    }
    float postPeak = 0.0f;
    for (int i = 0; i < 4096; ++i) postPeak = std::max(postPeak, std::abs(bufL[i]));
    std::printf("  Post-release tail peak=%.5f\n", postPeak);
    check(postPeak < peakL * 0.25f, "Note-off decays voice VCA cleanly");

    // 6. Test Local 61-key Keyboard ($8174 Keyscan Gate Array) + MIDI OUT forwarding
    board.drainMidiOut();
    board.setLocalKey(60, 100);
    board.runMilliseconds(30.0);
    auto midiOut = board.drainMidiOut();
    std::printf("  Local key C4 emitted %zu bytes on MIDI OUT\n", midiOut.size());
    check(!midiOut.empty(), "Local keyscan gate array triggered CPU A -> CPU B -> MIDI OUT");
    board.setLocalKey(60, 0);
    board.runMilliseconds(30.0);

    // 7. Test Hardware PG-800 Bit-Banged Serial Interface (change VCF Cutoff param 23 -> 120)
    board.sendPg800Param(23, 120);
    board.runMilliseconds(80.0);
    std::printf("  After PG-800 VCF FREQ=120: param[23]=%d, VFD=[%s]\n",
                board.getCurrentParamValue(23), board.getVfdText().c_str());
    check(board.getCurrentParamValue(23) == 120, "PG-800 serial interface updated CPU A VCF Cutoff to 120");

    // 8. Test Edit Mode & Parameter display on VFD
    board.tapButton(jx8p::JX8PBoard::Button::Edit, 40.0);
    board.runMilliseconds(120.0);
    std::printf("  VFD in EDIT mode: [%s]\n", board.getVfdText().c_str());
    check(board.getEditMode() == 7, "Front-panel EDIT button entered Parameter Edit mode");

    // 9. Test State Save / Restore round-trip
    auto state = board.saveState();
    check(state.size() > 4096, "saveState captured Internal SRAM + Cartridge RAM + live edit buffer");
    jx8p::JX8PBoard board2;
    board2.loadRoms(romA.data(), romA.size(), romB.data(), romB.size());
    check(board2.loadState(state.data(), state.size()), "loadState restored full synth state cleanly");
    check(board2.getCurrentParamValue(23) == 120, "Restored unsaved PG-800 edit parameter (VCF FREQ=120)");

    // 9b. Host automation floods the PG-800 port; the last value must still land
    for (int i = 0; i < 1500; ++i) board2.sendPg800Param(23, uint8_t((i * 37) & 0x7F));
    board2.sendPg800Param(23, 64);
    board2.runMilliseconds(3000.0);
    std::printf("  After 1500 PG-800 writes ending at 64: param[23]=%d\n", board2.getCurrentParamValue(23));
    check(board2.getCurrentParamValue(23) == 64, "PG-800 write flood keeps the last VCF Cutoff value");

    check(board.cpuA().trapCount == 0 && board.cpuB().illegalCount == 0,
          "Zero CPU traps or illegal opcodes across entire test run");

    // Regression JX8P-011: the host block size must not change the board output
    {
        auto render = [&](int blockSize) {
            jx8p::JX8PBoard b;
            b.setSampleRate(48000.0);
            b.loadRoms(romA.data(), romA.size(), romB.data(), romB.size());
            b.runMilliseconds(300.0);
            b.sendMidiNoteOn(0, 60, 100);
            std::vector<float> l(24000), r(24000);
            for (int p = 0; p < 24000; p += blockSize) b.processAudio(l.data() + p, r.data() + p, std::min(blockSize, 24000 - p), 1.0f);
            return l;
        };
        const auto ref = render(512);
        float peak = 0.0f, maxDiff = 0.0f;
        for (float x : ref) peak = std::max(peak, std::abs(x));
        for (int bs : { 1, 37, 100 }) {
            const auto out = render(bs);
            for (size_t i = 0; i < ref.size(); ++i) maxDiff = std::max(maxDiff, std::abs(out[i] - ref[i]));
        }
        std::printf("  Board block size 1/37/100 vs 512: peak=%.4f max diff=%.6f\n", peak, maxDiff);
        check(peak > 0.01f && maxDiff == 0.0f, "Board output does not depend on the host block size");
    }

    // Regression JX8P-014: the standalone TUNE and FINE pitch matches the firmware for all 128 values.
    // FINE is compared as the DCO2 to DCO1 interval, since the firmware note table is up to 1 cent off 12-TET.
    {
        jx8p::JX8PBoard fw;
        fw.setSampleRate(48000.0);
        fw.loadRoms(romA.data(), romA.size(), romB.data(), romB.size());
        fw.runMilliseconds(200.0);
        std::vector<float> l(960), r(960);
        double worstTune = 0.0, worstFine = 0.0;
        for (int byte : { 13, 19, 20 }) {
            const int note = byte == 20 ? 36 : 60;
            for (int v = 0; v < 128; ++v) {
                auto tone = jx8p::JX8PSysex::makeInitTone();
                tone[size_t(byte)] = uint8_t(v);
                fw.pushTone59ToHardware(tone);
                fw.runMilliseconds(20.0);
                fw.sendMidiNoteOn(0, uint8_t(note), 110);
                for (int i = 0; i < 5; ++i) fw.processAudio(l.data(), r.data(), 960, 1.0f);
                int voice = 0;
                for (int k = 0; k < 6; ++k) if (fw.analog().getShChannel(uint8_t(0xE0 + k)) > 100) voice = k;
                jx8p::JX8PStandaloneEngine sa;
                sa.setSampleRate(48000.0);
                sa.loadTone59(tone, 2, 0);
                sa.noteOn(note, 110);
                sa.processAudio(l.data(), r.data(), 64, 1.0f);
                const double sa1 = sa.analog().getPitDivider(0, 0), sa2 = sa.analog().getPitDivider(0, 1);
                const double fw1 = fw.analog().getPitDivider(voice, 0), fw2 = fw.analog().getPitDivider(voice, 1);
                if (byte == 13) worstTune = std::max(worstTune, std::abs(1200.0 * std::log2(fw1 / sa1)));
                if (byte == 19) worstTune = std::max(worstTune, std::abs(1200.0 * std::log2(fw2 / sa2)));
                if (byte == 20) worstFine = std::max(worstFine, std::abs(1200.0 * std::log2((fw2 / fw1) / (sa2 / sa1))));
                fw.sendMidiNoteOff(0, uint8_t(note));
                for (int i = 0; i < 3; ++i) fw.processAudio(l.data(), r.data(), 960, 1.0f);
            }
        }
        std::printf("  Standalone vs firmware, 128 values each: TUNE worst %.2f cents, FINE worst %.2f cents\n", worstTune, worstFine);
        check(worstTune < 1.0 && worstFine < 0.3, "Standalone TUNE and FINE match the firmware for all 128 values");
    }

    // Smooth 10 ms RMS release tail on Dual-CPU 6303+8031 ROM in both GATE (0) and ENV-2 (96) VCA modes
    {
        jx8p::JX8PBoard relBoard;
        relBoard.setSampleRate(48000.0);
        relBoard.loadRoms(romA.data(), romA.size(), romB.data(), romB.size());
        relBoard.runMilliseconds(250.0);
        const uint8_t modes[2] = { 0, 96 };
        std::vector<float> wl(480), wr(480);
        int mi = 0;
        while (mi < 2) {
            auto tone = jx8p::JX8PSysex::makeInitTone();
            tone[34] = 115;
            tone[43] = 0;
            tone[52] = 0;
            tone[54] = 127;
            tone[55] = 40;
            tone[58] = modes[mi];
            relBoard.pushTone59ToHardware(tone);
            relBoard.runMilliseconds(30.0);
            relBoard.sendMidiNoteOn(0, 60, 110);
            int hold = 0;
            while (hold < 18) {
                relBoard.processAudio(wl.data(), wr.data(), 480, 1.0f);
                ++hold;
            }
            relBoard.sendMidiNoteOff(0, 60);
            double firstRms = 0.0, lastRms = 0.0, prevRms = -1.0, maxDropDb = 0.0;
            int quietWins = 0;
            bool cliff = false;
            int w = 0;
            while (w < 120) {
                relBoard.processAudio(wl.data(), wr.data(), 480, 1.0f);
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
            std::printf("  ROM release (mode=%u): first=%.4f last=%.7f maxDrop=%.2f dB quietWins=%d\n",
                        modes[mi], firstRms, lastRms, maxDropDb, quietWins);
            check(firstRms > 0.03 && !cliff && maxDropDb < 12.0 && quietWins >= 2 && lastRms < 1.0e-6,
                  "JX-8P 6303+8031 ROM release fades smoothly through <-66 dB tail to silence");
            ++mi;
        }
    }

    // 10. DSP regressions: 8253 PIT reload 0 -> 65536, IR3R05 high-cutoff ZDF stability (1-G factor)
    {
        jx8p::JX8PAnalog an;
        an.setSampleRate(44100.0);
        an.write8253(0, 3, 0x36); // ch0, LSB+MSB
        an.write8253(0, 0, 0x00);
        an.write8253(0, 0, 0x00);
        check(an.getPitDivider(0, 0) == 65536u, "8253 PIT reload 0x0000 decodes to divisor 65536");

        // Set high cutoff (~8 kHz) and sub-oscillation resonance (kRes ~ 3.0 < 4.0) with zero osc input
        an.reset();
        an.setSampleRate(44100.0);
        auto setSh = [&](uint8_t ch, uint16_t val12) {
            an.writeMuxSelect(ch);
            an.writeDac12(uint8_t((val12 & 0x0F) << 4), uint8_t(val12 >> 4));
            an.writeShStrobe(true);
            an.writeShStrobe(false);
        };
        setSh(0xD6, 0);    // mix1 = 0
        setSh(0xD0, 0);    // voice 0 mix2 = 0
        setSh(0xD8, 3600); // voice 0 vcf ~8 kHz
        setSh(0xD7, 3600); // res -> kRes = (3600/4095)^2 * 3.92 = 3.03 < 4.0
        setSh(0xE0, 4095); // voice 0 vca = full
        setSh(0xE6, 4095); // master = full
        setSh(0xE7, 0);    // vcaLvl = full
        float l = 0, r = 0, tailPk = 0;
        for (int i = 0; i < 16000; ++i) {
            an.renderSample(l, r);
            if (i >= 8000) tailPk = std::max(tailPk, std::max(std::abs(l), std::abs(r)));
        }
        std::printf("  IR3R05 @ ~8kHz kRes=3.03 tailPeak=%.6f\n", tailPk);
        check(std::isfinite(tailPk) && tailPk < 0.005f, "IR3R05 must not prematurely self-oscillate at kRes=3.03 @ 8 kHz");

        // Regression: Intel8031 ORL/ANL C, bit must always fetch operand byte (no C++ short-circuit)
        uint8_t scRom[8] = { 0x72, 0x00, 0x82, 0x00, 0xA0, 0x00, 0xB0, 0x00 };
        jx8p::Intel8031 mcu;
        mcu.loadRom(scRom, sizeof(scRom));
        mcu.reset();
        mcu.PC = 0; mcu.PSW = 0x80; mcu.step(); const bool p1 = (mcu.PC == 2);
        mcu.PSW = 0x00; mcu.step(); const bool p2 = (mcu.PC == 4);
        mcu.PSW = 0x80; mcu.step(); const bool p3 = (mcu.PC == 6);
        mcu.PSW = 0x00; mcu.step(); const bool p4 = (mcu.PC == 8);
        check(p1 && p2 && p3 && p4, "Intel8031 ORL/ANL C, bit always consumes operand byte");

        // Regression: Intel 8253 counter-latch command (rw=0) must not overwrite rwMode
        jx8p::JX8PAnalog pit;
        pit.write8253(0, 3, 0x14); // ch0, rw=1 (LSB only), mode 2
        pit.write8253(0, 0, 100);
        const uint32_t d1 = pit.getPitDivider(0, 0);
        pit.write8253(0, 3, 0x00); // counter latch (rw=0)
        pit.write8253(0, 0, 200);
        const uint32_t d2 = pit.getPitDivider(0, 0);
        check(d1 == 100 && d2 == 200, "8253 counter-latch command preserves rwMode");
        pit.write8253(0, 0, 0); // Intel 8253 LSB-only loads 16-bit 0x0000 -> 65536 (matches MAME pit8253.cpp)
        check(pit.getPitDivider(0, 0) == 65536, "8253 LSB-only reload 0 maps to 65536");

        // Regression JX8P-001: CrossMod uses unipolar half-wave AM (carrier dominates sidebands)
        auto setupAnalogVoice = [](jx8p::JX8PAnalog& a, double sr, uint16_t div1, uint16_t div2,
                                   uint8_t portB, uint8_t portC) {
            a.reset();
            a.setSampleRate(sr);
            a.write8155(1, 0x88); // 8' / 8'
            a.write8155(2, portB);
            a.write8155(3, portC);
            a.write8253(0, 3, 0x36);
            a.write8253(0, 0, uint8_t(div1 & 0xFF));
            a.write8253(0, 0, uint8_t(div1 >> 8));
            a.write8253(2, 3, 0x36);
            a.write8253(2, 0, uint8_t(div2 & 0xFF));
            a.write8253(2, 0, uint8_t(div2 >> 8));
            auto sh = [&](uint8_t ch, uint16_t val12) {
                a.writeMuxSelect(ch);
                a.writeDac12(uint8_t((val12 & 0x0F) << 4), uint8_t(val12 >> 4));
                a.writeShStrobe(true);
                a.writeShStrobe(false);
            };
            sh(0xC0, 0x800); // DCO1 Pulse/Square selector
            sh(0xC8, 0x400); // DCO2 Saw selector
            sh(0xD6, 0);     // mix1 = 0 (isolate modulated DCO2)
            sh(0xD0, 4095);  // voice 0 mix2 = full
            sh(0xD8, 4095);  // vcf = wide open
            sh(0xD7, 0);     // res = 0
            sh(0xE0, 4095);  // voice 0 vca = full
            sh(0xE6, 4095);  // master = full
            sh(0xE7, 0);     // vcaLvl = full
        };
        auto dftMag = [](const std::vector<float>& sig, double freq, double sr) -> double {
            double re = 0.0, im = 0.0;
            const double w = 2.0 * 3.14159265358979323846 * freq / sr;
            for (size_t n = 0; n < sig.size(); ++n) {
                re += double(sig[n]) * std::cos(w * double(n));
                im += double(sig[n]) * std::sin(w * double(n));
            }
            return 2.0 * std::hypot(re, im) / double(sig.size());
        };
        {
            jx8p::JX8PAnalog xmodAn;
            constexpr double kSr = 48000.0;
            constexpr int kWarm = 4096;
            constexpr int kLen = 48000;
            // Port B: Chorus Off (0x40) | XMod::CrossMod (0x00); Port C: DCO1=Square(6), DCO2=Saw(5)
            setupAnalogVoice(xmodAn, kSr, 3333, 2273, 0x40, 0x2E);
            float tmpL = 0.0f, tmpR = 0.0f;
            for (int i = 0; i < kWarm; ++i) xmodAn.renderSample(tmpL, tmpR);
            std::vector<float> sig(kLen, 0.0f);
            bool xmodOk = true;
            for (int i = 0; i < kLen; ++i) {
                xmodAn.renderSample(tmpL, tmpR);
                if (!std::isfinite(tmpL) || std::abs(tmpL) > 1.0001f) xmodOk = false;
                sig[size_t(i)] = tmpL;
            }
            const double f1 = xmodAn.getVoiceFreqHz(0, 0);
            const double f2 = xmodAn.getVoiceFreqHz(0, 1);
            const double cMag = dftMag(sig, f2, kSr);
            const double sLo = dftMag(sig, f2 - f1, kSr);
            const double sHi = dftMag(sig, f2 + f1, kSr);
            const double csDb = 20.0 * std::log10(cMag / std::max(1e-9, 0.5 * (sLo + sHi)));
            std::printf("  XMOD CrossMod: c=%.4f s-=%.4f s+=%.4f c/s=%+.2f dB\n", cMag, sLo, sHi, csDb);
            check(xmodOk && csDb > 0.0, "XMod::CrossMod uses unipolar half-wave AM (carrier dominates sidebands)");

            // Sync2 combines hard sync with unipolar half-wave AM (quieter than ungated Sync1 and finite)
            auto measureRms = [&](uint8_t portB) -> float {
                setupAnalogVoice(xmodAn, kSr, 3333, 2273, portB, 0x2E);
                bool fin = true;
                double acc = 0.0;
                for (int i = 0; i < kWarm; ++i) xmodAn.renderSample(tmpL, tmpR);
                for (int i = 0; i < 16000; ++i) {
                    xmodAn.renderSample(tmpL, tmpR);
                    if (!std::isfinite(tmpL) || std::abs(tmpL) > 1.0001f) fin = false;
                    acc += double(tmpL) * double(tmpL);
                }
                return fin ? float(std::sqrt(acc / 16000.0)) : -1.0f;
            };
            const float rmsSync1 = measureRms(0x43); // Sync1
            const float rmsSync2 = measureRms(0x41); // Sync2 (Sync + unipolar AM)
            check(rmsSync1 > 0.1f && rmsSync2 > 0.05f && rmsSync2 < rmsSync1 * 0.85f,
                  "XMod::Sync2 applies unipolar AM gating on top of hard sync cleanly");
        }

        // Regression JX8P-008: IC32a gates the IC33 DCO2 prescaler with 8155 TIMER OUT (Service Manual p. 28)
        {
            jx8p::JX8PAnalog swallowAn;
            constexpr double kSr = 48000.0;
            setupAnalogVoice(swallowAn, kSr, 2272, 2251, 0x42, 0x2D);
            const double expectedHz = 1.0e6 / 2251.0 * (1.0 - 1.0 / 102.0);
            float l = 0.0f, r = 0.0f, prev = 0.0f;
            for (int i = 0; i < 4800; ++i) swallowAn.renderSample(l, r);
            double first = -1.0, last = -1.0;
            int crossings = 0;
            bool armed = false;
            for (int i = 0; i < 96000; ++i) {
                swallowAn.renderSample(l, r);
                if (l < -0.1f) armed = true;
                if (armed && prev < 0.0f && l >= 0.0f) {
                    last = double(i - 1) + double(prev / (prev - l));
                    if (first < 0.0) first = last;
                    ++crossings;
                    armed = false;
                }
                prev = l;
            }
            const double audioHz = double(crossings - 1) * kSr / (last - first);
            const double telemetryHz = swallowAn.getVoiceFreqHz(0, 1);
            std::printf("  DCO2 pulse swallow: telemetry=%.3f Hz audio=%.3f Hz expected=%.3f Hz\n", telemetryHz, audioHz, expectedHz);
            check(std::abs(telemetryHz - expectedHz) < 0.01 && std::abs(audioHz - expectedHz) < 0.05,
                  "DCO2 clock drops 1 pulse per 8155 timer count");
        }

        // Regression JX8P-009: the VCF CV is 320 DAC codes per octave. VCF KEY 83 (= 100%, owner's manual p. 17)
        // adds 320 codes per octave, and the Service Manual p. 10 test tone puts VCF FREQ 54 (2240) on A4.
        {
            jx8p::JX8PAnalog vcfAn;
            constexpr double kSr = 48000.0;
            auto setSh = [&](uint8_t ch, uint16_t val12) {
                vcfAn.writeMuxSelect(ch);
                vcfAn.writeDac12(uint8_t((val12 & 0x0F) << 4), uint8_t(val12 >> 4));
                vcfAn.writeShStrobe(true);
                vcfAn.writeShStrobe(false);
            };
            auto fundamental = [&](uint16_t div, uint16_t vcf12) {
                setupAnalogVoice(vcfAn, kSr, div, div, 0x42, 0x2D);
                setSh(0xD0, 400); // Low mix2 keeps the tanh stages linear
                setSh(0xD8, vcf12);
                float l = 0.0f, r = 0.0f;
                int w = 0;
                while (w < 4800) {
                    vcfAn.renderSample(l, r);
                    ++w;
                }
                std::vector<float> sig(9600);
                std::for_each(sig.begin(), sig.end(), [&](float& s) { vcfAn.renderSample(s, r); });
                return dftMag(sig, vcfAn.getVoiceFreqHz(0, 1), kSr);
            };
            // At f = fc each of the 4 poles gives -3.01 dB
            const double a4Db = 20.0 * std::log10(fundamental(2251, 2240) / fundamental(2251, 4095));
            const double a5Db = 20.0 * std::log10(fundamental(1125, 2560) / fundamental(1125, 4095));
            std::printf("  VCF CV scale: A4 at 2240 = %.2f dB, A5 at 2560 = %.2f dB (want -12.04)\n", a4Db, a5Db);
            check(std::abs(a4Db + 12.04) < 0.3 && std::abs(a5Db + 12.04) < 0.3,
                  "VCF CV is 320 codes per octave with FREQ 54 on A4");
        }

        // Regression JX8P-010: chorus LFO rate from IC26 (Service Manual p. 28). The R58/R57 Schmitt trigger and
        // the R60/R61/C62 integrator give 1.14 Hz with Q11 off (Chorus II) and 0.72 Hz with Q11 on (Chorus I).
        {
            jx8p::JX8PAnalog lfoAn;
            auto measureLfoHz = [&](uint8_t portB) {
                setupAnalogVoice(lfoAn, 48000.0, 10000, 10000, portB, 0x2D);
                // VCF at 99 Hz makes the 99 Hz DCO2 saw almost a sine
                lfoAn.writeMuxSelect(0xD8);
                lfoAn.writeDac12(uint8_t((1551 & 0x0F) << 4), uint8_t(1551 >> 4));
                lfoAn.writeShStrobe(true);
                lfoAn.writeShStrobe(false);
                // R - L removes the dry path. It is 0 when the anti-phase LFOs cross, 2 times per cycle.
                std::vector<double> rms;
                float l = 0.0f, r = 0.0f;
                for (int w = 0; w < 1000; ++w) {
                    double acc = 0.0;
                    for (int i = 0; i < 480; ++i) {
                        lfoAn.renderSample(l, r);
                        acc += double(r - l) * double(r - l);
                    }
                    rms.push_back(std::sqrt(acc / 480.0));
                }
                const double peak = *std::max_element(rms.begin(), rms.end());
                int count = 0, first = -1, last = -1;
                for (int w = 1; w + 1 < 1000; ++w) {
                    if (rms[size_t(w)] < 0.3 * peak && rms[size_t(w)] <= rms[size_t(w - 1)] && rms[size_t(w)] < rms[size_t(w + 1)]
                        && (last < 0 || w - last > 20)) {
                        if (first < 0) first = w;
                        last = w;
                        ++count;
                    }
                }
                return double(count - 1) / (2.0 * 0.01 * double(last - first));
            };
            const double chorus1Hz = measureLfoHz(0x02);
            const double chorus2Hz = measureLfoHz(0x82);
            std::printf("  Chorus LFO: I=%.3f Hz II=%.3f Hz (want 0.72, 1.14)\n", chorus1Hz, chorus2Hz);
            check(std::abs(chorus1Hz - 0.72) < 0.02 && std::abs(chorus2Hz - 1.14) < 0.03,
                  "Chorus LFO runs at 0.72 Hz (I) and 1.14 Hz (II)");
        }

        // Regression JX8P-004: the VCA follows the VCF. A closed VCA must not freeze VCF state.
        {
            jx8p::JX8PAnalog levelGated, vcaGated;
            auto setSh = [](jx8p::JX8PAnalog& a, uint8_t ch, uint16_t val12) {
                a.writeMuxSelect(ch);
                a.writeDac12(uint8_t((val12 & 0x0F) << 4), uint8_t(val12 >> 4));
                a.writeShStrobe(true);
                a.writeShStrobe(false);
            };
            // Chorus Off, HPF 0, XMod Off. DCO2 Saw at 300 Hz into a 228 Hz VCF.
            const std::array<jx8p::JX8PAnalog*, 2> pair{ &levelGated, &vcaGated };
            std::for_each(pair.begin(), pair.end(), [&](jx8p::JX8PAnalog* a) {
                setupAnalogVoice(*a, 48000.0, 3333, 3333, 0x42, 0x2D);
                setSh(*a, 0xD8, 1937);
            });
            setSh(levelGated, 0xE7, 4095);
            setSh(vcaGated, 0xE0, 0);
            float l = 0.0f, r = 0.0f, rL = 0.0f, rR = 0.0f;
            int warm = 0;
            while (warm < 48000) {
                levelGated.renderSample(l, r);
                vcaGated.renderSample(rL, rR);
                ++warm;
            }
            setSh(levelGated, 0xE7, 0);
            setSh(vcaGated, 0xE0, 4095);
            float maxDiff = 0.0f, peak = 0.0f;
            int checkIdx = 0;
            while (checkIdx < 480) {
                levelGated.renderSample(l, r);
                vcaGated.renderSample(rL, rR);
                maxDiff = std::max(maxDiff, std::abs(l - rL));
                peak = std::max(peak, std::abs(l));
                ++checkIdx;
            }
            std::printf("  VCA reopen after 1 s closed: peak=%.4f maxDiff=%.6f\n", peak, maxDiff);
            check(peak > 0.01f && maxDiff < 1.0e-5f,
                  "Closed VCA keeps the VCF running (onset matches level-gated reference)");

            // Regression JX8P-005: IC50/IC58 HPF filters the voice sum after the VCAs (Service Manual p. 28).
            // After the master ramp settles, HPF 3 output must match HPF 2 output through H3(z) / H2(z).
            jx8p::JX8PAnalog hpfOn, hpfOff;
            setupAnalogVoice(hpfOn, 48000.0, 3333, 3333, 0x72, 0x2D);
            setupAnalogVoice(hpfOff, 48000.0, 3333, 3333, 0x62, 0x2D);
            const float alpha2 = float(std::exp(-2.0 * 3.14159265358979323846 * 225.8 / 48000.0));
            const float alpha = float(std::exp(-2.0 * 3.14159265358979323846 * 720.5 / 48000.0));
            float prevIn = 0.0f, prevOut = 0.0f, hpfDiff = 0.0f, hpfPeak = 0.0f;
            int i = 0;
            while (i < 9600) {
                hpfOn.renderSample(l, r);
                hpfOff.renderSample(rL, rR);
                const float ref = alpha * prevOut + (1.0f + alpha) / (1.0f + alpha2) * (rL - alpha2 * prevIn);
                prevIn = rL;
                prevOut = ref;
                if (i >= 4800) {
                    hpfDiff = std::max(hpfDiff, std::abs(l - ref));
                    hpfPeak = std::max(hpfPeak, std::abs(l));
                }
                ++i;
            }
            std::printf("  HPF 3 vs HPF 2 + H3/H2: peak=%.4f maxDiff=%.6f\n", hpfPeak, hpfDiff);
            check(hpfPeak > 0.05f && hpfDiff < 1.0e-5f, "HPF acts on the summed voice output after the VCAs");

            // Regression JX8P-006: R83 = R85 = R87 = 47k, so the HPF passband gain is 1.
            // HPF 2/3 response, relative to HPF 0, must match s / (s + wc) / T0(s) within 0.05 dB.
            auto shelfDb = [](double f) {
                const std::complex<double> s(0.0, 2.0 * 3.14159265358979323846 * f);
                const auto h1 = (1.0 + s * 2.209e-3) / (1.0 + s * 2.679e-3);
                return 20.0 * std::log10(std::abs(1.0 + 0.47 * h1 * (1.0 + (100.0 / 47.0) / (1.0 + s * 2.2e-3))));
            };
            float worstDb = 0.0f;
            const std::array<double, 2> srs{ 48000.0, 96000.0 };
            const std::array<uint8_t, 2> portBs{ 0x62, 0x72 };
            const std::array<int, 4> harms{ 1, 3, 10, 30 };
            std::for_each(srs.begin(), srs.end(), [&](double sr) {
                std::for_each(portBs.begin(), portBs.end(), [&](uint8_t portB) {
                    const double fc = (portB == 0x62) ? 225.7 : 720.5;
                    setupAnalogVoice(hpfOn, sr, 3100, 3100, portB, 0x2D);
                    setupAnalogVoice(hpfOff, sr, 3100, 3100, 0x42, 0x2D);
                    hpfOn.write8155(4, 125);
                    hpfOff.write8155(4, 125);
                    std::vector<float> on(9600), off(9600);
                    int s = 0;
                    while (s < 9600) {
                        hpfOn.renderSample(l, r);
                        hpfOff.renderSample(rL, rR);
                        ++s;
                    }
                    s = 0;
                    while (s < 9600) {
                        hpfOn.renderSample(on[size_t(s)], r);
                        hpfOff.renderSample(off[size_t(s)], rR);
                        ++s;
                    }
                    std::for_each(harms.begin(), harms.end(), [&](int k) {
                        const double f = 320.0 * k;
                        const double gotDb = 20.0 * std::log10(dftMag(on, f, sr) / dftMag(off, f, sr));
                        const double wantDb = -10.0 * std::log10(1.0 + (fc / f) * (fc / f)) - shelfDb(f);
                        worstDb = std::max(worstDb, float(std::abs(gotDb - wantDb)));
                    });
                });
            });
            std::printf("  HPF 2/3 vs s/(s+wc): worst error=%.3f dB\n", worstDb);
            check(worstDb < 0.05f, "HPF 2/3 passband matches s/(s+wc) within 0.05 dB");

            // Regression JX8P-007: HPF 0 is the Y0 bass-boost shelf (R77/R79/R86/C111/C115 + IC58a).
            // Measure HPF 0 against HPF 3, then remove the 720.5 Hz HPF response. DCO2 is a 10 Hz saw.
            float worstShelfDb = 0.0f;
            const std::array<double, 5> shelfFreqs{ 10.0, 70.0, 230.0, 1000.0, 5000.0 };
            std::for_each(srs.begin(), srs.end(), [&](double sr) {
                setupAnalogVoice(hpfOn, sr, 50000, 50000, 0x42, 0x2D);
                setupAnalogVoice(hpfOff, sr, 50000, 50000, 0x72, 0x2D);
                hpfOn.write8155(1, 0x00);
                hpfOff.write8155(1, 0x00);
                hpfOn.write8155(4, 0);
                hpfOn.write8155(5, 0);
                hpfOff.write8155(4, 0);
                hpfOff.write8155(5, 0);
                const size_t len = size_t(sr);
                std::vector<float> on(len), off(len);
                size_t idx = 0;
                while (idx < len / 2) {
                    hpfOn.renderSample(l, r);
                    hpfOff.renderSample(rL, rR);
                    ++idx;
                }
                idx = 0;
                while (idx < len) {
                    hpfOn.renderSample(on[idx], r);
                    hpfOff.renderSample(off[idx], rR);
                    ++idx;
                }
                std::for_each(shelfFreqs.begin(), shelfFreqs.end(), [&](double f) {
                    const double hpf3Db = -10.0 * std::log10(1.0 + (720.5 / f) * (720.5 / f));
                    const double gotDb = 20.0 * std::log10(dftMag(on, f, sr) / dftMag(off, f, sr)) + hpf3Db;
                    worstShelfDb = std::max(worstShelfDb, float(std::abs(gotDb - shelfDb(f))));
                });
            });
            std::printf("  HPF 0 vs Y0 shelf |T0|: worst error=%.3f dB\n", worstShelfDb);
            check(worstShelfDb < 0.1f, "HPF 0 matches the Y0 bass-boost shelf within 0.1 dB");
        }

        // Regression JX8P-002: BBD chorus pre/post 4-pole LPF, dry-path independence, SR sweep, reset
        {
            jx8p::JX8PAnalog chAn;
            constexpr double kSr = 48000.0;
            constexpr int kWarm = 4096;
            constexpr int kLen = 4096;
            // 15 kHz Saw (div = 67 @ 1 MHz -> 14925 Hz) with wide-open VCF
            auto renderPair = [&](uint8_t portB, std::vector<float>& oL, std::vector<float>& oR) {
                setupAnalogVoice(chAn, kSr, 67, 67, portB, 0x2D);
                float l = 0.0f, r = 0.0f;
                for (int i = 0; i < 16000; ++i) chAn.renderSample(l, r);
                oL.resize(kLen); oR.resize(kLen);
                for (int i = 0; i < kLen; ++i) chAn.renderSample(oL[size_t(i)], oR[size_t(i)]);
            };
            std::vector<float> dryL, dryR, chL, chR;
            renderPair(0x42, dryL, dryR); // Chorus Off
            renderPair(0x82, chL, chR);   // Chorus II (targetWet = 0.60, dryGain = 0.85)
            std::vector<float> wetL(kLen);
            for (int i = 0; i < kLen; ++i) wetL[size_t(i)] = (chL[size_t(i)] - 0.85f * dryL[size_t(i)]) / 0.60f;
            // Measure total wet RMS vs dry RMS (immune to LFO Doppler shift spreading energy off a single DFT bin)
            double drySq = 0.0, wetSq = 0.0;
            for (int i = 0; i < kLen; ++i) {
                drySq += double(dryL[size_t(i)]) * double(dryL[size_t(i)]);
                wetSq += double(wetL[size_t(i)]) * double(wetL[size_t(i)]);
            }
            const double dryRms = std::sqrt(drySq / double(kLen));
            const double wetRms = std::sqrt(wetSq / double(kLen));
            const double attDb = 20.0 * std::log10(dryRms / std::max(1e-9, wetRms));
            const double f15 = chAn.getVoiceFreqHz(0, 1);
            std::printf("  BBD Chorus II @ %.0f Hz dryRms=%.4f wetRms=%.5f att=%.2f dB\n", f15, dryRms, wetRms, attDb);
            check(dryRms > 0.05 && attDb > 18.0, "MN3009 pre/post 4-pole LPF attenuates >12 kHz wet signal by >18 dB");

            // Dry path must stay linear (uncompressed by chorus-only limiter) when Chorus is Off
            auto measureDryPeak = [&](uint16_t master12) -> float {
                setupAnalogVoice(chAn, kSr, 2273, 2273, 0x42, 0x2D);
                chAn.writeMuxSelect(0xE6);
                chAn.writeDac12(uint8_t((master12 & 0x0F) << 4), uint8_t(master12 >> 4));
                chAn.writeShStrobe(true);
                chAn.writeShStrobe(false);
                float l = 0.0f, r = 0.0f, pk = 0.0f;
                for (int i = 0; i < kWarm; ++i) chAn.renderSample(l, r);
                for (int i = 0; i < 2048; ++i) {
                    chAn.renderSample(l, r);
                    pk = std::max(pk, std::abs(l));
                }
                return pk;
            };
            const float pkHalf = measureDryPeak(2048);
            const float pkFull = measureDryPeak(4095);
            const float ratio = pkFull / std::max(1e-6f, pkHalf);
            std::printf("  Dry path linearity (master full/half)=%.4f\n", ratio);
            check(std::abs(ratio - (4095.0f / 2048.0f)) < 0.02f,
                  "Dry path remains unmodified by chorus-only limiter when Chorus is Off");

            // Stereo spread + finite across 44.1 / 48 / 96 / 384 kHz
            bool srSweepOk = true;
            for (double sr : { 44100.0, 48000.0, 96000.0, 384000.0 }) {
                setupAnalogVoice(chAn, sr, 2273, 2273, 0x82, 0x2D); // Chorus II
                float l = 0.0f, r = 0.0f, delta = 0.0f;
                for (int i = 0; i < 4096; ++i) chAn.renderSample(l, r);
                for (int i = 0; i < 4096; ++i) {
                    chAn.renderSample(l, r);
                    if (!std::isfinite(l) || !std::isfinite(r) || std::abs(l) > 1.0001f || std::abs(r) > 1.0001f)
                        srSweepOk = false;
                    delta += std::abs(l - r);
                }
                if (delta < 0.1f) srSweepOk = false;
            }
            check(srSweepOk, "BBD Chorus stereo spread intact and finite across 44.1/48/96/384 kHz");

            // reset() zeroes all chorus filter states
            chAn.reset();
            chAn.setSampleRate(48000.0);
            chAn.write8155(2, 0x82); // Chorus II enabled, all VCAs 0
            float rstPk = 0.0f;
            for (int i = 0; i < 256; ++i) {
                float l = 0.0f, r = 0.0f;
                chAn.renderSample(l, r);
                rstPk = std::max(rstPk, std::max(std::abs(l), std::abs(r)));
            }
            check(rstPk == 0.0f, "JX8PAnalog::reset() zeroes all BBD chorus pre/post filter states");
        }

        // Regression JX8P-003: reject incompatible v3.1 IRQ1 vector / shifted bank offsets without mutating SRAM
        {
            jx8p::JX8PBoard rejBoard;
            auto badA = romA;
            badA[0x3FF8] = 0xED;
            badA[0x3FF9] = 0x22;
            badA[0x3121] = 0x00;
            const auto patchBefore = rejBoard.patchRam();
            const auto cartBefore = rejBoard.cartRam();
            check(jx8p::JX8PBoard::isValidCpuARom(romA.data(), romA.size()),
                  "isValidCpuARom accepts valid v2.1 CPU A ROM");
            check(!jx8p::JX8PBoard::isValidCpuARom(badA.data(), badA.size()),
                  "isValidCpuARom rejects v3.1-style IRQ1/bank-offset CPU A ROM");
            check(!rejBoard.loadRoms(badA.data(), badA.size(), romB.data(), romB.size()),
                  "JX8PBoard::loadRoms rejects v3.1-style CPU A ROM");
            check(rejBoard.patchRam() == patchBefore && rejBoard.cartRam() == cartBefore,
                  "Rejected loadRoms leaves patchRam_ and cartRam_ untouched");
        }
    }

    std::printf("=== Result: %d failure(s) ===\n", gFails);
    return gFails == 0 ? 0 : 1;
}
