/* SPDX-License-Identifier: MPL-2.0 */
#include "PluginEditor.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

// 25-key 1:1 QWERTY piano map (Z..M = C3..B3, Q..I = C4..C5; intentionally no ',').
struct QwertyKeyBinding {
    int keyCode;
    int midiNote;
};

constexpr std::array<QwertyKeyBinding, 25> kQwertyMap = {{
    { 'Z', 48 }, { 'S', 49 }, { 'X', 50 }, { 'D', 51 }, { 'C', 52 },
    { 'V', 53 }, { 'G', 54 }, { 'B', 55 }, { 'H', 56 }, { 'N', 57 },
    { 'J', 58 }, { 'M', 59 },
    { 'Q', 60 }, { '2', 61 }, { 'W', 62 }, { '3', 63 }, { 'E', 64 },
    { 'R', 65 }, { '5', 66 }, { 'T', 67 }, { '6', 68 }, { 'Y', 69 },
    { '7', 70 }, { 'U', 71 }, { 'I', 72 }
}};

bool isTextEditorFocused() {
    if (juce::Component::getCurrentlyModalComponent() != nullptr) return true;
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    return dynamic_cast<juce::TextEditor*>(focused) != nullptr;
}

juce::String tooltipForMembranePad(jx8p::JX8PBoard::Button b) {
    using B = jx8p::JX8PBoard::Button;
    const int idx = static_cast<int>(b);
    if (idx >= 0 && idx < 32)
        return "Tone " + juce::String(idx + 1) + " — Select patch 1..32 (or enter parameter digits / characters in Edit mode)";
    switch (b) {
        case B::Write:        return "Write Tone — Store edited tone into Internal Memory (I01-I32) or M-16C Cartridge";
        case B::Load:         return "Copy Cartridge -> Memory — Load M-16C Cartridge bank into Internal Memory";
        case B::Save:         return "Copy Memory -> Cartridge — Save Internal Memory bank into M-16C Cartridge";
        case B::MasterTune:   return "Master Tune — Adjust reference pitch via EDIT slider";
        case B::Midi:         return "MIDI Configuration — Select MIDI function code (11..26)";
        case B::Name:         return "Tone Name — Edit the 10-character tone name";
        case B::Edit:         return "Parameter Edit — Enter 2-digit parameter number (11..95) and adjust via EDIT slider";
        case B::Poly:         return "Key Mode: Poly (24-Voice Polyphonic; press again for Poly 2)";
        case B::Unison:       return "Key Mode: Unison (Stacked Voices; press again for Unison 2)";
        case B::Solo:         return "Key Mode: Solo (Monophonic; press again for Solo 2)";
        case B::AtVibrato:    return "Aftertouch -> LFO Vibrato On / Off";
        case B::AtBrilliance: return "Aftertouch -> VCF Filter Brilliance On / Off";
        case B::AtVolume:     return "Aftertouch -> VCA Output Volume On / Off";
        case B::Cartridge:    return "Cartridge Bank (C01-C32 M-16C Tones)";
        case B::Internal:     return "Internal Memory Bank (I01-I32 Programmable Tones)";
        case B::Preset:       return "Factory Preset Bank (P01-P32; press again for Preset B)";
        case B::ChainEnter:   return "Patch Chain Enter (Space in Name mode)";
        case B::ChainDown:    return "Patch Chain Step Back (<)";
        case B::ChainUp:      return "Patch Chain Step Forward (>)";
        default:              break;
    }
    return {};
}

} // namespace

DroppedFilePlan classifyDroppedFiles(const juce::StringArray& paths) {
    DroppedFilePlan plan;
    for (const auto& p : paths) {
        const juce::File f(p);
        const auto name = f.getFileName();
        if (name.startsWith(".") || name.equalsIgnoreCase(".DS_Store")) {
            ++plan.ignoredCount;
            continue;
        }
        const auto ext = f.getFileExtension().toLowerCase();
        if (ext == ".rom" || ext == ".bin" || ext == ".eprom" || ext == ".zip") {
            plan.romFiles.push_back(f);
            continue;
        }
        if (ext == ".syx" || ext == ".mid" || ext == ".jx8ppatch") {
            plan.patchFiles.push_back(f);
            continue;
        }
        ++plan.ignoredCount;
    }
    return plan;
}

