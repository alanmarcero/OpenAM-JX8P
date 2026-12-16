/* SPDX-License-Identifier: MPL-2.0 */
#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

// ============================================================================
// TonePadButton: Sculpted Roland JX-8P Membrane Touch-Pad (1..32)
// ============================================================================
TonePadButton::TonePadButton(int number1to32, bool bottomRow)
    : number_(number1to32), bottomRow_(bottomRow)
{
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void TonePadButton::setDisplayData(const juce::String& subLabel, bool active, bool editMode) {
    if (subLabel_ != subLabel || active_ != active || editMode_ != editMode) {
        subLabel_ = subLabel;
        active_   = active;
        editMode_ = editMode;
        repaint();
    }
}

void TonePadButton::mouseDown(const juce::MouseEvent&) {
    down_ = true;
    if (onPressChanged) onPressChanged(true);
    repaint();
}

void TonePadButton::mouseUp(const juce::MouseEvent&) {
    if (down_) {
        down_ = false;
        if (onPressChanged) onPressChanged(false);
        repaint();
    }
}

void TonePadButton::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat().reduced(0.6f);

    // Subtle membrane well shadow
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.fillRoundedRectangle(r.translated(0.0f, 1.0f), 3.0f);

    // Graphite membrane surface
    juce::Colour topCol = active_ ? juce::Colour(0xff303642) : juce::Colour(0xff232730);
    juce::Colour botCol = active_ ? juce::Colour(0xff1e222b) : juce::Colour(0xff181b21);
    if (down_) { topCol = topCol.darker(0.20f); botCol = botCol.darker(0.10f); }
    else if (hovered_) { topCol = topCol.brighter(0.12f); botCol = botCol.brighter(0.08f); }

    juce::ColourGradient grad(topCol, r.getTopLeft(), botCol, r.getBottomLeft(), false);
    g.setGradientFill(grad);
    g.fillRoundedRectangle(r, 3.0f);

    // Iconic Roland JX-8P thin color-coded accent bar along top edge of pad
    auto accentCol = editMode_
        ? JX8PLook::rolandAmber()
        : (active_ ? JX8PLook::rolandOrange()
                   : (bottomRow_ ? juce::Colour(0xffc96d3b).withAlpha(0.50f)
                                 : juce::Colour(0xff429c92).withAlpha(0.50f)));

    auto barRect = juce::Rectangle<float>(r.getX() + 3.0f, r.getY() + 2.2f, r.getWidth() - 6.0f, active_ ? 3.2f : 2.0f);
    if (active_) {
        g.setColour(JX8PLook::rolandOrange().withAlpha(0.35f));
        g.fillRoundedRectangle(barRect.expanded(1.5f, 1.5f), 2.0f);
    }
    g.setColour(accentCol);
    g.fillRoundedRectangle(barRect, 1.0f);

    // Pad number
    auto numArea = juce::Rectangle<float>(r.getX() + 2.0f, r.getY() + 6.5f, r.getWidth() - 4.0f, 14.0f);
    g.setColour(active_ ? juce::Colours::white : JX8PLook::silkIvory());
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    g.drawText(juce::String(number_), numArea, juce::Justification::centred);

    // Silkscreened Tone Name (or Edit Digit / Group hint)
    if (subLabel_.isNotEmpty()) {
        auto subArea = juce::Rectangle<float>(r.getX() + 2.0f, r.getBottom() - 14.0f, r.getWidth() - 4.0f, 12.0f);
        g.setColour(active_ ? JX8PLook::vfdCyan() : JX8PLook::silkMuted().brighter(0.15f));
        g.setFont(juce::FontOptions(7.6f, juce::Font::bold));
        g.drawFittedText(subLabel_, subArea.toNearestInt(), juce::Justification::centred, 1, 0.72f);
    }

    // Crisp rim
    g.setColour(active_ ? JX8PLook::rolandOrange().withAlpha(0.85f)
                        : juce::Colour(0xff3c4350).withAlpha(0.75f));
    g.drawRoundedRectangle(r, 3.0f, active_ ? 1.2f : 0.85f);
}

// ============================================================================
// Jx8pFaceplate: Hardware-Accurate Roland JX-8P Front Panel
// ============================================================================
Jx8pFaceplate::Jx8pFaceplate(OpenJX8PProcessor& proc)
    : proc_(proc), pg800_(proc)
{
    setLookAndFeel(&look_);
    addAndMakeVisible(vfd_);
    addAndMakeVisible(bender_);
    addAndMakeVisible(bendRange_);
    addAndMakeVisible(keyboard_);
    addChildComponent(pg800_);
    pg800_.onHoverInfo = [this](const juce::String& n, const juce::String& v, int cc, bool lck, bool lrn, const juce::String& d) {
        if (onHoverInfo) onHoverInfo(n, v, cc, lck, lrn, d);
    };

    // Assign tactile Roland styles to every button
    btnLoadRom_.getProperties().set("jxStyle", "util");
    btnCart_.getProperties().set("jxStyle", "util");
    btnProtect_.getProperties().set("jxStyle", "util");
    btnVersion_.getProperties().set("jxStyle", "util");
    btnPanic_.getProperties().set("jxStyle", "util");
    btnAudition_.getProperties().set("jxStyle", "audition");
    btnPg800_.getProperties().set("jxStyle", "pg800");

    for (auto* b : { &btnPoly_, &btnUnison_, &btnSolo_, &btnAtVib_, &btnAtBrill_, &btnAtVol_ })
        b->getProperties().set("jxStyle", "led");

    for (auto* b : { &btnBankCart_, &btnBankInt_, &btnBankPreset_, &btnPortaOn_, &btnHold_ })
        b->getProperties().set("jxStyle", "ledAmber");

    btnWrite_.getProperties().set("jxStyle", "write");
    btnEdit_.getProperties().set("jxStyle", "edit");

    btnLoad_.getProperties().set("jxStyle", "mode");
    btnLoad_.getProperties().set("stripeHex", "ff34b3a0");
    btnSave_.getProperties().set("jxStyle", "mode");
    btnSave_.getProperties().set("stripeHex", "ff34b3a0");
    btnTune_.getProperties().set("jxStyle", "mode");
    btnTune_.getProperties().set("stripeHex", "ffd4873b");
    btnMidi_.getProperties().set("jxStyle", "mode");
    btnMidi_.getProperties().set("stripeHex", "ff4fa8e8");
    btnName_.getProperties().set("jxStyle", "mode");
    btnName_.getProperties().set("stripeHex", "ffd4873b");
    btnChainEnter_.getProperties().set("jxStyle", "mode");
    btnChainEnter_.getProperties().set("stripeHex", "ff34b3a0");
    btnChainDown_.getProperties().set("jxStyle", "mode");
    btnChainDown_.getProperties().set("stripeHex", "ff34b3a0");
    btnChainUp_.getProperties().set("jxStyle", "mode");
    btnChainUp_.getProperties().set("stripeHex", "ff34b3a0");

    for (auto* b : { &btnLoadRom_, &btnPg800_, &btnAudition_, &btnPanic_, &btnVersion_, &btnCart_, &btnProtect_,
                     &btnPoly_, &btnUnison_, &btnSolo_, &btnBankCart_, &btnBankInt_, &btnBankPreset_,
                     &btnAtVib_, &btnAtBrill_, &btnAtVol_, &btnChainEnter_, &btnChainDown_, &btnChainUp_,
                     &btnWrite_, &btnLoad_, &btnSave_, &btnTune_, &btnMidi_, &btnName_, &btnEdit_,
                     &btnPortaOn_, &btnHold_ }) {
        addAndMakeVisible(*b);
    }

    for (int i = 0; i < 32; ++i) {
        tonePads_[size_t(i)] = std::make_unique<TonePadButton>(i + 1, i >= 16);
        addAndMakeVisible(*tonePads_[size_t(i)]);
    }

    sldVolume_.setRange(0.0, 1.5, 0.01);
    sldVolume_.setDoubleClickReturnValue(true, 1.0);
    sldVolume_.setTooltip("Master Output Volume (Double-click reset, right-click Lock/CC)");
    sldVolume_.addMouseListener(&faderListener_, false);
    volAttach_ = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        proc_.apvts, "master_volume", sldVolume_);
    addAndMakeVisible(sldVolume_);

    sldPortaTime_.setRange(0.0, 1.0, 0.004);
    sldPortaTime_.setDoubleClickReturnValue(true, 0.0);
    sldPortaTime_.setTooltip("Portamento Time (Double-click reset, right-click Lock/CC)");
    sldPortaTime_.addMouseListener(&faderListener_, false);
    sldPortaTime_.onDragStart = [this]() { proc_.uiBeginParamGesture("porta_time"); };
    sldPortaTime_.onDragEnd   = [this]() { proc_.uiEndParamGesture("porta_time"); };
    sldPortaTime_.onValueChange = [this]() { proc_.setPortamentoTime(float(sldPortaTime_.getValue())); };
    addAndMakeVisible(sldPortaTime_);

    sldAftertouch_.setRange(0.0, 1.0, 0.005);
    sldAftertouch_.setDoubleClickReturnValue(true, 0.0);
    sldAftertouch_.setTooltip("Aftertouch Pressure (Double-click reset, right-click Lock/CC)");
    sldAftertouch_.addMouseListener(&faderListener_, false);
    sldAftertouch_.onDragStart = [this]() { proc_.uiBeginParamGesture("aftertouch"); };
    sldAftertouch_.onDragEnd   = [this]() { proc_.uiEndParamGesture("aftertouch"); };
    sldAftertouch_.onValueChange = [this]() { proc_.setAftertouch(float(sldAftertouch_.getValue())); };
    addAndMakeVisible(sldAftertouch_);

    sldEdit_.setRange(0.0, 1.0, 0.004);
    sldEdit_.setValue(0.5, juce::dontSendNotification);
    sldEdit_.setDoubleClickReturnValue(true, 0.5);
    sldEdit_.setTooltip("Parameter Edit Slider (Double-click reset, right-click Lock/CC)");
    sldEdit_.addMouseListener(&faderListener_, false);
    sldEdit_.getProperties().set("accentHex", "ff4efac9");
    sldEdit_.onDragStart = [this]() { proc_.uiBeginParamGesture("edit_slider"); };
    sldEdit_.onDragEnd   = [this]() { proc_.uiEndParamGesture("edit_slider"); };
    sldEdit_.onValueChange = [this]() { proc_.setEditSlider(float(sldEdit_.getValue())); };
    addAndMakeVisible(sldEdit_);

    bender_.onBendChanged = [this](float b) { proc_.setPitchBend(b); };
    bender_.onModChanged  = [this](bool m)  { proc_.setModTrigger(m); };
    bendRange_.onIndexChanged = [this](int idx) { proc_.setBendRangeIndex(idx); };

    keyboard_.onKeyEvent = [this](int note, int vel) {
        proc_.sendLocalKey(note, vel);
    };

    wireButtons();
    syncFromProcessor();
}

