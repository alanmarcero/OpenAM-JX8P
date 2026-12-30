// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ui/Pg800Panel.h"
#include <algorithm>
#include <cmath>

namespace jx8p_ui {

namespace {

constexpr const char* kToneAlphabet = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-+*/.,:;'?!()[]<>";
constexpr int kToneAlphabetLen = 54;

int findAlphabetIndex(char ch) noexcept {
    const char upper = (ch >= 'a' && ch <= 'z') ? static_cast<char>(ch - ('a' - 'A')) : ch;
    int idx = 0;
    while (idx < kToneAlphabetLen) {
        if (kToneAlphabet[idx] == upper) return idx;
        ++idx;
    }
    return 0;
}

} // namespace

Pg800Panel::Pg800Panel(OpenJX8PProcessor& proc, const JX8PLook& look)
    : proc_(proc), look_(look) {
    setOpaque(true);
    setTitle("PG-800 Synthesizer Programmer");

    const auto& specs = jx8p::toneParamSpecs();
    size_t specIdx = 0;
    while (specIdx < specs.size()) {
        const auto& sp = specs[specIdx];
        JX8PControl::Style st = JX8PControl::Style::Slider;
        float defNorm = float(sp.defaultVal7) / 127.0f;
        if (sp.kind == jx8p::Pg800ControlKind::RotaryKnob) st = JX8PControl::Style::RotaryKnob;
        if (sp.numSteps >= 2) {
            st = JX8PControl::Style::DetentedSwitch;
            const int step = jx8p::decodeDiscreteStep(sp, sp.defaultVal7);
            defNorm = float(step) / float(sp.numSteps - 1);
        }
        auto* ctrl = new JX8PControl(look_, sp.apvtsId, sp.shortLabel, st, defNorm, sp.numSteps, sp.stepLabels);
        wireControl(ctrl, int(specIdx));
        ownedControls_.add(ctrl);
        toneControls_[specIdx] = ctrl;
        allControls_.push_back(ctrl);
        addAndMakeVisible(ctrl);
        ++specIdx;
    }

    // Level-2 & System controls mounted directly on the PG-800 panel so 100% of synthesis
    // and voice-assignment parameters are hands-on above the keybed.
    bendLfoCtrl_ = new JX8PControl(look_, "bend_lfo_depth", "BEND",
                                   JX8PControl::Style::Slider, 40.0f / 127.0f);
    wireAuxControl(bendLfoCtrl_);
    ownedControls_.add(bendLfoCtrl_);
    allControls_.push_back(bendLfoCtrl_);
    addAndMakeVisible(bendLfoCtrl_);

    keyAssignCtrl_ = new JX8PControl(look_, "key_assign_mode", "ASSIGN",
                                     JX8PControl::Style::DetentedSwitch, 0.0f, 6,
                                     std::array<const char*, 6>{ "P1", "U1", "S1", "P2", "U2", "S2" });
    wireAuxControl(keyAssignCtrl_);
    ownedControls_.add(keyAssignCtrl_);
    allControls_.push_back(keyAssignCtrl_);
    addAndMakeVisible(keyAssignCtrl_);

    atModeCtrl_ = new JX8PControl(look_, "aftertouch_mode", "AFTER",
                                  JX8PControl::Style::DetentedSwitch, 0.0f, 4,
                                  std::array<const char*, 6>{ "OFF", "VIB", "BRIL", "VOL", nullptr, nullptr });
    wireAuxControl(atModeCtrl_);
    ownedControls_.add(atModeCtrl_);
    allControls_.push_back(atModeCtrl_);
    addAndMakeVisible(atModeCtrl_);

    uniDetuneCtrl_ = new JX8PControl(look_, "unison_detune", "UNI DET",
                                     JX8PControl::Style::Slider, 12.0f / 127.0f);
    wireAuxControl(uniDetuneCtrl_);
    ownedControls_.add(uniDetuneCtrl_);
    allControls_.push_back(uniDetuneCtrl_);
    addAndMakeVisible(uniDetuneCtrl_);

    masterTuneCtrl_ = new JX8PControl(look_, "master_tune", "A4 TUNE",
                                      JX8PControl::Style::RotaryKnob, 0.5f);
    wireAuxControl(masterTuneCtrl_);
    ownedControls_.add(masterTuneCtrl_);
    allControls_.push_back(masterTuneCtrl_);
    addAndMakeVisible(masterTuneCtrl_);

    turboMidiCtrl_ = new JX8PControl(look_, "turbo_midi", "SERIAL",
                                     JX8PControl::Style::DetentedSwitch, 1.0f, 2,
                                     std::array<const char*, 6>{ "STD", "FAST", nullptr, nullptr, nullptr, nullptr });
    wireAuxControl(turboMidiCtrl_);
    ownedControls_.add(turboMidiCtrl_);
    allControls_.push_back(turboMidiCtrl_);
    addAndMakeVisible(turboMidiCtrl_);

    auto setupBtn = [this](SafeHardwareButton& b, juce::Colour bg, juce::Colour ink, const juce::String& tip) {
        b.setColour(juce::TextButton::buttonColourId, bg);
        b.setColour(juce::TextButton::textColourOffId, ink);
        b.setColour(juce::TextButton::textColourOnId, Palette::kVfdCore);
        b.setTooltip(tip);
        b.setWantsKeyboardFocus(false);
        addAndMakeVisible(b);
    };

    setupBtn(manualBtn_, Palette::kOffWhitePad, Palette::kPadDarkInk,
             "PG-800 Manual — Transmit all current PG-800 control positions to the synthesizer");
    manualBtn_.onClick = [this]() {
        proc_.sendPg800ManualMode();
        setHoverReadout("MANUAL: Panel values active");
    };

    setupBtn(writeBtn_, Palette::kCoralPad, Palette::kCoralInk,
             "PG-800 Write — Arm tone memory write on the synthesizer");
    writeBtn_.onClick = [this]() {
        proc_.tapButton(jx8p::JX8PBoard::Button::Write);
        setHoverReadout("WRITE: Select target tone pad 1..32");
        if (onPatchMutated) onPatchMutated();
    };

    setupBtn(peekBtn_, Palette::kYellowPad.darker(0.18f), Palette::kYellowInk,
             "PEEK Mode — Lock controls to inspect stored values by click or drag without mutating the active tone");
    peekBtn_.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff195341));
    peekBtn_.setClickingTogglesState(false);
    peekBtn_.onClick = [this]() { setPeekMode(!peekMode_); };

    setupBtn(initBtn_, Palette::kTopBarSurface, Palette::kSilverInk,
             "Scratch Init Tone — Initialize clean dual-DCO starter patch (respects locked params)");
    initBtn_.onClick = [this]() {
        proc_.initPatch();
        setHoverReadout("INIT: Loaded clean dual-DCO starter tone");
        if (onPatchMutated) onPatchMutated();
    };

    setupBtn(randBtn_, Palette::kSkyBluePad.darker(0.20f), Palette::kSkyBlueInk,
             "Randomize Tone — Generate musically useful variation (respects locked params)");
    randBtn_.onClick = [this]() {
        proc_.mutateCurrentPatch(0.35f);
        setHoverReadout("RAND: Generated new tone variation");
        if (onPatchMutated) onPatchMutated();
    };
}

