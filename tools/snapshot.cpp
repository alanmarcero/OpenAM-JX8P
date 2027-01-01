/* SPDX-License-Identifier: MPL-2.0 */
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "suite/MidiOutFramer.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <future>
#include <memory>
#include <thread>
#include <vector>

namespace {

int gFails = 0;

void check(bool ok, const char* msg) {
    std::printf("  [%s] %s\n", ok ? " OK " : "FAIL", msg);
    if (!ok) ++gFails;
}

// Tracks strict 1:1 beginChangeGesture/endChangeGesture invariants across all APVTS params.
class GestureRecorder final : public juce::AudioProcessorParameter::Listener {
public:
    explicit GestureRecorder(juce::AudioProcessor& proc) : proc_(proc) {
        for (auto* p : proc_.getParameters()) p->addListener(this);
    }
    ~GestureRecorder() override {
        for (auto* p : proc_.getParameters()) p->removeListener(this);
    }

    void reset() {
        begins = 0;
        ends = 0;
        valuesInsideGesture = 0;
        valuesOutsideGesture = 0;
        nestedErrors = 0;
        unmatchedEndErrors = 0;
        activeCount = 0;
    }

    void parameterValueChanged(int, float) override {
        if (activeCount > 0) {
            ++valuesInsideGesture;
            return;
        }
        ++valuesOutsideGesture;
    }

    void parameterGestureChanged(int, bool starting) override {
        if (starting) {
            ++begins;
            if (activeCount > 0) ++nestedErrors;
            ++activeCount;
            return;
        }
        ++ends;
        if (activeCount <= 0) {
            ++unmatchedEndErrors;
            return;
        }
        --activeCount;
    }

    int begins = 0;
    int ends = 0;
    int valuesInsideGesture = 0;
    int valuesOutsideGesture = 0;
    int nestedErrors = 0;
    int unmatchedEndErrors = 0;
    int activeCount = 0;

private:
    juce::AudioProcessor& proc_;
};

juce::MouseEvent makeEvent(juce::Component& target, juce::Point<float> pos,
                           juce::ModifierKeys mods, int clicks = 1) {
    auto src = juce::Desktop::getInstance().getMainMouseSource();
    return juce::MouseEvent(src, pos, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                            &target, &target, juce::Time::getCurrentTime(),
                            pos, juce::Time::getCurrentTime(), clicks, false);
}

// Measures fundamental frequency proxy via zero-crossing rate on rendered mono sum.
double estimateZeroCrossHz(OpenJX8PProcessor& proc, int numBlocks, int blockSize = 256) {
    juce::AudioBuffer<float> buf(2, blockSize);
    juce::MidiBuffer midi;
    std::vector<float> mono;
    mono.reserve(size_t(numBlocks * blockSize));
    for (int b = 0; b < numBlocks; ++b) {
        buf.clear();
        midi.clear();
        proc.processBlock(buf, midi);
        const float* l = buf.getReadPointer(0);
        const float* r = buf.getReadPointer(1);
        for (int i = 0; i < blockSize; ++i) mono.push_back(0.5f * (l[i] + r[i]));
    }
    int crossings = 0;
    const size_t start = mono.size() / 3;
    for (size_t i = start + 1; i < mono.size(); ++i) {
        if (mono[i - 1] <= 0.0f && mono[i] > 0.0f) ++crossings;
    }
    const double secs = double(mono.size() - start) / 48000.0;
    return (secs > 1e-4) ? (double(crossings) / secs) : 0.0;
}

float pumpBlocksPeak(OpenJX8PProcessor& proc, int blocks, juce::MidiBuffer* firstMidi = nullptr) {
    juce::AudioBuffer<float> buf(2, 256);
    float pk = 0.0f;
    for (int b = 0; b < blocks; ++b) {
        buf.clear();
        juce::MidiBuffer midi;
        if (b == 0 && firstMidi != nullptr) midi.swapWith(*firstMidi);
        proc.processBlock(buf, midi);
        pk = std::max(pk, std::max(buf.getMagnitude(0, 0, 256), buf.getMagnitude(1, 0, 256)));
    }
    return pk;
}

int runComprehensiveTests() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("=== OpenAM-JX8P Comprehensive Hardening & UI Verification ===\n");

    const auto tmpRoot = juce::File::getSpecialLocation(juce::File::tempDirectory)
                             .getChildFile("openam_jx8p_test_" + juce::String(juce::Time::currentTimeMillis()));
    tmpRoot.createDirectory();

    {
        OpenJX8PProcessor proc;
        proc.setTestStorageRoot(tmpRoot);
        proc.setPlayConfigDetails(0, 2, 48000.0, 256);
        proc.prepareToPlay(48000.0, 256);

        // 1) All 44 Tone params + Level 2 params + performance params exist in APVTS
        int toneFound = 0;
        for (const auto& sp : jx8p::toneParamSpecs()) {
            if (proc.apvts.getParameter(sp.apvtsId) != nullptr) ++toneFound;
        }
        check(toneFound == 44, "All 44 Tone params exist in APVTS");
        check(proc.apvts.getParameter("master_volume") != nullptr
                  && proc.apvts.getParameter("bend_range") != nullptr
                  && proc.apvts.getParameter("porta_on") != nullptr
                  && proc.apvts.getParameter("bend_lfo_depth") != nullptr
                  && proc.apvts.getParameter("unison_detune") != nullptr
                  && proc.apvts.getParameter("master_tune") != nullptr,
              "Level 2 & performance params exist in APVTS");

        // v2.1 ROM formats single digits without leading zeros ("  C1  "); standalone uses zero-padded prefixes.
        const auto bootSnap = proc.getUiSnapshot();
        const juce::String bootVfd(bootSnap.vfdChars, 16);
        const char* expectedBootVfd = bootSnap.romLoaded ? "  C1  BA JP08 02" : "  C01 BA JP08 02";
        check(bootVfd == expectedBootVfd
                  && bootSnap.activeBankId == "alan_m_bank_a"
                  && bootSnap.activeProgramName == "BA JP08 02"
                  && bootSnap.activeBank == 0 && bootSnap.activeToneNum == 0,
              "Cold-boot loads Alan M Bank A slot 1 ('  C01 BA JP08 02')");
        check(proc.getNumPrograms() == 96, "getNumPrograms() remains 96");
        int totalPresets = 0;
        for (const auto& bb : proc.bundledBanks()) totalPresets += int(bb.tones.size());
        check(totalPresets == 664, "All 664 presets pre-bundled via Jx8pPresetData");

        proc.stepPatch(-1);
        const auto wrapBack = proc.getUiSnapshot();
        proc.stepPatch(+1);
        const auto wrapFwd = proc.getUiSnapshot();
        proc.stepPatch(+1);
        const auto stepNext = proc.getUiSnapshot();
        proc.stepPatch(-1);
        check(wrapBack.activeBankId == "alan_m_bank_a" && wrapBack.activeToneNum == 31
                  && wrapBack.activeProgramName == "FX JP08 28"
                  && wrapFwd.activeBankId == "alan_m_bank_a" && wrapFwd.activeToneNum == 0
                  && wrapFwd.activeProgramName == "BA JP08 02"
                  && stepNext.activeBankId == "alan_m_bank_a" && stepNext.activeToneNum == 1
                  && stepNext.activeProgramName == "BA JP08 03",
              "stepPatch(+1)/(-1) wraps cleanly across Alan M Bank A");

        // 3) Bug #1: importNvramBackup() completes cleanly without deadlocking boardMutex_
        const auto nvramFile = tmpRoot.getChildFile("test_nvram.bin");
        check(proc.exportNvramBackup(nvramFile) && nvramFile.getSize() == 4096, "exportNvramBackup writes 4096 bytes");
        check(proc.importNvramBackup(nvramFile), "importNvramBackup completes with zero deadlock");

        // 4) Bug #3: try_to_lock miss in processBlock MUST clear midiMessages!
        {
            std::promise<void> lockedReady;
            std::promise<void> releaseLock;
            auto releaseFut = releaseLock.get_future();
            std::thread holder([&]() {
                auto lk = proc.acquireBoardLockForTest();
                lockedReady.set_value();
                releaseFut.wait();
            });
            lockedReady.get_future().wait();

            juce::AudioBuffer<float> audio(2, 128);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 0);
            proc.processBlock(audio, midi);
            releaseLock.set_value();
            holder.join();
            check(midi.isEmpty(), "try_to_lock miss clears midiMessages (zero MIDI echo leak)");
        }

        // 5) Bug #6: renderPreviewWav() runs offline without mutating live board/standalone state
        {
            const auto beforeTone = proc.getUiSnapshot().params;
            const auto wavFile = proc.renderPreviewWav();
            const auto afterTone = proc.getUiSnapshot().params;
            check(wavFile.existsAsFile() && wavFile.getSize() > 44 && beforeTone == afterTone,
                  "renderPreviewWav renders isolated WAV without mutating live board");
            wavFile.deleteFile();
        }

        // 5b) Master volume glides, so a change does not step at the block edge
        {
            auto gainCurve = [&](int blockSize) {
                OpenJX8PProcessor ref, gained;
                OpenJX8PProcessor* procs[2] = { &ref, &gained };
                std::vector<float> out[2];
                for (int k = 0; k < 2; ++k) {
                    auto& p = *procs[k];
                    p.setTestStorageRoot(tmpRoot);
                    p.setPlayConfigDetails(0, 2, 48000.0, blockSize);
                    p.prepareToPlay(48000.0, blockSize);
                    juce::AudioBuffer<float> buf(2, blockSize);
                    for (int start = 0; start < 8192; start += blockSize) {
                        if (k == 1 && start == 2048) {
                            auto* mv = p.apvts.getParameter("master_volume");
                            mv->setValueNotifyingHost(mv->convertTo0to1(0.5f));
                        }
                        juce::MidiBuffer midi;
                        if (start == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 0);
                        buf.clear();
                        p.processBlock(buf, midi);
                        out[k].insert(out[k].end(), buf.getReadPointer(0), buf.getReadPointer(0) + blockSize);
                    }
                }
                std::vector<float> gain;
                for (size_t i = 0; i < out[0].size(); ++i)
                    gain.push_back(std::abs(out[0][i]) > 1.0e-3f ? out[1][i] / out[0][i] : (gain.empty() ? 1.0f : gain.back()));
                return gain;
            };
            const auto g256 = gainCurve(256);
            const auto g64 = gainCurve(64);
            float maxStep = 0.0f, maxDiff = 0.0f;
            for (size_t i = 1; i < g256.size(); ++i) maxStep = std::max(maxStep, std::abs(g256[i] - g256[i - 1]));
            for (size_t i = 0; i < g256.size(); ++i) maxDiff = std::max(maxDiff, std::abs(g256[i] - g64[i]));
            std::printf("  Master volume 1.0 -> 0.5: max gain step %.4f, end gain %.3f, block 64 vs 256 diff %.6f\n",
                        maxStep, g256.back(), maxDiff);
            check(maxStep < 0.01f && std::abs(g256.back() - 0.5f) < 0.01f && maxDiff < 1.0e-4f,
                  "Master volume glides with no step at the block edge, for any block size");
        }