Jx8pFaceplate::~Jx8pFaceplate() {
    setLookAndFeel(nullptr);
}

void Jx8pFaceplate::setScrollWheelEnabled(bool enabled) {
    sldVolume_.setScrollWheelEnabled(enabled);
    sldPortaTime_.setScrollWheelEnabled(enabled);
    sldAftertouch_.setScrollWheelEnabled(enabled);
    sldEdit_.setScrollWheelEnabled(enabled);
    pg800_.setScrollWheelEnabled(enabled);
}

void Jx8pFaceplate::notifyFaderHover(juce::Component* comp, bool entered) {
    if (!onHoverInfo) return;
    if (!entered) { onHoverInfo({}, {}, -1, false, false, {}); return; }
    const char* id = nullptr;
    const char* name = nullptr;
    double val = 0.0;
    if (comp == &sldVolume_)          { id = "master_volume"; name = "Master Volume"; val = sldVolume_.getValue(); }
    else if (comp == &sldPortaTime_)  { id = "porta_time";    name = "Portamento Time"; val = sldPortaTime_.getValue(); }
    else if (comp == &sldAftertouch_) { id = "aftertouch";    name = "Aftertouch"; val = sldAftertouch_.getValue(); }
    else if (comp == &sldEdit_)       { id = "edit_slider";   name = "Edit Slider"; val = sldEdit_.getValue(); }
    if (!id) return;
    onHoverInfo(name, juce::String(juce::roundToInt(val * 100.0)) + "%",
                proc_.midiCc().assignment(id), proc_.midiCc().isLocked(id), proc_.midiCc().isLearning(id),
                "Double-click to reset, Shift fine, right-click or Alt-click for Lock / CC");
}

void Jx8pFaceplate::openFaderMenu(juce::Component* comp) {
    if (comp == &sldVolume_) proc_.midiCc().showMenu("master_volume", sldVolume_);
    else if (comp == &sldPortaTime_) proc_.midiCc().showMenu("porta_time", sldPortaTime_);
    else if (comp == &sldAftertouch_) proc_.midiCc().showMenu("aftertouch", sldAftertouch_);
    else if (comp == &sldEdit_) proc_.midiCc().showMenu("edit_slider", sldEdit_);
}

void Jx8pFaceplate::wireButtons() {
    using B = jx8p::JX8PBoard::Button;

    auto bindMomentary = [this](juce::TextButton& btn, B hwBtn) {
        btn.onStateChange = [this, &btn, hwBtn]() {
            proc_.pressButton(hwBtn, btn.isDown());
        };
    };

    for (int i = 0; i < 32; ++i) {
        B hwBtn = static_cast<B>(i);
        tonePads_[size_t(i)]->onPressChanged = [this, hwBtn](bool down) {
            proc_.pressButton(hwBtn, down);
        };
    }

    bindMomentary(btnPoly_,       B::Poly);
    bindMomentary(btnUnison_,     B::Unison);
    bindMomentary(btnSolo_,       B::Solo);
    bindMomentary(btnBankCart_,   B::Cartridge);
    bindMomentary(btnBankInt_,    B::Internal);
    bindMomentary(btnBankPreset_, B::Preset);

    bindMomentary(btnAtVib_,      B::AtVibrato);
    bindMomentary(btnAtBrill_,    B::AtBrilliance);
    bindMomentary(btnAtVol_,      B::AtVolume);
    bindMomentary(btnChainEnter_, B::ChainEnter);
    bindMomentary(btnChainDown_,  B::ChainDown);
    bindMomentary(btnChainUp_,    B::ChainUp);

    bindMomentary(btnWrite_, B::Write);
    bindMomentary(btnLoad_,  B::Load);
    bindMomentary(btnSave_,  B::Save);
    bindMomentary(btnTune_,  B::MasterTune);
    bindMomentary(btnMidi_,  B::Midi);
    bindMomentary(btnName_,  B::Name);
    bindMomentary(btnEdit_,  B::Edit);

    btnPortaOn_.setClickingTogglesState(true);
    btnPortaOn_.onClick = [this]() { proc_.setPortamentoOn(btnPortaOn_.getToggleState()); };

    btnHold_.setClickingTogglesState(true);
    btnHold_.onClick = [this]() { proc_.setHoldPedal(btnHold_.getToggleState()); };

    btnAudition_.onStateChange = [this]() { proc_.triggerAuditionChord(btnAudition_.isDown()); };
    btnPanic_.onClick   = [this]() { proc_.allNotesOff(); };
    btnVersion_.onClick = [this]() { proc_.triggerVersionBanner(); };
    btnLoadRom_.onClick = [this]() { openRomChooser(); };

    btnPg800_.setClickingTogglesState(true);
    btnPg800_.onClick = [this]() { setShowPg800(btnPg800_.getToggleState()); };

    btnCart_.setClickingTogglesState(true);
    btnCart_.setToggleState(true, juce::dontSendNotification);
    btnCart_.onClick = [this]() { proc_.setCartridgeInserted(btnCart_.getToggleState()); };

    btnProtect_.setClickingTogglesState(true);
    btnProtect_.onClick = [this]() { proc_.setInternalProtect(btnProtect_.getToggleState()); };
}