Pg800Panel::~Pg800Panel() {
    cancelAllGestures();
}

void Pg800Panel::wireControl(JX8PControl* ctrl, int specIdx) {
    ctrl->onBeginGesture = [this](const juce::String& id) { proc_.uiBeginParamGesture(id); };
    ctrl->onEndGesture = [this](const juce::String& id) { proc_.uiEndParamGesture(id); };
    ctrl->onValueChanged = [this, specIdx](const juce::String&, float norm01) {
        const auto& sp = jx8p::toneParamSpecs()[size_t(specIdx)];
        uint8_t val7 = uint8_t(std::clamp(int(std::lround(norm01 * 127.0f)), 0, 127));
        if (sp.numSteps >= 2) {
            const int step = std::clamp(int(std::lround(norm01 * float(sp.numSteps - 1))), 0, sp.numSteps - 1);
            val7 = jx8p::encodeDiscreteStep(sp, step);
        }
        proc_.sendPg800Param(sp.paramIndex, val7);
        const juce::String fmt = juce::String(jx8p::formatToneParamValue(sp, val7));
        setHoverReadout(juce::String(sp.editCode) + " " + sp.fullName + ": " + fmt);
    };
    ctrl->onContextMenu = [this](const juce::String& id, juce::Component& anchor, const juce::MouseEvent& e) {
        if (onParamContextMenu) onParamContextMenu(id, anchor, e);
    };
    ctrl->onHoverChanged = [this, specIdx](const juce::String& id, const juce::String& lbl, bool entered) {
        const auto& sp = jx8p::toneParamSpecs()[size_t(specIdx)];
        const int v = int(lastSnap_.params[sp.paramIndex]);
        const juce::String fmt = juce::String(jx8p::formatToneParamValue(sp, v));
        const juce::String prefix = peekMode_ ? "[PEEK] " : "";
        if (entered) setHoverReadout(prefix + juce::String(sp.editCode) + " " + sp.fullName + ": " + fmt);
        if (onParamHover) onParamHover(id, lbl, fmt, entered);
    };
    ctrl->onPeekInspect = [this, specIdx](const juce::String&) {
        const auto& sp = jx8p::toneParamSpecs()[size_t(specIdx)];
        const int v = int(lastSnap_.params[sp.paramIndex]);
        const juce::String fmt = juce::String(jx8p::formatToneParamValue(sp, v));
        setHoverReadout("[PEEK] " + juce::String(sp.editCode) + " " + sp.fullName + ": " + fmt);
    };
}