        // 6) Bug #8: ROM-less Undo/Redo/A-B/State Recall preserves restored patches (never wiped by defVal!)
        {
            proc.selectBankAndSlot("preset_a", 0); // Piano 1
            proc.sendPg800Param(23, 111); // VCF cutoff = 111
            proc.pushUndoCheckpoint("test_cutoff");
            proc.selectAbSlot(0);
            proc.selectAbSlot(1);
            proc.sendPg800Param(23, 33);
            proc.selectAbSlot(0);
            check(std::abs(proc.apvts.getRawParameterValue("pg_23")->load() - 111.0f) < 1.5f,
                  "ROM-less A/B compare preserves edited VCF cutoff");

            proc.sendPg800Param(23, 45);
            proc.pushUndoCheckpoint("test_cutoff2");
            check(proc.performUndo() && std::abs(proc.apvts.getRawParameterValue("pg_23")->load() - 111.0f) < 1.5f,
                  "ROM-less Undo restores previous cutoff cleanly");
            check(proc.performRedo() && std::abs(proc.apvts.getRawParameterValue("pg_23")->load() - 45.0f) < 1.5f,
                  "ROM-less Redo restores edited cutoff cleanly");

            // State round-trip + Lock Param preservation
            juce::MemoryBlock state;
            proc.getStateInformation(state);
            OpenJX8PProcessor proc2;
            proc2.setTestStorageRoot(tmpRoot);
            proc2.setPlayConfigDetails(0, 2, 48000.0, 256);
            proc2.prepareToPlay(48000.0, 256);
            proc2.setStateInformation(state.getData(), int(state.getSize()));
            const auto aSnap = proc2.getUiSnapshot();
            const juce::String aVfd(aSnap.vfdChars, 16);
            check(std::abs(proc2.apvts.getRawParameterValue("pg_23")->load() - 45.0f) < 1.5f,
                  "ROM-less getStateInformation / setStateInformation preserves edited tone");
            check(aSnap.activeBankId == "preset_a" && aSnap.activeBank == 2 && aSnap.activeToneNum == 0
                      && aVfd.startsWith(aSnap.romLoaded ? "  P1  " : "  P01 "),
                  "setStateInformation overrides Alan M Bank A startup back to preset_a");

            // Lock Param preserves locked pg_23 across patch load & Paste
            proc2.midiCc().setLocked("pg_23", true);
            proc2.selectBankAndSlot("preset_a", 16);
            check(std::abs(proc2.apvts.getRawParameterValue("pg_23")->load() - 45.0f) < 1.5f,
                  "Lock Param preserves locked parameter across patch changes");
            proc2.midiCc().setLocked("pg_23", false);

            proc2.selectBankAndSlot("preset_b", 2);
            juce::MemoryBlock stateB;
            proc2.getStateInformation(stateB);
            proc2.selectBankAndSlot("alan_m_bank_a", 0);
            proc2.setStateInformation(stateB.getData(), int(stateB.getSize()));
            const auto bSnap = proc2.getUiSnapshot();
            const juce::String bVfd(bSnap.vfdChars, 16);
            check(bSnap.activeBankId == "preset_b" && bSnap.activeBank == 3 && bSnap.activeToneNum == 2
                      && bVfd.startsWith(bSnap.romLoaded ? " -P3  " : "..P03 "),
                  "setStateInformation overrides Alan M Bank A back to preset_b");

            // replaceState keeps a raw host value, such as 0.6, in a bool parameter
            auto* portaOn = proc2.apvts.getParameter("porta_on");
            portaOn->setValueNotifyingHost(1.0f);
            juce::MemoryBlock stateBool;
            proc2.getStateInformation(stateBool);
            portaOn->setValueNotifyingHost(0.6f);
            proc2.setStateInformation(stateBool.getData(), int(stateBool.getSize()));
            std::printf("    (porta_on after restore: %.4f)\n", portaOn->getValue());
            check(portaOn->getValue() == 1.0f, "setStateInformation restores a bool parameter that held a raw 0.6");

            // A/B compare also calls replaceState
            std::vector<juce::AudioProcessorParameter*> bools;
            for (auto* p : proc2.getParameters())
                if (dynamic_cast<juce::AudioParameterBool*>(p) != nullptr) bools.push_back(p);
            proc2.selectAbSlot(0);
            for (auto* p : bools) p->setValueNotifyingHost(1.0f);
            proc2.selectAbSlot(1);
            for (auto* p : bools) p->setValueNotifyingHost(0.6f);
            pumpBlocksPeak(proc2, 1); // A/B reads porta_on back from the engine, which a block updates
            proc2.selectAbSlot(0);
            for (auto* p : bools) std::printf("    (%s after A/B: %.4f)\n", p->getName(64).toRawUTF8(), p->getValue());
            check(!bools.empty() && std::all_of(bools.begin(), bools.end(), [](auto* p) { return p->getValue() == 1.0f; }),
                  "A/B compare restores bool parameters that held a raw 0.6");

#if JUCE_MAC
            const suite::LastSessionState sessionProbe{ proc2, "OpenAM-JX8P" };
            const auto settingsFile = sessionProbe.standaloneSettingsFile();
            std::printf("    (crash recovery reads %s)\n", settingsFile.getFullPathName().toRawUTF8());
            check(settingsFile == juce::File("~/Library/Application Support/OpenAM-JX8P.settings"),
                  "LastSessionState checks the settings file that the Standalone app writes");
#endif
            check(suite::LastSessionState::isPluginHelperProcessName("auvaltool")
                      && suite::LastSessionState::isPluginHelperProcessName("pluginval")
                      && suite::LastSessionState::isPluginHelperProcessName("vst3plugintesthost")
                      && !suite::LastSessionState::isPluginHelperProcessName("reaper"),
                  "LastSessionState stays off in auval, pluginval and the VST3 test host");
        }

        // 7) Bug #11: Patch Browser Title-Case stdCategory filter & 59-byte content hash + saveCurrentPatchToUserBank
        {
            suite::PatchQueryFilter fq;
            fq.bankId = "preset_a";
            fq.category = "Keys";
            const auto keysMatches = proc.patchManager().query(fq);
            check(!keysMatches.empty(), "Patch Browser Title-Case stdCategory ('Keys') returns Factory Preset A pianos");

            suite::PatchQueryFilter fqAll;
            fqAll.bankId = "preset_a";
            const auto allA = proc.patchManager().query(fqAll);
            check(allA.size() == 32 && allA[0].contentHash != allA[16].contentHash,
                  "Patch Browser contentHash hashes 59-byte tone content");

            check(proc.saveCurrentPatchToUserBank("TestBrass", "Brass", "user_default"),
                  "saveCurrentPatchToUserBank saves patch & stores category metadata cleanly");

            const auto& banksAfterSave = proc.patchManager().banks();
            check(!banksAfterSave.empty()
                      && banksAfterSave.front().id == "alan_m_bank_a"
                      && banksAfterSave.front().name == "Alan M Bank A"
                      && banksAfterSave.front().kind == suite::BankKind::Factory
                      && banksAfterSave.front().readOnly
                      && banksAfterSave.front().patches.size() == 32,
                  "Alan M Bank A is featured first, read-only, 32 patches, and survives rescan");
            const bool loadedAlan = proc.selectBankAndSlot("alan_m_bank_a", 0);
            const auto alanSnap = proc.getUiSnapshot();
            check(loadedAlan && alanSnap.activeBankId == "alan_m_bank_a"
                      && alanSnap.activeBankName == "Alan M Bank A"
                      && alanSnap.activeProgramName == "BA JP08 02",
                  "selectBankAndSlot loads Alan M Bank A slot 1 cleanly");
        }

        // 8) Right-click / Alt-click menu contract: Lock Param, MIDI Learn, [MIDI Unlearn], CC Assignment, Value
        {
            auto readTopLabels = [&](juce::StringRef id) {
                juce::PopupMenu menu;
                std::vector<float> vals;
                proc.midiCc().buildContextMenu(menu, id, vals);
                std::vector<juce::String> labels;
                juce::PopupMenu::MenuItemIterator it(menu);
                while (it.next()) {
                    if (!it.getItem().isSeparator) labels.push_back(it.getItem().text);
                }
                return labels;
            };
            proc.midiCc().cancelLearn();
            proc.midiCc().assignCc("pg_23", -1);
            const auto unassigned = readTopLabels("pg_23");
            proc.midiCc().assignCc("pg_23", 74);
            const auto assigned = readTopLabels("pg_23");
            proc.midiCc().assignCc("pg_23", -1);
            check(unassigned.size() == 4
                      && unassigned[0] == "Lock Param"
                      && unassigned[1] == "MIDI Learn"
                      && unassigned[2] == "CC Assignment"
                      && unassigned[3] == "Value"
                      && assigned.size() == 5
                      && assigned[0] == "Lock Param"
                      && assigned[1] == "MIDI Learn"
                      && assigned[2] == "MIDI Unlearn (CC 74)"
                      && assigned[3] == "CC Assignment"
                      && assigned[4] == "Value",
                  "Right-click / Alt-click menu contains Lock Param, MIDI Learn, conditional MIDI Unlearn, CC Assignment, Value");
        }

        // 9) classifyDroppedFiles() pure test
        {
            juce::StringArray drop;
            drop.add("/tmp/notes.txt");
            drop.add("/tmp/.DS_Store");
            drop.add("/tmp/bank.syx");
            drop.add("/tmp/jx8p21a.rom");
            const auto plan = classifyDroppedFiles(drop);
            check(plan.romFiles.size() == 1 && plan.patchFiles.size() == 1 && plan.ignoredCount == 2,
                  "classifyDroppedFiles prioritizes ROMs, keeps .syx, and ignores .txt/.DS_Store");
        }

