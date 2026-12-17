/* SPDX-License-Identifier: MPL-2.0 */
#include "hw/JX8PBoard.h"
#include <cmath>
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
              "Authentic Roland firmware version banner ' 2.1   DEC 04/84' displayed");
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
    check(diffSum > 1.0f, "Roland BBD Stereo Chorus produces true L/R stereo spread");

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

    check(board.cpuA().trapCount == 0 && board.cpuB().illegalCount == 0,
          "Zero CPU traps or illegal opcodes across entire test run");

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
    }

    std::printf("=== Result: %d failure(s) ===\n", gFails);
    return gFails == 0 ? 0 : 1;
}