juce::String Pg800Panel::formatAuxReadout(const juce::String& id) const {
    if (id == "bend_lfo_depth")
        return "74 Bend LFO Depth: " + juce::String((int(lastSnap_.bendLfoDepth) * 100) >> 7);
    if (id == "key_assign_mode") {
        const int idx = jx8p::keyAssignHwCodeToIndex(lastSnap_.keyAssignMode);
        return "Key Assign: " + juce::String(jx8p::keyAssignModeLabel(idx));
    }
    if (id == "aftertouch_mode") {
        int atIdx = 0;
        if ((lastSnap_.aftertouchMask & 0x01u) != 0) atIdx = 1;
        if ((lastSnap_.aftertouchMask & 0x02u) != 0) atIdx = 2;
        if ((lastSnap_.aftertouchMask & 0x04u) != 0) atIdx = 3;
        return "Aftertouch: " + juce::String(jx8p::aftertouchModeLabel(atIdx));
    }
    if (id == "unison_detune")
        return "Unison Detune: " + juce::String(int(lastSnap_.unisonDetune));
    if (id == "master_tune") {
        if (auto* p = proc_.apvts.getParameter("master_tune"))
            return "Master Tune: " + p->getText(p->convertTo0to1(proc_.midiCc().valueFor("master_tune")), 64);
    }
    if (id == "turbo_midi")
        return juce::String("Serial Speed: ") + (lastSnap_.turboMidi ? "FAST" : "STANDARD");
    if (auto* p = proc_.apvts.getParameter(id))
        return p->getName(48) + ": " + p->getText(p->convertTo0to1(proc_.midiCc().valueFor(id)), 64);
    return id;
}

void Pg800Panel::wireAuxControl(JX8PControl* ctrl) {
    ctrl->onBeginGesture = [this](const juce::String& id) { proc_.uiBeginParamGesture(id); };
    ctrl->onEndGesture = [this](const juce::String& id) { proc_.uiEndParamGesture(id); };
    ctrl->onValueChanged = [this](const juce::String& id, float norm01) {
        if (id == "bend_lfo_depth") {
            const uint8_t v = uint8_t(std::clamp(int(std::lround(norm01 * 127.0f)), 0, 127));
            proc_.setBendLfoDepth(v);
            setHoverReadout("74 Bend LFO Depth: " + juce::String((int(v) * 100) >> 7));
            return;
        }
        if (id == "key_assign_mode") {
            const int idx = std::clamp(int(std::lround(norm01 * 5.0f)), 0, 5);
            proc_.setKeyAssignMode(idx);
            setHoverReadout("Key Assign: " + juce::String(jx8p::keyAssignModeLabel(idx)));
            return;
        }
        if (id == "aftertouch_mode") {
            const int idx = std::clamp(int(std::lround(norm01 * 3.0f)), 0, 3);
            proc_.setAftertouchMode(idx);
            setHoverReadout("Aftertouch: " + juce::String(jx8p::aftertouchModeLabel(idx)));
            return;
        }
        if (id == "unison_detune") {
            const uint8_t v = uint8_t(std::clamp(int(std::lround(norm01 * 127.0f)), 0, 127));
            proc_.setUnisonDetune(v);
            setHoverReadout("Unison Detune: " + juce::String(int(v)));
            return;
        }
        if (id == "master_tune") {
            if (auto* p = proc_.apvts.getParameter("master_tune")) {
                p->setValueNotifyingHost(std::clamp(norm01, 0.0f, 1.0f));
                setHoverReadout("Master Tune: " + p->getCurrentValueAsText());
            }
            return;
        }
        if (id == "turbo_midi") {
            const bool fast = norm01 >= 0.5f;
            proc_.setTurboMidi(fast);
            setHoverReadout(juce::String("Serial Speed: ") + (fast ? "FAST" : "STANDARD"));
        }
    };
    ctrl->onContextMenu = [this](const juce::String& id, juce::Component& anchor, const juce::MouseEvent& e) {
        if (onParamContextMenu) onParamContextMenu(id, anchor, e);
    };
    ctrl->onHoverChanged = [this](const juce::String& id, const juce::String& lbl, bool entered) {
        const juce::String txt = formatAuxReadout(id);
        const juce::String prefix = peekMode_ ? "[PEEK] " : "";
        if (entered) setHoverReadout(prefix + txt);
        if (onParamHover) onParamHover(id, lbl, txt, entered);
    };
    ctrl->onPeekInspect = [this](const juce::String& id) {
        setHoverReadout("[PEEK] " + formatAuxReadout(id));
    };
}

void Pg800Panel::setScrollWheelEnabled(bool enabled) {
    scrollEnabled_ = enabled;
    for (auto* c : allControls_) c->setScrollWheelEnabled(enabled);
}

void Pg800Panel::setPeekMode(bool enabled) {
    if (peekMode_ == enabled) return;
    peekMode_ = enabled;
    for (auto* c : allControls_) c->setPeekMode(peekMode_);
    peekBtn_.setToggleState(peekMode_, juce::dontSendNotification);
    peekBtn_.setColour(juce::TextButton::buttonColourId,
                       peekMode_ ? juce::Colour(0xff195341) : Palette::kYellowPad.darker(0.18f));
    peekBtn_.setColour(juce::TextButton::textColourOffId,
                       peekMode_ ? Palette::kVfdCore : Palette::kYellowInk);
    setHoverReadout(peekMode_ ? "[PEEK] Touch any control to inspect stored value"
                              : "PG-800 LIVE: Controls transmit directly");
    // Repaint the full PROGRAMMER module bay so peekSlit and its bloom above peekBtn_ always clear/light.
    const auto bay = moduleBoxes_[11].rect.isEmpty() ? getLocalBounds() : moduleBoxes_[11].rect.toNearestInt();
    repaint(bay);
}