        // 10) Editor Construction, Debug ExtendedSettingsDialog Leak Check, Geometry, Gestures, Wheels, Keybed & QWERTY!
        std::unique_ptr<OpenJX8PEditor> ed(static_cast<OpenJX8PEditor*>(proc.createEditor()));
        check(ed != nullptr, "OpenJX8PEditor constructs cleanly");
        if (ed != nullptr) {
            // Bug #4: Open and close ExtendedSettingsDialog (catches any Debug JUCE_LEAK_DETECTOR leaks!)
            ed->toggleSettingsOverlay(true);
            check(ed->isSettingsOverlayOpen(), "ExtendedSettingsDialog opens cleanly");
            ed->toggleSettingsOverlay(false);
            check(!ed->isSettingsOverlayOpen(), "ExtendedSettingsDialog closes cleanly (zero child leaks)");

            ed->toggleBrowserOverlay(true);
            check(ed->isBrowserOverlayOpen(), "PatchBrowserComponent opens cleanly");
            ed->toggleBrowserOverlay(false);

            // Verify PG-800 Hardware Programmer is permanently visible strictly above the 61-key keybed
            check(ed->pg800Panel().isVisible()
                      && ed->pg800Panel().getY() >= 392
                      && ed->pg800Panel().getBottom() <= ed->keyboardView().getY()
                      && ed->pg800Panel().getBottom() <= ed->wheelBay().getY(),
                  "PG-800 Hardware Programmer is permanently visible directly above the 61-key keybed and wheel bay");

            // Geometry & pairwise non-overlap checks across default faceplate + expanded Telemetry deck
            const float collapsedStageBottom = ed->stageComponent().getBounds().toFloat().getBottomRight()
                .transformedBy(ed->stageComponent().getTransform()).y;
            const bool collapsedClearsFooter =
                collapsedStageBottom <= float(ed->getHeight() - OpenJX8PEditor::kFooterH) + 0.5f;
            ed->setPg800Expanded(true);
            ed->refreshFromProcessorNow();
            const float expandedStageBottom = ed->stageComponent().getBounds().toFloat().getBottomRight()
                .transformedBy(ed->stageComponent().getTransform()).y;
            check(collapsedClearsFooter
                      && ed->telemetryPanel().isVisible()
                      && ed->telemetryPanel().getY() >= ed->keyboardView().getBottom()
                      && expandedStageBottom <= float(ed->getHeight() - OpenJX8PEditor::kFooterH) + 0.5f,
                  "Scaled stage clears the 20 px bottom version footer in both collapsed and expanded views");

            auto checkNoOverlap = [](const std::vector<juce::Rectangle<float>>& rects) -> bool {
                for (size_t i = 0; i < rects.size(); ++i) {
                    for (size_t j = i + 1; j < rects.size(); ++j) {
                        if (rects[i].reduced(0.5f).intersects(rects[j].reduced(0.5f))) return false;
                    }
                }
                return true;
            };

            std::vector<juce::Rectangle<float>> padRects;
            int redLedCount = 0;
            for (const auto& p : ed->membranePads()) {
                padRects.push_back(p.rect);
                if (p.hasRedSlitLed) ++redLedCount;
            }
            check(padRects.size() == 51 && redLedCount == 6 && checkNoOverlap(padRects),
                  "All 51 membrane pads non-overlapping with strictly ONLY 6 hardware red slit LEDs");

            std::vector<juce::Rectangle<float>> editRects;
            for (const auto& c : ed->editMapCells()) editRects.push_back(c.rect);
            check(editRects.size() == 59 && checkNoOverlap(editRects),
                  "All 59 printed EDIT MAP entries non-overlapping and clickable");

            std::vector<juce::Rectangle<float>> pgRects;
            for (auto* c : ed->pg800Panel().allParamControls()) pgRects.push_back(c->getBounds().toFloat());
            pgRects.push_back(ed->pg800Panel().manualButtonBounds().toFloat());
            pgRects.push_back(ed->pg800Panel().writeButtonBounds().toFloat());
            pgRects.push_back(ed->pg800Panel().peekButtonBounds().toFloat());
            pgRects.push_back(ed->pg800Panel().initButtonBounds().toFloat());
            pgRects.push_back(ed->pg800Panel().randButtonBounds().toFloat());
            for (int ni = 0; ni < jx8p_ui::Pg800Panel::kToneNameLen; ++ni)
                pgRects.push_back(ed->pg800Panel().toneNameCellBounds(ni));
            check(ed->pg800Panel().allParamControls().size() == 50 && checkNoOverlap(pgRects),
                  "All 44 Tone + 6 Level-2/System PG-800 controls + 5 buttons + 10 Tone Name cells non-overlapping");

            // Front-panel Analog Unison module non-overlap + defaults + Model/Body/Vintage menu + DSP verification
            {
                auto& us = ed->unisonStrip();
                bool uniNoOverlap = !us.getBounds().intersects(ed->vfdDisplay().getBounds())
                                 && !us.getBounds().intersects(ed->keyboardView().getBounds());
                for (const auto& p : ed->membranePads()) {
                    if (p.rect.intersects(us.getBounds().toFloat())) uniNoOverlap = false;
                }
                check(uniNoOverlap, "Front-panel Analog Unison module has zero overlap with VFD, pads, or keybed");
                us.syncFromProcessor();
                check(!us.isUnisonEnabled() && us.unisonModel() == 1,
                      "Analog Unison defaults to OFF and Analog 60% (model=1)");
                juce::PopupMenu analogMenu;
                us.buildAnalogModeMenu(analogMenu);
                check(analogMenu.getNumItems() >= 5,
                      "Analog Unison right-click menu exposes Model, Body, and Vintage items");
                bool hasLockItem = false;
                for (juce::PopupMenu::MenuItemIterator it(analogMenu); it.next();)
                    hasLockItem = hasLockItem || it.getItem().itemID == 400;
                const int menusBefore = ed->openMenuCount();
                us.applyAnalogModeMenuResult(400);
                const bool lockMenuOpened = ed->openMenuCount() == menusBefore + 1;
                juce::PopupMenu::dismissAllActiveMenus();
                juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
                check(hasLockItem && lockMenuOpened, "ANALOG menu opens Lock Param, CC Assignment and Value");
            }

            // GlyphArrangement text-fit check on membrane pad labels using exact rendered font sizes
            jx8p_ui::JX8PLook testLook;
            bool textFits = true;
            for (const auto& p : ed->membranePads()) {
                const juce::String l1(p.line1);
                const juce::String l2(p.line2);
                if (l1 == "<" || l1 == ">" || l1 == "CART_DN" || l1 == "CART_UP") continue;
                const bool twoLines = l2.isNotEmpty();
                const float fontH = twoLines ? 7.6f
                                             : (p.rect.getWidth() < 30.0f ? 10.6f
                                             : (l1.length() >= 9 ? 6.2f
                                             : (l1.length() >= 7 ? 7.4f : 8.6f)));
                const auto f = testLook.condensedBold(fontH);
                juce::GlyphArrangement ga;
                ga.addLineOfText(f, l1, 0.0f, 0.0f);
                if (ga.getBoundingBox(0, -1, true).getWidth() > p.rect.getWidth() - 2.2f) textFits = false;
                if (twoLines) {
                    juce::GlyphArrangement ga2;
                    ga2.addLineOfText(f, l2, 0.0f, 0.0f);
                    if (ga2.getBoundingBox(0, -1, true).getWidth() > p.rect.getWidth() - 2.2f) textFits = false;
                }
            }
            check(textFits, "GlyphArrangement verifies all membrane pad legends fit their pads");

            // Exhaustive 63/63 APVTS Parameter Validation + 1:1 GestureRecorder + PEEK + 10-Char Tone Name!
            {
                proc.initPatch();
                pumpBlocksPeak(proc, 4);
                ed->refreshFromProcessorNow();

                GestureRecorder rec(proc);
                std::vector<jx8p_ui::JX8PControl*> sweepControls = ed->pg800Panel().allParamControls();
                for (auto* c : ed->leftCheekControls()) sweepControls.push_back(c);

                bool rightClickSafe = true;
                bool allTipsPresent = true;
                int mutatedControls = 0;
                for (auto* ctrl : sweepControls) {
                    if (ctrl->getTooltip().isEmpty()) allTipsPresent = false;
                    auto* hostParam = proc.apvts.getParameter(ctrl->paramId());
                    if (hostParam == nullptr) {
                        rightClickSafe = false;
                        continue;
                    }
                    const float before = ctrl->normValue();
                    const float hostBefore = hostParam->getValue();

                    // Alt-click must NOT change value or fire any gesture
                    const auto ctr = ctrl->getLocalBounds().toFloat().getCentre();
                    ctrl->mouseDown(makeEvent(*ctrl, ctr, juce::ModifierKeys::altModifier));
                    juce::PopupMenu::dismissAllActiveMenus();
                    if (std::abs(ctrl->normValue() - before) > 1e-4f) rightClickSafe = false;

                    // Drive control toward opposite extreme so every parameter demonstrably mutates
                    const float dragDy = (before > 0.5f) ? 72.0f : -72.0f;
                    const float targetY = (before > 0.5f) ? float(ctrl->getHeight()) - 18.0f : 10.0f;
                    const juce::Point<float> downPt = (ctrl->style() == jx8p_ui::JX8PControl::Style::DetentedSwitch)
                        ? juce::Point<float>{ ctr.x, targetY }
                        : ctr;
                    const juce::Point<float> dragPt = (ctrl->style() == jx8p_ui::JX8PControl::Style::DetentedSwitch)
                        ? juce::Point<float>{ ctr.x, targetY }
                        : juce::Point<float>{ ctr.x, ctr.y + dragDy };

                    const int bBefore = rec.begins;
                    const int eBefore = rec.ends;
                    ctrl->mouseDown(makeEvent(*ctrl, downPt, juce::ModifierKeys::leftButtonModifier));
                    ctrl->mouseDrag(makeEvent(*ctrl, dragPt, juce::ModifierKeys::leftButtonModifier));
                    ctrl->mouseUp(makeEvent(*ctrl, dragPt, juce::ModifierKeys::noModifiers));
                    if ((rec.begins - bBefore) != 1 || (rec.ends - eBefore) != 1) rightClickSafe = false;
                    if (std::abs(hostParam->getValue() - hostBefore) > 1e-4f) ++mutatedControls;
                }

                int unisonMutated = 0;
                {
                    auto& us = ed->unisonStrip();
                    for (int idx = 0; idx < 3; ++idx) {
                        static constexpr const char* kDialIds[3] = {
                            suite::kParamUnisonVoices, suite::kParamUnisonDetune, suite::kParamUnisonSpread
                        };
                        auto* hp = proc.apvts.getParameter(kDialIds[idx]);
                        const float hb = hp != nullptr ? hp->getValue() : 0.0f;
                        const auto ctr = us.dialBounds(idx).getCentre();
                        const int bBefore = rec.begins;
                        const int eBefore = rec.ends;
                        us.mouseDown(makeEvent(us, ctr, juce::ModifierKeys::leftButtonModifier));
                        us.mouseDrag(makeEvent(us, { ctr.x + 28.0f, ctr.y }, juce::ModifierKeys::leftButtonModifier));
                        us.mouseUp(makeEvent(us, { ctr.x + 28.0f, ctr.y }, juce::ModifierKeys::noModifiers));
                        if ((rec.begins - bBefore) != 1 || (rec.ends - eBefore) != 1) rightClickSafe = false;
                        if (hp != nullptr && std::abs(hp->getValue() - hb) > 1e-4f) ++unisonMutated;
                        us.mouseDoubleClick(makeEvent(us, ctr, juce::ModifierKeys::leftButtonModifier, 2));
                    }
                    const auto mCtr = us.analogButtonBounds().getCentre();
                    const float mBefore = proc.apvts.getParameter(suite::kParamUnisonModel)->getValue();
                    us.mouseDown(makeEvent(us, mCtr, juce::ModifierKeys::leftButtonModifier));
                    us.mouseUp(makeEvent(us, mCtr, juce::ModifierKeys::noModifiers));
                    if (std::abs(proc.apvts.getParameter(suite::kParamUnisonModel)->getValue() - mBefore) > 1e-4f)
                        ++unisonMutated;

                    const float bodyBefore = proc.apvts.getParameter(suite::kParamUnisonBody)->getValue();
                    us.applyAnalogModeMenuResult(202); // 50% Body
                    if (std::abs(proc.apvts.getParameter(suite::kParamUnisonBody)->getValue() - bodyBefore) > 1e-4f)
                        ++unisonMutated;
                    us.applyAnalogModeMenuResult(200); // restore 100%

                    const float vintBefore = proc.apvts.getParameter(suite::kParamUnisonVintage)->getValue();
                    us.applyAnalogModeMenuResult(302); // 50% Vintage
                    if (std::abs(proc.apvts.getParameter(suite::kParamUnisonVintage)->getValue() - vintBefore) > 1e-4f)
                        ++unisonMutated;
                    us.applyAnalogModeMenuResult(300); // restore 100%

                    const auto uCtr = us.unisonButtonBounds().getCentre();
                    us.mouseDown(makeEvent(us, uCtr, juce::ModifierKeys::leftButtonModifier));
                    us.mouseUp(makeEvent(us, uCtr, juce::ModifierKeys::noModifiers));
                    if (us.isUnisonEnabled()) ++unisonMutated;
                    check(us.isUnisonEnabled(), "Unison toggle button enables Analog Unison");
                    us.mouseDown(makeEvent(us, uCtr, juce::ModifierKeys::leftButtonModifier));
                    us.mouseUp(makeEvent(us, uCtr, juce::ModifierKeys::noModifiers));
                    check(!us.isUnisonEnabled(), "Unison toggle button returns Analog Unison to OFF");
                }
                pumpBlocksPeak(proc, 4);
                ed->refreshFromProcessorNow();
                std::printf("    (UI Parameter Sweep: %d/%d PG-800+Cheek + %d/7 Unison = %d/%d total APVTS params mutated)\n",
                            mutatedControls, int(sweepControls.size()), unisonMutated,
                            mutatedControls + unisonMutated, proc.getParameters().size());
                check(allTipsPresent
                          && proc.getParameters().size() == 63
                          && mutatedControls == 56
                          && unisonMutated == 7
                          && (mutatedControls + unisonMutated) == proc.getParameters().size(),
                      "All 63/63 APVTS parameters validated end-to-end via above-keybed UI controls");
                check(rightClickSafe && rec.nestedErrors == 0 && rec.unmatchedEndErrors == 0
                          && rec.activeCount == 0 && rec.valuesOutsideGesture == 0,
                      "Every-control-slot MouseEvent sweep passes 1:1 GestureRecorder & non-mutating Alt-click");

                // PEEK mode verification:
                // 1) When PEEK is OFF, hovering controls does NOT peek values in the readout or tooltips.
                // 2) Clicking PEEK lights the red slit LED and enables hover value peeking with 0 mutations/gestures.
                // 3) Controls remain interactive (sliders are NOT blocked) while PEEK is ON.
                // 4) Clicking PEEK again extinguishes the LED and disables hover value peeking.
                rec.reset();
                ed->pg800Panel().setPeekMode(false);
                ed->pg800Panel().setHoverReadout("PG-800 READY");
                const auto pb = ed->pg800Panel().peekButtonBounds();
                const int ledX = pb.getCentreX();
                const int ledY = pb.getY() - 7;
                auto samplePeekLed = [&]() {
                    juce::Image img(juce::Image::ARGB, ed->pg800Panel().getWidth(), ed->pg800Panel().getHeight(), true);
                    {
                        juce::Graphics g(img);
                        ed->pg800Panel().paint(g);
                    }
                    return img.getPixelAt(ledX, ledY);
                };
                juce::TextButton* peekBtn = nullptr;
                int childIdx = 0;
                while (childIdx < ed->pg800Panel().getNumChildComponents()) {
                    if (auto* b = dynamic_cast<juce::TextButton*>(ed->pg800Panel().getChildComponent(childIdx));
                        b != nullptr && b->getButtonText() == "PEEK") {
                        peekBtn = b;
                        break;
                    }
                    ++childIdx;
                }
                auto clickPeekButton = [&]() {
                    check(peekBtn != nullptr, "PG-800 PEEK button exists");
                    juce::Component& bc = *peekBtn;
                    const auto ctr = peekBtn->getLocalBounds().toFloat().getCentre();
                    bc.mouseDown(makeEvent(*peekBtn, ctr, juce::ModifierKeys::leftButtonModifier));
                    bc.mouseUp(makeEvent(*peekBtn, ctr, juce::ModifierKeys::noModifiers));
                };

                bool offHoverSilent = !ed->pg800Panel().isPeekMode() && samplePeekLed().getRed() < 100;
                size_t ctrlIdx = 0;
                const auto& pgCtrls = ed->pg800Panel().allParamControls();
                while (ctrlIdx < pgCtrls.size()) {
                    auto* ctrl = pgCtrls[ctrlIdx];
                    const auto ctr = ctrl->getLocalBounds().toFloat().getCentre();
                    ctrl->mouseEnter(makeEvent(*ctrl, ctr, juce::ModifierKeys::noModifiers));
                    if (ed->pg800Panel().hoverReadoutText() != "PG-800 READY") offHoverSilent = false;
                    if (ctrl->getTooltip().contains(": ")) offHoverSilent = false;
                    ctrl->mouseExit(makeEvent(*ctrl, ctr, juce::ModifierKeys::noModifiers));
                    ++ctrlIdx;
                }

                clickPeekButton();
                const auto ledOnCol = samplePeekLed();
                std::vector<float> peekBaseline;
                int paramIdx = 0;
                while (paramIdx < proc.getParameters().size()) {
                    peekBaseline.push_back(proc.getParameters()[paramIdx]->getValue());
                    ++paramIdx;
                }
                bool onHoverPeeksAll = ed->pg800Panel().isPeekMode() && peekBtn->getToggleState();
                ctrlIdx = 0;
                while (ctrlIdx < pgCtrls.size()) {
                    auto* ctrl = pgCtrls[ctrlIdx];
                    const auto ctr = ctrl->getLocalBounds().toFloat().getCentre();
                    ed->pg800Panel().setHoverReadout("PEEK: Hover any control to inspect value");
                    ctrl->mouseEnter(makeEvent(*ctrl, ctr, juce::ModifierKeys::noModifiers));
                    const auto peeked = ed->pg800Panel().hoverReadoutText();
                    if (!peeked.contains(": ") || peeked.startsWith("[PEEK]") || !ctrl->getTooltip().contains(": "))
                        onHoverPeeksAll = false;
                    ctrl->mouseExit(makeEvent(*ctrl, ctr, juce::ModifierKeys::noModifiers));
                    ++ctrlIdx;
                }
                bool peekHoverUnchanged = (rec.begins == 0 && rec.ends == 0);
                size_t pi = 0;
                while (pi < peekBaseline.size()) {
                    if (std::abs(proc.getParameters()[int(pi)]->getValue() - peekBaseline[pi]) > 1e-5f)
                        peekHoverUnchanged = false;
                    ++pi;
                }

                // Confirm sliders are NOT blocked while PEEK is ON.
                jx8p_ui::JX8PControl* dragTarget = nullptr;
                ctrlIdx = 0;
                while (ctrlIdx < pgCtrls.size()) {
                    if (pgCtrls[ctrlIdx]->style() == jx8p_ui::JX8PControl::Style::Slider) {
                        dragTarget = pgCtrls[ctrlIdx];
                        break;
                    }
                    ++ctrlIdx;
                }
                check(dragTarget != nullptr, "Found PG-800 slider for PEEK drag check");
                auto* dragParam = proc.apvts.getParameter(dragTarget->paramId());
                check(dragParam != nullptr, "Found APVTS parameter for PEEK drag check");
                const float beforeDragNorm = dragTarget->normValue();
                const float dy = (beforeDragNorm > 0.5f) ? 45.0f : -45.0f;
                const auto dCtr = dragTarget->getLocalBounds().toFloat().getCentre();
                rec.reset();
                dragTarget->mouseDown(makeEvent(*dragTarget, dCtr, juce::ModifierKeys::leftButtonModifier));
                dragTarget->mouseDrag(makeEvent(*dragTarget, { dCtr.x, dCtr.y + dy }, juce::ModifierKeys::leftButtonModifier));
                dragTarget->mouseUp(makeEvent(*dragTarget, { dCtr.x, dCtr.y + dy }, juce::ModifierKeys::noModifiers));
                pumpBlocksPeak(proc, 2);
                ed->refreshFromProcessorNow();
                const bool sliderMovedInPeek = std::abs(dragTarget->normValue() - beforeDragNorm) > 0.05f
                    && rec.begins == 1 && rec.ends == 1;
                dragParam->beginChangeGesture();
                dragParam->setValueNotifyingHost(beforeDragNorm);
                dragParam->endChangeGesture();
                pumpBlocksPeak(proc, 2);
                ed->refreshFromProcessorNow();

                clickPeekButton();
                const auto ledOffCol = samplePeekLed();
                auto* firstCtrl = pgCtrls.front();
                const auto fCtr = firstCtrl->getLocalBounds().toFloat().getCentre();
                firstCtrl->mouseEnter(makeEvent(*firstCtrl, fCtr, juce::ModifierKeys::noModifiers));
                const bool offAgainSilent = (ed->pg800Panel().hoverReadoutText() == "PG-800 READY");
                firstCtrl->mouseExit(makeEvent(*firstCtrl, fCtr, juce::ModifierKeys::noModifiers));
                const bool peekLedClears = !ed->pg800Panel().isPeekMode()
                    && !peekBtn->getToggleState()
                    && ledOnCol.getRed() > 200 && ledOffCol.getRed() < 100;
                check(offHoverSilent && onHoverPeeksAll && peekHoverUnchanged && sliderMovedInPeek
                          && peekLedClears && offAgainSilent,
                      "PG-800 PEEK mode gates hover value peeking, keeps sliders interactive, and toggles LED cleanly");

                // Verify AUDITION CHORD toggle syncs back to OFF when PANIC silences the chord.
                proc.triggerAuditionChord(true);
                ed->refreshFromProcessorNow();
                const bool auditionLit = proc.getUiSnapshot().auditionChordActive;
                proc.allNotesOff();
                ed->refreshFromProcessorNow();
                check(auditionLit && !proc.getUiSnapshot().auditionChordActive,
                      "AUDITION CHORD snapshot state tracks active chord and clears on PANIC");

                // 10-character Tone Name edit ("OPENAMJX8P") directly via PG-800 display character cells
                static constexpr const char* kTargetName = "OPENAMJX8P";
                static constexpr const char* kAlpha = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-+*/.,:;'?!()[]<>";
                for (int ci = 0; ci < 10; ++ci) {
                    const auto cellCtr = ed->pg800Panel().toneNameCellBounds(ci).getCentre();
                    ed->pg800Panel().mouseDoubleClick(
                        makeEvent(ed->pg800Panel(), cellCtr, juce::ModifierKeys::leftButtonModifier, 2));
                    int targetIdx = 0;
                    while (kAlpha[targetIdx] != '\0' && kAlpha[targetIdx] != kTargetName[ci]) ++targetIdx;
                    if (targetIdx > 1) ed->pg800Panel().stepToneNameCell(ci, targetIdx - 1);
                    if (targetIdx >= 1) {
                        ed->pg800Panel().mouseDown(
                            makeEvent(ed->pg800Panel(), cellCtr, juce::ModifierKeys::leftButtonModifier));
                    }
                }
                pumpBlocksPeak(proc, 2);
                ed->refreshFromProcessorNow();
                check(proc.getUiSnapshot().activeProgramName == "OPENAMJX8P",
                      "PG-800 10-cell Tone Name editor writes all 10 characters ('OPENAMJX8P') cleanly");

                // Mid-drag collapse cleanly closes active gesture!
                rec.reset();
                auto* freqCtrl = ed->pg800Panel().allParamControls().front();
                freqCtrl->mouseDown(makeEvent(*freqCtrl, { 10.0f, 40.0f }, juce::ModifierKeys::leftButtonModifier));
                ed->setPg800Expanded(false);
                check(rec.begins == rec.ends && rec.activeCount == 0,
                      "Collapsing Telemetry deck mid-drag cleanly terminates open automation gesture");
            }

            // Right-click on PG-800 toggle pill does NOT expand it!
            {
                const bool wasExp = ed->isPg800Expanded();
                auto& btn = ed->pg800ToggleButton();
                btn.mouseDown(makeEvent(btn, btn.getLocalBounds().toFloat().getCentre(),
                                        juce::ModifierKeys::rightButtonModifier));
                check(ed->isPg800Expanded() == wasExp, "Right-click on PG-800 toggle does not expand/collapse");
            }

            // Interactive MIDI Learn: CC 120-123 guard, CC 64 capture in processBlock, DSP/UI sync, Unison live sync, banner & Esc priority
            {
                auto& cc = proc.midiCc();
                cc.cancelLearn();
                cc.assignCc("pg_23", -1);
                cc.assignCc(suite::kParamUnisonOn, -1);
                const int baseChildren = ed->getNumChildComponents();

                cc.startLearn("pg_23", &ed->pg800Panel());
                ed->refreshFromProcessorNow();
                const bool armedOk = cc.isLearning()
                    && cc.isLearning("pg_23")
                    && cc.learningDisplayName().isNotEmpty()
                    && ed->getNumChildComponents() == baseChildren + 1
                    && ed->pg800Panel().hoverReadoutText().startsWith("MIDI LEARN:");

                juce::MidiBuffer modeMidi;
                for (int modeCc : { 120, 121, 123 })
                    modeMidi.addEvent(juce::MidiMessage::controllerEvent(1, modeCc, 0), 0);
                pumpBlocksPeak(proc, 1, &modeMidi);
                const bool modeCcIgnored = cc.isLearning("pg_23") && cc.assignment("pg_23") == -1;

                juce::MidiBuffer cc64Midi;
                cc64Midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 100), 0);
                pumpBlocksPeak(proc, 1, &cc64Midi);
                const auto snapAfter = proc.getUiSnapshot();
                const bool capturedCc64 = !cc.isLearning()
                    && cc.assignment("pg_23") == 64
                    && cc.hasMapping(64)
                    && std::abs(cc.valueFor("pg_23") - 100.0f) < 1.5f
                    && snapAfter.params[23] == 100;
                const bool hostNotifiedOnce = cc.flushHostNotification() && !cc.flushHostNotification();