OpenJX8PEditor::OpenJX8PEditor(OpenJX8PProcessor& processor)
    : AudioProcessorEditor(&processor), proc_(processor), unisonStrip_(processor.apvts) {
    setLookAndFeel(&look_);
    setWantsKeyboardFocus(true);
    setTitle("OpenAM-JX8P Synthesizer");

    addAndMakeVisible(stage_);
    stage_.setLookAndFeel(&look_);

    // ---- 1) Unified 34 px Top Studio Utility Bar ----
    auto wireTopBtn = [this](SafeTopButton& b, juce::Colour bg, juce::Colour ink, const juce::String& tip) {
        b.setColour(juce::TextButton::buttonColourId, bg);
        b.setColour(juce::TextButton::textColourOffId, ink);
        b.setColour(juce::TextButton::textColourOnId, jx8p_ui::Palette::kVfdCore);
        b.setTooltip(tip);
        b.setWantsKeyboardFocus(false);
        stage_.addAndMakeVisible(b);
    };

    bankBox_.setTooltip("Select Preset Bank (664 pre-bundled JX-8P presets + User)");
    bankBox_.setWantsKeyboardFocus(false);
    bankBox_.onChange = [this]() {
        const int idx = bankBox_.getSelectedId() - 1;
        const auto& banks = proc_.patchManager().banks();
        if (idx >= 0 && size_t(idx) < banks.size()) {
            proc_.selectBankAndSlot(banks[size_t(idx)].id, 0);
            refreshFromProcessorNow();
        }
    };
    stage_.addAndMakeVisible(bankBox_);

    wireTopBtn(prevPatchBtn_, jx8p_ui::Palette::kTopBarSurface, jx8p_ui::Palette::kTopBarInk, "Previous Patch");
    prevPatchBtn_.chevron = SafeTopButton::Chevron::Left;
    prevPatchBtn_.setRepeatSpeed(350, 95);
    prevPatchBtn_.onClick = [this]() { proc_.stepPatch(-1); refreshFromProcessorNow(); };
    prevPatchBtn_.onWheel = [this](const juce::MouseWheelDetails& w) {
        proc_.stepPatch(w.deltaY > 0.0f ? -1 : 1);
        refreshFromProcessorNow();
    };

    wireTopBtn(patchBannerBtn_, juce::Colour(0xff142620), jx8p_ui::Palette::kVfdCore,
               "Open Patch & Bank Browser (scroll wheel steps patches)");
    patchBannerBtn_.onClick = [this]() { toggleBrowserOverlay(!isBrowserOverlayOpen()); };
    patchBannerBtn_.onWheel = [this](const juce::MouseWheelDetails& w) {
        proc_.stepPatch(w.deltaY > 0.0f ? -1 : 1);
        refreshFromProcessorNow();
    };

    wireTopBtn(nextPatchBtn_, jx8p_ui::Palette::kTopBarSurface, jx8p_ui::Palette::kTopBarInk, "Next Patch");
    nextPatchBtn_.chevron = SafeTopButton::Chevron::Right;
    nextPatchBtn_.setRepeatSpeed(350, 95);
    nextPatchBtn_.onClick = [this]() { proc_.stepPatch(+1); refreshFromProcessorNow(); };
    nextPatchBtn_.onWheel = [this](const juce::MouseWheelDetails& w) {
        proc_.stepPatch(w.deltaY > 0.0f ? -1 : 1);
        refreshFromProcessorNow();
    };

    wireTopBtn(loadRomBtn_, jx8p_ui::Palette::kTopBarSurface, jx8p_ui::Palette::kTopBarInk,
               "Load your own JX-8P v2.1 EPROMs (jx8p21a.rom + jx8-21b.rom or .zip)");
    loadRomBtn_.onClick = [this]() { openRomChooser(); };

    wireTopBtn(importSyxBtn_, jx8p_ui::Palette::kTopBarSurface, jx8p_ui::Palette::kTopBarInk,
               "Import JX-8P .syx or .mid SysEx tones");
    importSyxBtn_.onClick = [this]() { openSysexImportChooser(); };

    wireTopBtn(saveSyxBtn_, jx8p_ui::Palette::kTopBarSurface, jx8p_ui::Palette::kTopBarInk,
               "Export current Tone (.syx) or 32-Patch Bank");
    saveSyxBtn_.onClick = [this]() { openSysexExportChooser(); };

    wireTopBtn(abABtn_, jx8p_ui::Palette::kTopBarSurface, jx8p_ui::Palette::kTopBarInk, "Compare Slot A");
    abABtn_.onClick = [this]() { proc_.selectAbSlot(0); refreshFromProcessorNow(); };
    wireTopBtn(abBBtn_, jx8p_ui::Palette::kTopBarSurface, jx8p_ui::Palette::kTopBarInk, "Compare Slot B");
    abBBtn_.onClick = [this]() { proc_.selectAbSlot(1); refreshFromProcessorNow(); };
    wireTopBtn(abCopyBtn_, jx8p_ui::Palette::kTopBarSurface, jx8p_ui::Palette::kTopBarInk, "Copy Active A/B Slot");
    abCopyBtn_.onClick = [this]() { proc_.copyActiveAbSlot(); };

    wireTopBtn(undoBtn_, jx8p_ui::Palette::kTopBarSurface, jx8p_ui::Palette::kTopBarInk, "Undo (Cmd/Ctrl+Z)");
    undoBtn_.onClick = [this]() { proc_.performUndo(); refreshFromProcessorNow(); };
    wireTopBtn(redoBtn_, jx8p_ui::Palette::kTopBarSurface, jx8p_ui::Palette::kTopBarInk, "Redo (Cmd/Ctrl+Shift+Z)");
    redoBtn_.onClick = [this]() { proc_.performRedo(); refreshFromProcessorNow(); };

    wireTopBtn(pg800ToggleBtn_, jx8p_ui::Palette::kTopBarSurface, jx8p_ui::Palette::kTopBarInk,
               "Expand / Collapse Live Silicon Telemetry & Analog Monitor Deck");
    pg800ToggleBtn_.setClickingTogglesState(false);
    pg800ToggleBtn_.onClick = [this]() { setPg800Expanded(!pg800Expanded_); };

    wireTopBtn(settingsBtn_, jx8p_ui::Palette::kTopBarSurface, jx8p_ui::Palette::kTopBarInk,
               "Extended Settings (Audio, MIDI, Wheels vs Classic Bender, ROM Manager)");
    settingsBtn_.onClick = [this]() { toggleSettingsOverlay(!isSettingsOverlayOpen()); };

    wireTopBtn(panicBtn_, juce::Colour(0xff9a241e), jx8p_ui::Palette::kSilverInk,
               "MIDI Panic: All Notes Off (Esc)");
    panicBtn_.onClick = [this]() {
        releaseAllPerformanceInputs();
        proc_.allNotesOff();
    };

    // ---- 2) Center Flush Glossy Black NEC FIP16A5 VFD ----
    stage_.addAndMakeVisible(vfd_);

    // ---- 3) Left-Cheek Hardware Sliders & Switches (VOLUME, AFTER TOUCH, EDIT, BEND RANGE, PORTAMENTO, ON/OFF) ----
    auto makeCheekCtrl = [&](const char* paramId, const char* label, jx8p_ui::JX8PControl::Style style,
                             float defNorm, int steps = 0, std::array<const char*, 4> stepLabels = {}) {
        auto* c = new jx8p_ui::JX8PControl(look_, paramId, label, style, defNorm, steps, stepLabels);
        c->setShowBottomLabel(false);
        c->onBeginGesture = [this](const juce::String& id) { proc_.uiBeginParamGesture(id); };
        c->onEndGesture = [this](const juce::String& id) { proc_.uiEndParamGesture(id); };
        c->onContextMenu = [this](const juce::String& id, juce::Component& anchor, const juce::MouseEvent&) {
            showParamMenu({ id }, anchor);
        };
        c->onHoverChanged = [this](const juce::String& id, const juce::String& lbl, bool entered) {
            if (!pg800_.isPeekMode() || !entered) return;
            if (auto* p = proc_.apvts.getParameter(id))
                pg800_.setHoverReadout(lbl + ": " + p->getText(p->convertTo0to1(proc_.midiCc().valueFor(id)), 64));
        };
        ownedCheekControls_.add(c);
        cheekControls_.push_back(c);
        stage_.addAndMakeVisible(c);
        return c;
    };

    volSlider_ = makeCheekCtrl("master_volume", "VOLUME", jx8p_ui::JX8PControl::Style::Slider, 1.0f / 1.5f);
    volSlider_->onValueChanged = [this](const juce::String&, float norm) {
        if (auto* p = proc_.apvts.getParameter("master_volume"))
            p->setValueNotifyingHost(std::clamp(norm, 0.0f, 1.0f));
    };

    atSlider_ = makeCheekCtrl("aftertouch", "AFTER TOUCH", jx8p_ui::JX8PControl::Style::Slider, 0.0f);
    atSlider_->onValueChanged = [this](const juce::String&, float norm) { proc_.setAftertouch(norm); };

    editSlider_ = makeCheekCtrl("edit_slider", "EDIT", jx8p_ui::JX8PControl::Style::Slider, 0.5f);
    editSlider_->onValueChanged = [this](const juce::String&, float norm) { proc_.setEditSlider(norm); };

    bendRangeSw_ = makeCheekCtrl("bend_range", "BEND RANGE", jx8p_ui::JX8PControl::Style::DetentedSwitch,
                                 0.0f, 4, { "2", "3", "4", "7" });
    bendRangeSw_->onValueChanged = [this](const juce::String&, float norm) {
        const int idx = std::clamp(int(std::lround(norm * 3.0f)), 0, 3);
        proc_.setBendRangeIndex(idx);
    };

    portaSlider_ = makeCheekCtrl("porta_time", "PORTAMENTO", jx8p_ui::JX8PControl::Style::CompactSlider, 0.0f);
    portaSlider_->onValueChanged = [this](const juce::String&, float norm) { proc_.setPortamentoTime(norm); };

    portaOnSw_ = makeCheekCtrl("porta_on", "ON/OFF", jx8p_ui::JX8PControl::Style::DetentedSwitch,
                               0.0f, 2, { "OFF", "ON", "", "" });
    portaOnSw_->onValueChanged = [this](const juce::String&, float norm) { proc_.setPortamentoOn(norm >= 0.5f); };

    const auto initSettings = proc_.getExtendedSettings();
    if (initSettings.tooltipsEnabled)
        tooltipWindow_ = std::make_unique<juce::TooltipWindow>(this, 500);
    const bool scrollOn = initSettings.scrollWheelEnabled;
    for (auto* c : cheekControls_) c->setScrollWheelEnabled(scrollOn);

    // ---- 4) Lower-Left JX-8P-Inspired Pitch/Mod Wheel Bay (+ Classic Bender Option) ----
    wheelBay_.setClassicBenderMode(initSettings.useClassicBender);
    wheelBay_.setScrollWheelEnabled(initSettings.scrollWheelEnabled);
    wheelBay_.onPitchChanged = [this](float bp) { proc_.setPitchBend(bp); };
    wheelBay_.onModWheelChanged = [this](float norm) { proc_.setModWheel(norm); };
    wheelBay_.onModTriggerChanged = [this](bool pushed) { proc_.setModTrigger(pushed); };
    stage_.addAndMakeVisible(wheelBay_);

    // ---- 5) 61-Key Velocity + Aftertouch Keybed over Dark Black Dust Felt ----
    keyboard_.onNoteEvent = [this](int note, int vel) { proc_.sendLocalKey(note, vel); };
    keyboard_.onAftertouchDrag = [this](float norm) { proc_.setKeyPressure(norm); };
    stage_.addAndMakeVisible(keyboard_);

    // ---- 6) Permanently Mounted May 1985 PG-800 Programmer Above Keybed + Collapsible Telemetry Deck ----
    pg800_.onParamContextMenu = [this](const juce::String& id, juce::Component& anchor, const juce::MouseEvent&) {
        showParamMenu({ id }, anchor);
    };
    pg800_.onPatchMutated = [this]() { refreshFromProcessorNow(); };
    pg800_.setScrollWheelEnabled(proc_.getExtendedSettings().scrollWheelEnabled);
    stage_.addAndMakeVisible(pg800_);
    stage_.addChildComponent(telemetry_);

    // ---- 6b) Front-Panel Analog Unison Module on the Upper Pewter Deck ----
    {
        suite::AnalogUnisonStrip::Theme ut;
        ut.layout = suite::AnalogUnisonStrip::LayoutKind::CompactBox;
        ut.controlKind = suite::AnalogUnisonStrip::ControlKind::HorizontalFader;
        ut.wellTop = jx8p_ui::Palette::kMembraneTop;
        ut.wellBot = jx8p_ui::Palette::kMembraneBot;
        ut.wellBorder = jx8p_ui::Palette::kMembraneRule.withAlpha(0.70f);
        ut.ruleCol = jx8p_ui::Palette::kCeruleanInk;
        ut.headerInk = jx8p_ui::Palette::kSilverInk;
        ut.labelInk = jx8p_ui::Palette::kSilverInk.withAlpha(0.92f);
        ut.valueInk = jx8p_ui::Palette::kVfdCore;
        ut.btnOffTop = juce::Colour(0xff52565e);
        ut.btnOffBot = juce::Colour(0xff3e4249);
        ut.btnOnTop = jx8p_ui::Palette::kCoralPad;
        ut.btnOnBot = jx8p_ui::Palette::kCoralPad.darker(0.22f);
        ut.analogOnTop = jx8p_ui::Palette::kSkyBluePad;
        ut.analogOnBot = jx8p_ui::Palette::kSkyBluePad.darker(0.22f);
        ut.ledOff = jx8p_ui::Palette::kLedOff;
        ut.ledOn = jx8p_ui::Palette::kLedRuby;
        ut.ledCore = jx8p_ui::Palette::kLedCore;
        ut.slotBg = jx8p_ui::Palette::kTroughDark;
        ut.trackFill = jx8p_ui::Palette::kVfdEmerald;
        ut.capTop = jx8p_ui::Palette::kCapTop;
        ut.capBot = jx8p_ui::Palette::kCapDark;
        ut.capAccent = jx8p_ui::Palette::kSliderPip;
        unisonStrip_.setTheme(ut);
        unisonStrip_.setScrollWheelEnabled(proc_.getExtendedSettings().scrollWheelEnabled);
        unisonStrip_.fontProvider = [this](float h, bool mono) {
            return mono ? look_.monoMedium(h) : look_.condensedBold(h).withExtraKerningFactor(0.05f);
        };
        unisonStrip_.ccAssignmentProvider = [this](const juce::String& id) {
            return proc_.midiCc().assignment(id);
        };
        unisonStrip_.valueProvider = [this](const juce::String& id) {
            return proc_.midiCc().valueFor(id);
        };
        unisonStrip_.onParamContextMenu = [this](const juce::String& id, juce::Component& anchor, const juce::MouseEvent&) {
            showParamMenu({ id }, anchor);
        };
        unisonStrip_.onParamGroupMenu = [this](const std::vector<juce::String>& ids) { showParamMenu(ids, unisonStrip_); };
        unisonStrip_.onUndoCheckpoint = [this](const char* lbl) { proc_.pushUndoCheckpoint(lbl); };
        stage_.addAndMakeVisible(unisonStrip_);
    }

    buildMembraneGeometry();
    buildEditMapGeometry();
    populateBankSelector();

    pg800Expanded_ = proc_.isPg800Expanded();
    telemetry_.setVisible(pg800Expanded_);
    pg800ToggleBtn_.setButtonText("MONITOR  ");
    pg800ToggleBtn_.chevron = pg800Expanded_ ? SafeTopButton::Chevron::Up : SafeTopButton::Chevron::Down;
    pg800ToggleBtn_.setColour(juce::TextButton::buttonColourId,
                              pg800Expanded_ ? juce::Colour(0xff195341) : jx8p_ui::Palette::kTopBarSurface);

    // Configure aspect-ratio-locked resizable window (never storing expanded height as savedEditorH_).
    const int targetTotalH = pg800Expanded_ ? kExpandedTotalH : kCollapsedTotalH;
    const int initW = (proc_.savedEditorWidth() >= 720 && proc_.savedEditorWidth() <= 2400)
        ? proc_.savedEditorWidth()
        : computeFittedWidth(targetTotalH);
    const int initH = int(std::lround(double(initW) * double(targetTotalH) / double(kLogicalW)));

    setResizable(true, true);
    getConstrainer()->setFixedAspectRatio(double(kLogicalW) / double(targetTotalH));
    setResizeLimits(720, int(std::lround(720.0 * double(targetTotalH) / double(kLogicalW))),
                    2400, int(std::lround(2400.0 * double(targetTotalH) / double(kLogicalW))));
    setSize(initW, initH);

    layoutStageChildren();
    refreshFromProcessorNow();
    startTimerHz(30);
}

OpenJX8PEditor::~OpenJX8PEditor() {
    stopTimer();
    if (auditionActive_) {
        auditionActive_ = false;
        proc_.triggerAuditionChord(false);
    }
    juce::PopupMenu::dismissAllActiveMenus();
    fileChooser_.reset();
    releaseAllPerformanceInputs();
    unisonStrip_.cancelActiveGesture();
    pg800_.cancelAllGestures();
    for (auto* c : cheekControls_) c->cancelActiveGesture();
    if (patchBrowser_ != nullptr) patchBrowser_->setLookAndFeel(nullptr);
    if (settingsDialog_ != nullptr) settingsDialog_->setLookAndFeel(nullptr);
    patchBrowser_.reset();
    settingsDialog_.reset();
    stage_.setLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}

