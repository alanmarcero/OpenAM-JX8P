/* SPDX-License-Identifier: MPL-2.0 */
#include "ui/Pg800Panel.h"
#include <algorithm>
#include <cmath>

namespace jx8p_ui {

Pg800Panel::Pg800Panel(OpenJX8PProcessor& proc, const JX8PLook& look)
    : proc_(proc), look_(look) {
    setOpaque(true);
    setTitle("PG-800 Programmer Deck");

    const auto& specs = jx8p::toneParamSpecs();
    for (size_t i = 0; i < specs.size(); ++i) {
        const auto& sp = specs[i];
        JX8PControl::Style st = JX8PControl::Style::Slider;
        float defNorm = float(sp.defaultVal7) / 127.0f;
        if (sp.kind == jx8p::Pg800ControlKind::RotaryKnob) st = JX8PControl::Style::RotaryKnob;
        if (sp.numSteps >= 2) {
            st = JX8PControl::Style::DetentedSwitch;
            const int step = jx8p::decodeDiscreteStep(sp, sp.defaultVal7);
            defNorm = float(step) / float(sp.numSteps - 1);
        }
        auto* ctrl = new JX8PControl(look_, sp.apvtsId, sp.shortLabel, st, defNorm, sp.numSteps, sp.stepLabels);
        wireControl(ctrl, int(i));
        ownedControls_.add(ctrl);
        toneControls_[i] = ctrl;
        allControls_.push_back(ctrl);
        addAndMakeVisible(ctrl);
    }

    // Level 2 & System controls integrated cleanly beside FUNCTION / PG-800 brand bay.
    bendLfoCtrl_ = new JX8PControl(look_, "bend_lfo_depth", "BEND LFO",
                                   JX8PControl::Style::CompactSlider, 40.0f / 127.0f);
    wireLevel2Control(bendLfoCtrl_);
    ownedControls_.add(bendLfoCtrl_);
    allControls_.push_back(bendLfoCtrl_);
    addAndMakeVisible(bendLfoCtrl_);

    uniDetuneCtrl_ = new JX8PControl(look_, "unison_detune", "UNI DET",
                                     JX8PControl::Style::CompactSlider, 12.0f / 127.0f);
    wireLevel2Control(uniDetuneCtrl_);
    ownedControls_.add(uniDetuneCtrl_);
    allControls_.push_back(uniDetuneCtrl_);
    addAndMakeVisible(uniDetuneCtrl_);

    masterTuneCtrl_ = new JX8PControl(look_, "master_tune", "A4 TUNE",
                                      JX8PControl::Style::RotaryKnob, 0.5f);
    wireLevel2Control(masterTuneCtrl_);
    ownedControls_.add(masterTuneCtrl_);
    allControls_.push_back(masterTuneCtrl_);
    addAndMakeVisible(masterTuneCtrl_);

    // PG-800 FUNCTION pushbuttons + hardware utility switches.
    auto setupBtn = [this](SafeHardwareButton& b, juce::Colour bg, juce::Colour ink) {
        b.setColour(juce::TextButton::buttonColourId, bg);
        b.setColour(juce::TextButton::textColourOffId, ink);
        b.setColour(juce::TextButton::textColourOnId, Palette::kVfdCore);
        b.setWantsKeyboardFocus(false);
        addAndMakeVisible(b);
    };

    setupBtn(manualBtn_, Palette::kOffWhitePad, Palette::kPadDarkInk);
    manualBtn_.setTooltip("PG-800 Manual — Send all current PG-800 control positions to the synthesizer");
    manualBtn_.onClick = [this]() { proc_.sendPg800ManualMode(); };

    setupBtn(writeBtn_, Palette::kCoralPad, Palette::kCoralInk);
    writeBtn_.setTooltip("PG-800 Write — Arm tone memory write on the synthesizer");
    writeBtn_.onClick = [this]() { proc_.tapButton(jx8p::JX8PBoard::Button::Write); };

    setupBtn(auditionBtn_, Palette::kTopBarSurface, Palette::kSilverInk);
    auditionBtn_.setTooltip("Toggle C-Major Audition Chord");
    auditionBtn_.setClickingTogglesState(true);
    auditionBtn_.onClick = [this]() { proc_.triggerAuditionChord(auditionBtn_.getToggleState()); };

    setupBtn(cartToggleBtn_, Palette::kTopBarSurface, Palette::kSilverInk);
    cartToggleBtn_.setTooltip("Insert or Eject Virtual M-16C Memory Cartridge");
    cartToggleBtn_.setClickingTogglesState(true);
    cartToggleBtn_.setToggleState(true, juce::dontSendNotification);
    cartToggleBtn_.onClick = [this]() {
        const bool in = cartToggleBtn_.getToggleState();
        cartToggleBtn_.setButtonText(in ? "M-16C IN" : "M-16C OUT");
        proc_.setCartridgeInserted(in);
    };

    setupBtn(protectBtn_, Palette::kTopBarSurface, Palette::kSilverInk);
    protectBtn_.setTooltip("Toggle Rear-Panel Memory Protect Switch");
    protectBtn_.setClickingTogglesState(true);
    protectBtn_.onClick = [this]() {
        const bool prot = protectBtn_.getToggleState();
        protectBtn_.setButtonText(prot ? "PROT ON" : "PROTECT");
        proc_.setInternalProtect(prot);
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
        if (entered) setHoverReadout(juce::String(sp.editCode) + " " + sp.fullName + ": " + fmt);
        if (onParamHover) onParamHover(id, lbl, fmt, entered);
    };
}

void Pg800Panel::wireLevel2Control(JX8PControl* ctrl) {
    ctrl->onBeginGesture = [this](const juce::String& id) { proc_.uiBeginParamGesture(id); };
    ctrl->onEndGesture = [this](const juce::String& id) { proc_.uiEndParamGesture(id); };
    ctrl->onValueChanged = [this](const juce::String& id, float norm01) {
        if (id == "bend_lfo_depth") {
            const uint8_t v = uint8_t(std::clamp(int(std::lround(norm01 * 127.0f)), 0, 127));
            proc_.setBendLfoDepth(v);
            setHoverReadout("74 Bend LFO Depth: " + juce::String((int(v) * 100) >> 7));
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
                setHoverReadout("Master Tune: A4 = " + p->getCurrentValueAsText());
            }
        }
    };
    ctrl->onContextMenu = [this](const juce::String& id, juce::Component& anchor, const juce::MouseEvent& e) {
        if (onParamContextMenu) onParamContextMenu(id, anchor, e);
    };
    ctrl->onHoverChanged = [this](const juce::String& id, const juce::String& lbl, bool entered) {
        juce::String valTxt;
        if (auto* p = proc_.apvts.getParameter(id)) valTxt = p->getCurrentValueAsText();
        if (entered) setHoverReadout(lbl + ": " + valTxt);
        if (onParamHover) onParamHover(id, lbl, valTxt, entered);
    };
}