void Jx8pFaceplate::setShowPg800(bool show) {
    showPg800_ = show;
    btnPg800_.setToggleState(show, juce::dontSendNotification);
    pg800_.setVisible(show);
    if (onHeightModeChanged) onHeightModeChanged();
    resized();
    repaint();
}

void Jx8pFaceplate::openRomChooser() {
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Select Roland JX-8P v2.1 ROM (.zip, .rom, or .syx)",
        juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Downloads"),
        "*.zip;*.rom;*.bin;*.syx");

    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& fc) {
            auto f = fc.getResult();
            if (f.existsAsFile()) {
                proc_.loadRomFromFile(f);
                syncFromProcessor();
            }
        });
}

void Jx8pFaceplate::setInjectedSnapshot(const JX8PUiSnapshot& snap) {
    injected_ = true;
    applySnapshot(snap);
}

void Jx8pFaceplate::syncFromProcessor() {
    if (injected_) return;
    applySnapshot(proc_.getUiSnapshot());
}

void Jx8pFaceplate::applySnapshot(const JX8PUiSnapshot& s) {
    snap_ = s;
    vfd_.update(snap_.vfdChars, snap_.vfdBlink, snap_.vfdCursorCol, snap_.vfdCursorBlink, snap_.romLoaded);
    pg800_.syncFromSnapshot(snap_);
    bender_.setVisualState(snap_.pitchBend, snap_.modPush);
    bendRange_.setIndex(snap_.bendRangeIdx);
    keyboard_.syncMidiNotes(snap_.activeNotes);

    btnPortaOn_.setToggleState(snap_.portaOn, juce::dontSendNotification);
    btnHold_.setToggleState(snap_.holdPedal, juce::dontSendNotification);
    btnCart_.setToggleState(snap_.cartridgeInserted, juce::dontSendNotification);
    btnProtect_.setToggleState(snap_.internalProtect, juce::dontSendNotification);

    btnBankCart_.setToggleState(snap_.activeBank == 0, juce::dontSendNotification);
    btnBankInt_.setToggleState(snap_.activeBank == 1, juce::dontSendNotification);
    btnBankPreset_.setToggleState(snap_.activeBank == 2 || snap_.activeBank == 3, juce::dontSendNotification);

    // Update all 32 tactile membrane tone pads with live bank names (or Edit param group hints)
    static constexpr const char* kEditHints[9] = {
        "DCO-1", "DCO-2", "DCO MOD", "MIXER", "VCF", "VCA/CHOR", "LFO", "ENV-1", "ENV-2"
    };
    const bool inEdit = (snap_.editMode == 7);
    for (int i = 0; i < 32; ++i) {
        juce::String sub;
        if (inEdit) {
            sub = (i < 9) ? juce::String(kEditHints[i]) : "";
        } else {
            sub = snap_.bankToneNames[size_t(i)];
            if (sub.length() > 10) sub = sub.substring(0, 10);
        }
        bool isAct = snap_.romLoaded && !inEdit && (snap_.activeToneNum == i);
        tonePads_[size_t(i)]->setDisplayData(sub, isAct, inEdit && i < 9);
    }

    btnPoly_.setToggleState(snap_.leds.poly, juce::dontSendNotification);
    btnUnison_.setToggleState(snap_.leds.unison, juce::dontSendNotification);
    btnSolo_.setToggleState(snap_.leds.solo, juce::dontSendNotification);
    btnAtVib_.setToggleState(snap_.leds.atVibrato, juce::dontSendNotification);
    btnAtBrill_.setToggleState(snap_.leds.atBrilliance, juce::dontSendNotification);
    btnAtVol_.setToggleState(snap_.leds.atVolume, juce::dontSendNotification);

    btnEdit_.setToggleState(snap_.editMode == 7, juce::dontSendNotification);
    btnName_.setToggleState(snap_.editMode == 6, juce::dontSendNotification);
    btnMidi_.setToggleState(snap_.editMode == 5, juce::dontSendNotification);
    btnTune_.setToggleState(snap_.editMode == 4, juce::dontSendNotification);

    repaint();
}