int OpenJX8PEditor::computeFittedWidth(int targetLogicalH) const {
    int maxW = 1440;
    int maxH = 980;
    if (const auto* disp = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) {
        maxW = std::max(840, disp->userArea.getWidth() - 48);
        maxH = std::max(540, disp->userArea.getHeight() - 72);
    }
    const double scaleW = double(maxW) / double(kLogicalW);
    const double scaleH = double(maxH) / double(targetLogicalH);
    const double scale = std::clamp(std::min({ 1.0, scaleW, scaleH }), 0.50, 1.0);
    return std::max(720, int(std::floor(double(kLogicalW) * scale)));
}

void OpenJX8PEditor::setPg800Expanded(bool expanded) {
    if (pg800Expanded_ == expanded) return;
    pg800_.cancelAllGestures();

    // Preserve collapsed width cleanly; never let expanded height pollute savedEditorH_.
    const int curW = std::max(720, getWidth());
    pg800Expanded_ = expanded;
    proc_.setPg800Expanded(pg800Expanded_);
    telemetry_.setVisible(pg800Expanded_);
    pg800ToggleBtn_.setButtonText("MONITOR  ");
    pg800ToggleBtn_.chevron = pg800Expanded_ ? SafeTopButton::Chevron::Up : SafeTopButton::Chevron::Down;
    pg800ToggleBtn_.setColour(juce::TextButton::buttonColourId,
                              pg800Expanded_ ? juce::Colour(0xff195341) : jx8p_ui::Palette::kTopBarSurface);

    const int targetTotalH = pg800Expanded_ ? kExpandedTotalH : kCollapsedTotalH;
    const int clampedW = std::min(curW, computeFittedWidth(targetTotalH));
    const int nextH = int(std::lround(double(clampedW) * double(targetTotalH) / double(kLogicalW)));

    getConstrainer()->setFixedAspectRatio(double(kLogicalW) / double(targetTotalH));
    setResizeLimits(720, int(std::lround(720.0 * double(targetTotalH) / double(kLogicalW))),
                    2400, int(std::lround(2400.0 * double(targetTotalH) / double(kLogicalW))));
    setSize(clampedW, nextH);
    layoutStageChildren();
    repaint();
}

void OpenJX8PEditor::setClassicBenderMode(bool classic) {
    auto next = proc_.getExtendedSettings();
    next.useClassicBender = classic;
    proc_.applyExtendedSettings(next);
    wheelBay_.setClassicBenderMode(classic);
}

void OpenJX8PEditor::releaseAllPerformanceInputs() {
    wheelBay_.releasePitchSpring();
    keyboard_.releaseMouseNote();
    for (int n = 0; n < 128; ++n) {
        if (!qwertyHeldNotes_[size_t(n)]) continue;
        qwertyHeldNotes_[size_t(n)] = false;
        proc_.sendLocalKey(n, 0);
    }
    if (pressedPadIdx_ >= 0 && size_t(pressedPadIdx_) < pads_.size()) {
        proc_.pressButton(pads_[size_t(pressedPadIdx_)].button, false);
        pressedPadIdx_ = -1;
    }
}

void OpenJX8PEditor::syncQwertyKeys(const std::function<bool(int)>& isKeyDownFn,
                                    juce::ModifierKeys mods,
                                    bool forceEnable) {
    const bool allowed = forceEnable
        || proc_.getExtendedSettings().qwertyCaptureEnabled
        || proc_.wrapperType == juce::AudioProcessor::wrapperType_Standalone;
    if (!allowed || isTextEditorFocused() || isBrowserOverlayOpen() || isSettingsOverlayOpen()) {
        for (int n = 0; n < 128; ++n) {
            if (!qwertyHeldNotes_[size_t(n)]) continue;
            qwertyHeldNotes_[size_t(n)] = false;
            proc_.sendLocalKey(n, 0);
        }
        return;
    }

    const bool anyMod = mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown();
    for (const auto& kb : kQwertyMap) {
        const bool down = isKeyDownFn(kb.keyCode);
        const bool wasHeld = qwertyHeldNotes_[size_t(kb.midiNote)];

        // Always allow releasing an already-held note even if Cmd/Ctrl/Alt was pressed mid-hold!
        if (!down && wasHeld) {
            qwertyHeldNotes_[size_t(kb.midiNote)] = false;
            proc_.sendLocalKey(kb.midiNote, 0);
            continue;
        }
        // Never trigger new notes when any modifier key is held (protects Cmd+C, Cmd+Z, etc.).
        if (down && !wasHeld && !anyMod) {
            qwertyHeldNotes_[size_t(kb.midiNote)] = true;
            proc_.sendLocalKey(kb.midiNote, 104);
        }
    }
}

void OpenJX8PEditor::focusLost(FocusChangeType) {
    releaseAllPerformanceInputs();
}

bool OpenJX8PEditor::keyPressed(const juce::KeyPress& key) {
    if (juce::Component::getCurrentlyModalComponent() != nullptr) return false;
    if (key == juce::KeyPress::escapeKey) {
        if (proc_.midiCc().isLearning()) {
            proc_.midiCc().cancelLearn();
            refreshFromProcessorNow();
            return true;
        }
        ++auditionGen_;
        if (auditionActive_) {
            auditionActive_ = false;
            proc_.triggerAuditionChord(false);
        }
        releaseAllPerformanceInputs();
        proc_.allNotesOff();
        if (isSettingsOverlayOpen()) toggleSettingsOverlay(false);
        if (isBrowserOverlayOpen()) toggleBrowserOverlay(false);
        return true;
    }
    if (key.getModifiers().isCommandDown() && !isTextEditorFocused()
        && !isBrowserOverlayOpen() && !isSettingsOverlayOpen()
        && (key.getKeyCode() == 'Z' || key.getKeyCode() == 'z')) {
        if (key.getModifiers().isShiftDown()) {
            proc_.performRedo();
            refreshFromProcessorNow();
            return true;
        }
        proc_.performUndo();
        refreshFromProcessorNow();
        return true;
    }
    return false;
}

bool OpenJX8PEditor::keyStateChanged(bool) {
    syncQwertyKeys([](int code) { return juce::KeyPress::isKeyCurrentlyDown(code); },
                   juce::ModifierKeys::getCurrentModifiersRealtime(), false);
    return false;
}

juce::Rectangle<int> OpenJX8PEditor::logicalToScreenRect(juce::Component& target) const {
    return target.getScreenBounds();
}

void OpenJX8PEditor::showParamMenu(std::vector<juce::String> paramIds, juce::Component& anchor) {
    if (paramIds.front().isEmpty()) return;
    juce::Component::SafePointer<OpenJX8PEditor> safe(this);
    proc_.midiCc().showMenu(
        std::move(paramIds),
        anchor,
        &look_,
        logicalToScreenRect(anchor),
        [safe](bool opening) {
            if (safe == nullptr) return;
            safe->openMenuCount_ = std::max(0, safe->openMenuCount_ + (opening ? 1 : -1));
        },
        [safe](const juce::String&) {
            if (safe == nullptr) return;
            safe->proc_.pushUndoCheckpoint("menu");
            safe->refreshFromProcessorNow();
        });
}

void OpenJX8PEditor::populateBankSelector() {
    bankBox_.clear(juce::dontSendNotification);
    const auto& banks = proc_.patchManager().banks();
    int selectedId = 1;
    for (size_t i = 0; i < banks.size(); ++i) {
        bankBox_.addItem(banks[i].name + " (" + juce::String(int(banks[i].patches.size())) + ")", int(i) + 1);
        if (banks[i].id == lastSnap_.activeBankId) selectedId = int(i) + 1;
    }
    if (bankBox_.getNumItems() > 0) bankBox_.setSelectedId(selectedId, juce::dontSendNotification);
}

void OpenJX8PEditor::buildMembraneGeometry() {
    using B = jx8p::JX8PBoard::Button;
    using namespace jx8p_ui::Palette;
    pads_.clear();

    const float row1Y = 242.0f;
    const float row2Y = 306.0f;
    const float padH = 34.0f;

    // 1) WRITE / COPY (Coral-red #EC4E49, dark ink) + EDIT (Off-white #DCDBD8, cerulean ink)
    pads_.push_back({ B::Write,      { 184.0f, row1Y, 42.0f, padH }, kCoralPad, kCoralInk,   "WRITE",   "",     "",  false, -1 });
    pads_.push_back({ B::Load,       { 230.0f, row1Y, 44.0f, padH }, kCoralPad, kCoralInk,   "CART_DN", "",     "",  false, -1 });
    pads_.push_back({ B::Save,       { 278.0f, row1Y, 44.0f, padH }, kCoralPad, kCoralInk,   "CART_UP", "",     "",  false, -1 });

    pads_.push_back({ B::MasterTune, { 184.0f, row2Y, 33.0f, padH }, kEditPad, kCeruleanInk, "MASTER",     "TUNE", "",  false, -1 });
    pads_.push_back({ B::Midi,       { 220.0f, row2Y, 29.0f, padH }, kEditPad, kCeruleanInk, "MIDI",       "",     "",  false, -1 });
    pads_.push_back({ B::Name,       { 252.0f, row2Y, 30.0f, padH }, kEditPad, kCeruleanInk, "NAME",       "",     "",  false, -1 });
    pads_.push_back({ B::Edit,       { 285.0f, row2Y, 37.0f, padH }, kEditPad, kCeruleanInk, "PARAMETER",  "",     "",  false, -1 });

    // 2) KEY MODE & AFTER TOUCH (6 Golden-yellow #F4BB28 pads + ONLY 6 Hardware Red Slit LEDs!)
    pads_.push_back({ B::Poly,         { 334.0f, row1Y, 36.0f, padH }, kYellowPad, kYellowInk, "POLY",       "", "W", true, 0 });
    pads_.push_back({ B::Unison,       { 374.0f, row1Y, 36.0f, padH }, kYellowPad, kYellowInk, "UNISON",     "", "X", true, 1 });
    pads_.push_back({ B::Solo,         { 414.0f, row1Y, 36.0f, padH }, kYellowPad, kYellowInk, "SOLO",       "", "Y", true, 2 });

    pads_.push_back({ B::AtVibrato,    { 334.0f, row2Y, 36.0f, padH }, kYellowPad, kYellowInk, "VIBRATO",    "", "*", true, 3 });
    pads_.push_back({ B::AtBrilliance, { 374.0f, row2Y, 36.0f, padH }, kYellowPad, kYellowInk, "BRILLIANCE", "", "-", true, 4 });
    pads_.push_back({ B::AtVolume,     { 414.0f, row2Y, 36.0f, padH }, kYellowPad, kYellowInk, "VOLUME",     "", ",", true, 5 });

    // 3) BANK (3 off-white, NO LEDs) & PATCH CHAIN (3 sky-blue #5CB6EA, NO LEDs)
    pads_.push_back({ B::Cartridge,  { 460.0f, row1Y, 36.0f, padH }, kEditPad,    kPadDarkInk, "CARTRIDGE", "", "Z",     false, -1 });
    pads_.push_back({ B::Internal,   { 500.0f, row1Y, 36.0f, padH }, kEditPad,    kPadDarkInk, "INTERNAL",  "", "/",     false, -1 });
    pads_.push_back({ B::Preset,     { 540.0f, row1Y, 36.0f, padH }, kEditPad,    kPadDarkInk, "PRESET",    "", "\\",    false, -1 });

    pads_.push_back({ B::ChainEnter, { 460.0f, row2Y, 36.0f, padH }, kSkyBluePad, kSkyBlueInk, "ENTER", "",      "SPACE", false, -1 });
    pads_.push_back({ B::ChainDown,  { 500.0f, row2Y, 36.0f, padH }, kSkyBluePad, kSkyBlueInk, "<",     "",      "",      false, -1 });
    pads_.push_back({ B::ChainUp,    { 540.0f, row2Y, 36.0f, padH }, kSkyBluePad, kSkyBlueInk, ">",     "",      "",      false, -1 });

    // 4) TONE 1..32 Matrix (2x16 warm off-white #E2E1DC, NO LEDs)
    static constexpr const char* kNums[32] = {
        "1","2","3","4","5","6","7","8","9","10","11","12","13","14","15","16",
        "17","18","19","20","21","22","23","24","25","26","27","28","29","30","31","32"
    };
    static constexpr const char* kGlyphs[32] = {
        "1","2","3","4","5","6","7","8","9","0","A","B","C","D","E","F",
        "G","H","I","J","K","L","M","N","O","P","Q","R","S","T","U","V"
    };
    for (int i = 0; i < 32; ++i) {
        const int col = i % 16;
        const int row = i / 16;
        const float x = 586.0f + float(col) * 30.0f;
        const float y = (row == 0) ? row1Y : row2Y;
        pads_.push_back({
            static_cast<B>(i),
            { x, y, 27.0f, padH },
            kOffWhitePad, kPadDarkInk,
            kNums[i], "", kGlyphs[i], false, -1
        });
    }
}