void Pg800Panel::cancelAllGestures() {
    for (auto* c : allControls_) c->cancelActiveGesture();
}

void Pg800Panel::setHoverReadout(const juce::String& text) {
    if (hoverReadout_ == text) return;
    hoverReadout_ = text;
    repaint(consoleDisplayRect_.toNearestInt());
}

juce::Rectangle<float> Pg800Panel::toneNameCellBounds(int idx0to9) const noexcept {
    if (idx0to9 < 0 || idx0to9 >= kToneNameLen) return {};
    return toneNameCells_[size_t(idx0to9)];
}

void Pg800Panel::stepToneNameCell(int idx0to9, int delta) {
    if (idx0to9 < 0 || idx0to9 >= kToneNameLen || delta == 0) return;
    if (peekMode_) {
        setHoverReadout("[PEEK] Tone Name [" + juce::String(idx0to9 + 1) + "]: '"
                        + juce::String::charToString(lastSnap_.toneNameChars[size_t(idx0to9)]) + "'");
        return;
    }
    const int cur = findAlphabetIndex(lastSnap_.toneNameChars[size_t(idx0to9)]);
    const int next = (cur + (delta % kToneAlphabetLen) + kToneAlphabetLen) % kToneAlphabetLen;
    const char nextCh = kToneAlphabet[next];
    lastSnap_.toneNameChars[size_t(idx0to9)] = nextCh;
    proc_.setToneNameChar(idx0to9, nextCh);
    setHoverReadout("Tone Name [" + juce::String(idx0to9 + 1) + "/10]: '"
                    + juce::String::charToString(nextCh) + "'");
    repaint(consoleDisplayRect_.toNearestInt());
    if (onPatchMutated) onPatchMutated();
}

int Pg800Panel::hitTestToneNameCell(juce::Point<float> pt) const noexcept {
    int idx = 0;
    while (idx < kToneNameLen) {
        if (toneNameCells_[size_t(idx)].contains(pt)) return idx;
        ++idx;
    }
    return -1;
}

void Pg800Panel::mouseDown(const juce::MouseEvent& e) {
    if (isMenuTrigger(e) || !e.mods.isLeftButtonDown()) return;
    const int cell = hitTestToneNameCell(e.position);
    if (cell < 0) return;
    stepToneNameCell(cell, e.mods.isShiftDown() ? -1 : 1);
}

void Pg800Panel::mouseDoubleClick(const juce::MouseEvent& e) {
    if (isMenuTrigger(e)) return;
    const int cell = hitTestToneNameCell(e.position);
    if (cell < 0 || peekMode_) return;
    lastSnap_.toneNameChars[size_t(cell)] = ' ';
    proc_.setToneNameChar(cell, ' ');
    setHoverReadout("Tone Name [" + juce::String(cell + 1) + "/10]: cleared");
    repaint(consoleDisplayRect_.toNearestInt());
    if (onPatchMutated) onPatchMutated();
}

void Pg800Panel::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    if (!scrollEnabled_ || wheel.deltaY == 0.0f) return;
    const int cell = hitTestToneNameCell(e.position);
    if (cell < 0) return;
    stepToneNameCell(cell, wheel.deltaY > 0.0f ? 1 : -1);
}

void Pg800Panel::mouseMove(const juce::MouseEvent& e) {
    const int cell = hitTestToneNameCell(e.position);
    if (cell >= 0) {
        setTooltip("Tone Name Character " + juce::String(cell + 1)
                   + " — Click or scroll to step A-Z / 0-9; Shift-click steps back; double-click clears to space");
    }
    if (cell < 0 && getTooltip().isNotEmpty()) setTooltip({});
    if (cell == hoveredNameCell_) return;
    hoveredNameCell_ = cell;
    repaint(consoleDisplayRect_.toNearestInt());
}

void Pg800Panel::mouseExit(const juce::MouseEvent&) {
    setTooltip({});
    if (hoveredNameCell_ < 0) return;
    hoveredNameCell_ = -1;
    repaint(consoleDisplayRect_.toNearestInt());
}