void Pg800Panel::setScrollWheelEnabled(bool enabled) {
    for (auto* c : allControls_) c->setScrollWheelEnabled(enabled);
}

void Pg800Panel::cancelAllGestures() {
    for (auto* c : allControls_) c->cancelActiveGesture();
}

void Pg800Panel::setHoverReadout(const juce::String& text) {
    if (hoverReadout_ == text) return;
    hoverReadout_ = text;
    repaint(telemetryRect_.toNearestInt());
}

void Pg800Panel::syncFromSnapshot(const JX8PUiSnapshot& snap) {
    const auto& specs = jx8p::toneParamSpecs();
    for (size_t i = 0; i < specs.size(); ++i) {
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
    }
    if (bendLfoCtrl_ != nullptr) {
        bendLfoCtrl_->setNormValueFromHost(float(snap.bendLfoDepth) / 127.0f);
        const int cc = proc_.midiCc().assignment("bend_lfo_depth");
        const juce::String ccTag = (cc >= 0) ? (" [CC " + juce::String(cc) + "]") : juce::String{};
        bendLfoCtrl_->setTooltip("74 Bend LFO Depth: " + juce::String((int(snap.bendLfoDepth) * 100) >> 7) + ccTag
                                 + " — Double-click to reset; right-click or Alt-click for Lock / CC / Value");
    }
    if (uniDetuneCtrl_ != nullptr) {
        uniDetuneCtrl_->setNormValueFromHost(float(snap.unisonDetune) / 127.0f);
        const int cc = proc_.midiCc().assignment("unison_detune");
        const juce::String ccTag = (cc >= 0) ? (" [CC " + juce::String(cc) + "]") : juce::String{};
        uniDetuneCtrl_->setTooltip("Unison Detune: " + juce::String(int(snap.unisonDetune)) + ccTag
                                  + " — Double-click to reset; right-click or Alt-click for Lock / CC / Value");
    }
    if (masterTuneCtrl_ != nullptr) {
        if (auto* p = proc_.apvts.getParameter("master_tune")) {
            masterTuneCtrl_->setNormValueFromHost(p->convertTo0to1(float(snap.masterTuneHz)));
            const int cc = proc_.midiCc().assignment("master_tune");
            const juce::String ccTag = (cc >= 0) ? (" [CC " + juce::String(cc) + "]") : juce::String{};
            masterTuneCtrl_->setTooltip("Master Tune: " + p->getCurrentValueAsText() + ccTag
                                        + " — Double-click to reset to 440.0 Hz; right-click or Alt-click for Lock / CC / Value");
        }
    }

    cartToggleBtn_.setToggleState(snap.cartridgeInserted, juce::dontSendNotification);
    cartToggleBtn_.setButtonText(snap.cartridgeInserted ? "M-16C IN" : "M-16C OUT");
    protectBtn_.setToggleState(snap.internalProtect, juce::dontSendNotification);
    protectBtn_.setButtonText(snap.internalProtect ? "PROT ON" : "PROTECT");

    bool telemDirty = (snap.cartridgeInserted != lastSnap_.cartridgeInserted)
                   || (snap.internalProtect != lastSnap_.internalProtect)
                   || (snap.chorusMode != lastSnap_.chorusMode)
                   || (snap.hpfStep != lastSnap_.hpfStep)
                   || (snap.dco1Wave != lastSnap_.dco1Wave)
                   || (snap.dco2Wave != lastSnap_.dco2Wave)
                   || (snap.xmodMode != lastSnap_.xmodMode)
                   || (std::abs(snap.peakL - lastSnap_.peakL) > 0.002f)
                   || (std::abs(snap.peakR - lastSnap_.peakR) > 0.002f)
                   || (snap.params != lastSnap_.params);
    if (!telemDirty) {
        for (size_t v = 0; v < snap.voices.size(); ++v) {
            if (snap.voices[v].active != lastSnap_.voices[v].active
                || std::abs(snap.voices[v].vcaCv - lastSnap_.voices[v].vcaCv) > 0.01f
                || snap.voices[v].active) {
                telemDirty = true;
                break;
            }
        }
    }
    lastSnap_ = snap;
    if (telemDirty)
        repaint(telemetryRect_.toNearestInt());
}

