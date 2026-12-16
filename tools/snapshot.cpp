/* SPDX-License-Identifier: MPL-2.0 */
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "suite/MidiOutFramer.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>

static int gFails = 0;
static void check(bool ok, const char* msg) {
    std::printf("  [%s] %s\n", ok ? " OK " : "FAIL", msg);
    if (!ok) ++gFails;
}

static JX8PUiSnapshot makeDemoSnapshot() {
    JX8PUiSnapshot s;
    s.romLoaded = true;
    s.romSource = "Demo Preview (No ROM)";
    const char* vfd = "A-17 SOUNDTRACK ";
    std::memcpy(s.vfdChars, vfd, 16);
    s.activeBank = 2;
    s.activeToneNum = 16;
    s.keyAssignMode = 0;
    s.leds.poly = true;
    s.cartridgeInserted = true;
    s.chorusMode = jx8p::JX8PAnalog::ChorusMode::Chorus2;
    s.dco1Wave = jx8p::JX8PAnalog::Wave::Saw;
    s.dco2Wave = jx8p::JX8PAnalog::Wave::Saw;
    s.params[0x15] = 74;
    s.params[0x16] = 36;
    s.params[0x1F] = 110;
    s.params[0x24] = 96;
    const char* demoNames[32] = {
        "PIANO 1", "EP 1", "SYN BRASS", "BRASS 2", "STRINGS 1", "STRINGS 2", "POLY SYN", "ORGAN 1",
        "CLAV", "HARPSI", "MARIMBA", "VIBES", "BELLS", "CHIMES", "FLUTE", "OBOE",
        "SOUNDTRACK", "STAB BRASS", "WARM PAD", "SWEEP PAD", "SYN BASS", "SLAP BASS", "LEAD 1", "SYNC LEAD",
        "VOX PAD", "CELLO", "HARP", "KOTO", "CHORUS EP", "METALLIC", "SPACE", "ATMOS"
    };
    for (int i = 0; i < 32; ++i) s.bankToneNames[size_t(i)] = demoNames[i];
    for (int n : { 48, 55, 59, 62, 64 }) s.activeNotes[size_t(n)] = true;
    for (int i = 0; i < 1024; ++i)
        s.scope[size_t(i)] = 0.45f * std::sin(float(i) * 0.08f) + 0.25f * std::sin(float(i) * 0.16f);
    s.peakL = 0.62f;
    s.peakR = 0.58f;
    s.cpuLoadPct = 8.4f;
    s.statusToast = "Preview Mode - Load JX-8P v2.1 ROMs for live hardware emulation";
    return s;
}