void Jx8pFaceplate::drawChassisAndSections(juce::Graphics& g) {
    auto bounds = getLocalBounds().toFloat();

    // Brushed charcoal-slate Roland chassis gradient
    juce::ColourGradient body(JX8PLook::chassisTop(), 0.0f, 0.0f,
                              JX8PLook::chassisBot(), 0.0f, bounds.getHeight(), false);
    g.setGradientFill(body);
    g.fillAll();

    // Subtle anodized horizontal brushed metal micro-grain
    for (int y = 0; y < getHeight(); y += 3) {
        g.setColour((y & 1) ? juce::Colours::white.withAlpha(0.012f)
                            : juce::Colours::black.withAlpha(0.018f));
        g.drawHorizontalLine(y, 12.0f, bounds.getWidth() - 12.0f);
    }

    // Left & Right chamfered brushed gunmetal end-cheeks with recessed screw fasteners
    auto drawEndCheek = [&](float x, bool isLeft) {
        auto cr = juce::Rectangle<float>(x, 0.0f, 12.0f, bounds.getHeight());
        juce::ColourGradient cg(isLeft ? juce::Colour(0xff2d323b) : juce::Colour(0xff14171c), cr.getTopLeft(),
                                isLeft ? juce::Colour(0xff16191f) : juce::Colour(0xff2a2f38), cr.getTopRight(), false);
        g.setGradientFill(cg);
        g.fillRect(cr);
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.drawVerticalLine(int(isLeft ? cr.getRight() : cr.getX()), 0.0f, bounds.getHeight());

        // Hex screws at top & bottom of end-cheek
        for (float sy : { 22.0f, bounds.getHeight() - 22.0f }) {
            float cx = cr.getCentreX();
            g.setColour(juce::Colour(0xff0b0d10));
            g.fillEllipse(cx - 3.5f, sy - 3.5f, 7.0f, 7.0f);
            g.setColour(juce::Colour(0xff525b68));
            g.drawEllipse(cx - 3.0f, sy - 3.0f, 6.0f, 6.0f, 0.9f);
            g.drawLine(cx - 2.0f, sy, cx + 2.0f, sy, 0.9f);
        }
    };
    drawEndCheek(0.0f, true);
    drawEndCheek(bounds.getWidth() - 12.0f, false);

    // ---- Top Fascia Header Band (y = 0..48) ----
    juce::ColourGradient hdrGrad(juce::Colour(0xff14171c), 0.0f, 0.0f,
                                 juce::Colour(0xff1c2028), 0.0f, 48.0f, false);
    g.setGradientFill(hdrGrad);
    g.fillRect(12.0f, 0.0f, bounds.getWidth() - 24.0f, 48.0f);

    // Iconic Roland JX-8P vermilion-orange + silver double accent pinstripe!
    g.setColour(JX8PLook::rolandOrange());
    g.fillRect(12.0f, 45.0f, bounds.getWidth() - 24.0f, 2.2f);
    g.setColour(JX8PLook::silkIvory().withAlpha(0.28f));
    g.fillRect(12.0f, 48.0f, bounds.getWidth() - 24.0f, 1.0f);

    // Roland & JX-8P Emblem
    g.setColour(JX8PLook::rolandOrange());
    g.setFont(juce::FontOptions(17.5f, juce::Font::bold));
    g.drawText("Roland", 24, 6, 76, 22, juce::Justification::centredLeft);

    g.setColour(JX8PLook::silkIvory());
    g.setFont(juce::FontOptions(22.0f, juce::Font::bold));
    g.drawText("JX-8P", 94, 5, 86, 24, juce::Justification::centredLeft);

    g.setColour(JX8PLook::silkMuted());
    g.setFont(juce::FontOptions(8.2f, juce::Font::bold));
    g.drawText("PROGRAMMABLE POLYPHONIC SYNTHESIZER  |  OPENAM-JX8P HARDWARE EMULATOR",
               24, 29, 390, 12, juce::Justification::centredLeft);

    // Dual-CPU Silicon Status Pill (Center of Header)
    auto cpuPill = juce::Rectangle<float>(426.0f, 11.0f, 286.0f, 24.0f);
    g.setColour(juce::Colour(0xff0b0e12));
    g.fillRoundedRectangle(cpuPill, 4.0f);
    g.setColour(juce::Colour(0xff2c3340));
    g.drawRoundedRectangle(cpuPill, 4.0f, 1.0f);
    JX8PLook::drawHardwareLed(g, cpuPill.getX() + 12.0f, cpuPill.getCentreY(), 3.0f,
                              snap_.romLoaded ? JX8PLook::vfdCyan() : JX8PLook::ledRed(), snap_.romLoaded);
    g.setColour(snap_.romLoaded ? JX8PLook::silkIvory().withAlpha(0.90f) : JX8PLook::rolandAmber());
    g.setFont(juce::FontOptions(9.2f, juce::Font::bold));
    juce::String statusTxt = snap_.statusToast.isNotEmpty()
        ? snap_.statusToast
        : (snap_.romLoaded ? ("HD6303R + 8031 LIVE  |  " + snap_.romSource)
                           : "DROP ROLAND JX-8P v2.1 ROM (.ZIP / .ROM)");
    g.drawFittedText(statusTxt, cpuPill.reduced(22.0f, 2.0f).withTrimmedLeft(2.0f).toNearestInt(),
                     juce::Justification::centredLeft, 1, 0.85f);

    // ---- Helper for recessed hardware section panels ----
    auto drawSectionWell = [&](juce::Rectangle<int> rect, const char* title, juce::Colour accent) {
        auto rf = rect.toFloat();
        g.setColour(juce::Colour(0xff101318));
        g.fillRoundedRectangle(rf, 5.0f);
        g.setColour(juce::Colour(0xff2c3340));
        g.drawRoundedRectangle(rf.reduced(0.5f), 5.0f, 1.0f);

        // Top silkscreen header strip
        g.setColour(accent);
        g.fillRoundedRectangle(rf.getX() + 7.0f, rf.getY() + 5.0f, 3.0f, 9.0f, 1.0f);
        g.setColour(JX8PLook::silkIvory().withAlpha(0.88f));
        g.setFont(juce::FontOptions(8.8f, juce::Font::bold));
        g.drawText(title, int(rf.getX()) + 14, int(rf.getY()) + 3, rect.getWidth() - 18, 12, juce::Justification::centredLeft);
    };

    // Row 1 Section Wells (y = 56..202)
    drawSectionWell({ 20,  56, 168, 146 }, "PERFORMANCE FADERS", JX8PLook::rolandOrange());
    drawSectionWell({ 196, 56, 146, 146 }, "KEY ASSIGN / BANK",  JX8PLook::ledRed());
    drawSectionWell({ 888, 56,  66, 146 }, "EDIT",               JX8PLook::vfdCyan());
    drawSectionWell({ 962, 56, 258, 146 }, "AFTERTOUCH / CHAIN / MODE", JX8PLook::rolandAmber());

    // Fader silkscreen captions
    g.setColour(JX8PLook::silkMuted());
    g.setFont(juce::FontOptions(8.2f, juce::Font::bold));
    g.drawText("VOLUME", 26,  72, 48, 11, juce::Justification::centred);
    g.drawText("PORTA",  80,  72, 48, 11, juce::Justification::centred);
    g.drawText("A.TOUCH",134, 72, 48, 11, juce::Justification::centred);
    g.drawText("PARAM",  892, 72, 58, 11, juce::Justification::centred);

    // Row 2 Left: Bender / Mod / Switches Well (y = 210..374)
    drawSectionWell({ 20, 210, 168, 164 }, "BENDER / MODULATION", JX8PLook::rolandOrange());
    g.setColour(JX8PLook::silkMuted());
    g.setFont(juce::FontOptions(8.0f, juce::Font::bold));
    g.drawText("BEND RANGE (SEMITONES)", 28, 326, 152, 11, juce::Justification::centred);

    // Row 2 Right: Iconic 32-Pad Membrane Touch-Switch Panel Frame
    {
        auto mf = matrixFrameRect_.toFloat();
        g.setColour(juce::Colour(0xff101318));
        g.fillRoundedRectangle(mf, 5.0f);
        g.setColour(juce::Colour(0xff2c3340));
        g.drawRoundedRectangle(mf.reduced(0.5f), 5.0f, 1.0f);

        // Bank label & subtle Roland membrane header strip (pure ASCII to prevent Windows codepage issues)
        static constexpr const char* kBankTitles[4] = {
            "CARTRIDGE BANK (M-16C)  |  TONES 1-32",
            "INTERNAL USER MEMORY  |  TONES 1-32",
            "FACTORY PRESET BANK A  |  TONES 1-32",
            "FACTORY PRESET BANK B  |  TONES 1-32"
        };
        const char* bankTitle = (snap_.editMode == 7)
            ? "PARAMETER EDIT KEYPAD  |  ENTER 2-DIGIT CODE (11-95) + ADJUST EDIT FADER"
            : kBankTitles[snap_.activeBank & 3];

        g.setColour(snap_.editMode == 7 ? JX8PLook::rolandAmber() : JX8PLook::rolandOrange());
        g.fillRoundedRectangle(mf.getX() + 8.0f, mf.getY() + 6.0f, 4.0f, 10.0f, 1.5f);
        g.setColour(JX8PLook::silkIvory());
        g.setFont(juce::FontOptions(9.2f, juce::Font::bold));
        g.drawText(bankTitle, int(mf.getX()) + 17, int(mf.getY()) + 4, 620, 14, juce::Justification::centredLeft);

        // Quick parameter reference legend on right side of membrane header
        g.setColour(JX8PLook::silkMuted());
        g.setFont(juce::FontOptions(8.0f, juce::Font::bold));
        g.drawText("11-15 DCO1  |  21-27 DCO2  |  41-45 MIX  |  51-58 VCF  |  61-64 VCA/CHOR  |  71-74 LFO  |  81-95 ENV",
                   int(mf.getRight()) - 525, int(mf.getY()) + 5, 515, 12, juce::Justification::centredRight);
    }

    // Center Telemetry Console right beneath the VFD
    drawTelemetryConsole(g, telemRect_.toFloat());
}