void OpenJX8PEditor::buildEditMapGeometry() {
    editCells_.clear();

    struct ColSpec {
        const char* header;
        std::vector<std::tuple<uint8_t, uint8_t, const char*>> entries;
    };

    // Authentic 59-entry 1985 JX-8P printed EDIT MAP (sm_017.jpg) across 5 cols x 2 tiers.
    const std::array<ColSpec, 10> cols = {{
        { "DCO-1",   { {11,0,"11 RANG"}, {12,1,"12 WAVE"}, {13,2,"13 TUNE"}, {14,3,"14 LFO"},  {15,4,"15 ENV"} } },
        { "DCO-2",   { {21,5,"21 RANG"}, {22,6,"22 WAVE"}, {23,7,"23 XMOD"}, {24,8,"24 TUNE"}, {25,9,"25 FINE"}, {26,10,"26 LFO"}, {27,11,"27 ENV"} } },
        { "DCO MOD", { {31,15,"31 DYNA"}, {32,16,"32 MODE"} } },
        { "MIXER",   { {41,17,"41 DCO1"}, {42,18,"42 DCO2"}, {43,19,"43 ENV"}, {44,20,"44 DYNA"}, {45,21,"45 MODE"} } },
        { "VCF",     { {51,22,"51 HPF"},  {52,23,"52 FREQ"}, {53,24,"53 RES"}, {54,25,"54 LFO"},  {55,26,"55 ENV"}, {56,27,"56 KEYF"}, {57,28,"57 DYNA"}, {58,29,"58 MODE"} } },
        { "VCA/CH",  { {61,30,"61 LVL"},  {62,47,"62 MODE"}, {63,31,"63 DYNA"}, {64,32,"64 CHOR"} } },
        { "LFO",     { {71,33,"71 WAVE"}, {72,34,"72 DLY"},  {73,35,"73 RATE"}, {74,250,"74 BEND"} } },
        { "ENV-1",   { {81,36,"81 ATT"},  {82,37,"82 DEC"},  {83,38,"83 SUS"}, {84,39,"84 REL"},  {85,40,"85 KEYF"} } },
        { "ENV-2",   { {91,41,"91 ATT"},  {92,42,"92 DEC"},  {93,43,"93 SUS"}, {94,44,"94 REL"},  {95,45,"95 KEYF"} } },
        { "MIDI",    { {11,255,"11 CH"},  {12,255,"12 PC"},  {13,255,"13 AT"}, {14,255,"14 BND"}, {15,255,"15 MOD"},
                       {16,255,"16 PRT"}, {17,255,"17 HLD"}, {18,255,"18 VOL"}, {21,255,"21 MODE"}, {22,255,"22 SEND"},
                       {23,255,"23 DYN"}, {24,255,"24 LOC"}, {25,255,"25 ACT"}, {26,255,"26 SYX"} } }
    }};

    const float mapX = 1074.0f;
    const float colW = 62.0f;
    for (int ci = 0; ci < 10; ++ci) {
        const int tier = ci / 5;
        const int col = ci % 5;
        const float cx = mapX + float(col) * colW;
        const float topY = (tier == 0) ? 232.0f : 324.0f;
        const auto& entries = cols[size_t(ci)].entries;
        const bool splitTwoSubCols = (ci == 9); // 14 MIDI items fit cleanly in 2 sub-columns of 7 rows
        for (size_t ri = 0; ri < entries.size(); ++ri) {
            const auto [code, pid, lbl] = entries[ri];
            if (splitTwoSubCols) {
                const int subCol = int(ri) / 7;
                const int subRow = int(ri) % 7;
                editCells_.push_back({ code, pid, lbl,
                    { cx + float(subCol) * 31.0f, topY + float(subRow) * 8.6f, 30.5f, 8.2f } });
                continue;
            }
            editCells_.push_back({ code, pid, lbl,
                { cx, topY + float(ri) * 9.5f, colW - 2.0f, 9.0f } });
        }
    }
}

void OpenJX8PEditor::layoutStageChildren() {
    const int stageH = pg800Expanded_ ? kExpandedH : kCollapsedH;
    stage_.setBounds(0, 0, kLogicalW, stageH);

    // ---- 1) Unified 34 px Top Studio Utility Bar ----
    bankBox_.setBounds(118, 5, 146, 24);
    prevPatchBtn_.setBounds(268, 5, 24, 24);
    patchBannerBtn_.setBounds(294, 5, 198, 24);
    nextPatchBtn_.setBounds(494, 5, 24, 24);
    statusPillRect_ = { 526, 5, 126, 24 };

    loadRomBtn_.setBounds(690, 5, 72, 24);
    importSyxBtn_.setBounds(766, 5, 82, 24);
    saveSyxBtn_.setBounds(852, 5, 70, 24);
    abABtn_.setBounds(930, 5, 24, 24);
    abBBtn_.setBounds(956, 5, 24, 24);
    abCopyBtn_.setBounds(982, 5, 42, 24);
    undoBtn_.setBounds(1032, 5, 44, 24);
    redoBtn_.setBounds(1078, 5, 44, 24);
    pg800ToggleBtn_.setBounds(1130, 5, 86, 24);
    settingsBtn_.setBounds(1222, 5, 68, 24);
    panicBtn_.setBounds(1296, 5, 56, 24);
    topMeterRect_ = { 1360, 6, 70, 22 };

    // ---- 2) Center Flush Smoked-Black 16-Char NEC FIP16A5 VFD + Right-Side Analog Unison Module ----
    vfd_.setBounds(584, 112, 392, 68);
    unisonStrip_.setBounds(1004, 108, 368, 76);

    // ---- 3) Left-Cheek Hardware Sliders & Switches ----
    volSlider_->setBounds(20, 168, 44, 130);
    atSlider_->setBounds(66, 168, 44, 130);
    editSlider_->setBounds(112, 168, 44, 130);

    bendRangeSw_->setBounds(20, 340, 46, 94);
    portaSlider_->setBounds(70, 340, 40, 94);
    portaOnSw_->setBounds(114, 366, 46, 62);

    // ---- 4) Permanently Mounted May 1985 PG-800 Hardware Programmer Directly Above Keybed ----
    pg800_.setBounds(0, kProgrammerY, kLogicalW, jx8p_ui::Pg800Panel::kDeckHeight);

    // ---- 5) Lower-Left JX-8P Performance Wheel Bay + 61-Key Keybed over Dark Black Dust Felt ----
    wheelBay_.setBounds(14, kKeybedY + 14, 148, 212);
    keyboard_.setBounds(178, kKeybedY, 1212, 228);

    // ---- 6) Collapsible Live Silicon Telemetry & Analog Monitor Deck Below Keybed ----
    telemetry_.setBounds(0, kCollapsedH, kLogicalW, jx8p_ui::TelemetryPanel::kDeckHeight);

    // Keep the scaled hardware stage strictly above the 20 px bottom version footer.
    const auto content = getLocalBounds().withTrimmedBottom(kFooterH);
    const float sx = float(content.getWidth()) / float(kLogicalW);
    const float sy = float(content.getHeight()) / float(stageH);
    const float scale = std::max(0.1f, std::min(sx, sy));
    const float offsetX = 0.5f * (float(content.getWidth()) - float(kLogicalW) * scale);
    stage_.setTransform(juce::AffineTransform::scale(scale).translated(offsetX, 0.0f));

    // Layout modal overlays cleanly inside the scaled window bounds above the footer.
    if (patchBrowser_ != nullptr && patchBrowser_->isVisible()) {
        patchBrowser_->setBounds(content.reduced(24, 38));
    }
    if (settingsDialog_ != nullptr && settingsDialog_->isVisible()) {
        const auto area = content.reduced(40, 42);
        const int dw = std::min(740, area.getWidth());
        const int dh = std::min(440, area.getHeight());
        settingsDialog_->setBounds(area.withSizeKeepingCentre(dw, dh));
    }
}

void OpenJX8PEditor::resized() {
    layoutStageChildren();
    // Save collapsed dimensions only (never persist expanded PG-800 height as savedEditorH_).
    const int w = getWidth();
    const int collapsedH = int(std::lround(double(w) * double(kCollapsedTotalH) / double(kLogicalW)));
    proc_.setSavedEditorSize(w, collapsedH);
}