void Pg800Panel::syncFromSnapshot(const JX8PUiSnapshot& snap) {
    const auto& specs = jx8p::toneParamSpecs();
    size_t i = 0;
    while (i < specs.size()) {
        const auto& sp = specs[i];
        const int val7 = int(snap.params[sp.paramIndex]);
        float norm = float(val7) / 127.0f;
        if (sp.numSteps >= 2) {
            const int step = jx8p::decodeDiscreteStep(sp, val7);
            norm = float(step) / float(sp.numSteps - 1);
        }
        toneControls_[i]->setNormValueFromHost(norm);
        const int cc = proc_.midiCc().assignment(sp.apvtsId);
        const juce::String ccTag = (cc >= 0) ? (" [CC " + juce::String(cc) + "]") : juce::String{};
        toneControls_[i]->setTooltip(
            juce::String(sp.editCode) + " " + sp.fullName + ": " + juce::String(jx8p::formatToneParamValue(sp, val7))
            + ccTag + " — Double-click to reset; right-click or Alt-click for Lock / CC / Value");
        ++i;
    }

    auto syncAuxTooltip = [this](JX8PControl* ctrl, const juce::String& summary) {
        if (ctrl == nullptr) return;
        const int cc = proc_.midiCc().assignment(ctrl->paramId());
        const juce::String ccTag = (cc >= 0) ? (" [CC " + juce::String(cc) + "]") : juce::String{};
        ctrl->setTooltip(summary + ccTag + " — Double-click to reset; right-click or Alt-click for Lock / CC / Value");
    };

    if (bendLfoCtrl_ != nullptr) {
        bendLfoCtrl_->setNormValueFromHost(float(snap.bendLfoDepth) / 127.0f);
        syncAuxTooltip(bendLfoCtrl_, "74 Bend LFO Depth: " + juce::String((int(snap.bendLfoDepth) * 100) >> 7));
    }
    if (keyAssignCtrl_ != nullptr) {
        const int kaIdx = jx8p::keyAssignHwCodeToIndex(snap.keyAssignMode);
        keyAssignCtrl_->setNormValueFromHost(float(kaIdx) / 5.0f);
        syncAuxTooltip(keyAssignCtrl_, "Key Assign Mode: " + juce::String(jx8p::keyAssignModeLabel(kaIdx)));
    }
    if (atModeCtrl_ != nullptr) {
        int atIdx = 0;
        if ((snap.aftertouchMask & 0x01u) != 0) atIdx = 1;
        if ((snap.aftertouchMask & 0x02u) != 0) atIdx = 2;
        if ((snap.aftertouchMask & 0x04u) != 0) atIdx = 3;
        atModeCtrl_->setNormValueFromHost(float(atIdx) / 3.0f);
        syncAuxTooltip(atModeCtrl_, "Aftertouch Mode: " + juce::String(jx8p::aftertouchModeLabel(atIdx)));
    }
    if (uniDetuneCtrl_ != nullptr) {
        uniDetuneCtrl_->setNormValueFromHost(float(snap.unisonDetune) / 127.0f);
        syncAuxTooltip(uniDetuneCtrl_, "Unison Detune: " + juce::String(int(snap.unisonDetune)));
    }
    if (masterTuneCtrl_ != nullptr) {
        if (auto* p = proc_.apvts.getParameter("master_tune")) {
            const float norm = p->convertTo0to1(proc_.midiCc().valueFor("master_tune"));
            masterTuneCtrl_->setNormValueFromHost(norm);
            syncAuxTooltip(masterTuneCtrl_, "Master Tune: " + p->getText(norm, 64));
        }
    }
    if (turboMidiCtrl_ != nullptr) {
        turboMidiCtrl_->setNormValueFromHost(snap.turboMidi ? 1.0f : 0.0f);
        syncAuxTooltip(turboMidiCtrl_, juce::String("Low-Latency Serial: ") + (snap.turboMidi ? "FAST" : "STANDARD"));
    }

    const bool isLearning = proc_.midiCc().isLearning();
    if (isLearning) {
        auto display = proc_.midiCc().learningDisplayName();
        if (display.isEmpty()) display = "Parameter";
        wasLearningReadout_ = true;
        setHoverReadout("MIDI LEARN: " + display + " (Esc to cancel)");
    }
    if (!isLearning && wasLearningReadout_) {
        wasLearningReadout_ = false;
        setHoverReadout(peekMode_ ? "[PEEK] Touch any control to inspect stored value"
                                  : "PG-800 READY | Hover or drag any control");
    }

    const bool nameDirty = (snap.toneNameChars != lastSnap_.toneNameChars)
                        || (snap.activeBank != lastSnap_.activeBank)
                        || (snap.activeToneNum != lastSnap_.activeToneNum)
                        || (snap.patchDirty != lastSnap_.patchDirty);
    lastSnap_ = snap;
    if (nameDirty) repaint(consoleDisplayRect_.toNearestInt());
}