void Jx8pFaceplate::drawTelemetryConsole(juce::Graphics& g, juce::Rectangle<float> area) {
    g.setColour(juce::Colour(0xff0a0d11));
    g.fillRoundedRectangle(area, 5.0f);
    g.setColour(juce::Colour(0xff2c3340));
    g.drawRoundedRectangle(area.reduced(0.5f), 5.0f, 1.0f);

    auto inner = area.reduced(7.0f, 5.0f);

    // 1) 6 Analog Voice Cards (IR3R05 VCF + VCA live bars!)
    auto voiceBox = inner.removeFromLeft(224.0f);
    float vw = voiceBox.getWidth() / 6.0f;
    for (int v = 0; v < 6; ++v) {
        auto cell = juce::Rectangle<float>(voiceBox.getX() + float(v) * vw, voiceBox.getY(), vw - 3.0f, voiceBox.getHeight());
        const auto& vt = snap_.voices[size_t(v)];

        g.setColour(vt.active ? juce::Colour(0xff13221d) : juce::Colour(0xff12151b));
        g.fillRoundedRectangle(cell, 3.0f);
        g.setColour(vt.active ? JX8PLook::vfdCyan().withAlpha(0.55f) : juce::Colour(0xff252b35));
        g.drawRoundedRectangle(cell, 3.0f, 0.8f);

        // Voice label + LED pip
        g.setColour(vt.active ? JX8PLook::vfdCyan() : JX8PLook::silkMuted());
        g.setFont(juce::FontOptions(8.2f, juce::Font::bold));
        g.drawText("V" + juce::String(v + 1), cell.withHeight(12.0f), juce::Justification::centred);

        // Twin vertical mini-bars: left = VCF cutoff (amber), right = VCA env (cyan)
        auto bars = cell.withTrimmedTop(13.0f).withTrimmedBottom(10.0f).reduced(5.0f, 0.0f);
        float bw = (bars.getWidth() - 3.0f) * 0.5f;
        auto vcfR = juce::Rectangle<float>(bars.getX(), bars.getY(), bw, bars.getHeight());
        auto vcaR = juce::Rectangle<float>(bars.getX() + bw + 3.0f, bars.getY(), bw, bars.getHeight());

        g.setColour(juce::Colour(0xff080a0d));
        g.fillRect(vcfR);
        g.fillRect(vcaR);

        float vcfH = vcfR.getHeight() * std::clamp(vt.vcfCv, 0.0f, 1.0f);
        float vcaH = vcaR.getHeight() * std::clamp(vt.vcaCv, 0.0f, 1.0f);
        g.setColour(JX8PLook::rolandAmber().withAlpha(vt.active ? 0.95f : 0.35f));
        g.fillRect(vcfR.withTop(vcfR.getBottom() - vcfH));
        g.setColour(JX8PLook::vfdCyan().withAlpha(vt.active ? 0.95f : 0.25f));
        g.fillRect(vcaR.withTop(vcaR.getBottom() - vcaH));

        g.setColour(JX8PLook::silkMuted().withAlpha(0.70f));
        g.setFont(juce::FontOptions(6.8f, juce::Font::plain));
        g.drawText("F  A", cell.withTop(cell.getBottom() - 10.0f), juce::Justification::centred);
    }

    inner.removeFromLeft(7.0f);

    // 2) Live Phosphor-Cyan Audio Oscilloscope (zero-crossing triggered over 768 samples = ~16 ms!)
    auto scopeBox = inner.removeFromLeft(136.0f);
    g.setColour(juce::Colour(0xff05100d));
    g.fillRoundedRectangle(scopeBox, 3.5f);
    g.setColour(juce::Colour(0xff193930));
    g.drawRoundedRectangle(scopeBox, 3.5f, 0.9f);
    // Subtle CRT graticule grid
    g.setColour(JX8PLook::vfdCyan().withAlpha(0.08f));
    g.drawHorizontalLine(int(scopeBox.getCentreY()), scopeBox.getX() + 2.0f, scopeBox.getRight() - 2.0f);
    g.drawVerticalLine(int(scopeBox.getCentreX()), scopeBox.getY() + 2.0f, scopeBox.getBottom() - 2.0f);

    int trig = 0;
    for (int i = 1; i < 360; ++i) {
        if (snap_.scope[size_t(i - 1)] <= 0.0f && snap_.scope[size_t(i)] > 0.0f) {
            trig = i;
            break;
        }
    }
    // Auto-gain normalization for crisp visibility without clipping
    float scPeak = 0.08f;
    for (int i = trig; i < trig + 640 && i < 1024; ++i)
        scPeak = std::max(scPeak, std::abs(snap_.scope[size_t(i)]));
    float scGain = std::min(3.5f, 0.82f / scPeak);

    juce::Path wave;
    auto sr = scopeBox.reduced(3.0f, 4.0f);
    constexpr int kPts = 128;
    for (int i = 0; i < kPts; ++i) {
        int idx = std::min(1023, trig + i * 5);
        float x = sr.getX() + sr.getWidth() * (float(i) / float(kPts - 1));
        float s = std::clamp(snap_.scope[size_t(idx)] * scGain, -1.0f, 1.0f);
        float y = sr.getCentreY() - s * (sr.getHeight() * 0.45f);
        if (i == 0) wave.startNewSubPath(x, y);
        else        wave.lineTo(x, y);
    }
    g.setColour(JX8PLook::vfdCyan().withAlpha(0.28f));
    g.strokePath(wave, juce::PathStrokeType(3.2f));
    g.setColour(JX8PLook::vfdCyan());
    g.strokePath(wave, juce::PathStrokeType(1.35f));

    inner.removeFromLeft(7.0f);

    // 3) Hardware uPD8155H Signal Badges + Segmented Stereo VU Meters
    auto rightBox = inner;
    auto badgeRow = rightBox.removeFromTop(21.0f);

    auto wfName = [](jx8p::JX8PAnalog::Wave w) -> const char* {
        switch (w) {
            case jx8p::JX8PAnalog::Wave::Noise:  return "NOIS";
            case jx8p::JX8PAnalog::Wave::Square: return "SQR";
            case jx8p::JX8PAnalog::Wave::Pulse:  return "PLS";
            case jx8p::JX8PAnalog::Wave::Saw:    return "SAW";
        }
        return "SAW";
    };
    auto xmName = [](jx8p::JX8PAnalog::XMod m) -> const char* {
        switch (m) {
            case jx8p::JX8PAnalog::XMod::Off:      return "OFF";
            case jx8p::JX8PAnalog::XMod::Sync1:    return "SNC1";
            case jx8p::JX8PAnalog::XMod::Sync2:    return "SNC2";
            case jx8p::JX8PAnalog::XMod::CrossMod: return "XMOD";
        }
        return "OFF";
    };
    auto chName = [](jx8p::JX8PAnalog::ChorusMode c) -> const char* {
        switch (c) {
            case jx8p::JX8PAnalog::ChorusMode::Off:     return "CH:OFF";
            case jx8p::JX8PAnalog::ChorusMode::Chorus1: return "CHOR I";
            case jx8p::JX8PAnalog::ChorusMode::Chorus2: return "CHOR II";
        }
        return "CH:OFF";
    };

    auto drawBadge = [&](juce::Rectangle<float> br, const juce::String& txt, juce::Colour col, bool lit) {
        g.setColour(lit ? col.withAlpha(0.20f) : juce::Colour(0xff141820));
        g.fillRoundedRectangle(br, 2.5f);
        g.setColour(lit ? col.withAlpha(0.85f) : juce::Colour(0xff2c3340));
        g.drawRoundedRectangle(br, 2.5f, 0.8f);
        g.setColour(lit ? col.brighter(0.25f) : JX8PLook::silkMuted());
        g.setFont(juce::FontOptions(7.6f, juce::Font::bold));
        g.drawText(txt, br, juce::Justification::centred);
    };

    float bw = (badgeRow.getWidth() - 6.0f) / 3.0f;
    drawBadge(badgeRow.removeFromLeft(bw),
              juce::String(wfName(snap_.dco1Wave)) + "+" + wfName(snap_.dco2Wave),
              JX8PLook::rolandAmber(), true);
    badgeRow.removeFromLeft(3.0f);
    drawBadge(badgeRow.removeFromLeft(bw),
              xmName(snap_.xmodMode),
              JX8PLook::rolandOrange(), snap_.xmodMode != jx8p::JX8PAnalog::XMod::Off);
    badgeRow.removeFromLeft(3.0f);
    drawBadge(badgeRow,
              chName(snap_.chorusMode),
              JX8PLook::vfdCyan(), snap_.chorusMode != jx8p::JX8PAnalog::ChorusMode::Off);

    // Segmented Stereo L/R LED VU Meters
    rightBox.removeFromTop(4.0f);
    auto drawVuRow = [&](juce::Rectangle<float> vr, const char* chLabel, float level) {
        g.setColour(JX8PLook::silkMuted());
        g.setFont(juce::FontOptions(8.0f, juce::Font::bold));
        g.drawText(chLabel, vr.removeFromLeft(11.0f), juce::Justification::centredLeft);

        constexpr int kSegs = 16;
        float sw = (vr.getWidth() - float(kSegs - 1) * 1.5f) / float(kSegs);
        // Gentle perceptual boost so normal chords light 7-13 LEDs richly
        float norm = std::clamp(std::sqrt(level * 2.2f), 0.0f, 1.0f);
        int litCount = int(std::lround(norm * float(kSegs)));
        for (int s = 0; s < kSegs; ++s) {
            auto sr2 = juce::Rectangle<float>(vr.getX() + float(s) * (sw + 1.5f), vr.getY() + 1.5f, sw, vr.getHeight() - 3.0f);
            juce::Colour segCol = (s >= 13) ? JX8PLook::ledRed()
                                            : ((s >= 10) ? JX8PLook::rolandAmber() : JX8PLook::vfdCyan());
            g.setColour(s < litCount ? segCol : segCol.withMultipliedBrightness(0.14f));
            g.fillRoundedRectangle(sr2, 1.0f);
        }
    };

    float halfH = rightBox.getHeight() * 0.5f;
    drawVuRow(rightBox.removeFromTop(halfH), "L", snap_.peakL);
    drawVuRow(rightBox, "R", snap_.peakR);
}