void OpenJX8PEditor::rebuildStaticBgIfNeeded(double scaleFactor) {
    const double quantScale = std::clamp(std::round(scaleFactor * 100.0) / 100.0, 1.0, 3.0);
    if (staticBg_.isValid() && std::abs(staticBgScale_ - quantScale) < 1e-4) return;

    const int imgW = int(std::ceil(double(kLogicalW) * quantScale));
    const int imgH = int(std::ceil(double(kCollapsedH) * quantScale));
    staticBg_ = juce::Image(juce::Image::ARGB, imgW, imgH, true);
    staticBgScale_ = quantScale;

    juce::Graphics g(staticBg_);
    g.addTransform(juce::AffineTransform::scale(float(quantScale)));

    using namespace jx8p_ui;
    const auto& grain = look_.pewterGrainTile();

    // ---- 1) Folded Satin Metallic Warm Taupe-Bronze / Gunmetal-Pewter Steel Chassis ----
    // Upper front-panel left & right sloped pewter cheeks (y = 34..kProgrammerY)
    JX8PLook::drawPewterPanel(g, { 0.0f, float(kTopBarH), 176.0f, float(kProgrammerY - kTopBarH) }, grain, 0.0f, true);
    JX8PLook::drawPewterPanel(g, { 1392.0f, float(kTopBarH), 48.0f, float(kProgrammerY - kTopBarH) }, grain, 0.0f, true);
    // Center upper deck (x = 176..1392, y = 34..212)
    JX8PLook::drawPewterPanel(g, { 176.0f, float(kTopBarH), 1216.0f, 178.0f }, grain, 0.0f, false);
    // Lower pewter transition rail into the docked PG-800 Programmer (y = 392..kProgrammerY)
    JX8PLook::drawPewterPanel(g, { 176.0f, 392.0f, 1216.0f, float(kProgrammerY - 392) }, grain, 0.0f, false);

    // Lower performance wheel cheek, right cheek, black dust-felt cavity, and bottom front steel rail (y = kKeybedY..kCollapsedH)
    JX8PLook::drawPewterPanel(g, { 0.0f, float(kKeybedY), 176.0f, float(kCollapsedH - kKeybedY) }, grain, 0.0f, true);
    JX8PLook::drawPewterPanel(g, { 1392.0f, float(kKeybedY), 48.0f, float(kCollapsedH - kKeybedY) }, grain, 0.0f, true);
    g.setColour(Palette::kBlackFelt);
    g.fillRect(176.0f, float(kKeybedY), 1216.0f, float(kCollapsedH - kKeybedY - 12));
    JX8PLook::drawPewterPanel(g, { 176.0f, float(kCollapsedH - 12), 1216.0f, 12.0f }, grain, 0.0f, true);

    // Shadowed bevel underneath the pewter rail into the PG-800 deck
    g.setColour(juce::Colour(0x28fff8f0));
    g.fillRect(176.0f, 393.0f, 1216.0f, 1.5f);
    juce::ColourGradient lipGrad(juce::Colour(0x00000000), 176.0f, float(kProgrammerY - 22),
                                 juce::Colour(0x70000000), 176.0f, float(kProgrammerY), false);
    g.setGradientFill(lipGrad);
    g.fillRect(176.0f, float(kProgrammerY - 22), 1216.0f, 22.0f);

    // Authentic vertical panel seam grooves separating sloped pewter cheeks from center body
    JX8PLook::drawVerticalSeam(g, 176.0f, float(kTopBarH), float(kProgrammerY));
    JX8PLook::drawVerticalSeam(g, 1392.0f, float(kTopBarH), float(kProgrammerY));
    JX8PLook::drawVerticalSeam(g, 176.0f, float(kKeybedY), float(kCollapsedH));
    JX8PLook::drawVerticalSeam(g, 1392.0f, float(kKeybedY), float(kCollapsedH));

    // ---- 2) Top-Left OpenAM JX-8P Branding ----
    JX8PLook::drawJx8pEmblem(g, { 200.0f, 64.0f, 286.0f, 120.0f }, look_);

    // Subtle folded-metal horizon catch-light running horizontally across the sloped upper deck
    juce::ColourGradient foldBand(juce::Colour(0x16fff8f0), 176.0f, 44.0f,
                                  juce::Colour(0x00ffffff), 176.0f, 88.0f, false);
    g.setGradientFill(foldBand);
    g.fillRect(176.0f, 44.0f, 1216.0f, 44.0f);

    // ---- 3) Single-Band Flat Tactile Membrane Fascia (#373A3F, y = 212..392) ----
    const juce::Rectangle<float> mem(177.5f, 212.0f, 1213.0f, 180.0f);
    juce::ColourGradient memGrad(Palette::kMembraneTop, mem.getX(), mem.getY(),
                                 Palette::kMembraneBot, mem.getX(), mem.getBottom(), false);
    g.setGradientFill(memGrad);
    g.fillRect(mem);

    // Authentic silver-white top & bottom membrane fascia hairlines
    g.setColour(Palette::kMembraneRule);
    g.fillRect(mem.getX(), mem.getY(), mem.getWidth(), 1.6f);
    g.fillRect(mem.getX(), mem.getBottom() - 1.4f, mem.getWidth(), 1.4f);
}

void OpenJX8PEditor::paintFaceplateSilkscreen(juce::Graphics& g) const {
    using namespace jx8p_ui;

    // ---- 1) Rear-Panel Jack Locator Legends Along Top Rim (drawn crisp at device resolution) ----
    g.setColour(Palette::kSilverInk.withAlpha(0.76f));
    g.setFont(look_.condensedBold(8.5f).withExtraKerningFactor(0.07f));
    struct RearLegend { float x; const char* text; };
    static constexpr RearLegend kRear[] = {
        { 196.0f, "OUTPUT  STEREO / MONO" },
        { 358.0f, "LEVEL  H / M / L" },
        { 488.0f, "PHONES" },
        { 572.0f, "HOLD PEDAL" },
        { 684.0f, "MIDI  IN / OUT / THRU" },
        { 864.0f, "PROTECT  ON / OFF" },
        { 1036.0f, "PG-800" },
        { 1268.0f, "POWER" }
    };
    for (const auto& rl : kRear) {
        g.drawText(rl.text, juce::Rectangle<float>(rl.x, float(kTopBarH) + 5.0f, 144.0f, 11.5f),
                   juce::Justification::centredLeft, false);
        g.fillRect(rl.x, float(kTopBarH) + 2.0f, 12.0f, 1.3f);
    }

    // ---- 2) Left-Cheek Silkscreen Labels (MEMORY CARTRIDGE, VOLUME, AFTER TOUCH, EDIT, BEND RANGE, PORTAMENTO) ----
    g.setColour(Palette::kSilverInk.withAlpha(0.95f));
    g.setFont(look_.condensedBold(10.0f).withExtraKerningFactor(0.08f));
    g.drawText("MEMORY CARTRIDGE", juce::Rectangle<float>(14.0f, 56.0f, 148.0f, 14.0f), juce::Justification::centred, false);

    g.setFont(look_.condensedBold(9.6f).withExtraKerningFactor(0.06f));
    g.drawText("VOLUME", juce::Rectangle<float>(18.0f, 150.0f, 48.0f, 13.0f), juce::Justification::centred, false);
    g.drawText("AFTER", juce::Rectangle<float>(64.0f, 140.0f, 48.0f, 12.0f), juce::Justification::centred, false);
    g.drawText("TOUCH", juce::Rectangle<float>(64.0f, 151.0f, 48.0f, 12.0f), juce::Justification::centred, false);
    g.drawText("EDIT", juce::Rectangle<float>(110.0f, 150.0f, 48.0f, 13.0f), juce::Justification::centred, false);

    // "10 .. 5 .. 0" shared calibration numerals beside the 3 left-cheek sliders
    g.setFont(look_.monoMedium(8.8f));
    g.setColour(Palette::kSilverInk.withAlpha(0.84f));
    g.drawText("10", juce::Rectangle<float>(2.0f, 172.0f, 17.0f, 10.5f), juce::Justification::centredRight, false);
    g.drawText("5",  juce::Rectangle<float>(2.0f, 228.0f, 17.0f, 10.5f), juce::Justification::centredRight, false);
    g.drawText("0",  juce::Rectangle<float>(2.0f, 284.0f, 17.0f, 10.5f), juce::Justification::centredRight, false);

    g.setColour(Palette::kSilverInk.withAlpha(0.95f));
    g.setFont(look_.condensedBold(9.4f).withExtraKerningFactor(0.05f));
    g.drawText("BEND", juce::Rectangle<float>(14.0f, 314.0f, 48.0f, 11.5f), juce::Justification::centred, false);
    g.drawText("RANGE", juce::Rectangle<float>(14.0f, 324.0f, 48.0f, 11.5f), juce::Justification::centred, false);
    g.drawText("PORTAMENTO", juce::Rectangle<float>(64.0f, 324.0f, 92.0f, 11.5f), juce::Justification::centred, false);

    // ---- 3) Membrane Section Headers & Rules ----
    g.setColour(Palette::kSilverInk.withAlpha(0.94f));
    g.setFont(look_.condensedBold(9.6f).withExtraKerningFactor(0.08f));
    g.drawText("WRITE", 184.0f, 224.0f, 42.0f, 12.0f, juce::Justification::centred, false);
    g.drawText("COPY",  230.0f, 224.0f, 92.0f, 12.0f, juce::Justification::centred, false);

    // Cerulean-blue EDIT rule & caption
    g.setColour(Palette::kCeruleanInk);
    g.fillRect(184.0f, 290.0f, 138.0f, 1.5f);
    g.drawText("EDIT", 184.0f, 279.0f, 138.0f, 11.0f, juce::Justification::centred, false);

    g.setColour(Palette::kSilverInk.withAlpha(0.94f));
    g.drawText("KEY MODE",    334.0f, 217.0f, 116.0f, 11.0f, juce::Justification::centred, false);
    g.drawText("AFTER TOUCH", 334.0f, 282.0f, 116.0f, 11.0f, juce::Justification::centred, false);
    g.drawText("BANK",        460.0f, 224.0f, 116.0f, 11.0f, juce::Justification::centred, false);
    g.drawText("PATCH CHAIN", 460.0f, 289.0f, 116.0f, 11.0f, juce::Justification::centred, false);
    g.setFont(look_.condensedBold(8.8f));
    g.drawText("RESET",       500.0f, 344.0f, 76.0f, 11.0f, juce::Justification::centred, false);

    // TONE 1-32 header + cerulean PARAMETER NUMBER bar strictly under pads 1..9!
    g.setFont(look_.condensedBold(10.0f).withExtraKerningFactor(0.10f));
    g.drawText("TONE", 586.0f, 223.0f, 477.0f, 12.0f, juce::Justification::centred, false);
    g.setColour(Palette::kCeruleanInk);
    g.fillRect(586.0f, 286.0f, 267.0f, 1.8f);
    g.setFont(look_.condensedBold(9.2f).withExtraKerningFactor(0.09f));
    g.drawText("PARAMETER NUMBER", 586.0f, 288.0f, 267.0f, 12.0f, juce::Justification::centred, false);

    // Vertical hairline separating TONE 1..32 from the 59-entry printed EDIT MAP
    g.setColour(Palette::kMembraneRule.withAlpha(0.48f));
    g.fillRect(1068.0f, 218.0f, 1.0f, 168.0f);

    // ---- 4) Far-Right Printed 59-Entry EDIT MAP (sm_017.jpg) ----
    static constexpr const char* kColTitles[10] = {
        "DCO-1", "DCO-2", "DCO MOD", "MIXER", "VCF",
        "VCA/CH", "LFO", "ENV-1", "ENV-2", "MIDI"
    };
    const float mapX = 1074.0f;
    const float colW = 62.0f;
    g.setColour(Palette::kMembraneRule.withAlpha(0.18f));
    for (int col = 1; col < 5; ++col) {
        g.fillRect(mapX + float(col) * colW - 3.0f, 220.0f, 0.8f, 164.0f);
    }
    g.fillRect(mapX, 307.0f, colW * 5.0f - 4.0f, 0.8f);
    g.setFont(look_.condensedBold(8.8f).withExtraKerningFactor(0.05f));
    for (int ci = 0; ci < 10; ++ci) {
        const int tier = ci / 5;
        const int col = ci % 5;
        const float cx = mapX + float(col) * colW;
        const float hy = (tier == 0) ? 220.0f : 312.0f;
        g.setColour(ci == 9 ? Palette::kCeruleanInk : Palette::kSilverInk);
        g.drawText(kColTitles[ci], juce::Rectangle<float>(cx, hy, colW - 2.0f, 10.5f),
                   juce::Justification::centredLeft, false);
        g.setColour(Palette::kMembraneRule.withAlpha(0.36f));
        g.fillRect(cx, hy + 10.5f, colW - 4.0f, 0.8f);
    }

    const auto mainMapFont = look_.monoMedium(8.0f);
    const auto midiMapFont = look_.monoMedium(7.7f);
    for (const auto& cell : editCells_) {
        g.setFont(cell.paramIndex == 255 ? midiMapFont : mainMapFont);
        g.setColour(cell.paramIndex == 255 ? Palette::kCeruleanInk.withAlpha(0.95f)
                                           : Palette::kEditMapInk.withAlpha(0.96f));
        g.drawText(cell.label, cell.rect, juce::Justification::centredLeft, false);
    }
}