void Pg800Panel::resized() {
    // Full-width 1440 x 452 PG-800 Hardware Programmer layout mounted directly above the 61-key keybed.
    // Row 1 (y = 14..226, h = 212): DCO-1, DCO-2, DCO MOD, MIXER, VCF (uniform y = 36..216 baseline).
    // Row 2 (y = 238..440, h = 202): VCA, CHORUS, LFO, ENVELOPE-1, ENVELOPE-2, ASSIGN / TUNE, PG-800 CONSOLE.
    moduleBoxes_[0]  = { "DCO-1",         { 16.0f,   14.0f, 256.0f, 212.0f } };
    moduleBoxes_[1]  = { "DCO-2",         { 280.0f,  14.0f, 362.0f, 212.0f } };
    moduleBoxes_[2]  = { "DCO MOD",       { 650.0f,  14.0f, 110.0f, 212.0f } };
    moduleBoxes_[3]  = { "MIXER",         { 768.0f,  14.0f, 232.0f, 212.0f } };
    moduleBoxes_[4]  = { "VCF",           { 1008.0f, 14.0f, 416.0f, 212.0f } };

    moduleBoxes_[5]  = { "VCA",           { 16.0f,  238.0f, 154.0f, 202.0f } };
    moduleBoxes_[6]  = { "CHORUS",        { 178.0f, 238.0f,  70.0f, 202.0f } };
    moduleBoxes_[7]  = { "LFO",           { 256.0f, 238.0f, 184.0f, 202.0f } };
    moduleBoxes_[8]  = { "ENVELOPE-1",    { 448.0f, 238.0f, 224.0f, 202.0f } };
    moduleBoxes_[9]  = { "ENVELOPE-2",    { 680.0f, 238.0f, 224.0f, 202.0f } };
    moduleBoxes_[10] = { "ASSIGN / TUNE", { 912.0f, 238.0f, 252.0f, 202.0f } };
    moduleBoxes_[11] = { "PROGRAMMER",    { 1172.0f, 238.0f, 252.0f, 202.0f } };

    dcoLinkBracket_ = { 642.0f, 92.0f, 8.0f, 56.0f };

    auto byParam = [&](uint8_t pid) -> JX8PControl* {
        const int idx = jx8p::findToneSpecIndexByParam(pid);
        if (idx < 0) return nullptr;
        return toneControls_[size_t(idx)];
    };

    // Row 1: DCO-1
    byParam(0)->setBounds(22,  36, 48, 180);  // 11 RANGE (4P)
    byParam(1)->setBounds(72,  36, 52, 180);  // 12 WAVE (4P)
    byParam(2)->setBounds(126, 36, 58, 180);  // 13 TUNE (Rotary)
    byParam(3)->setBounds(186, 36, 38, 180);  // 14 LFO (Slider)
    byParam(4)->setBounds(226, 36, 38, 180);  // 15 ENV (Slider)

    // Row 1: DCO-2
    byParam(5)->setBounds(286, 36, 48, 180);  // 21 RANGE (4P)
    byParam(6)->setBounds(336, 36, 50, 180);  // 22 WAVE (4P)
    byParam(7)->setBounds(388, 36, 52, 180);  // 23 CROSS (4P)
    byParam(8)->setBounds(442, 36, 56, 180);  // 24 TUNE (Rotary)
    byParam(9)->setBounds(500, 36, 56, 180);  // 25 FINE (Rotary)
    byParam(10)->setBounds(558, 36, 38, 180); // 26 LFO (Slider)
    byParam(11)->setBounds(598, 36, 38, 180); // 27 ENV (Slider)

    // Row 1: Shared DCO MOD
    byParam(15)->setBounds(656, 36, 46, 180); // 31 DYNA (4P)
    byParam(16)->setBounds(704, 36, 48, 180); // 32 MODE (4P)

    // Row 1: MIXER
    byParam(17)->setBounds(774, 36, 40, 180); // 41 DCO-1
    byParam(18)->setBounds(816, 36, 40, 180); // 42 DCO-2
    byParam(19)->setBounds(858, 36, 40, 180); // 43 ENV
    byParam(20)->setBounds(900, 36, 46, 180); // 44 DYNA (4P)
    byParam(21)->setBounds(948, 36, 46, 180); // 45 MODE (4P)

    // Row 1: VCF
    byParam(22)->setBounds(1014, 36, 46, 180); // 51 HPF (4P)
    byParam(23)->setBounds(1062, 36, 46, 180); // 52 FREQ
    byParam(24)->setBounds(1110, 36, 46, 180); // 53 RES
    byParam(25)->setBounds(1158, 36, 46, 180); // 54 LFO
    byParam(26)->setBounds(1206, 36, 46, 180); // 55 ENV
    byParam(27)->setBounds(1254, 36, 46, 180); // 56 KEYF
    byParam(28)->setBounds(1304, 36, 54, 180); // 57 DYNA (4P)
    byParam(29)->setBounds(1360, 36, 56, 180); // 58 MODE (4P)

    // Row 2: VCA
    byParam(30)->setBounds(22,  258, 40, 174); // 61 LEVEL
    byParam(47)->setBounds(64,  258, 50, 174); // 62 MODE (2P GATE/ENV2)
    byParam(31)->setBounds(116, 258, 48, 174); // 63 DYNA (4P)

    // Row 2: CHORUS
    byParam(32)->setBounds(186, 258, 54, 174); // 64 MODE (3P OFF/I/II)

    // Row 2: LFO (including 74 BEND LFO DEPTH)
    byParam(33)->setBounds(262, 258, 48, 174); // 71 WAVE (3P RND/SQR/SIN)
    byParam(34)->setBounds(312, 258, 38, 174); // 72 DELAY
    byParam(35)->setBounds(352, 258, 38, 174); // 73 RATE
    bendLfoCtrl_->setBounds(392, 258, 42, 174); // 74 BEND

    // Row 2: ENVELOPE-1
    byParam(36)->setBounds(454, 258, 38, 174); // 81 ATTACK
    byParam(37)->setBounds(494, 258, 38, 174); // 82 DECAY
    byParam(38)->setBounds(534, 258, 38, 174); // 83 SUSTAIN
    byParam(39)->setBounds(574, 258, 38, 174); // 84 RELEASE
    byParam(40)->setBounds(616, 258, 50, 174); // 85 KEYF (4P)

    // Row 2: ENVELOPE-2
    byParam(41)->setBounds(686, 258, 38, 174); // 91 ATTACK
    byParam(42)->setBounds(726, 258, 38, 174); // 92 DECAY
    byParam(43)->setBounds(766, 258, 38, 174); // 93 SUSTAIN
    byParam(44)->setBounds(806, 258, 38, 174); // 94 RELEASE
    byParam(45)->setBounds(848, 258, 50, 174); // 95 KEYF (4P)

    // Row 2: ASSIGN / TUNE (Level-2 & System controls)
    keyAssignCtrl_->setBounds(918,  258, 46, 174); // Key Assign (6P)
    atModeCtrl_->setBounds(966,     258, 48, 174); // Aftertouch Mode (4P)
    uniDetuneCtrl_->setBounds(1016, 258, 40, 174); // Unison Detune
    masterTuneCtrl_->setBounds(1058, 258, 52, 174); // Master A4 Tune (Rotary)
    turboMidiCtrl_->setBounds(1112, 258, 46, 174); // Serial Speed (2P)

    // Row 2: PG-800 Console, 10-Char Tone Name Display & Hardware Function Pushbuttons
    consoleBrandRect_   = { 1180.0f, 246.0f, 236.0f, 54.0f };
    consoleDisplayRect_ = { 1180.0f, 304.0f, 236.0f, 78.0f };
    const float cellX0 = consoleDisplayRect_.getX() + 28.0f;
    const float cellW = 20.0f;
    int c = 0;
    while (c < kToneNameLen) {
        toneNameCells_[size_t(c)] = { cellX0 + float(c) * cellW, consoleDisplayRect_.getY() + 7.0f, cellW - 1.5f, 23.0f };
        ++c;
    }
    readoutTextRect_ = { consoleDisplayRect_.getX() + 7.0f, consoleDisplayRect_.getY() + 34.0f,
                         consoleDisplayRect_.getWidth() - 14.0f, 39.0f };

    manualBtn_.setBounds(1180, 398, 52, 30);
    writeBtn_.setBounds(1235,  398, 46, 30);
    peekBtn_.setBounds(1284,   398, 44, 30);
    initBtn_.setBounds(1331,   398, 41, 30);
    randBtn_.setBounds(1375,   398, 41, 30);
}