void Jx8pFaceplate::paint(juce::Graphics& g) {
    drawChassisAndSections(g);
}

void Jx8pFaceplate::resized() {
    // Top bar utility buttons (y = 11..35)
    int rx = getWidth() - 22;
    auto placeTop = [&](juce::TextButton& b, int w) {
        rx -= w;
        b.setBounds(rx, 11, w, 24);
        rx -= 5;
    };
    placeTop(btnLoadRom_,  74);
    placeTop(btnPg800_,    66);
    placeTop(btnAudition_, 74);
    placeTop(btnPanic_,    52);
    placeTop(btnVersion_,  42);
    placeTop(btnCart_,     54);
    placeTop(btnProtect_,  48);

    // ---- Row 1 (y = 56..202) ----
    // 1) Left Performance Faders (x = 20..188)
    sldVolume_.setBounds(30,  84, 40, 110);
    sldPortaTime_.setBounds(84,  84, 40, 110);
    sldAftertouch_.setBounds(138, 84, 40, 110);

    // 2) Key Assign & Bank Matrix (x = 196..342)
    btnPoly_.setBounds(204, 76, 62, 36);
    btnUnison_.setBounds(204, 116, 62, 36);
    btnSolo_.setBounds(204, 156, 62, 36);

    btnBankCart_.setBounds(272, 76, 62, 36);
    btnBankInt_.setBounds(272, 116, 62, 36);
    btnBankPreset_.setBounds(272, 156, 62, 36);

    // 3) Center NEC FIP16A5 VFD + Live Analog Telemetry Console (x = 350..880)
    vfd_.setBounds(350, 56, 530, 72);
    telemRect_ = juce::Rectangle<int>(350, 134, 530, 68);

    // 4) Master Parameter Edit Fader (x = 888..954)
    sldEdit_.setBounds(901, 84, 40, 110);

    // 5) Right Aftertouch, Patch Chain & Mode Buttons (x = 962..1220)
    btnAtVib_.setBounds(970,  76, 78, 34);
    btnAtBrill_.setBounds(1052, 76, 78, 34);
    btnAtVol_.setBounds(1134, 76, 78, 34);

    btnChainEnter_.setBounds(970,  113, 78, 27);
    btnChainDown_.setBounds(1052, 113, 78, 27);
    btnChainUp_.setBounds(1134, 113, 78, 27);

    // Mode strip (2 crisp rows: WRITE/LOAD/SAVE/M.TUNE + MIDI/NAME/EDIT)
    btnWrite_.setBounds(970,  145, 58, 23);
    btnLoad_.setBounds(1031, 145, 58, 23);
    btnSave_.setBounds(1092, 145, 58, 23);
    btnTune_.setBounds(1153, 145, 59, 23);

    btnMidi_.setBounds(970,  172, 78, 24);
    btnName_.setBounds(1052, 172, 78, 24);
    btnEdit_.setBounds(1134, 172, 78, 24);

    // ---- Row 2 (y = 210..374) ----
    // Left: Porta/Hold + 3D Bender Paddle + 4-step Bend Range Switch
    btnPortaOn_.setBounds(28,  228, 74, 34);
    btnHold_.setBounds(106, 228, 74, 34);
    bender_.setBounds(28, 268, 152, 54);
    bendRange_.setBounds(28, 338, 152, 30);

    // Right: Iconic 32-Pad Roland Membrane Matrix (x = 196..1220, y = 210..374)
    matrixFrameRect_ = juce::Rectangle<int>(196, 210, 1024, 164);
    {
        auto grid = matrixFrameRect_.reduced(8, 6);
        grid.removeFromTop(18); // Bank title bar
        const int gapX = 4;
        const int gapY = 6;
        int pw = (grid.getWidth() - gapX * 15) / 16;
        int ph = (grid.getHeight() - gapY) / 2;
        for (int i = 0; i < 32; ++i) {
            int row = i / 16;
            int col = i % 16;
            int px = grid.getX() + col * (pw + gapX);
            int py = grid.getY() + row * (ph + gapY);
            tonePads_[size_t(i)]->setBounds(px, py, pw, ph);
        }
    }

    // ---- Row 3: 61-Key Sculpted Roland Keybed (y = 382..576) ----
    keyboard_.setBounds(20, 382, getWidth() - 40, 194);

    // ---- Optional Docked Roland PG-800 Programmer Deck (y = 584..850) ----
    if (showPg800_) {
        pg800_.setBounds(20, 584, getWidth() - 40, 266);
    }
}

// ============================================================================
// OpenJX8PEditor: Aspect-Locked Resizable Commercial Wrapper
// ============================================================================
OpenJX8PEditor::OpenJX8PEditor(OpenJX8PProcessor& proc)
    : AudioProcessorEditor(&proc), proc_(proc), faceplate_(proc) {
    setTitle("OpenAM-JX8P");
    setDescription("Hardware-Level Roland JX-8P Dual-CPU Synthesizer + PG-800 Programmer");
    std::fill(std::begin(qwertyHeld_), std::end(qwertyHeld_), false);

    addAndMakeVisible(faceplate_);
    addAndMakeVisible(hoverBar_);

    suite::SuiteToolbar::Callbacks tb;
    tb.onOpenBrowser = [this]() { togglePatchBrowserOverlay(); };
    tb.onPrevPatch = [this]() { proc_.setCurrentProgram((proc_.getCurrentProgram() + 95) % 96); };
    tb.onNextPatch = [this]() { proc_.setCurrentProgram((proc_.getCurrentProgram() + 1) % 96); };
    tb.onUndo = [this]() { proc_.performUndo(); syncFromProcessor(); };
    tb.onRedo = [this]() { proc_.performRedo(); syncFromProcessor(); };
    tb.onSelectAb = [this](int slot) { proc_.selectAbSlot(slot); syncFromProcessor(); };
    tb.onCopyAb = [this]() { proc_.copyActiveAbSlot(); };
    tb.onPanic = [this]() { proc_.allNotesOff(); };
    tb.onMasterVolumeChanged = [this](float db) {
        auto s = proc_.getExtendedSettings();
        s.rt.masterVolumeDb = db;
        proc_.applyExtendedSettings(s);
    };
    tb.onLimiterModeChanged = [this](int mode) {
        auto s = proc_.getExtendedSettings();
        s.rt.limiterMode = mode;
        proc_.applyExtendedSettings(s);
    };
    tb.onMasterLockToggled = [this](bool locked) {
        auto s = proc_.getExtendedSettings();
        s.rt.lockMasterSection = locked;
        proc_.applyExtendedSettings(s);
    };
    tb.onTogglePostFx = [this]() { setShowPg800(!faceplate_.isPg800Visible()); };
    tb.onZoomSelected = [this](float sc) {
        const float eff = (sc <= 0.0f) ? 1.0f : std::clamp(sc, 0.50f, 2.00f);
        updateAspectForMode(eff);
    };
    tb.onOpenSettings = [this]() { toggleExtendedSettingsOverlay(); };
    tb.onRenderWav = [this]() { return proc_.renderPreviewWav(); };

    suiteToolbar_ = std::make_unique<suite::SuiteToolbar>(std::move(tb), false, true, false);
    addAndMakeVisible(*suiteToolbar_);

    faceplate_.onHoverInfo = [this](const juce::String& n, const juce::String& v, int cc, bool lck, bool lrn, const juce::String& d) {
        if (n.isEmpty()) hoverBar_.clearInfo();
        else hoverBar_.setInfo(n, v, cc, lck, lrn, d);
    };
    faceplate_.onHeightModeChanged = [this]() {
        const float curScale = (getWidth() > 200) ? (float(getWidth()) / float(kWidth)) : 1.0f;
        if (suiteToolbar_) suiteToolbar_->setPostFxActive(faceplate_.isPg800Visible());
        updateAspectForMode(curScale);
    };

    applyUiPreferences(proc_.getExtendedSettings());
    setResizable(true, true);

    const int savedW = proc_.savedEditorWidth();
    const float initScale = (savedW >= 620) ? std::clamp(float(savedW) / float(kWidth), 0.50f, 2.00f) : 1.0f;
    updateAspectForMode(initScale);
    syncFromProcessor();
    startTimerHz(30);
}