void Pg800Panel::resized() {
    // Authentic May 1985 PG-800 9-module layout aligned cleanly across 1440 x 540.
    // Row 1: y = 14..304 (h = 290); Row 2: y = 314..524 (h = 210); Right Bay: x = 1144..1424.
    moduleBoxes_[0] = { "DCO-1 / DCO-2", { 16.0f,  14.0f, 436.0f, 290.0f } };
    moduleBoxes_[1] = { "MIXER",         { 460.0f, 14.0f, 190.0f, 290.0f } };
    moduleBoxes_[2] = { "VCF",           { 658.0f, 14.0f, 312.0f, 290.0f } };
    moduleBoxes_[3] = { "VCA",           { 978.0f, 14.0f, 156.0f, 290.0f } };
    moduleBoxes_[4] = { "LFO",           { 16.0f,  314.0f, 164.0f, 210.0f } };
    moduleBoxes_[5] = { "ENVELOPE-1",    { 188.0f, 314.0f, 228.0f, 210.0f } };
    moduleBoxes_[6] = { "ENVELOPE-2",    { 424.0f, 314.0f, 228.0f, 210.0f } };
    moduleBoxes_[7] = { "CHORUS",        { 660.0f, 314.0f, 76.0f,  210.0f } };
    moduleBoxes_[8] = { "FUNCTION",      { 744.0f, 314.0f, 138.0f, 210.0f } };
    pgBrandRect_    = { 890.0f, 314.0f, 244.0f, 210.0f };
    telemetryRect_  = { 1144.0f, 14.0f, 280.0f, 510.0f };

    auto byParam = [&](uint8_t pid) -> JX8PControl* {
        const int idx = jx8p::findToneSpecIndexByParam(pid);
        return (idx >= 0) ? toneControls_[size_t(idx)] : nullptr;
    };

    // ---- 1) Shared DCO-1 / DCO-2 Box (with white bracket to shared DYNA & MODE) ----
    const auto dco = moduleBoxes_[0].rect;
    dcoSubDivider_ = { dco.getX() + 10.0f, dco.getY() + 148.0f, 322.0f, 1.0f };
    dcoSharedBracket_ = { dco.getX() + 346.0f, dco.getY() + 80.0f, 8.0f, 136.0f };

    // DCO-1 top sub-row (y = 34..144)
    byParam(0)->setBounds(24,  44, 48, 96);  // RANGE (4P)
    byParam(1)->setBounds(76,  44, 52, 96);  // WAVE (4P)
    byParam(2)->setBounds(140, 56, 62, 78);  // TUNE (Rotary Knob)
    byParam(3)->setBounds(224, 34, 46, 108); // LFO (Slider)
    byParam(4)->setBounds(282, 34, 46, 108); // ENV (Slider)

    // DCO-2 bottom sub-row (y = 158..296)
    byParam(5)->setBounds(22,  176, 42, 104); // RANGE (4P)
    byParam(6)->setBounds(66,  176, 46, 104); // WAVE (4P)
    byParam(7)->setBounds(114, 176, 46, 104); // CROSS (4P)
    byParam(8)->setBounds(162, 194, 52, 76);  // TUNE (Rotary Knob)
    byParam(9)->setBounds(220, 194, 52, 76);  // FINE (Rotary Knob)
    byParam(10)->setBounds(276, 166, 34, 124); // LFO (Slider)
    byParam(11)->setBounds(312, 166, 34, 124); // ENV (Slider)

    // Shared DCO-MOD switches on right flank inside DCO-1/2 box
    byParam(15)->setBounds(362, 100, 42, 114); // DCO DYNA (4P)
    byParam(16)->setBounds(406, 100, 42, 114); // DCO MODE (4P)

    // ---- 2) MIXER ----
    byParam(17)->setBounds(468, 42, 34, 246); // DCO-1
    byParam(18)->setBounds(504, 42, 34, 246); // DCO-2
    byParam(19)->setBounds(540, 42, 34, 246); // ENV
    byParam(20)->setBounds(576, 98, 36, 124); // DYNA (4P)
    byParam(21)->setBounds(612, 98, 36, 124); // MODE (4P)

    // ---- 3) VCF ----
    byParam(22)->setBounds(664, 98, 36, 124); // HPF (4P)
    byParam(23)->setBounds(702, 42, 34, 246); // FREQ
    byParam(24)->setBounds(738, 42, 34, 246); // RES
    byParam(25)->setBounds(774, 42, 34, 246); // LFO
    byParam(26)->setBounds(810, 42, 34, 246); // ENV
    byParam(27)->setBounds(846, 42, 34, 246); // KEYF
    byParam(28)->setBounds(884, 98, 40, 124); // DYNA (4P)
    byParam(29)->setBounds(926, 98, 40, 124); // MODE (4P)

    // ---- 4) VCA ----
    byParam(30)->setBounds(986,  42, 38, 246); // LEVEL
    byParam(47)->setBounds(1030, 116, 48, 92); // MODE (genuine 2-pos GATE / ENV2!)
    byParam(31)->setBounds(1082, 98, 46, 124); // DYNA (4P)

    // ---- 5) LFO ----
    byParam(33)->setBounds(24,  372, 48, 108); // WAVE (genuine 3-pos RND / SQR / SIN!)
    byParam(34)->setBounds(80,  338, 42, 174); // DELAY
    byParam(35)->setBounds(128, 338, 42, 174); // RATE

    // ---- 6) ENVELOPE-1 ----
    byParam(36)->setBounds(196, 338, 40, 174); // ATTACK
    byParam(37)->setBounds(238, 338, 40, 174); // DECAY
    byParam(38)->setBounds(280, 338, 40, 174); // SUSTAIN
    byParam(39)->setBounds(322, 338, 40, 174); // RELEASE
    byParam(40)->setBounds(366, 372, 46, 114); // KEYF (4P)

    // ---- 7) ENVELOPE-2 ----
    byParam(41)->setBounds(432, 338, 40, 174); // ATTACK
    byParam(42)->setBounds(474, 338, 40, 174); // DECAY
    byParam(43)->setBounds(516, 338, 40, 174); // SUSTAIN
    byParam(44)->setBounds(558, 338, 40, 174); // RELEASE
    byParam(45)->setBounds(602, 372, 46, 114); // KEYF (4P)

    // ---- 8) CHORUS ----
    byParam(32)->setBounds(670, 376, 56, 104); // CHORUS (genuine 3-pos OFF / I / II!)

    // ---- 9) FUNCTION (MANUAL + WRITE pushbuttons + Level-2 Bend LFO / Unison Detune) ----
    manualBtn_.setBounds(754, 344, 56, 32);
    writeBtn_.setBounds(816,  344, 56, 32);
    bendLfoCtrl_->setBounds(758, 390, 50, 122);
    uniDetuneCtrl_->setBounds(818, 390, 50, 122);

    // ---- PG-800 Brand Bay + Master A4 Tune + Hardware Utility Toggles ----
    masterTuneCtrl_->setBounds(904, 412, 68, 86);
    auditionBtn_.setBounds(986, 412, 136, 26);
    cartToggleBtn_.setBounds(986, 444, 136, 26);
    protectBtn_.setBounds(986, 476, 136, 26);
}