void OpenJX8PEditor::paintTopBar(juce::Graphics& g) const {
    using namespace jx8p_ui;
    const juce::Rectangle<float> bar(0.0f, 0.0f, float(kLogicalW), float(kTopBarH));
    g.setColour(Palette::kTopBarBg);
    g.fillRect(bar);
    g.setColour(Palette::kTopBarBorder);
    g.fillRect(0.0f, float(kTopBarH) - 1.0f, float(kLogicalW), 1.0f);

    // Compact OpenAM-JX8P left badge with emerald power indicator dot
    g.setColour(Palette::kVfdEmerald);
    g.fillEllipse(10.0f, float(kTopBarH) * 0.5f - 3.0f, 6.0f, 6.0f);
    g.setColour(Palette::kTopBarInk);
    g.setFont(look_.displayBold(13.5f).withExtraKerningFactor(0.03f));
    g.drawText("OpenAM-JX8P", 21, 0, 96, kTopBarH, juce::Justification::centredLeft, false);

    // Engine Status Pill (Standalone 664 Presets vs v2.1 Dual-CPU)
    const auto sp = statusPillRect_.toFloat();
    g.setColour(lastSnap_.romLoaded ? juce::Colour(0xff14392b) : juce::Colour(0xff23211e));
    g.fillRoundedRectangle(sp, 3.0f);
    g.setColour(lastSnap_.romLoaded ? Palette::kVfdEmerald.withAlpha(0.75f) : Palette::kPewterHi.withAlpha(0.65f));
    g.drawRoundedRectangle(sp, 3.0f, 0.9f);
    g.setColour(lastSnap_.romLoaded ? Palette::kVfdCore : Palette::kSilverInk);
    g.setFont(look_.monoMedium(9.5f));
    g.drawText(lastSnap_.romLoaded ? "v2.1 DUAL-CPU" : "STANDALONE 664", sp, juce::Justification::centred, false);

    // Compact stereo L/R output meter
    const auto mr = topMeterRect_.toFloat();
    g.setColour(juce::Colour(0xff0b0c0d));
    g.fillRoundedRectangle(mr, 2.5f);
    g.setColour(Palette::kTopBarBorder);
    g.drawRoundedRectangle(mr, 2.5f, 0.9f);
    auto drawCh = [&](float y, float pk) {
        const float w = (mr.getWidth() - 8.0f) * std::clamp(pk, 0.0f, 1.0f);
        const juce::Colour col = (pk >= 0.98f) ? Palette::kVermilion
                               : (pk >= 0.78f) ? Palette::kYellowPad : Palette::kVfdEmerald;
        g.setColour(col);
        g.fillRoundedRectangle(mr.getX() + 4.0f, y, w, 5.0f, 1.0f);
    };
    drawCh(mr.getY() + 4.5f, lastSnap_.peakL);
    drawCh(mr.getY() + 12.5f, lastSnap_.peakR);
    // Subtle studio LED meter segment notches
    g.setColour(juce::Colour(0x880b0c0d));
    for (int seg = 1; seg < 10; ++seg) {
        const float sx = mr.getX() + 4.0f + (mr.getWidth() - 8.0f) * (float(seg) / 10.0f);
        g.fillRect(sx, mr.getY() + 3.0f, 1.0f, mr.getHeight() - 6.0f);
    }
}

void OpenJX8PEditor::paintDynamicMembrane(juce::Graphics& g) const {
    using namespace jx8p_ui;

    // 1) Left-Cheek Recessed MEMORY CARTRIDGE (M-16C) Slot
    const auto cs = cartSlotRect_;
    g.setColour(Palette::kSeamDark);
    g.fillRoundedRectangle(cs, 3.0f);
    g.setColour(cartSlotHovered_ ? Palette::kVfdEmerald.withAlpha(0.75f) : Palette::kTroughRim.withAlpha(0.55f));
    g.drawRoundedRectangle(cs, 3.0f, 1.0f);
    if (lastSnap_.cartridgeInserted) {
        const auto cart = cs.reduced(4.0f, 5.0f);
        juce::ColourGradient cg(juce::Colour(0xff2c2e33), cart.getX(), cart.getY(),
                                juce::Colour(0xff141619), cart.getX(), cart.getBottom(), false);
        g.setGradientFill(cg);
        g.fillRoundedRectangle(cart, 2.0f);
        g.setColour(Palette::kSilverInk.withAlpha(0.82f));
        g.setFont(look_.condensedBold(9.5f).withExtraKerningFactor(0.10f));
        g.drawText("M-16C", cart, juce::Justification::centred, false);
        g.setColour(Palette::kVermilion);
        g.fillRect(cart.getX() + 6.0f, cart.getY() + 3.0f, 14.0f, 2.0f);
    }
    if (!lastSnap_.cartridgeInserted) {
        g.setColour(Palette::kTopBarMuted.withAlpha(0.65f));
        g.setFont(look_.monoMedium(8.5f));
        g.drawText("EMPTY SLOT", cs, juce::Justification::centred, false);
    }

    // 2) All 56 Membrane Pads + ONLY the 6 authentic hardware red slit LEDs!
    const bool ledState[6] = {
        lastSnap_.leds.poly,
        lastSnap_.leds.unison,
        lastSnap_.leds.solo,
        lastSnap_.leds.atVibrato,
        lastSnap_.leds.atBrilliance,
        lastSnap_.leds.atVolume
    };

    for (size_t i = 0; i < pads_.size(); ++i) {
        const auto& p = pads_[i];
        bool activeRing = false;
        const int bid = static_cast<int>(p.button);
        if (bid >= 0 && bid < 32 && bid == int(lastSnap_.activeToneNum)) activeRing = true;
        if (p.button == jx8p::JX8PBoard::Button::Cartridge && lastSnap_.activeBank == 0) activeRing = true;
        if (p.button == jx8p::JX8PBoard::Button::Internal && lastSnap_.activeBank == 1) activeRing = true;
        if (p.button == jx8p::JX8PBoard::Button::Preset && (lastSnap_.activeBank == 2 || lastSnap_.activeBank == 3))
            activeRing = true;
        if (p.button == jx8p::JX8PBoard::Button::Edit && lastSnap_.editMode == 7) activeRing = true;

        JX8PLook::drawMembranePad(g, p.rect, p.fill, p.ink, p.line1, p.line2, p.cornerGlyph, look_,
                                  int(i) == pressedPadIdx_, activeRing, int(i) == hoveredPadIdx_);

        // ONLY the 6 authentic GL 5HD5 hardware red slit LEDs directly above the 6 golden-yellow pads!
        if (p.hasRedSlitLed && p.ledIndex >= 0 && p.ledIndex < 6) {
            const juce::Rectangle<float> slit(p.rect.getCentreX() - 6.0f, p.rect.getY() - 8.5f, 12.0f, 3.8f);
            JX8PLook::drawRedSlitLed(g, slit, ledState[p.ledIndex]);
        }
    }

    // 3) Hover / Active highlight on clickable 59-entry EDIT MAP cells
    for (size_t i = 0; i < editCells_.size(); ++i) {
        const auto& cell = editCells_[i];
        const bool isActive = (lastSnap_.editMode == 7 && cell.paramIndex == lastSnap_.editParamIndex);
        const bool isHover = (int(i) == hoveredEditCellIdx_);
        if (!isActive && !isHover) continue;
        g.setColour(isActive ? Palette::kVfdEmerald.withAlpha(0.28f) : juce::Colour(0x28ffffff));
        g.fillRoundedRectangle(cell.rect.expanded(1.0f, 0.5f), 1.5f);
        g.setColour(isActive ? Palette::kVfdCore : Palette::kSilverInk);
        g.setFont(look_.monoMedium(7.6f));
        g.drawText(cell.label, cell.rect, juce::Justification::centredLeft, false);
    }

    // 4) Optional unobtrusive status toast above VFD (only when non-empty)
    if (lastSnap_.statusToast.isNotEmpty()) {
        const juce::Rectangle<float> toast(584.0f, 78.0f, 392.0f, 24.0f);
        g.setColour(juce::Colour(0xdc141917));
        g.fillRoundedRectangle(toast, 3.0f);
        g.setColour(Palette::kVfdEmerald.withAlpha(0.65f));
        g.drawRoundedRectangle(toast, 3.0f, 0.9f);
        g.setColour(Palette::kVfdCore);
        g.setFont(look_.monoMedium(10.0f));
        g.drawFittedText(lastSnap_.statusToast, toast.reduced(8.0f, 2.0f).toNearestInt(),
                         juce::Justification::centredLeft, 1);
    }
}

void OpenJX8PEditor::paintStage(juce::Graphics& g) {
    g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
    const double physScale = g.getInternalContext().getPhysicalPixelScaleFactor();
    rebuildStaticBgIfNeeded(physScale);
    if (staticBg_.isValid()) {
        g.drawImage(staticBg_, juce::Rectangle<float>(0.0f, 0.0f, float(kLogicalW), float(kCollapsedH)));
    }
    paintFaceplateSilkscreen(g);
    paintTopBar(g);
    paintDynamicMembrane(g);
}

void OpenJX8PEditor::paint(juce::Graphics& g) {
    g.fillAll(jx8p_ui::Palette::kTopBarBg);

    const auto footer = getLocalBounds().removeFromBottom(kFooterH);
    g.setColour(jx8p_ui::Palette::kTopBarBorder);
    g.fillRect(footer.getX(), footer.getY(), footer.getWidth(), 1);

    g.setColour(jx8p_ui::Palette::kTopBarMuted);
    g.setFont(look_.monoMedium(11.0f));
    g.drawText("v" JucePlugin_VersionString,
               footer.reduced(8, 1).withTrimmedRight(18),
               juce::Justification::centredRight, false);
}