                cc.assignCc(suite::kParamUnisonOn, 20);
                juce::MidiBuffer uniMidi;
                uniMidi.addEvent(juce::MidiMessage::controllerEvent(1, 20, 127), 0);
                pumpBlocksPeak(proc, 1, &uniMidi);
                ed->refreshFromProcessorNow();
                const bool unisonUiSynced = ed->unisonStrip().isUnisonEnabled();
                cc.assignCc(suite::kParamUnisonOn, -1);
                cc.clearOverride(suite::kParamUnisonOn);

                cc.assignCc("pg_23", -1);
                cc.clearOverride("pg_23");
                const bool unlearned = cc.assignment("pg_23") == -1 && !cc.hasMapping(64);
                cc.cancelLearn();

                ed->toggleBrowserOverlay(true);
                const int childrenWithOverlay = ed->getNumChildComponents();
                cc.startLearn("master_volume", &ed->pg800Panel());
                const bool bannerAttached = ed->getNumChildComponents() == childrenWithOverlay + 1;
                const bool escHandled = ed->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
                const bool cancelledCleanly = !cc.isLearning()
                    && ed->isBrowserOverlayOpen()
                    && ed->getNumChildComponents() == childrenWithOverlay;
                ed->toggleBrowserOverlay(false);
                ed->refreshFromProcessorNow();
                check(armedOk && modeCcIgnored && capturedCc64 && hostNotifiedOnce && unisonUiSynced
                          && unlearned && bannerAttached && escHandled && cancelledCleanly,
                      "Interactive MIDI Learn guards CC 120-123, captures CC 64 in processBlock, updates DSP/UI & Unison strip, notifies host, unlearns, and cancels banner on Esc");
            }

            // Hover-transition repaint gating check
            {
                const auto pad0 = ed->membranePads()[0].rect.getCentre();
                const auto pad1 = ed->membranePads()[1].rect.getCentre();
                ed->stageComponent().mouseMove(makeEvent(ed->stageComponent(), pad0, juce::ModifierKeys::noModifiers));
                const int r1 = ed->hoverRepaintCount();
                ed->stageComponent().mouseMove(makeEvent(ed->stageComponent(), pad0.translated(2.0f, 0.0f), juce::ModifierKeys::noModifiers));
                const int r2 = ed->hoverRepaintCount();
                ed->stageComponent().mouseMove(makeEvent(ed->stageComponent(), pad1, juce::ModifierKeys::noModifiers));
                const int r3 = ed->hoverRepaintCount();
                check(r2 == r1 && r3 == r1 + 1, "Hover-transition repaint gating skips intra-region mouse moves");
            }

            // ProcessBlock-pumped Pitch Wheel, Classic Bender, and Mod Wheel verification!
            {
                // Use pure sawtooth Init Tone for clean pitch-frequency measurement
                proc.initPatch();
                // One saw, no chorus: the chorus comb and the DCO2 beat add zero crossings to the (L+R)/2 sum
                proc.apvts.getParameter("pg_32")->setValueNotifyingHost(0.0f);
                proc.apvts.getParameter("pg_18")->setValueNotifyingHost(0.0f);
                proc.setBendRangeIndex(3); // 7 semitones for huge unmistakable delta
                proc.sendLocalKey(60, 110);
                const double baseHz = estimateZeroCrossHz(proc, 14);

                auto& wb = ed->wheelBay();
                const auto pCtr = wb.pitchWheelRect().getCentre();
                wb.mouseDown(makeEvent(wb, pCtr, juce::ModifierKeys::leftButtonModifier));
                wb.mouseDrag(makeEvent(wb, { pCtr.x, pCtr.y - 60.0f }, juce::ModifierKeys::leftButtonModifier));
                const double bentHz = estimateZeroCrossHz(proc, 14);
                check(wb.pitchValue() > 0.5f && bentHz > baseHz * 1.18,
                      "Pitch Wheel drag produces measurable upward pitch bend in rendered audio");

                wb.mouseUp(makeEvent(wb, { pCtr.x, pCtr.y - 60.0f }, juce::ModifierKeys::noModifiers));
                check(std::abs(wb.pitchValue()) < 1e-4f, "Pitch Wheel spring-returns to exact 0.0f on mouseUp");

                // Pitch wheel scroll never latches
                juce::MouseWheelDetails wd{};
                wd.deltaY = 0.5f;
                wb.mouseWheelMove(makeEvent(wb, pCtr, juce::ModifierKeys::noModifiers), wd);
                check(std::abs(wb.pitchValue()) < 1e-4f, "Pitch Wheel ignores scroll wheel (never latches)");

                // Mod Wheel drag latches > 0.25f, 3 scroll ticks monotonic, double-click resets < 0.01f
                const auto mCtr = wb.modWheelRect().getCentre();
                wb.mouseDown(makeEvent(wb, mCtr, juce::ModifierKeys::leftButtonModifier));
                wb.mouseDrag(makeEvent(wb, { mCtr.x, mCtr.y - 48.0f }, juce::ModifierKeys::leftButtonModifier));
                wb.mouseUp(makeEvent(wb, { mCtr.x, mCtr.y - 48.0f }, juce::ModifierKeys::noModifiers));
                pumpBlocksPeak(proc, 4);
                const float latchedMod = wb.modValue();
                const float beforeScroll = latchedMod;
                wb.mouseWheelMove(makeEvent(wb, mCtr, juce::ModifierKeys::noModifiers), wd);
                const float s1 = wb.modValue();
                wb.mouseWheelMove(makeEvent(wb, mCtr, juce::ModifierKeys::noModifiers), wd);
                const float s2 = wb.modValue();
                wb.mouseWheelMove(makeEvent(wb, mCtr, juce::ModifierKeys::noModifiers), wd);
                const float s3 = wb.modValue();
                wb.mouseDoubleClick(makeEvent(wb, mCtr, juce::ModifierKeys::leftButtonModifier, 2));
                check(latchedMod > 0.25f && s1 > beforeScroll && s2 > s1 && s3 > s2 && wb.modValue() < 0.01f,
                      "Mod Wheel latches on mouseUp, steps monotonically on scroll, and resets on double-click");

                // Host MIDI CC 1 & PB sync bidirectionally to UI; CC 121 resets both to 0.0f
                juce::MidiBuffer mHost;
                mHost.addEvent(juce::MidiMessage::controllerEvent(1, 1, 96), 0);
                mHost.addEvent(juce::MidiMessage::pitchWheel(1, 14000), 4);
                pumpBlocksPeak(proc, 2, &mHost);
                ed->refreshFromProcessorNow();
                const bool hostSynced = wb.modValue() > 0.65f && wb.pitchValue() > 0.50f;
                juce::MidiBuffer mReset;
                mReset.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 0);
                pumpBlocksPeak(proc, 2, &mReset);
                ed->refreshFromProcessorNow();
                check(hostSynced && wb.modValue() < 0.01f && std::abs(wb.pitchValue()) < 0.01f,
                      "Host MIDI CC 1 / Pitch Bend sync UI wheels and CC 121 resets both to 0.0f");

                // Classic Bender mode toggle
                ed->setClassicBenderMode(true);
                const auto bCtr = wb.classicTorusRect().getCentre();
                wb.mouseDown(makeEvent(wb, bCtr, juce::ModifierKeys::leftButtonModifier));
                wb.mouseDrag(makeEvent(wb, { bCtr.x + 30.0f, bCtr.y - 35.0f }, juce::ModifierKeys::leftButtonModifier));
                const bool classicActive = wb.pitchValue() > 0.2f && wb.modTriggerValue();
                wb.mouseUp(makeEvent(wb, bCtr, juce::ModifierKeys::noModifiers));
                check(classicActive && std::abs(wb.pitchValue()) < 1e-4f && !wb.modTriggerValue(),
                      "Classic Bender mode drives pitch bend + LFO push and spring-returns cleanly");
                ed->setClassicBenderMode(false);
                proc.allNotesOff();
                pumpBlocksPeak(proc, 4);
            }

            // A vertical keybed drag is key pressure: the AFTER TOUCH slider keeps its value and the pressure ends at mouse-up
            {
                auto& kb = ed->keyboardView();
                const int prevProgram = proc.getCurrentProgram();
                proc.setCurrentProgram(8); // ORGAN 1: instant envelopes, steady level
                proc.setAftertouchMode(3);
                proc.setAftertouch(0.5f);
                juce::MidiBuffer noPressure; // clear pressure left by earlier checks
                noPressure.addEvent(juce::MidiMessage::channelPressureChange(1, 0), 0);
                pumpBlocksPeak(proc, 100, &noPressure);
                const auto key = kb.keyBoundsForNote(60);
                const juce::Point<float> top{ key.getX() + key.getWidth() * 0.3f, key.getY() + 6.0f };
                const auto low = top.translated(0.0f, std::min(75.0f, key.getHeight() - 12.0f));
                auto pressPeak = [&](bool drag) {
                    kb.mouseDown(makeEvent(kb, top, juce::ModifierKeys::leftButtonModifier));
                    if (drag) kb.mouseDrag(makeEvent(kb, low, juce::ModifierKeys::leftButtonModifier));
                    pumpBlocksPeak(proc, 60);
                    const float pk = pumpBlocksPeak(proc, 60);
                    kb.mouseUp(makeEvent(kb, drag ? low : top, juce::ModifierKeys::leftButtonModifier));
                    pumpBlocksPeak(proc, 200);
                    return pk;
                };
                const float plain = pressPeak(false);
                const float pressed = pressPeak(true);
                const float after = pressPeak(false);
                const float slider = proc.apvts.getRawParameterValue("aftertouch")->load();
                std::printf("    (keybed drag: plain peak %.4f, dragged %.4f, plain after %.4f, AFTER TOUCH slider %.3f)\n",
                            plain, pressed, after, slider);
                check(std::abs(slider - 0.5f) < 1e-3f && pressed > plain * 1.2f && after * 1.2f < pressed,
                      "A vertical keybed drag sends key pressure, keeps the AFTER TOUCH slider and ends at mouse-up");
                proc.setAftertouch(0.0f);
                proc.setAftertouchMode(0);
                proc.setCurrentProgram(prevProgram);
                pumpBlocksPeak(proc, 40);
            }

            // EDIT MAP cell 21 matches the printed map
            {
                juce::String cell21;
                for (const auto& cell : ed->editMapCells())
                    if (cell.editCode == 21 && cell.paramIndex == 255) cell21 = cell.label;
                check(cell21 == "21 MODE", "EDIT MAP cell 21 reads 21 MODE, as the printed EDIT MAP does");
            }

            // A right-click or Alt-click that moves before mouse-up does not fire a top-bar or PG-800 button
            {
                std::function<juce::TextButton*(juce::Component&, const juce::String&)> findButton =
                    [&](juce::Component& parent, const juce::String& text) -> juce::TextButton* {
                    for (auto* child : parent.getChildren()) {
                        if (auto* b = dynamic_cast<juce::TextButton*>(child); b != nullptr && b->getButtonText() == text) return b;
                        if (auto* b = findButton(*child, text)) return b;
                    }
                    return nullptr;
                };
                int fired = 0;
                for (const char* text : { "LOAD ROM", "MANUAL" }) {
                    auto* b = findButton(*ed, text);
                    if (b == nullptr) {
                        ++fired;
                        continue;
                    }
                    const auto savedClick = b->onClick;
                    b->onClick = [&fired] { ++fired; };
                    for (int mods : { int(juce::ModifierKeys::rightButtonModifier),
                                      int(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier) }) {
                        juce::Component& bc = *b; // Button hides the mouse callbacks
                        const auto ctr = b->getLocalBounds().getCentre().toFloat();
                        bc.mouseDown(makeEvent(*b, ctr, juce::ModifierKeys(mods)));
                        bc.mouseDrag(makeEvent(*b, ctr.translated(1.0f, 0.0f), juce::ModifierKeys(mods)));
                        // A drag with the pointer over the button leaves it down; a headless test has no pointer
                        b->setState(juce::Button::buttonDown);
                        bc.mouseUp(makeEvent(*b, ctr.translated(1.0f, 0.0f), juce::ModifierKeys(mods)));
                        b->setState(juce::Button::buttonNormal);
                    }
                    b->onClick = savedClick;
                }
                check(fired == 0, "A right-click or Alt-click that moves 1 px fires no top-bar or PG-800 button");
            }

            // Tooltips need a TooltipWindow and honour ExtendedSettings::tooltipsEnabled (JX8P-c12)
            {
                const auto countTooltipWindows = [&]() {
                    int n = 0;
                    for (auto* child : ed->getChildren())
                        if (dynamic_cast<juce::TooltipWindow*>(child) != nullptr) ++n;
                    return n;
                };
                check(countTooltipWindows() == 1, "The editor owns a TooltipWindow, so control tooltips show");

                check(ed->leftCheekControls().front()->getTooltip().isNotEmpty(),
                      "JX8P-c12: Left-cheek VOLUME control exposes a live hover tooltip");
                check(ed->pg800Panel().allParamControls().front()->getTooltip().isNotEmpty(),
                      "JX8P-c12: PG-800 controls expose live hover tooltips");
                check(ed->wheelBay().getTooltip().isNotEmpty(),
                      "JX8P-c12: Performance wheel bay exposes a hover tooltip");
                check(ed->unisonStrip().getTooltip().isNotEmpty(),
                      "JX8P-c12: Unison strip exposes a hover tooltip");

                auto& stg = ed->stageComponent();
                auto* stgTip = dynamic_cast<juce::TooltipClient*>(&stg);
                check(stgTip != nullptr, "JX8P-c12: Stage implements TooltipClient for membrane pads and EDIT MAP");
                if (stgTip != nullptr && !ed->membranePads().empty() && !ed->editMapCells().empty()) {
                    const auto padPt = ed->membranePads().front().rect.getCentre();
                    stg.mouseMove(makeEvent(stg, padPt, juce::ModifierKeys::noModifiers));
                    const auto padTooltip = stgTip->getTooltip();
                    const auto cellPt = ed->editMapCells().front().rect.getCentre();
                    stg.mouseMove(makeEvent(stg, cellPt, juce::ModifierKeys::noModifiers));
                    const auto cellTooltip = stgTip->getTooltip();
                    stg.mouseExit(makeEvent(stg, cellPt, juce::ModifierKeys::noModifiers));
                    check(padTooltip.isNotEmpty() && cellTooltip.isNotEmpty(),
                          "JX8P-c12: Hovering membrane pads and EDIT MAP cells updates Stage tooltip");
                }

                // Toggle "Show Tooltips" inside ExtendedSettingsDialog and verify TooltipWindow count 1 -> 0 -> 1
                ed->toggleSettingsOverlay(true);
                juce::ToggleButton* showTipsToggle = nullptr;
                std::function<void(juce::Component&)> findTipsToggle = [&](juce::Component& root) {
                    if (auto* tb = dynamic_cast<juce::ToggleButton*>(&root);
                        tb != nullptr && tb->getButtonText() == "Show Tooltips") {
                        showTipsToggle = tb;
                        return;
                    }
                    if (auto* tc = dynamic_cast<juce::TabbedComponent*>(&root)) {
                        for (int t = 0; t < tc->getNumTabs() && showTipsToggle == nullptr; ++t)
                            if (auto* page = tc->getTabContentComponent(t))
                                findTipsToggle(*page);
                    }
                    if (auto* vp = dynamic_cast<juce::Viewport*>(&root)) {
                        if (auto* viewed = vp->getViewedComponent())
                            findTipsToggle(*viewed);
                    }
                    for (auto* c : root.getChildren()) {
                        findTipsToggle(*c);
                        if (showTipsToggle != nullptr) return;
                    }
                };
                findTipsToggle(*ed);
                check(showTipsToggle != nullptr, "JX8P-c12: ExtendedSettingsDialog exposes Show Tooltips toggle");
                if (showTipsToggle != nullptr) {
                    showTipsToggle->setToggleState(false, juce::sendNotificationSync);
                    const int afterOff = countTooltipWindows();
                    showTipsToggle->setToggleState(true, juce::sendNotificationSync);
                    const int afterOn = countTooltipWindows();
                    check(afterOff == 0 && afterOn == 1 && proc.getExtendedSettings().tooltipsEnabled,
                          "JX8P-c12: Show Tooltips toggle removes and restores TooltipWindow live");
                }
                ed->toggleSettingsOverlay(false);

                // Formatted text round-trip (ATC1-c11) & Value submenu bipolar center / discrete deduplication (VA-c11)
                auto* mvParam = proc.apvts.getParameter("master_volume");
                auto* rngParam = proc.apvts.getParameter("pg_00");
                auto* tuneParam = proc.apvts.getParameter("pg_02");
                auto* cutParam = proc.apvts.getParameter("pg_23");
                check(mvParam != nullptr && std::abs(mvParam->convertFrom0to1(mvParam->getValueForText("100%")) - 1.0f) < 0.01f,
                      "ATC1-c11: master_volume parses formatted '100%' text");
                check(rngParam != nullptr && juce::roundToInt(rngParam->convertFrom0to1(rngParam->getValueForText("16'"))) <= 31
                          && juce::roundToInt(rngParam->convertFrom0to1(rngParam->getValueForText("2'"))) >= 96,
                      "ATC1-c11: discrete pg_00 DCO-1 Range parses formatted '16\\'' and '2\\'' labels");
                check(tuneParam != nullptr
                          && juce::roundToInt(tuneParam->convertFrom0to1(tuneParam->getValueForText("-12"))) <= 5
                          && juce::roundToInt(tuneParam->convertFrom0to1(tuneParam->getValueForText("12"))) >= 122
                          && std::abs(juce::roundToInt(tuneParam->convertFrom0to1(tuneParam->getValueForText("00"))) - 64) <= 1,
                      "ATC1-c11: bipolar pg_02 DCO-1 Tune parses '-12', '12', and '00'");
                check(cutParam != nullptr
                          && std::abs(juce::roundToInt(cutParam->convertFrom0to1(cutParam->getValueForText("50"))) - 64) <= 1,
                      "ATC1-c11: 00..99 pg_23 VCF Cutoff parses formatted '50' to midpoint ~64");

                juce::PopupMenu tuneMenu;
                std::vector<float> tuneVals;
                proc.midiCc().addValueMenuItems(tuneMenu, "pg_02", tuneVals);
                bool hasBipolarZero = false;
                for (juce::PopupMenu::MenuItemIterator it(tuneMenu); it.next();)
                    if (it.getItem().text == "00" || it.getItem().text == "+00" || it.getItem().text == "0")
                        hasBipolarZero = true;
                check(hasBipolarZero, "VA-c11: Bipolar pg_02 Value submenu includes center zero item");

                juce::PopupMenu rngMenu;
                std::vector<float> rngVals;
                proc.midiCc().addValueMenuItems(rngMenu, "pg_00", rngVals);
                check(rngVals.size() == 4u, "Discrete 4-step pg_00 Value submenu deduplicates to 4 unique range items");

                // PatchBrowser Close ignores right-click and Alt-click + 2px drag (TX81Z-c13)
                ed->toggleBrowserOverlay(true);
                juce::Component* browserClose = nullptr;
                std::function<void(juce::Component&)> findClose = [&](juce::Component& root) {
                    for (auto* c : root.getChildren()) {
                        if (auto* tb = dynamic_cast<juce::TextButton*>(c);
                            tb != nullptr && tb->getButtonText() == "Close") {
                            browserClose = tb;
                            return;
                        }
                        findClose(*c);
                        if (browserClose != nullptr) return;
                    }
                };
                findClose(*ed);
                check(browserClose != nullptr, "TX81Z-c13: PatchBrowser Close button found");
                if (browserClose != nullptr) {
                    juce::Component::SafePointer<juce::Component> safeClose(browserClose);
                    for (int mods : { int(juce::ModifierKeys::rightButtonModifier),
                                      int(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier) }) {
                        if (safeClose == nullptr) break;
                        const auto ctr = safeClose->getLocalBounds().getCentre().toFloat();
                        safeClose->mouseDown(makeEvent(*safeClose, ctr, juce::ModifierKeys(mods)));
                        safeClose->mouseDrag(makeEvent(*safeClose, ctr.translated(2.0f, 1.0f), juce::ModifierKeys(mods)));
                        safeClose->mouseUp(makeEvent(*safeClose, ctr.translated(2.0f, 1.0f), juce::ModifierKeys(mods)));
                    }
                    const bool stayedOpen = (safeClose != nullptr && safeClose->isVisible() && ed->isBrowserOverlayOpen());
                    if (safeClose != nullptr) {
                        const auto ctr = safeClose->getLocalBounds().getCentre().toFloat();
                        safeClose->mouseDown(makeEvent(*safeClose, ctr, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
                        safeClose->mouseUp(makeEvent(*safeClose, ctr, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
                    }
                    check(stayedOpen && !ed->isBrowserOverlayOpen(),
                          "TX81Z-c13: PatchBrowser Close ignores right-click and Alt-click + 2px drag");
                }
                ed->toggleBrowserOverlay(false);
            }

            // Hovering a left-cheek control only peeks its name and value in the readout when PEEK is ON
            {
                auto* vol = ed->leftCheekControls().front();
                const auto ctr = vol->getLocalBounds().getCentre().toFloat();
                ed->pg800Panel().setPeekMode(false);
                ed->pg800Panel().setHoverReadout("PG-800 READY");
                vol->mouseEnter(makeEvent(*vol, ctr, juce::ModifierKeys::noModifiers));
                const auto offReadout = ed->pg800Panel().hoverReadoutText();
                vol->mouseExit(makeEvent(*vol, ctr, juce::ModifierKeys::noModifiers));

                ed->pg800Panel().setPeekMode(true);
                vol->mouseEnter(makeEvent(*vol, ctr, juce::ModifierKeys::noModifiers));
                const auto onReadout = ed->pg800Panel().hoverReadoutText();
                vol->mouseExit(makeEvent(*vol, ctr, juce::ModifierKeys::noModifiers));
                ed->pg800Panel().setPeekMode(false);
                std::printf("    (hover VOLUME: off=\"%s\" peek=\"%s\")\n",
                            offReadout.toRawUTF8(), onReadout.toRawUTF8());
                check(offReadout == "PG-800 READY" && onReadout.startsWith("VOLUME: "),
                      "Hovering a left-cheek control peeks its name and value only when PEEK is ON");
            }

            // 61-Key Keybed: vertical velocity, off-keybed glissando release, QWERTY & Scale-Lock
            {
                auto& kb = ed->keyboardView();
                const auto c4Rect = kb.keyBoundsForNote(60);
                const int velTop = kb.velocityForPoint(60, { c4Rect.getCentreX(), c4Rect.getY() + 4.0f });
                const int velBot = kb.velocityForPoint(60, { c4Rect.getCentreX(), c4Rect.getBottom() - 4.0f });
                check(velTop >= 44 && velBot <= 127 && velBot > velTop + 40,
                      "61-Key Keybed maps vertical Y position to velocity (44..127)");

                kb.mouseDown(makeEvent(kb, c4Rect.getCentre(), juce::ModifierKeys::leftButtonModifier));
                const bool heldOnDown = (kb.heldMouseNote() == 60);
                kb.mouseUp(makeEvent(kb, c4Rect.getCentre(), juce::ModifierKeys::rightButtonModifier));
                const bool heldAfterRightUp = (kb.heldMouseNote() == 60);
                kb.mouseDrag(makeEvent(kb, { -20.0f, -20.0f }, juce::ModifierKeys::leftButtonModifier));
                check(heldOnDown && heldAfterRightUp && kb.heldMouseNote() < 0,
                      "Off-keybed mouse drag glissando cleanly releases held note and right-button mouseUp keeps left hold");

                auto* volCtrl = ed->leftCheekControls().front();
                if (auto* mvP = proc.apvts.getParameter("master_volume")) {
                    mvP->setValueNotifyingHost(mvP->getDefaultValue());
                    const float defRaw = mvP->convertFrom0to1(mvP->getDefaultValue());
                    proc.midiCc().assignCc("master_volume", 89);
                    proc.midiCc().applyCc(89, 127);
                    const bool overrode = std::abs(proc.midiCc().valueFor("master_volume") - defRaw) > 0.1f;
                    volCtrl->setNormValueFromHost(mvP->getDefaultValue());
                    const auto vc = volCtrl->getLocalBounds().getCentre().toFloat();
                    volCtrl->mouseDoubleClick(makeEvent(*volCtrl, vc, juce::ModifierKeys::leftButtonModifier));
                    check(overrode && std::abs(proc.midiCc().valueFor("master_volume") - defRaw) < 0.01f,
                          "Wave 2: Double-click clears active MIDI CC override even when host param equals default");
                    proc.midiCc().assignCc("master_volume", -1);
                }

                // QWERTY syncQwertyKeys seam: 'Q' -> MIDI 60 + audio > 0.01f; Cmd+C triggers zero notes;
                // releasing 'Q' while Cmd is held still releases MIDI 60!
                ed->syncQwertyKeys([](int c) { return c == 'Q'; }, juce::ModifierKeys::noModifiers, true);
                const float qPeak = pumpBlocksPeak(proc, 8);
                const bool qActive = proc.getUiSnapshot().activeNotes[60];
                ed->syncQwertyKeys([](int c) { return c == 'C'; }, juce::ModifierKeys::commandModifier, true);
                const bool qReleasedUnderCmd = !proc.getUiSnapshot().activeNotes[60] && !proc.getUiSnapshot().activeNotes[52];
                check(qActive && qPeak > 0.01f && qReleasedUnderCmd,
                      "QWERTY 'Q' sounds MIDI 60 (>0.01f), Cmd+C triggers zero notes, release under Cmd works");

                // Mid-hold Scale-Lock change never strands a note!
                auto scExt = proc.getExtendedSettings();
                scExt.rt.scaleLockType = static_cast<int>(suite::ScaleLockType::Major);
                scExt.rt.scaleLockRoot = 0; // C Major: C#4 (61) snaps to C4 (60)
                proc.applyExtendedSettings(scExt);
                juce::MidiBuffer mOn;
                mOn.addEvent(juce::MidiMessage::noteOn(1, 61, juce::uint8(105)), 0);
                pumpBlocksPeak(proc, 2, &mOn);
                scExt.rt.scaleLockType = static_cast<int>(suite::ScaleLockType::Off);
                proc.applyExtendedSettings(scExt);
                juce::MidiBuffer mOff;
                mOff.addEvent(juce::MidiMessage::noteOff(1, 61), 0);
                pumpBlocksPeak(proc, 2, &mOff);
                check(!proc.getUiSnapshot().activeNotes[60] && !proc.getUiSnapshot().activeNotes[61],
                      "Mid-hold scale-lock change releases originally mapped note without stranding");

                // Esc / Panic silences held notes cleanly
                ed->syncQwertyKeys([](int c) { return c == 'Q'; }, juce::ModifierKeys::noModifiers, true);
                pumpBlocksPeak(proc, 4);
                ed->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
                pumpBlocksPeak(proc, 4);
                check(!proc.getUiSnapshot().activeNotes[60], "Esc key cleanly releases all performance inputs & notes");

                // MidiOutFramer<16384> streaming test (multi-block SysEx + interleaved 0xF8 clock + NoteOn)
                suite::MidiOutFramer<16384> framer;
                juce::MidiBuffer outMidi;
                const uint8_t stream[] = { 0xF0, 0x41, 0x35, 0xF8, 0x00, 0x21, 0x20, 0x01, 0xF7, 0x90, 0x3C, 0x64 };
                for (uint8_t b : stream) framer.pushByteToMidiBuffer(b, 4, outMidi);
                int syxCnt = 0;
                int rtCnt = 0;
                int ntCnt = 0;
                for (const auto meta : outMidi) {
                    const auto m = meta.getMessage();
                    if (m.isSysEx()) ++syxCnt;
                    if (m.isMidiClock()) ++rtCnt;
                    if (m.isNoteOn()) ++ntCnt;
                }
                check(syxCnt == 1 && rtCnt == 1 && ntCnt == 1,
                      "MidiOutFramer<16384> emits complete SysEx + interleaved 0xF8 clock + NoteOn");

                // Live PopupMenu open + editor teardown safety
                juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
                auto* anyCtrl = ed->leftCheekControls().front();
                anyCtrl->mouseDown(makeEvent(*anyCtrl, anyCtrl->getLocalBounds().toFloat().getCentre(),
                                             juce::ModifierKeys::rightButtonModifier));
                const int beforeTeardown = ed->openMenuCount();
                ed.reset();
                juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
                const bool stillOpen = juce::PopupMenu::dismissAllActiveMenus();
                std::printf("    (PopupMenu beforeTeardown=%d stillOpen=%d)\n", beforeTeardown, stillOpen ? 1 : 0);
                check(beforeTeardown >= 1 && !stillOpen,
                      "Editor destructor cleanly dismisses any open PopupMenu (dismissAllActiveMenus == false)");
            }
        }
        ed.reset();
    }

    // SoftClip passes a -6 dBFS sine unchanged and holds +6 dBFS under the ceiling
    {
        suite::SafetyLimiter lim;
        lim.setMode(suite::SafetyLimiter::Mode::SoftClip);
        lim.setMasterVolumeDb(0.0f);
        lim.setCeilingDb(-0.3f);
        lim.prepare(48000.0);
        float quietErr = 0.0f;
        float loudPeak = 0.0f;
        for (float amp : { 0.5f, 2.0f }) {
            std::vector<float> l(4800), r(4800);
            for (size_t i = 0; i < l.size(); ++i)
                l[i] = r[i] = amp * std::sin(juce::MathConstants<float>::twoPi * 1000.0f * float(i) / 48000.0f);
            const std::vector<float> in = l;
            lim.process(l.data(), r.data(), int(l.size()));
            for (size_t i = 0; i < l.size(); ++i) {
                quietErr = amp < 1.0f ? std::max(quietErr, std::abs(l[i] - in[i])) : quietErr;
                loudPeak = amp > 1.0f ? std::max(loudPeak, std::abs(l[i])) : loudPeak;
            }
        }
        std::printf("    (SoftClip: -6 dBFS max error %.6f, +6 dBFS peak %.6f)\n", quietErr, loudPeak);
        check(quietErr == 0.0f && loudPeak <= std::pow(10.0f, -0.3f / 20.0f),
              "SoftClip leaves a -6 dBFS sine unchanged and holds +6 dBFS at the ceiling");
    }

    // Stuck notes, in standalone mode and, with OPENJX8P_TEST_ROM_DIR set, in ROM mode
    for (int pass = 0; pass < 2; ++pass) {
        const char* romDir = std::getenv("OPENJX8P_TEST_ROM_DIR");
        if (pass == 1 && romDir == nullptr) break;
        const char* mode = pass == 0 ? "standalone" : "ROM";
        OpenJX8PProcessor proc;
        proc.setTestStorageRoot(tmpRoot);
        proc.setPlayConfigDetails(0, 2, 48000.0, 256);
        proc.prepareToPlay(48000.0, 256);
        if (pass == 1) check(proc.loadRomFromFile(juce::File(romDir)), "Stuck-note checks load the ROMs");
        proc.initPatch();
        juce::AudioBuffer<float> buf(2, 64);

        // A block that misses the board lock (for example while the host saves state) must keep its note-off
        juce::MidiBuffer lockOn;
        lockOn.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 7);
        const float lockPlayed = pumpBlocksPeak(proc, 40, &lockOn);
        {
            std::promise<void> lockedReady;
            std::promise<void> releaseLock;
            auto releaseFut = releaseLock.get_future();
            std::thread holder([&]() {
                auto lk = proc.acquireBoardLockForTest();
                lockedReady.set_value();
                releaseFut.wait();
            });
            lockedReady.get_future().wait();
            juce::MidiBuffer lockOff;
            lockOff.addEvent(juce::MidiMessage::noteOff(1, 60), 7);
            proc.processBlock(buf, lockOff);
            releaseLock.set_value();
            holder.join();
        }
        pumpBlocksPeak(proc, 2 * 48000 / 256);
        const float lockTail = pumpBlocksPeak(proc, 24000 / 256);
        std::printf("    (%s: note-off sent while the board lock was busy: played peak %.4f, tail peak %.6f)\n", mode, lockPlayed, lockTail);
        check(lockPlayed > 0.01f && lockTail < 1e-4f, pass == 0 ? "Standalone: a note-off sent while the board lock is busy still releases the note"
                                                                : "ROM: a note-off sent while the board lock is busy still releases the note");

        // The host drops MIDI while it bypasses the plugin, so a note-off sent then must not leave the note on
        juce::MidiBuffer bypassOn;
        bypassOn.addEvent(juce::MidiMessage::noteOn(1, 62, juce::uint8(100)), 7);
        const float bypassPlayed = pumpBlocksPeak(proc, 40, &bypassOn);
        juce::MidiBuffer bypassOff;
        bypassOff.addEvent(juce::MidiMessage::noteOff(1, 62), 7);
        proc.processBlockBypassed(buf, bypassOff);
        pumpBlocksPeak(proc, 2 * 48000 / 256);
        const float bypassTail = pumpBlocksPeak(proc, 24000 / 256);
        std::printf("    (%s: note-off sent while bypassed: played peak %.4f, tail peak %.6f)\n", mode, bypassPlayed, bypassTail);
        check(bypassPlayed > 0.01f && bypassTail < 1e-4f, pass == 0 ? "Standalone: a note-off sent while bypassed still releases the note"
                                                                    : "ROM: a note-off sent while bypassed still releases the note");

        // The same with sustain down: the pedal-up is lost as well, so the release must lift the pedal too
        juce::MidiBuffer susOn;
        susOn.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
        susOn.addEvent(juce::MidiMessage::noteOn(1, 65, juce::uint8(100)), 7);
        const float susPlayed = pumpBlocksPeak(proc, 40, &susOn);
        juce::MidiBuffer susOff;
        susOff.addEvent(juce::MidiMessage::noteOff(1, 65), 7);
        susOff.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 9);
        proc.processBlockBypassed(buf, susOff);
        pumpBlocksPeak(proc, 2 * 48000 / 256);
        const float susTail = pumpBlocksPeak(proc, 24000 / 256);
        std::printf("    (%s: note-off and pedal-up sent while bypassed: played peak %.4f, tail peak %.6f)\n", mode, susPlayed, susTail);
        check(susPlayed > 0.01f && susTail < 1e-4f, pass == 0 ? "Standalone: a sustained note whose note-off and pedal-up came while bypassed releases"
                                                              : "ROM: a sustained note whose note-off and pedal-up came while bypassed releases");

        // A VST3 host can send a note-off in a zero-sample process call
        juce::MidiBuffer zeroOn;
        zeroOn.addEvent(juce::MidiMessage::noteOn(1, 64, juce::uint8(100)), 7);
        const float zeroPlayed = pumpBlocksPeak(proc, 40, &zeroOn);
        juce::MidiBuffer zeroOff;
        zeroOff.addEvent(juce::MidiMessage::noteOff(1, 64), 0);
        juce::AudioBuffer<float> emptyBuf(2, 0);
        proc.processBlock(emptyBuf, zeroOff);
        pumpBlocksPeak(proc, 2 * 48000 / 256);
        const float zeroTail = pumpBlocksPeak(proc, 24000 / 256);
        std::printf("    (%s: note-off sent in a zero-sample block: played peak %.4f, tail peak %.6f)\n", mode, zeroPlayed, zeroTail);
        check(zeroPlayed > 0.01f && zeroTail < 1e-4f, pass == 0 ? "Standalone: a note-off sent in a zero-sample block still releases the note"
                                                                : "ROM: a note-off sent in a zero-sample block still releases the note");

        // A key-up must not be lost when the UI command queue fills while another thread holds the board lock
        {
            std::promise<void> lockedReady;
            std::thread holder([&]() {
                auto lk = proc.acquireBoardLockForTest();
                lockedReady.set_value();
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
            });
            lockedReady.get_future().wait();
            proc.sendLocalKey(60, 100);
            for (int i = 0; i < 300; ++i) proc.sendLocalKey(61, 0);
            proc.sendLocalKey(60, 0);
            holder.join();
        }
        pumpBlocksPeak(proc, 2 * 48000 / 256);
        const float uiTail = pumpBlocksPeak(proc, 24000 / 256);
        std::printf("    (%s: key-up queued behind 300 UI commands while the lock was busy: tail peak %.6f)\n", mode, uiTail);
        check(uiTail < 1e-4f, pass == 0 ? "Standalone: a full UI command queue does not drop a key-up"
                                        : "ROM: a full UI command queue does not drop a key-up");
    }

    // ROM mode: after host automation floods a parameter, the firmware keeps the value it ends on
    if (const char* romDir = std::getenv("OPENJX8P_TEST_ROM_DIR")) {
        OpenJX8PProcessor proc;
        proc.setTestStorageRoot(tmpRoot);
        proc.setPlayConfigDetails(0, 2, 48000.0, 16);
        proc.prepareToPlay(48000.0, 16);
        check(proc.loadRomFromFile(juce::File(romDir)), "Automation checks load the ROMs");
        proc.setCurrentProgram(0);
        auto* cutoff = proc.apvts.getParameter("pg_23");
        auto* keyAssign = proc.apvts.getParameter("key_assign_mode");
        juce::AudioBuffer<float> buf(2, 16);
        auto pump = [&](int blocks) {
            for (int b = 0; b < blocks; ++b) {
                buf.clear();
                juce::MidiBuffer midi;
                proc.processBlock(buf, midi);
            }
        };
        pump(3000);
        juce::Random rng(1);
        auto flood = [&](juce::RangedAudioParameter* param, float end) {
            for (int b = 0; b < 1500; ++b) {
                param->setValueNotifyingHost(rng.nextFloat());
                pump(1);
            }
            param->setValueNotifyingHost(end);
            pump(9000);
        };
        flood(keyAssign, 0.0f);
        flood(cutoff, cutoff->convertTo0to1(45.0f));
        const auto snap = proc.getUiSnapshot();
        const int fwKeyAssign = jx8p::keyAssignHwCodeToIndex(snap.keyAssignMode);
        std::printf("    (ROM: after 1500 automation steps: VCF Cutoff %d (want 45), Key Assign %d (want 0))\n",
                    int(snap.params[23]), fwKeyAssign);
        check(snap.params[23] == 45 && fwKeyAssign == 0,
              "ROM: the firmware keeps the last VCF Cutoff and Key Assign values after an automation flood");

        // ROM mode 24-voice polyphony across 4 synchronized JX8PBoard instances:
        // 1 voice stays on board 0 (boards 1..3 idle), 24 simultaneous notes engage all 24 voices,
        // and Note Offs silence all 24 voices cleanly.
        proc.initPatch();
        proc.sendPg800Param(23, 110); // VCF open
        proc.sendPg800Param(32, 16);  // Chorus off
        proc.sendPg800Param(41, 0);   // ENV2 instant attack
        proc.sendPg800Param(43, 127); // ENV2 full sustain
        proc.sendPg800Param(44, 10);  // ENV2 short release
        proc.sendPg800Param(47, 96);  // VCA mode = ENV2
        pump(300);

        juce::MidiBuffer oneOn;
        oneOn.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(108)), 0);
        const float romOnePeak = pumpBlocksPeak(proc, 40, &oneOn);
        const auto oneSnap = proc.getUiSnapshot();
        int expActiveOnSingle = 0;
        for (size_t v = 6; v < 24; ++v) {
            if (oneSnap.voices[v].active) ++expActiveOnSingle;
        }
        juce::MidiBuffer oneOff;
        oneOff.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
        pumpBlocksPeak(proc, 120, &oneOff);

        juce::MidiBuffer chord24On;
        for (int i = 0; i < 24; ++i)
            chord24On.addEvent(juce::MidiMessage::noteOn(1, 48 + i, juce::uint8(100)), 0);
        const float rom24Peak = pumpBlocksPeak(proc, 80, &chord24On);
        const auto chord24Snap = proc.getUiSnapshot();
        int rom24Active = 0;
        for (const auto& vt : chord24Snap.voices) {
            if (vt.active) ++rom24Active;
        }
        juce::MidiBuffer chord24Off;
        for (int i = 0; i < 24; ++i)
            chord24Off.addEvent(juce::MidiMessage::noteOff(1, 48 + i), 0);
        pumpBlocksPeak(proc, 240, &chord24Off);
        const float rom24Tail = pumpBlocksPeak(proc, 60);
        const auto after24Snap = proc.getUiSnapshot();
        int rom24Remaining = 0;
        for (const auto& vt : after24Snap.voices) {
            if (vt.active) ++rom24Remaining;
        }
        std::printf("    (ROM 24-voice: singlePk=%.4f expActive=%d chord24Pk=%.4f active=%d/24 tail=%.6f rem=%d)\n",
                    romOnePeak, expActiveOnSingle, rom24Peak, rom24Active, rom24Tail, rom24Remaining);
        check(romOnePeak > 0.05f && expActiveOnSingle == 0,
              "ROM: single note plays on board 0 while expansion boards 1..3 remain idle");
        check(rom24Peak > 0.1f && rom24Active == 24 && rom24Tail < 1e-4f && rom24Remaining == 0,
              "ROM: 24 simultaneous notes play across all 4 boards without stealing and release cleanly");
    }

    tmpRoot.deleteRecursively();
    std::printf("=== OpenAM-JX8P Verification: %s (%d failures) ===\n",
                gFails == 0 ? "PASS" : "FAIL", gFails);
    return gFails == 0 ? 0 : 1;
}