OpenJX8PEditor::~OpenJX8PEditor() {
    stopTimer();
}

void OpenJX8PEditor::updateAspectForMode(float targetScale) {
    const float sc = std::clamp(targetScale, 0.50f, 2.00f);
    const int baseH = faceplate_.isPg800Visible() ? kHeightPg800 : kHeight;
    getConstrainer()->setFixedAspectRatio(double(kWidth) / double(baseH));
    setResizeLimits(int(std::lround(kWidth * 0.50)), int(std::lround(baseH * 0.50)),
                    int(std::lround(kWidth * 2.00)), int(std::lround(baseH * 2.00)));
    setSize(int(std::lround(double(kWidth) * sc)), int(std::lround(double(baseH) * sc)));
}

void OpenJX8PEditor::setShowPg800(bool show) {
    faceplate_.setShowPg800(show);
}

void OpenJX8PEditor::applyUiPreferences(const suite::ExtendedSettings& s) {
    uiTheme_ = s.theme;
    qwertyEnabled_ = (proc_.wrapperType == juce::AudioProcessor::wrapperType_Standalone) || s.qwertyCaptureEnabled;
    showHoverBar_ = s.hoverBarEnabled;
    setWantsKeyboardFocus(qwertyEnabled_);
    faceplate_.setScrollWheelEnabled(s.scrollWheelEnabled);
    tooltipWindow_.setMillisecondsBeforeTipAppears(s.tooltipsEnabled ? 550 : 600000);

    const auto th = suite::ToolbarTheme::forTheme(uiTheme_, juce::Colour(0xFFE85D2Au));
    if (suiteToolbar_) suiteToolbar_->setTheme(th);
    hoverBar_.setTheme(th);
    hoverBar_.setVisible(showHoverBar_);
    if (patchBrowser_) patchBrowser_->setTheme(th);
    if (settingsDialog_) settingsDialog_->setTheme(th);
    resized();
}

void OpenJX8PEditor::syncFromProcessor() {
    faceplate_.syncFromProcessor();
    if (!suiteToolbar_) return;
    const auto st = proc_.getUiSnapshot();
    const auto& ext = proc_.getExtendedSettings();
    const auto prog = proc_.getProgramName(proc_.getCurrentProgram()).trim();
    suiteToolbar_->setPatchDisplay(prog, proc_.isPatchDirty());
    suiteToolbar_->setUndoState(proc_.canUndo(), proc_.canRedo());
    suiteToolbar_->setAbState(proc_.abActiveSlot());
    suiteToolbar_->setMasterState(ext.rt.masterVolumeDb, ext.rt.limiterMode, ext.rt.lockMasterSection);
    suiteToolbar_->setPostFxActive(faceplate_.isPg800Visible());
    int voices = 0;
    for (const auto& v : st.voices) if (v.active || v.vcaCv > 0.01f) ++voices;
    suiteToolbar_->updateTelemetry(st.peakL, st.peakR, st.limiterGrDb, st.clipped, voices, st.cpuLoadPct);
}

void OpenJX8PEditor::timerCallback() {
    faceplate_.tickBlink();
    syncFromProcessor();
}

void OpenJX8PEditor::paint(juce::Graphics& g) {
    g.fillAll(juce::Colour(0xff14171c));
}

void OpenJX8PEditor::paintOverChildren(juce::Graphics& g) {
    if (!dragHover_) return;
    g.setColour(JX8PLook::vfdCyan().withAlpha(0.16f));
    g.fillAll();
    g.setColour(JX8PLook::vfdCyan());
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(8.0f), 6.0f, 2.5f);
    g.setFont(juce::FontOptions(20.0f, juce::Font::bold));
    g.drawText("DROP ROLAND JX-8P ROM (.ZIP / .ROM) OR SYSEX (.SYX)",
               getLocalBounds(), juce::Justification::centred);
}

void OpenJX8PEditor::resized() {
    const int w = getWidth();
    const int h = getHeight();
    if (w >= 620) proc_.setSavedEditorSize(w, h);

    const int topH = kToolbarH;
    const int botH = showHoverBar_ ? kHoverH : 0;
    if (suiteToolbar_) suiteToolbar_->setBounds(0, 0, w, topH);
    if (showHoverBar_) hoverBar_.setBounds(0, h - botH, w, botH);

    const int availH = std::max(100, h - topH - botH);
    const int fpW = Jx8pFaceplate::kLogicalW;
    const int fpH = faceplate_.isPg800Visible() ? Jx8pFaceplate::kLogicalHPg800 : Jx8pFaceplate::kLogicalH;
    faceplate_.setBounds(0, 0, fpW, fpH);
    const float sx = float(w) / float(fpW);
    const float sy = float(availH) / float(fpH);
    const float sc = std::min(sx, sy);
    const float ox = (float(w) - float(fpW) * sc) * 0.5f;
    const float oy = float(topH) + (float(availH) - float(fpH) * sc) * 0.5f;
    faceplate_.setTransform(juce::AffineTransform::scale(sc).translated(ox, oy));

    const auto overlayBounds = juce::Rectangle<int>(0, topH, w, availH).reduced(16, 12);
    if (patchBrowser_) patchBrowser_->setBounds(overlayBounds);
    if (settingsDialog_) settingsDialog_->setBounds(overlayBounds);
    if (resizableCorner != nullptr) resizableCorner->setBounds(w - 14, h - 14, 14, 14);
}

void OpenJX8PEditor::setBrowserOverlayVisible(bool show) {
    if (show && (patchBrowser_ == nullptr || !patchBrowser_->isVisible()))
        togglePatchBrowserOverlay();
    else if (!show && patchBrowser_ != nullptr && patchBrowser_->isVisible())
        togglePatchBrowserOverlay();
}

void OpenJX8PEditor::setSettingsOverlayVisible(bool show) {
    if (show && (settingsDialog_ == nullptr || !settingsDialog_->isVisible()))
        toggleExtendedSettingsOverlay();
    else if (!show && settingsDialog_ != nullptr && settingsDialog_->isVisible())
        toggleExtendedSettingsOverlay();
}