void Pg800Panel::paintModuleBox(juce::Graphics& g, const ModuleBox& box) const {
    const auto r = box.rect;
    const auto font = look_.condensedBold(11.2f).withExtraKerningFactor(0.08f);
    juce::GlyphArrangement ga;
    ga.addLineOfText(font, box.title, 0.0f, 0.0f);
    const float titleW = ga.getBoundingBox(0, -1, true).getWidth() + 12.0f;
    const float titleX = r.getX() + 10.0f;

    juce::Path frame;
    frame.startNewSubPath(titleX + titleW, r.getY());
    frame.lineTo(r.getRight(), r.getY());
    frame.lineTo(r.getRight(), r.getBottom());
    frame.lineTo(r.getX(), r.getBottom());
    frame.lineTo(r.getX(), r.getY());
    frame.lineTo(titleX, r.getY());

    g.setColour(Palette::kSilverInk.withAlpha(0.84f));
    g.strokePath(frame, juce::PathStrokeType(1.25f));

    g.setFont(font);
    g.setColour(Palette::kSilverInk);
    g.drawText(box.title, titleX, r.getY() - 7.5f, titleW, 15.0f, juce::Justification::centred, false);
}

void Pg800Panel::paintConsoleBay(juce::Graphics& g) const {
    // Compact authentic PG-800 emblem with green SYNTH communication LED.
    const auto br = consoleBrandRect_;
    const juce::Rectangle<float> ledRect(br.getX() + 4.0f, br.getY() + 5.0f, 7.0f, 7.0f);
    g.setColour(juce::Colour(0xff101815));
    g.fillEllipse(ledRect.expanded(1.4f));
    g.setColour(Palette::kVfdSpill.withAlpha(0.38f));
    g.fillEllipse(ledRect.expanded(4.2f));
    g.setColour(Palette::kVfdEmerald);
    g.fillEllipse(ledRect);
    g.setColour(Palette::kVfdCore);
    g.fillEllipse(ledRect.reduced(1.8f));

    g.setColour(Palette::kSilverInk.withAlpha(0.92f));
    g.setFont(look_.condensedBold(9.5f).withExtraKerningFactor(0.10f));
    g.drawText("SYNTH LINK", br.getX() + 16.0f, br.getY() + 2.5f, 84.0f, 12.0f,
               juce::Justification::centredLeft, false);

    g.setFont(look_.displayBold(14.0f).withExtraKerningFactor(0.04f));
    g.drawText("OPENAM", br.getX() + 4.0f, br.getY() + 17.0f, 82.0f, 18.0f,
               juce::Justification::centredLeft, false);
    g.setFont(look_.displayBold(26.0f).withHorizontalScale(1.14f));
    g.drawText("PG-800", br.getX() + 76.0f, br.getY() + 11.0f, 156.0f, 28.0f,
               juce::Justification::centredLeft, false);

    g.setColour(Palette::kVermilion);
    g.fillRect(br.getX() + 4.0f, br.getY() + 40.0f, br.getWidth() - 8.0f, 2.2f);
    g.setColour(Palette::kSilverInk.withAlpha(0.86f));
    g.setFont(look_.semiCondensedBold(9.6f).withExtraKerningFactor(0.10f));
    g.drawText("SYNTHESIZER PROGRAMMER", br.getX() + 4.0f, br.getY() + 43.0f, br.getWidth() - 8.0f, 12.0f,
               juce::Justification::centredLeft, false);

    // Smoked-black emerald readout + 10-character interactive Tone Name strip.
    const auto dr = consoleDisplayRect_;
    g.setColour(Palette::kVfdGlass);
    g.fillRoundedRectangle(dr, 3.5f);
    g.setColour(Palette::kVfdCavity);
    g.fillRoundedRectangle(dr.reduced(1.5f), 2.5f);
    g.setColour(peekMode_ ? Palette::kYellowPad.withAlpha(0.75f) : Palette::kVfdEmerald.withAlpha(0.45f));
    g.drawRoundedRectangle(dr.reduced(0.5f), 3.5f, 1.0f);

    char bankCh = 'P';
    if (lastSnap_.activeBank == 0) bankCh = 'C';
    if (lastSnap_.activeBank == 1) bankCh = 'I';
    const juce::String slotTag = juce::String::charToString(bankCh)
                               + juce::String::formatted("%02d", int(lastSnap_.activeToneNum) + 1);
    g.setColour(Palette::kVfdEmerald.withAlpha(0.85f));
    g.setFont(look_.monoMedium(8.2f));
    g.drawText(slotTag, dr.getX() + 4.0f, dr.getY() + 13.0f, 23.0f, 14.0f, juce::Justification::centred, false);

    g.setFont(look_.monoMedium(12.4f));
    int c = 0;
    while (c < kToneNameLen) {
        const auto cr = toneNameCells_[size_t(c)];
        const bool isHov = (c == hoveredNameCell_);
        g.setColour(isHov ? juce::Colour(0xff193c30) : juce::Colour(0xff0d1c17));
        g.fillRoundedRectangle(cr, 2.0f);
        g.setColour(isHov ? Palette::kVfdEmerald.withAlpha(0.90f) : juce::Colour(0xff1e3b31));
        g.drawRoundedRectangle(cr, 2.0f, 0.8f);
        const char ch = lastSnap_.toneNameChars[size_t(c)];
        if (ch != ' ') {
            g.setColour(Palette::kVfdEmerald.withAlpha(0.22f));
            g.drawText(juce::String::charToString(ch), cr.expanded(0.6f), juce::Justification::centred, false);
        }
        g.setColour(Palette::kVfdCore);
        g.drawText(juce::String::charToString(ch), cr, juce::Justification::centred, false);
        ++c;
    }

    // PEEK status slit LED centered cleanly between display bezel and PEEK button
    const auto pb = peekBtn_.getBounds().toFloat();
    const juce::Rectangle<float> peekSlit(pb.getCentreX() - 5.5f, pb.getY() - 8.5f, 11.0f, 3.0f);
    JX8PLook::drawRedSlitLed(g, peekSlit, peekMode_);

    g.setColour(juce::Colour(0xff1a3028));
    g.fillRect(dr.getX() + 6.0f, dr.getY() + 34.5f, dr.getWidth() - 12.0f, 0.8f);

    g.setColour((peekMode_ || wasLearningReadout_) ? Palette::kYellowPad : Palette::kVfdCore);
    g.setFont(look_.monoMedium(9.4f));
    g.drawFittedText(hoverReadout_, readoutTextRect_.toNearestInt(), juce::Justification::centredLeft, 2);
}