void OpenJX8PEditor::paintOverChildren(juce::Graphics& g) {
    if (!dragHover_) return;
    const auto b = getLocalBounds().toFloat().reduced(8.0f);
    g.setColour(juce::Colour(0xba0e1714));
    g.fillRoundedRectangle(b, 8.0f);
    g.setColour(jx8p_ui::Palette::kVfdEmerald);
    g.drawRoundedRectangle(b, 8.0f, 2.5f);
    g.setColour(jx8p_ui::Palette::kVfdCore);
    g.setFont(look_.displayBold(22.0f));
    g.drawText("DROP .SYX / .MID / .JX8PPATCH / v2.1 EPROMs TO LOAD",
               b, juce::Justification::centred, false);
}

void OpenJX8PEditor::stageMouseDown(const juce::MouseEvent& e) {
    if (jx8p_ui::isMenuTrigger(e)) return;
    const auto pt = e.position;

    if (cartSlotRect_.contains(pt)) {
        proc_.selectBankAndSlot("cartridge", 0);
        refreshFromProcessorNow();
        return;
    }

    for (size_t i = 0; i < pads_.size(); ++i) {
        if (!pads_[i].rect.contains(pt)) continue;
        pressedPadIdx_ = int(i);
        proc_.pressButton(pads_[i].button, true);
        stage_.repaint(pads_[i].rect.expanded(4.0f, 12.0f).toNearestInt());
        refreshFromProcessorNow();
        return;
    }

    for (size_t i = 0; i < editCells_.size(); ++i) {
        if (!editCells_[i].rect.contains(pt)) continue;
        if (editCells_[i].paramIndex < 48) {
            proc_.selectEditMapParam(editCells_[i].paramIndex);
            refreshFromProcessorNow();
            return;
        }
        if (editCells_[i].paramIndex == 250) {
            pg800_.setHoverReadout("74 Bend LFO Depth: " + juce::String((int(lastSnap_.bendLfoDepth) * 100) >> 7));
            return;
        }
        if (editCells_[i].paramIndex == 255) {
            toggleSettingsOverlay(true);
            return;
        }
    }
}

void OpenJX8PEditor::stageMouseUp(const juce::MouseEvent& e) {
    if (e.mods.isRightButtonDown() && !e.mods.isLeftButtonDown()) return;
    if (pressedPadIdx_ < 0 || size_t(pressedPadIdx_) >= pads_.size()) return;
    const int idx = pressedPadIdx_;
    pressedPadIdx_ = -1;
    proc_.pressButton(pads_[size_t(idx)].button, false);
    stage_.repaint(pads_[size_t(idx)].rect.expanded(4.0f, 12.0f).toNearestInt());
}

void OpenJX8PEditor::stageMouseMove(const juce::MouseEvent& e) {
    const auto pt = e.position;
    const bool nextCart = cartSlotRect_.contains(pt);
    int nextPad = -1;
    for (size_t i = 0; i < pads_.size(); ++i) {
        if (pads_[i].rect.contains(pt)) {
            nextPad = int(i);
            break;
        }
    }
    int nextCell = -1;
    for (size_t i = 0; i < editCells_.size(); ++i) {
        if (editCells_[i].rect.contains(pt)) {
            nextCell = int(i);
            break;
        }
    }
    juce::String tip;
    if (nextCart) {
        tip = lastSnap_.cartridgeInserted ? "M-16C Memory Cartridge Slot — Click to select Cartridge Bank (C01-C32)"
                                          : "Empty M-16C Cartridge Slot";
    } else if (nextPad >= 0) {
        tip = tooltipForMembranePad(pads_[size_t(nextPad)].button);
    } else if (nextCell >= 0) {
        const auto& cell = editCells_[size_t(nextCell)];
        if (cell.paramIndex < 48) {
            const int spIdx = jx8p::findToneSpecIndexByParam(cell.paramIndex);
            tip = (spIdx >= 0)
                      ? ("EDIT MAP " + juce::String(cell.label) + " (" + jx8p::toneParamSpecs()[size_t(spIdx)].fullName + ") — Click to edit")
                      : ("EDIT MAP " + juce::String(cell.label) + " — Click to select parameter");
        } else if (cell.paramIndex == 250) {
            tip = "EDIT MAP 74 BEND — Click to open PG-800 Bend LFO Depth control";
        } else {
            tip = "MIDI EDIT MAP " + juce::String(cell.label) + " — Click to open MIDI Settings";
        }
    } else if (vfd_.getBounds().toFloat().contains(pt)) {
        tip = "16-Character Vacuum Fluorescent Display: " + vfd_.currentText().trim();
    } else if (topMeterRect_.toFloat().contains(pt)) {
        tip = "Stereo Output Level Meter (L / R)";
    } else if (statusPillRect_.toFloat().contains(pt)) {
        tip = lastSnap_.romLoaded ? "Engine Status: v2.1 Dual-CPU Hardware ROMs Active"
                                  : "Engine Status: Zero-ROM Standalone Silicon Engine (664 Bundled Presets)";
    }
    if (stage_.getTooltip() != tip)
        stage_.setTooltip(tip);
    // Hover-transition repaint gating: zero repaints while mouse moves within the same region!
    if (nextCart == cartSlotHovered_ && nextPad == hoveredPadIdx_ && nextCell == hoveredEditCellIdx_) return;
    cartSlotHovered_ = nextCart;
    hoveredPadIdx_ = nextPad;
    hoveredEditCellIdx_ = nextCell;
    ++hoverRepaints_;
    stage_.repaint();
}

void OpenJX8PEditor::stageMouseExit(const juce::MouseEvent&) {
    stage_.setTooltip({});
    if (!cartSlotHovered_ && hoveredPadIdx_ < 0 && hoveredEditCellIdx_ < 0) return;
    cartSlotHovered_ = false;
    hoveredPadIdx_ = -1;
    hoveredEditCellIdx_ = -1;
    ++hoverRepaints_;
    stage_.repaint();
}

void OpenJX8PEditor::syncUiFromSnapshot(const JX8PUiSnapshot& snap) {
    vfd_.setState(snap.vfdChars, snap.vfdBlink, snap.vfdCursorCol, snap.vfdCursorBlink);

    if (volSlider_ != nullptr) {
        const float mv = std::clamp(proc_.midiCc().valueFor("master_volume") / 1.5f, 0.0f, 1.0f);
        volSlider_->setNormValueFromHost(mv);
    }
    if (atSlider_ != nullptr) atSlider_->setNormValueFromHost(snap.aftertouch);
    if (editSlider_ != nullptr) editSlider_->setNormValueFromHost(snap.editSlider);
    if (bendRangeSw_ != nullptr) bendRangeSw_->setNormValueFromHost(float(snap.bendRangeIdx) / 3.0f);
    if (portaSlider_ != nullptr) portaSlider_->setNormValueFromHost(snap.portaTime);
    if (portaOnSw_ != nullptr) portaOnSw_->setNormValueFromHost(snap.portaOn ? 1.0f : 0.0f);

    for (auto* c : cheekControls_) {
        if (auto* p = proc_.apvts.getParameter(c->paramId())) {
            const float effVal = proc_.midiCc().valueFor(c->paramId());
            const int cc = proc_.midiCc().assignment(c->paramId());
            const juce::String ccTag = (cc >= 0) ? (" [CC " + juce::String(cc) + "]") : juce::String{};
            const juce::String valTag = pg800_.isPeekMode() ? (": " + p->getText(p->convertTo0to1(effVal), 64)) : juce::String{};
            c->setTooltip(p->getName(64) + valTag + ccTag
                          + " — Double-click to reset; right-click or Alt-click for Lock / CC / Value");
        }
    }

    wheelBay_.setFromHost(snap.pitchBend, snap.modWheel, snap.modPush);
    keyboard_.setActiveNotes(snap.activeNotes);
    unisonStrip_.syncFromProcessor();
    pg800_.syncFromSnapshot(snap);
    if (pg800Expanded_) telemetry_.syncFromSnapshot(snap);

    const char bankPrefix = (snap.activeBank == 0) ? 'C' : (snap.activeBank == 1 ? 'I' : 'P');
    const juce::String banner = juce::String(snap.patchDirty ? "* " : "")
        + "[" + juce::String::charToString(bankPrefix) + juce::String::formatted("%02d", int(snap.activeToneNum) + 1) + "] "
        + (snap.activeProgramName.isEmpty() ? juce::String("INIT TONE") : snap.activeProgramName);
    if (patchBannerBtn_.getButtonText() != banner) patchBannerBtn_.setButtonText(banner);

    const auto& banks = proc_.patchManager().banks();
    for (size_t i = 0; i < banks.size(); ++i) {
        if (banks[i].id == snap.activeBankId && bankBox_.getSelectedId() != int(i) + 1) {
            bankBox_.setSelectedId(int(i) + 1, juce::dontSendNotification);
            break;
        }
    }

    const int abSlot = proc_.abActiveSlot();
    abABtn_.setColour(juce::TextButton::buttonColourId,
                      abSlot == 0 ? juce::Colour(0xff195341) : jx8p_ui::Palette::kTopBarSurface);
    abBBtn_.setColour(juce::TextButton::buttonColourId,
                      abSlot == 1 ? juce::Colour(0xff195341) : jx8p_ui::Palette::kTopBarSurface);
    abCopyBtn_.setButtonText(abSlot == 0 ? "A>B" : "B>A");
    undoBtn_.setEnabled(proc_.canUndo());
    redoBtn_.setEnabled(proc_.canRedo());

    const bool visualChanged =
        (lastSnap_.romLoaded != snap.romLoaded)
        || (lastSnap_.activeBank != snap.activeBank)
        || (lastSnap_.activeToneNum != snap.activeToneNum)
        || (lastSnap_.editMode != snap.editMode)
        || (lastSnap_.editParamIndex != snap.editParamIndex)
        || (lastSnap_.cartridgeInserted != snap.cartridgeInserted)
        || (lastSnap_.leds.poly != snap.leds.poly)
        || (lastSnap_.leds.unison != snap.leds.unison)
        || (lastSnap_.leds.solo != snap.leds.solo)
        || (lastSnap_.leds.atVibrato != snap.leds.atVibrato)
        || (lastSnap_.leds.atBrilliance != snap.leds.atBrilliance)
        || (lastSnap_.leds.atVolume != snap.leds.atVolume)
        || (lastSnap_.statusToast != snap.statusToast);
    const bool meterChanged = std::abs(lastPaintedPeakL_ - snap.peakL) > 0.008f
                           || std::abs(lastPaintedPeakR_ - snap.peakR) > 0.008f
                           || (snap.peakL == 0.0f && lastPaintedPeakL_ != 0.0f)
                           || (snap.peakR == 0.0f && lastPaintedPeakR_ != 0.0f);

    lastSnap_ = snap;
    if (visualChanged || meterChanged) {
        lastPaintedPeakL_ = snap.peakL;
        lastPaintedPeakR_ = snap.peakR;
    }
    if (visualChanged) stage_.repaint();
    if (!visualChanged && meterChanged) stage_.repaint(topMeterRect_);
}

void OpenJX8PEditor::refreshFromProcessorNow() {
    syncUiFromSnapshot(proc_.getUiSnapshot());
}

void OpenJX8PEditor::timerCallback() {
    ++blinkTick_;
    vfd_.setBlinkPhase(((blinkTick_ / 10u) & 1u) == 0u);
    syncUiFromSnapshot(proc_.getUiSnapshot());
}