void OpenJX8PEditor::togglePatchBrowserOverlay() {
    if (settingsDialog_) settingsDialog_->setVisible(false);
    if (patchBrowser_ == nullptr) {
        suite::PatchBrowserComponent::Callbacks cb;
        cb.onLoadPatch = [this](const suite::PatchRecord& r) { proc_.loadPatchRecord(r); syncFromProcessor(); };
        cb.onAutoAudition = [this]() {
            proc_.triggerAuditionChord(true);
            juce::Timer::callAfterDelay(260, [safe = juce::Component::SafePointer<OpenJX8PEditor>(this)]() {
                if (safe != nullptr) safe->proc_.triggerAuditionChord(false);
            });
        };
        cb.onSavePatch = [this](const juce::String& name, const juce::String& bankId) {
            proc_.saveCurrentPatchToUserBank(name, bankId);
            if (patchBrowser_) patchBrowser_->reload();
        };
        cb.onSavePatchAs = cb.onSavePatch;
        cb.onRevertPatch = [this]() { proc_.revertToSavedPatch(); syncFromProcessor(); };
        cb.onInitPatch = [this]() { proc_.initPatch(); syncFromProcessor(); };
        cb.onMutatePatch = [this](float amt) { proc_.mutateCurrentPatch(amt); syncFromProcessor(); };
        cb.onCopyPatch = [this]() { proc_.copyPatchToClipboard(); };
        cb.onPastePatch = [this]() { proc_.pastePatchFromClipboard(); syncFromProcessor(); };
        cb.onImportFiles = [this]() {
            fileChooser_ = std::make_unique<juce::FileChooser>("Import JX-8P SysEx / Patch / Pack", juce::File(), "*.syx;*.jx8ppatch;*.zip");
            fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                      | juce::FileBrowserComponent::canSelectMultipleItems,
                [this](const juce::FileChooser& fc) {
                    for (const auto& f : fc.getResults()) proc_.importPatchFile(f);
                    if (patchBrowser_) patchBrowser_->reload();
                });
        };
        cb.onExportSyx = [this]() {
            fileChooser_ = std::make_unique<juce::FileChooser>("Export Roland JX-8P Tone (.syx)", juce::File(), "*.syx");
            fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                [this](const juce::FileChooser& fc) {
                    const auto dest = fc.getResult();
                    if (dest != juce::File()) proc_.exportCurrentToneSysex(dest);
                });
        };
        cb.onExportZip = [this]() {
            fileChooser_ = std::make_unique<juce::FileChooser>("Export JX-8P Patch Pack (.zip)", juce::File(), "*.zip");
            fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                [this](const juce::FileChooser& fc) {
                    const auto dest = fc.getResult();
                    if (dest != juce::File()) proc_.exportPatchPackZip(dest);
                });
        };
        cb.onCreateUserBank = [this](const juce::String& n) { proc_.createUserPatchBank(n); if (patchBrowser_) patchBrowser_->reload(); };
        cb.onRenameUserBank = [this](const juce::String& id, const juce::String& n) { proc_.renameUserPatchBank(id, n); if (patchBrowser_) patchBrowser_->reload(); };
        cb.onDuplicateUserBank = [this](const juce::String& id) { proc_.duplicateUserPatchBank(id); if (patchBrowser_) patchBrowser_->reload(); };
        cb.onDeleteUserBank = [this](const juce::String& id) { proc_.deleteUserPatchBank(id); if (patchBrowser_) patchBrowser_->reload(); };
        cb.onClose = [this]() { resized(); };

        patchBrowser_ = std::make_unique<suite::PatchBrowserComponent>(proc_.patchManager(), std::move(cb));
        patchBrowser_->setTheme(suite::ToolbarTheme::forTheme(uiTheme_, juce::Colour(0xFFE85D2Au)));
        addChildComponent(*patchBrowser_);
    }
    const bool show = !patchBrowser_->isVisible();
    if (show) {
        proc_.rebuildPatchManagerBanks();
        patchBrowser_->reload();
    }
    patchBrowser_->setVisible(show);
    if (show) patchBrowser_->toFront(true);
    resized();
}

void OpenJX8PEditor::toggleExtendedSettingsOverlay() {
    if (patchBrowser_) patchBrowser_->setVisible(false);
    if (settingsDialog_ == nullptr) {
        suite::ExtendedSettingsDialog::Callbacks cb;
        cb.onSettingsChanged = [this](const suite::ExtendedSettings& s) {
            proc_.applyExtendedSettings(s);
            applyUiPreferences(s);
        };
        cb.onSaveCcProfile = [this](const juce::File& f) { proc_.midiCc().saveProfile(f); };
        cb.onLoadCcProfile = [this](const juce::File& f) { proc_.midiCc().loadProfile(f); };
        cb.onSaveDefaults = [this]() { proc_.getExtendedSettings().saveDefaults("OpenAM-JX8P"); };
        cb.onClose = [this]() { resized(); };

        auto hwInfo = proc_.buildHardwareRomInfo();
        hwInfo.onBrowseRom = [this]() {
            fileChooser_ = std::make_unique<juce::FileChooser>("Select Roland JX-8P ROM (.zip / .rom)", juce::File(), "*.zip;*.rom;*.bin");
            fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                [this](const juce::FileChooser& fc) {
                    const auto f = fc.getResult();
                    if (f.existsAsFile()) proc_.loadRomFromFile(f);
                });
        };
        hwInfo.onBackupNvram = [this]() {
            fileChooser_ = std::make_unique<juce::FileChooser>("Backup JX-8P SRAM + M-16C (.bin)", juce::File(), "*.bin");
            fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                [this](const juce::FileChooser& fc) {
                    const auto f = fc.getResult();
                    if (f != juce::File()) proc_.exportNvramBackup(f);
                });
        };
        hwInfo.onRestoreNvram = [this]() {
            fileChooser_ = std::make_unique<juce::FileChooser>("Restore JX-8P SRAM + M-16C (.bin)", juce::File(), "*.bin");
            fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                [this](const juce::FileChooser& fc) {
                    const auto f = fc.getResult();
                    if (f.existsAsFile()) proc_.importNvramBackup(f);
                });
        };

        settingsDialog_ = std::make_unique<suite::ExtendedSettingsDialog>(
            proc_.getExtendedSettings(), &proc_.midiCc(), &proc_.mtsClient(),
            hwInfo, std::move(cb), "OpenAM-JX8P");
        settingsDialog_->setTheme(suite::ToolbarTheme::forTheme(uiTheme_, juce::Colour(0xFFE85D2Au)));
        addChildComponent(*settingsDialog_);
    }
    const bool show = !settingsDialog_->isVisible();
    settingsDialog_->setVisible(show);
    if (show) settingsDialog_->toFront(true);
    resized();
}

bool OpenJX8PEditor::isInterestedInFileDrag(const juce::StringArray& files) {
    for (const auto& f : files) {
        const auto low = f.toLowerCase();
        if (low.endsWith(".zip") || low.endsWith(".rom") || low.endsWith(".bin")
            || low.endsWith(".syx") || low.endsWith(".jx8ppatch"))
            return true;
    }
    return false;
}

void OpenJX8PEditor::filesDropped(const juce::StringArray& files, int, int) {
    dragHover_ = false;
    for (const auto& path : files) {
        if (proc_.importPatchFile(juce::File(path)))
            break;
    }
    syncFromProcessor();
}

static int qwertyToMidiNote(int keyCode) {
    switch (keyCode) {
        case 'z': case 'Z': return 48;
        case 's': case 'S': return 49;
        case 'x': case 'X': return 50;
        case 'd': case 'D': return 51;
        case 'c': case 'C': return 52;
        case 'v': case 'V': return 53;
        case 'g': case 'G': return 54;
        case 'b': case 'B': return 55;
        case 'h': case 'H': return 56;
        case 'n': case 'N': return 57;
        case 'j': case 'J': return 58;
        case 'm': case 'M': return 59;
        case 'q': case 'Q': return 60;
        case '2':           return 61;
        case 'w': case 'W': return 62;
        case '3':           return 63;
        case 'e': case 'E': return 64;
        case 'r': case 'R': return 65;
        case '5':           return 66;
        case 't': case 'T': return 67;
        case '6':           return 68;
        case 'y': case 'Y': return 69;
        case '7':           return 70;
        case 'u': case 'U': return 71;
        case 'i': case 'I': return 72;
        default: return -1;
    }
}

bool OpenJX8PEditor::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress::escapeKey) {
        proc_.allNotesOff();
        return true;
    }
    if (key.getModifiers().isCommandDown() && (key.getKeyCode() == 'Z' || key.getKeyCode() == 'z')) {
        if (key.getModifiers().isShiftDown()) return proc_.performRedo();
        return proc_.performUndo();
    }
    if (!qwertyEnabled_) return false;
    const int note = qwertyToMidiNote(key.getKeyCode());
    if (note >= 0 && !qwertyHeld_[note]) {
        qwertyHeld_[note] = true;
        proc_.sendLocalKey(note, 108);
        faceplate_.setKeyHighlight(note, true);
        return true;
    }
    return false;
}

bool OpenJX8PEditor::keyStateChanged(bool) {
    if (!qwertyEnabled_) return false;
    static constexpr int kKeys[] = {
        'Z','S','X','D','C','V','G','B','H','N','J','M',
        'Q','2','W','3','E','R','5','T','6','Y','7','U','I'
    };
    bool any = false;
    for (int kc : kKeys) {
        const int note = qwertyToMidiNote(kc);
        if (note >= 0 && qwertyHeld_[note] && !juce::KeyPress::isKeyCurrentlyDown(kc)) {
            qwertyHeld_[note] = false;
            proc_.sendLocalKey(note, 0);
            faceplate_.setKeyHighlight(note, false);
            any = true;
        }
    }
    return any;
}