bool saveEditorPng(OpenJX8PEditor& ed, float scale, const juce::String& outPath) {
    const int imgW = int(std::lround(float(ed.getWidth()) * scale));
    const int imgH = int(std::lround(float(ed.getHeight()) * scale));
    juce::Image img(juce::Image::ARGB, imgW, imgH, true);
    {
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::scale(scale));
        ed.paintEntireComponent(g, false);
    }
    juce::File outFile(juce::File::isAbsolutePath(outPath)
                           ? juce::File(outPath)
                           : juce::File::getCurrentWorkingDirectory().getChildFile(outPath));
    outFile.getParentDirectory().createDirectory();
    outFile.deleteFile();
    juce::PNGImageFormat png;
    auto os = outFile.createOutputStream();
    if (!os) return false;
    const bool ok = png.writeImageToStream(img, *os);
    std::printf("  Saved PNG: %s (%dx%d)\n", outFile.getFullPathName().toRawUTF8(), imgW, imgH);
    return ok;
}

} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;

    bool runTests = false;
    bool expanded = false;
    bool classicBender = false;
    bool demoMode = false;
    float scale = 1.0f;
    juce::String outPath = "docs/screenshots/preview.png";
    bool explicitOut = false;

    for (int i = 1; i < argc; ++i) {
        const juce::String arg(argv[i]);
        if (arg == "--test-ui" || arg == "--verify-ui") { runTests = true; continue; }
        if (arg == "--demo") { demoMode = true; continue; }
        if (arg == "--norom") { continue; }
        if (arg == "--expanded" || arg == "--pg800") { expanded = true; continue; }
        if (arg == "--classic-bender") { classicBender = true; continue; }
        if (arg == "--scale" && i + 1 < argc) { scale = float(std::atof(argv[++i])); continue; }
        if (arg == "--out" && i + 1 < argc) { outPath = argv[++i]; explicitOut = true; continue; }
        if (!arg.startsWith("--") && !explicitOut) { outPath = arg; explicitOut = true; continue; }
    }

    if (runTests) {
        const int testRc = runComprehensiveTests();
        if (testRc != 0) return testRc;
        if (!explicitOut && !demoMode) return 0;
    }

    OpenJX8PProcessor proc;
    const auto tmpRoot = juce::File::getSpecialLocation(juce::File::tempDirectory)
                             .getChildFile("openam_jx8p_shot_" + juce::String(juce::Time::currentTimeMillis()));
    proc.setTestStorageRoot(tmpRoot);
    proc.setPlayConfigDetails(0, 2, 48000.0, 256);
    proc.prepareToPlay(48000.0, 256);
    proc.setDemoSnapshotState(true);

    std::unique_ptr<OpenJX8PEditor> ed(static_cast<OpenJX8PEditor*>(proc.createEditor()));
    ed->setSize(OpenJX8PEditor::kLogicalW, OpenJX8PEditor::kCollapsedTotalH);
    if (expanded) {
        ed->setPg800Expanded(true);
        ed->setSize(OpenJX8PEditor::kLogicalW, OpenJX8PEditor::kExpandedTotalH);
    }
    if (classicBender) ed->setClassicBenderMode(true);
    ed->refreshFromProcessorNow();

    const bool ok = saveEditorPng(*ed, scale, outPath);
    ed.reset();
    tmpRoot.deleteRecursively();
    return ok ? 0 : 1;
}