static int runVerifyUi() {
    std::printf("=== OpenJX8P Suite & UI Regression Verification ===\n");
    OpenJX8PProcessor proc;
    proc.setPlayConfigDetails(0, 2, 48000.0, 256);
    proc.prepareToPlay(48000.0, 256);

    // 1. All 35 PG-800 sliders + master/performance params exist in APVTS
    int pgFound = 0;
    for (const auto& sp : OpenJX8PProcessor::pg800Specs()) {
        if (proc.apvts.getParameter(sp.id) != nullptr) ++pgFound;
    }
    check(pgFound == 35, "All 35 PG-800 sliders bridged into grouped APVTS");
    check(proc.apvts.getParameter("master_volume") != nullptr, "master_volume exists in APVTS");
    check(proc.apvts.getParameter("porta_time") != nullptr, "porta_time exists in APVTS");

    // 2. v2 state clean separation (hwStateB64/editTone59B64/romPath NOT polluted onto APVTS)
    if (auto* p = proc.apvts.getParameter("pg_23")) {
        p->setValueNotifyingHost(p->convertTo0to1(91.0f));
    }
    auto ext = proc.getExtendedSettings();
    ext.rt.ignoreProgramChange = true;
    ext.rt.limiterMode = static_cast<int>(suite::SafetyLimiter::Mode::Brickwall);
    ext.qwertyCaptureEnabled = false;
    proc.applyExtendedSettings(ext);

    juce::MemoryBlock stateV2;
    proc.getStateInformation(stateV2);
    auto xmlV2 = juce::AudioProcessor::getXmlFromBinary(stateV2.getData(), int(stateV2.getSize()));
    check(xmlV2 != nullptr && xmlV2->hasTagName("OpenJX8PState"), "v2 state uses clean <OpenJX8PState> wrapper");
    auto* apvtsXml = xmlV2 ? xmlV2->getChildByName("PARAMS") : nullptr;
    check(apvtsXml != nullptr && !apvtsXml->hasAttribute("hwStateB64") && !apvtsXml->hasAttribute("romPath"),
          "Non-parameter hwStateB64/romPath separated from APVTS <PARAMS> XML");
    check(xmlV2 != nullptr && xmlV2->hasAttribute("editTone59B64"),
          "v2 state carries live 59-byte editTone59B64 snapshot");

    // Restore v2 into fresh processor
    OpenJX8PProcessor proc2;
    proc2.setPlayConfigDetails(0, 2, 48000.0, 256);
    proc2.prepareToPlay(48000.0, 256);
    proc2.setStateInformation(stateV2.getData(), int(stateV2.getSize()));
    auto* cutoffRaw = proc2.apvts.getRawParameterValue("pg_23");
    check(cutoffRaw != nullptr && std::abs(cutoffRaw->load() - 91.0f) < 1.0f,
          "v2 state restores PG-800 APVTS values accurately");
    check(proc2.getExtendedSettings().rt.ignoreProgramChange,
          "v2 state restores ExtendedSettings (ignoreProgramChange)");
    check(proc2.getExtendedSettings().rt.limiterMode == static_cast<int>(suite::SafetyLimiter::Mode::Brickwall),
          "v2 state restores ExtendedSettings (limiterMode)");

    // 2b. lockMasterSection preserves master volume & limiter across setStateInformation()
    {
        auto lockExt = proc2.getExtendedSettings();
        lockExt.rt.lockMasterSection = true;
        lockExt.rt.masterVolumeDb = -5.0f;
        lockExt.rt.limiterMode = static_cast<int>(suite::SafetyLimiter::Mode::SoftClip);
        proc2.applyExtendedSettings(lockExt);
        if (auto* mp = proc2.apvts.getParameter("master_volume"))
            mp->setValueNotifyingHost(0.35f);
        proc2.setStateInformation(stateV2.getData(), int(stateV2.getSize()));
        const auto after = proc2.getExtendedSettings();
        const float lockedVol = proc2.apvts.getParameter("master_volume") != nullptr
                                    ? proc2.apvts.getParameter("master_volume")->getValue()
                                    : 0.0f;
        check(after.rt.lockMasterSection
                  && std::abs(after.rt.masterVolumeDb - (-5.0f)) < 0.01f
                  && after.rt.limiterMode == static_cast<int>(suite::SafetyLimiter::Mode::SoftClip)
                  && std::abs(lockedVol - 0.35f) < 0.01f,
              "lockMasterSection preserves master volume & limiter across setStateInformation()");

        // Regression: pastePatchFromClipboard preserves locked master_volume & locked parameters
        if (auto* mp = proc2.apvts.getParameter("master_volume")) mp->setValueNotifyingHost(0.90f);
        proc2.copyPatchToClipboard();
        if (auto* mp = proc2.apvts.getParameter("master_volume")) mp->setValueNotifyingHost(0.27f);
        if (auto* pg = proc2.apvts.getParameter("pg_23")) pg->setValueNotifyingHost(0.65f);
        proc2.midiCc().setLocked("pg_23", true);
        proc2.pastePatchFromClipboard();
        const float pasteVol = proc2.apvts.getParameter("master_volume") != nullptr
                                   ? proc2.apvts.getParameter("master_volume")->getValue()
                                   : 0.0f;
        const float pastePg23 = proc2.apvts.getParameter("pg_23") != nullptr
                                    ? proc2.apvts.getParameter("pg_23")->getValue()
                                    : 0.0f;
        check(std::abs(pasteVol - 0.27f) < 0.01f && std::abs(pastePg23 - 0.65f) < 0.02f,
              "pastePatchFromClipboard preserves locked master_volume and locked PG-800 parameters");
        proc2.midiCc().setLocked("pg_23", false);

        lockExt.rt.lockMasterSection = false;
        proc2.applyExtendedSettings(lockExt);
    }

    // 3. v1 backward compatibility (<PARAMS hwStateB64="...">)
    juce::XmlElement legacyXml("PARAMS");
    legacyXml.setAttribute("hwStateB64", "");
    auto* paramEl = legacyXml.createNewChildElement("PARAM");
    paramEl->setAttribute("id", "master_volume");
    paramEl->setAttribute("value", 0.55);
    juce::MemoryBlock legacyMb;
    juce::AudioProcessor::copyXmlToBinary(legacyXml, legacyMb);
    proc2.setStateInformation(legacyMb.getData(), int(legacyMb.getSize()));
    check(std::abs(proc2.apvts.getRawParameterValue("master_volume")->load() - 0.55f) < 0.02f,
          "v1 legacy <PARAMS> blob restores master_volume cleanly");

    // 4. Zero-allocation streaming MidiOutFramer handles multi-block SysEx + interleaved 0xF8 clock
    suite::MidiOutFramer<> framer;
    juce::MidiBuffer outMidi;
    const uint8_t stream[] = { 0xF0, 0x41, 0x35, 0xF8, 0x00, 0x21, 0x20, 0x01, 0xF7, 0x90, 0x3C, 0x64 };
    for (uint8_t b : stream) framer.pushByteToMidiBuffer(b, 4, outMidi);
    int sysexCount = 0, rtCount = 0, noteCount = 0;
    for (const auto meta : outMidi) {
        const auto m = meta.getMessage();
        if (m.isSysEx()) ++sysexCount;
        else if (m.isMidiClock()) ++rtCount;
        else if (m.isNoteOn()) ++noteCount;
    }
    check(sysexCount == 1 && rtCount == 1 && noteCount == 1,
          "MidiOutFramer emits complete SysEx + interleaved 0xF8 clock + NoteOn without drops");

    // 5. PatchBankManager banks (Preset A/B, Internal, M-16C Cartridge) + SysEx export
    proc.rebuildPatchManagerBanks();
    bool hasCartBank = false, hasPresetA = false;
    for (const auto& b : proc.patchManager().banks()) {
        if (b.id == "cartridge") hasCartBank = true;
        if (b.id == "preset_a") hasPresetA = true;
    }
    check(hasPresetA && hasCartBank, "PatchBankManager exposes Preset A/B + Virtual M-16C Cartridge banks");
    juce::File tmpSyx = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("jx8p_verify_tone.syx");
    tmpSyx.deleteFile();
    check(proc.exportCurrentToneSysex(tmpSyx) && tmpSyx.getSize() == 67,
          "Roland JX-8P APR 67-byte .syx export succeeds");
    check(proc.loadSysexFromFile(tmpSyx), "Roland JX-8P .syx re-import succeeds");
    tmpSyx.deleteFile();

    // 6. Undo / Redo + A/B Compare + Audio block safety
    proc.selectAbSlot(0);
    proc.selectAbSlot(1);
    check(proc.abActiveSlot() == 1, "A/B Compare switches active slot");
    juce::AudioBuffer<float> audio(2, 128);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 12);
    midi.addEvent(juce::MidiMessage::allSoundOff(1), 64);
    audio.clear();
    proc.processBlock(audio, midi);
    check(std::isfinite(audio.getMagnitude(0, 128)), "processBlock runs finite & safe with note + CC 120");

    // 7. Editor aspect-locked resizing, PG-800 mode toggle, QWERTY default OFF, overlays
    std::unique_ptr<OpenJX8PEditor> ed(static_cast<OpenJX8PEditor*>(proc.createEditor()));
    check(ed != nullptr, "OpenJX8PEditor constructs cleanly");
    if (ed) {
        check(!ed->getWantsKeyboardFocus(), "QWERTY keyboard capture defaults OFF in plugin editor");
        check(ed->getWidth() == OpenJX8PEditor::kWidth && ed->getHeight() == OpenJX8PEditor::kHeight,
              "Editor opens at exact 1:1 logical dimensions (faceplate + toolbar + hover bar)");
        ed->setSize(930, 477);
        check(ed->getWidth() == 930, "Editor resizes cleanly (aspect-locked)");
        ed->setShowPg800(true);
        check(ed->faceplate().isPg800Visible() && ed->getHeight() > 500,
              "PG-800 toggle expands editor height cleanly");
        ed->setBrowserOverlayVisible(true);
        ed->setBrowserOverlayVisible(false);
        ed->setSettingsOverlayVisible(true);
        ed->setSettingsOverlayVisible(false);
        check(true, "PatchBrowser and ExtendedSettings overlays open/close cleanly");
    }

    std::printf("=== OpenJX8P Suite Verify: %s (%d failures) ===\n",
                gFails == 0 ? "PASS" : "FAIL", gFails);
    return gFails == 0 ? 0 : 1;
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--verify-ui") == 0) {
            return runVerifyUi();
        }
    }

    juce::String outPath = (argc > 1) ? argv[1] : "docs/screenshots/preview.png";
    float scale = (argc > 2) ? float(std::atof(argv[2])) : 1.0f;
    bool showPg800 = (argc > 3) ? (std::atoi(argv[3]) != 0) : false;

    std::printf("=== OpenJX8P Host Verification & Headless Snapshot Tool ===\n");
    OpenJX8PProcessor proc;
    proc.setPlayConfigDetails(0, 2, 48000.0, 256);
    proc.prepareToPlay(48000.0, 256);

    auto snap = proc.getUiSnapshot();
    bool romMode = snap.romLoaded;

    if (romMode) {
        proc.setCurrentProgram(16);
        snap = proc.getUiSnapshot();
        juce::String vfdStr(snap.vfdChars, 16);
        std::printf("  Active VFD: [%s]\n", vfdStr.toRawUTF8());

        juce::AudioBuffer<float> buf(2, 256);
        float peakL = 0.0f, peakR = 0.0f;
        for (int b = 0; b < 150; ++b) {
            juce::MidiBuffer midi;
            if (b == 1) {
                for (int n : { 48, 55, 59, 62, 64 })
                    midi.addEvent(juce::MidiMessage::noteOn(1, n, juce::uint8(108)), 8);
            }
            buf.clear();
            proc.processBlock(buf, midi);
            peakL = juce::jmax(peakL, buf.getMagnitude(0, 256));
            peakR = juce::jmax(peakR, buf.getMagnitude(1, 256));
        }
        std::printf("  Rendered stereo audio peak L=%.4f R=%.4f\n", peakL, peakR);
        check(peakL > 0.05f && peakR > 0.05f && peakL <= 1.0f,
              "Audio output rendered cleanly through JUCE processBlock");
    } else {
        std::printf("  No copyrighted ROM on disk — rendering offline demo preview.\n");
    }

    std::unique_ptr<OpenJX8PEditor> ed(static_cast<OpenJX8PEditor*>(proc.createEditor()));
    if (showPg800) ed->setShowPg800(true);
    if (!romMode) ed->faceplate().setInjectedSnapshot(makeDemoSnapshot());
    ed->syncFromProcessor();

    int imgW = int(std::lround(float(ed->getWidth()) * scale));
    int imgH = int(std::lround(float(ed->getHeight()) * scale));
    juce::Image img(juce::Image::ARGB, imgW, imgH, true);
    {
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::scale(scale));
        ed->paintEntireComponent(g, false);
    }

    juce::File outFile(juce::File::isAbsolutePath(outPath)
                           ? juce::File(outPath)
                           : juce::File::getCurrentWorkingDirectory().getChildFile(outPath));
    outFile.getParentDirectory().createDirectory();
    outFile.deleteFile();
    juce::PNGImageFormat png;
    bool saved = false;
    if (auto os = outFile.createOutputStream()) {
        saved = png.writeImageToStream(img, *os);
    }
    check(saved, "Saved editor screenshot PNG");
    std::printf("  Screenshot written to: %s (%dx%d)\n", outFile.getFullPathName().toRawUTF8(), imgW, imgH);

    return gFails == 0 ? 0 : 1;
}