void Pg800Panel::paint(juce::Graphics& g) {
    const auto b = getLocalBounds().toFloat();
    // Machined recessed side rails grounding the PG-800 chassis inside the JX-8P frame.
    JX8PLook::drawPewterPanel(g, { 0.0f, 0.0f, 8.0f, b.getHeight() }, look_.pewterGrainTile(), 0.0f, true);
    JX8PLook::drawPewterPanel(g, { b.getWidth() - 8.0f, 0.0f, 8.0f, b.getHeight() }, look_.pewterGrainTile(), 0.0f, true);
    JX8PLook::drawPewterPanel(g, { 8.0f, 0.0f, b.getWidth() - 16.0f, b.getHeight() }, look_.pewterGrainTile(), 0.0f, false);
    JX8PLook::drawVerticalSeam(g, 8.0f, 0.0f, b.getHeight());
    JX8PLook::drawVerticalSeam(g, b.getWidth() - 8.0f, 0.0f, b.getHeight());
    JX8PLook::drawHorizontalSeam(g, 0.0f, b.getWidth(), 0.0f, true);
    JX8PLook::drawHorizontalSeam(g, 0.0f, b.getWidth(), b.getBottom() - 2.5f, false);

    for (const auto& box : moduleBoxes_) paintModuleBox(g, box);

    // Authentic white silkscreen bridge joining DCO-1 and DCO-2 into shared DCO MOD.
    g.setColour(Palette::kSilverInk.withAlpha(0.76f));
    g.fillRect(272.0f, 120.0f, 8.0f, 1.3f);
    g.fillRect(dcoLinkBracket_.getX(), 120.0f, dcoLinkBracket_.getWidth(), 1.3f);

    paintConsoleBay(g);
}

} // namespace jx8p_ui