void Pg800Panel::paintModuleBox(juce::Graphics& g, const ModuleBox& box) const {
    const auto r = box.rect;
    // Crisp 1.2 px PG-800 white silkscreen border with header gap.
    const auto font = look_.condensedBold(11.5f).withExtraKerningFactor(0.08f);
    juce::GlyphArrangement ga;
    ga.addLineOfText(font, box.title, 0.0f, 0.0f);
    const float titleW = ga.getBoundingBox(0, -1, true).getWidth() + 14.0f;
    const float titleX = r.getX() + 12.0f;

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

void Pg800Panel::paintTelemetryBay(juce::Graphics& g, juce::Rectangle<float> area) const {
    // Dark smoked-glass studio telemetry bay cleanly separated from the JX-8P VFD.
    g.setColour(Palette::kSeamDark);
    g.fillRoundedRectangle(area, 4.0f);
    g.setColour(juce::Colour(0xff101413));
    g.fillRoundedRectangle(area.reduced(1.5f), 3.0f);
    g.setColour(Palette::kPewterHi.withAlpha(0.55f));
    g.drawRoundedRectangle(area.reduced(0.5f), 4.0f, 1.0f);

    auto inner = area.reduced(12.0f, 10.0f);
    g.setColour(Palette::kVfdEmerald);
    g.setFont(look_.condensedBold(11.5f).withExtraKerningFactor(0.10f));
    g.drawText("LIVE SILICON TELEMETRY", inner.removeFromTop(16.0f), juce::Justification::centredLeft, false);

    g.setColour(Palette::kTopBarMuted);
    g.setFont(look_.monoMedium(9.2f));
    const juce::String engTxt = lastSnap_.romLoaded
        ? "DUAL-CPU v2.1 (4x6 = 24 VOICES)"
        : "STANDALONE SILICON (24x IR3R05)";
    g.drawText(engTxt, inner.removeFromTop(14.0f), juce::Justification::centredLeft, false);
    inner.removeFromTop(6.0f);

    // 1) Stereo Phosphor Emerald Oscilloscope
    const auto scopeRect = inner.removeFromTop(112.0f);
    g.setColour(Palette::kVfdCavity);
    g.fillRoundedRectangle(scopeRect, 3.0f);
    g.setColour(Palette::kVfdUnlit);
    g.drawLine(scopeRect.getX() + 4.0f, scopeRect.getCentreY(), scopeRect.getRight() - 4.0f, scopeRect.getCentreY(), 0.8f);
    for (int i = 1; i < 4; ++i) {
        const float gx = scopeRect.getX() + scopeRect.getWidth() * (float(i) / 4.0f);
        g.drawLine(gx, scopeRect.getY() + 4.0f, gx, scopeRect.getBottom() - 4.0f, 0.7f);
    }

    juce::Path wave;
    const int pts = 160;
    for (int i = 0; i < pts; ++i) {
        const size_t idx = (size_t(i) * lastSnap_.scope.size()) / size_t(pts);
        const float s = std::clamp(lastSnap_.scope[idx], -1.0f, 1.0f);
        const float px = scopeRect.getX() + 4.0f + (float(i) / float(pts - 1)) * (scopeRect.getWidth() - 8.0f);
        const float py = scopeRect.getCentreY() - s * (scopeRect.getHeight() * 0.42f);
        if (i == 0) wave.startNewSubPath(px, py);
        if (i > 0) wave.lineTo(px, py);
    }
    g.setColour(Palette::kVfdEmerald.withAlpha(0.26f));
    g.strokePath(wave, juce::PathStrokeType(4.0f));
    g.setColour(Palette::kVfdEmerald);
    g.strokePath(wave, juce::PathStrokeType(1.6f));
    g.setColour(Palette::kVfdCore.withAlpha(0.72f));
    g.strokePath(wave, juce::PathStrokeType(0.8f));
    g.setColour(juce::Colour(0xff233630));
    g.drawRoundedRectangle(scopeRect, 3.0f, 1.0f);

    inner.removeFromTop(12.0f);

    // 2) 24-Voice IR3R05 VCF / VCA Activity Matrix (2 columns x 12 voices)
    int activeVoices = 0;
    for (const auto& vt : lastSnap_.voices) {
        if (vt.active) ++activeVoices;
    }
    const auto hdrRow = inner.removeFromTop(14.0f);
    g.setColour(Palette::kSilverInk.withAlpha(0.85f));
    g.setFont(look_.condensedBold(10.5f).withExtraKerningFactor(0.08f));
    g.drawText("24-VOICE IR3R05 VCF / VCA", hdrRow, juce::Justification::centredLeft, false);
    g.setColour(activeVoices > 0 ? Palette::kVfdEmerald : Palette::kTopBarMuted);
    g.setFont(look_.monoMedium(9.2f));
    g.drawText(juce::String(activeVoices) + "/24", hdrRow, juce::Justification::centredRight, false);
    inner.removeFromTop(4.0f);

    const auto voiceBox = inner.removeFromTop(136.0f);
    constexpr float kColGap = 8.0f;
    const float colW = (voiceBox.getWidth() - kColGap) * 0.5f;
    const float rowH = voiceBox.getHeight() / 12.0f;
    for (int v = 0; v < 24; ++v) {
        const int col = v / 12;
        const int r = v % 12;
        const auto cell = juce::Rectangle<float>(
            voiceBox.getX() + float(col) * (colW + kColGap),
            voiceBox.getY() + float(r) * rowH,
            colW, rowH - 1.5f);
        const auto& vt = lastSnap_.voices[size_t(v)];
        g.setColour(vt.active ? Palette::kVfdEmerald : Palette::kTopBarMuted);
        g.setFont(look_.monoMedium(8.0f));
        g.drawText(juce::String::formatted("V%02d", v + 1), cell.getX(), cell.getY(), 22.0f, cell.getHeight(),
                   juce::Justification::centredLeft, false);

        const float barX = cell.getX() + 23.0f;
        const float barW = cell.getWidth() - 24.0f;
        const float subH = (cell.getHeight() - 2.0f) * 0.5f;

        // VCF cutoff bar (cerulean)
        g.setColour(juce::Colour(0xff141c1a));
        g.fillRoundedRectangle(barX, cell.getY() + 0.5f, barW, subH, 1.0f);
        g.setColour(Palette::kCeruleanInk);
        g.fillRoundedRectangle(barX, cell.getY() + 0.5f, barW * std::clamp(vt.vcfCv, 0.0f, 1.0f), subH, 1.0f);

        // VCA level bar (emerald phosphor)
        g.setColour(juce::Colour(0xff141c1a));
        g.fillRoundedRectangle(barX, cell.getY() + subH + 1.5f, barW, subH, 1.0f);
        g.setColour(Palette::kVfdEmerald);
        g.fillRoundedRectangle(barX, cell.getY() + subH + 1.5f, barW * std::clamp(vt.vcaCv, 0.0f, 1.0f), subH, 1.0f);
    }

    inner.removeFromTop(10.0f);

    // 3) uPD8155H Analog Routing Badges (DCO-1, DCO-2, XMOD, HPF, MN3009 Chorus)
    static constexpr const char* kWaveNames[4] = { "NOISE", "SQR", "PULSE", "SAW" };
    static constexpr const char* kXModNames[4] = { "OFF", "SYNC1", "SYNC2", "XMOD" };
    static constexpr const char* kChNames[3]   = { "OFF", "CH I", "CH II" };
    const juce::String badges[5] = {
        "DCO1: " + juce::String(kWaveNames[std::clamp(int(lastSnap_.dco1Wave), 0, 3)]),
        "DCO2: " + juce::String(kWaveNames[std::clamp(int(lastSnap_.dco2Wave), 0, 3)]),
        "XMOD: " + juce::String(kXModNames[std::clamp(int(lastSnap_.xmodMode), 0, 3)]),
        "HPF: STEP " + juce::String(std::clamp(lastSnap_.hpfStep, 0, 3)),
        "MN3009: " + juce::String(kChNames[std::clamp(int(lastSnap_.chorusMode), 0, 2)])
    };
    g.setFont(look_.monoMedium(9.5f));
    for (int i = 0; i < 5; ++i) {
        const auto row = inner.removeFromTop(20.0f);
        g.setColour(juce::Colour(0xff19211e));
        g.fillRoundedRectangle(row.reduced(0.0f, 1.5f), 2.5f);
        g.setColour(Palette::kSilverInk.withAlpha(0.88f));
        g.drawText(badges[i], row.reduced(7.0f, 0.0f), juce::Justification::centredLeft, false);
    }

    inner.removeFromTop(8.0f);

    // 4) Live Parameter / Hover Readout Footer
    const auto foot = inner.removeFromTop(std::max(38.0f, inner.getHeight()));
    g.setColour(juce::Colour(0xff141917));
    g.fillRoundedRectangle(foot, 3.0f);
    g.setColour(Palette::kVfdEmerald.withAlpha(0.35f));
    g.drawRoundedRectangle(foot, 3.0f, 0.8f);
    g.setColour(Palette::kVfdCore);
    g.setFont(look_.monoMedium(9.5f));
    g.drawFittedText(hoverReadout_, foot.reduced(7.0f, 4.0f).toNearestInt(),
                     juce::Justification::centredLeft, 3);
}

void Pg800Panel::paint(juce::Graphics& g) {
    const auto b = getLocalBounds().toFloat();
    JX8PLook::drawPewterPanel(g, b, look_.pewterGrainTile(), 0.0f, false);
    JX8PLook::drawHorizontalSeam(g, 0.0f, b.getWidth(), 0.0f, true);

    for (const auto& box : moduleBoxes_) paintModuleBox(g, box);

    // Internal DCO-1 / DCO-2 sub-row rule + authentic white bracket linking both rows to shared DYNA & MODE.
    g.setColour(Palette::kSilverInk.withAlpha(0.45f));
    g.fillRect(dcoSubDivider_);
    g.setFont(look_.condensedBold(10.0f));
    g.setColour(Palette::kSilverInk.withAlpha(0.92f));
    g.drawText("DCO-1", 26.0f, 24.0f, 48.0f, 12.0f, juce::Justification::centredLeft, false);
    g.drawText("DCO-2", 26.0f, 152.0f, 48.0f, 12.0f, juce::Justification::centredLeft, false);

    // White bracket joining DCO-1 and DCO-2 rows to shared DCO DYNAMICS / MODE switches
    juce::Path br;
    const float bx = dcoSharedBracket_.getX();
    br.startNewSubPath(bx - 5.0f, dcoSharedBracket_.getY());
    br.lineTo(bx, dcoSharedBracket_.getY());
    br.lineTo(bx, dcoSharedBracket_.getBottom());
    br.lineTo(bx - 5.0f, dcoSharedBracket_.getBottom());
    br.startNewSubPath(bx, dcoSharedBracket_.getCentreY());
    br.lineTo(bx + 8.0f, dcoSharedBracket_.getCentreY());
    g.setColour(Palette::kSilverInk.withAlpha(0.80f));
    g.strokePath(br, juce::PathStrokeType(1.2f));

    // Upper-right PG-800 emblem inside Row 2 right panel
    JX8PLook::drawPg800Emblem(g, pgBrandRect_.withHeight(86.0f).translated(0.0f, 8.0f), look_);

    // Live Silicon Telemetry Bay (moved cleanly out from under the JX-8P VFD!)
    paintTelemetryBay(g, telemetryRect_);
}

} // namespace jx8p_ui