bool OpenJX8PEditor::isInterestedInFileDrag(const juce::StringArray& files) {
    const auto plan = classifyDroppedFiles(files);
    return !plan.romFiles.empty() || !plan.patchFiles.empty();
}

void OpenJX8PEditor::fileDragEnter(const juce::StringArray& files, int, int) {
    if (!isInterestedInFileDrag(files)) return;
    dragHover_ = true;
    repaint();
}

void OpenJX8PEditor::fileDragExit(const juce::StringArray&) {
    if (!dragHover_) return;
    dragHover_ = false;
    repaint();
}

void OpenJX8PEditor::filesDropped(const juce::StringArray& files, int, int) {
    dragHover_ = false;
    repaint();
    const auto plan = classifyDroppedFiles(files);
    // Load ROM bundles first so subsequent .syx files target dual-CPU hardware when both are dropped.
    for (const auto& rf : plan.romFiles) proc_.loadRomFromFile(rf);
    for (const auto& pf : plan.patchFiles) proc_.importPatchFile(pf);
    populateBankSelector();
    refreshFromProcessorNow();
}

void OpenJX8PEditor::toggleBrowserOverlay(bool show) {
    if (!show) {
        ++auditionGen_;
        if (auditionActive_) {
            auditionActive_ = false;
            proc_.triggerAuditionChord(false);
        }
        releaseAllPerformanceInputs();
        if (patchBrowser_ != nullptr) patchBrowser_->setVisible(false);
        return;
    }
    if (settingsDialog_ != nullptr) settingsDialog_->setVisible(false);
    if (patchBrowser_ == nullptr) {
        suite::PatchBrowserComponent::Callbacks cb;
        cb.onLoadPatch = [this](const suite::PatchRecord& rec) {
            proc_.loadPatchRecord(rec);
            refreshFromProcessorNow();
        };
        cb.onAutoAudition = [this]() {
            const uint64_t gen = ++auditionGen_;
            if (auditionActive_)
                proc_.triggerAuditionChord(false);
            proc_.triggerAuditionChord(true);
            auditionActive_ = true;
            juce::Timer::callAfterDelay(280, [safe = juce::Component::SafePointer<OpenJX8PEditor>(this), gen]() {
                if (safe == nullptr || safe->auditionGen_ != gen)
                    return;
                safe->auditionActive_ = false;
                safe->proc_.triggerAuditionChord(false);
            });
        };
        cb.onSavePatch = [this](const juce::String& name, const juce::String& category) {
            proc_.saveCurrentPatchToUserBank(name, category, "user_default");
            populateBankSelector();
            if (patchBrowser_ != nullptr) patchBrowser_->reload();
        };
        cb.onSavePatchAs = cb.onSavePatch;
        cb.onRevertPatch = [this]() { proc_.revertToSavedPatch(); refreshFromProcessorNow(); };
        cb.onInitPatch = [this]() { proc_.initPatch(); refreshFromProcessorNow(); };
        cb.onMutatePatch = [this](float amt) { proc_.mutateCurrentPatch(amt); refreshFromProcessorNow(); };
        cb.onCopyPatch = [this]() { proc_.copyPatchToClipboard(); };
        cb.onPastePatch = [this]() { proc_.pastePatchFromClipboard(); refreshFromProcessorNow(); };
        cb.onImportFiles = [this]() { openSysexImportChooser(); };
        cb.onExportSyx = [this]() { openSysexExportChooser(); };
        cb.onExportZip = [this]() { openPatchZipExportChooser(); };
        cb.onCreateUserBank = [this](const juce::String& nm) {
            proc_.createUserPatchBank(nm);
            populateBankSelector();
        };
        cb.onRenameUserBank = [this](const juce::String& id, const juce::String& nm) {
            proc_.renameUserPatchBank(id, nm);
            populateBankSelector();
        };
        cb.onDuplicateUserBank = [this](const juce::String& id) {
            proc_.duplicateUserPatchBank(id);
            populateBankSelector();
        };
        cb.onDeleteUserBank = [this](const juce::String& id) {
            proc_.deleteUserPatchBank(id);
            populateBankSelector();
        };
        cb.onRescan = [this]() {
            proc_.rebuildPatchManagerBanks();
            populateBankSelector();
        };
        cb.onStopAudition = [this]() {
            ++auditionGen_;
            if (auditionActive_) {
                auditionActive_ = false;
                proc_.triggerAuditionChord(false);
            }
            releaseAllPerformanceInputs();
        };
        cb.onClose = [this]() {
            toggleBrowserOverlay(false);
        };

        patchBrowser_ = std::make_unique<suite::PatchBrowserComponent>(proc_.patchManager(), std::move(cb));
        patchBrowser_->setLookAndFeel(&look_);
        patchBrowser_->setTheme(suite::ToolbarTheme::forTheme(suite::UiTheme::DarkGraphite, jx8p_ui::Palette::kVfdEmerald));
        addChildComponent(patchBrowser_.get());
    }
    patchBrowser_->reload();
    patchBrowser_->setCurrentPatchUri(lastSnap_.activePatchUri, lastSnap_.patchDirty);
    patchBrowser_->setVisible(true);
    patchBrowser_->toFront(true);
    layoutStageChildren();
}

void OpenJX8PEditor::toggleSettingsOverlay(bool show) {
    if (!show) {
        if (settingsDialog_ != nullptr) settingsDialog_->setLookAndFeel(nullptr);
        settingsDialog_.reset();
        return;
    }
    if (patchBrowser_ != nullptr) patchBrowser_->setVisible(false);

    auto hwInfo = proc_.buildHardwareRomInfo();
    hwInfo.onBrowseRom = [this]() { openRomChooser(); };
    hwInfo.onBackupNvram = [this]() { openNvramBackupChooser(); };
    hwInfo.onRestoreNvram = [this]() { openNvramRestoreChooser(); };

    suite::ExtendedSettingsDialog::Callbacks cb;
    cb.onSettingsChanged = [this](const suite::ExtendedSettings& next) {
        proc_.applyExtendedSettings(next);
        wheelBay_.setClassicBenderMode(next.useClassicBender);
        wheelBay_.setScrollWheelEnabled(next.scrollWheelEnabled);
        pg800_.setScrollWheelEnabled(next.scrollWheelEnabled);
        unisonStrip_.setScrollWheelEnabled(next.scrollWheelEnabled);
        for (auto* c : cheekControls_) c->setScrollWheelEnabled(next.scrollWheelEnabled);
        if (next.tooltipsEnabled && tooltipWindow_ == nullptr)
            tooltipWindow_ = std::make_unique<juce::TooltipWindow>(this, 500);
        if (!next.tooltipsEnabled)
            tooltipWindow_.reset();
        refreshFromProcessorNow();
    };
    cb.onSaveDefaults = [this]() { proc_.getExtendedSettings().saveDefaults("OpenAM-JX8P"); };
    cb.onSaveCcProfile = [this](const juce::File& f) { proc_.midiCc().saveProfile(f); };
    cb.onLoadCcProfile = [this](const juce::File& f) {
        if (proc_.midiCc().loadProfile(f) && settingsDialog_ != nullptr)
            settingsDialog_->refreshCcSummary();
    };
    cb.onClose = [this]() {
        if (settingsDialog_ != nullptr) settingsDialog_->setLookAndFeel(nullptr);
        settingsDialog_.reset();
    };

    settingsDialog_ = std::make_unique<suite::ExtendedSettingsDialog>(
        proc_.getExtendedSettings(), &proc_.midiCc(), hwInfo, std::move(cb), "OpenAM-JX8P");
    settingsDialog_->setLookAndFeel(&look_);
    settingsDialog_->setTheme(suite::ToolbarTheme::forTheme(suite::UiTheme::DarkGraphite, jx8p_ui::Palette::kVfdEmerald));
    addAndMakeVisible(settingsDialog_.get());
    settingsDialog_->toFront(true);
    layoutStageChildren();
}

// ---- SafePointer-Protected Async FileChoosers (Bug #5: zero raw-[this] UAFs!) ----
void OpenJX8PEditor::openRomChooser() {
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Select JX-8P v2.1 ROMs (jx8p21a.rom / jx8-21b.rom / .zip)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.rom;*.bin;*.zip");
    juce::Component::SafePointer<OpenJX8PEditor> safe(this);
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe](const juce::FileChooser& fc) {
            if (safe == nullptr) return;
            const auto f = fc.getResult();
            if (!f.exists()) return;
            safe->proc_.loadRomFromFile(f);
            safe->populateBankSelector();
            safe->refreshFromProcessorNow();
        });
}

void OpenJX8PEditor::openSysexImportChooser() {
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Import JX-8P SysEx / Patch (.syx, .mid, .jx8ppatch)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.syx;*.mid;*.jx8ppatch;*.zip");
    juce::Component::SafePointer<OpenJX8PEditor> safe(this);
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe](const juce::FileChooser& fc) {
            if (safe == nullptr) return;
            const auto f = fc.getResult();
            if (!f.existsAsFile()) return;
            safe->proc_.importPatchFile(f);
            safe->populateBankSelector();
            safe->refreshFromProcessorNow();
        });
}

void OpenJX8PEditor::openSysexExportChooser() {
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Export JX-8P APR SysEx Tone (.syx)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("jx8p_tone.syx"), "*.syx");
    juce::Component::SafePointer<OpenJX8PEditor> safe(this);
    fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [safe](const juce::FileChooser& fc) {
            if (safe == nullptr) return;
            const auto f = fc.getResult();
            if (f == juce::File()) return;
            safe->proc_.exportCurrentToneSysex(f);
            safe->refreshFromProcessorNow();
        });
}

void OpenJX8PEditor::openNvramBackupChooser() {
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Backup JX-8P Internal + M-16C NVRAM (.bin)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("jx8p_nvram.bin"), "*.bin");
    juce::Component::SafePointer<OpenJX8PEditor> safe(this);
    fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [safe](const juce::FileChooser& fc) {
            if (safe == nullptr) return;
            const auto f = fc.getResult();
            if (f != juce::File()) safe->proc_.exportNvramBackup(f);
        });
}

void OpenJX8PEditor::openNvramRestoreChooser() {
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Restore JX-8P NVRAM Backup (.bin)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.bin");
    juce::Component::SafePointer<OpenJX8PEditor> safe(this);
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe](const juce::FileChooser& fc) {
            if (safe == nullptr) return;
            const auto f = fc.getResult();
            if (!f.existsAsFile()) return;
            safe->proc_.importNvramBackup(f);
            safe->populateBankSelector();
            safe->refreshFromProcessorNow();
        });
}

void OpenJX8PEditor::openPatchZipExportChooser() {
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Export User Patches as Portable Zip",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("OpenAM-JX8P-Patches.zip"), "*.zip");
    juce::Component::SafePointer<OpenJX8PEditor> safe(this);
    fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [safe](const juce::FileChooser& fc) {
            if (safe == nullptr) return;
            const auto f = fc.getResult();
            if (f != juce::File()) safe->proc_.exportPatchPackZip(f);
        });
}
