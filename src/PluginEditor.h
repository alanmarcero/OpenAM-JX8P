/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "suite/ExtendedSettingsDialog.h"
#include "suite/PatchBrowserComponent.h"
#include "suite/SuiteToolbar.h"
#include "ui/JX8PLook.h"
#include "ui/VfdDisplay.h"
#include "ui/BenderPaddle.h"
#include "ui/Pg800Panel.h"
#include "ui/KeyboardView.h"
#include <array>
#include <functional>
#include <memory>

class TonePadButton : public juce::Component {
public:
    TonePadButton(int number1to32, bool bottomRow);

    std::function<void(bool down)> onPressChanged;

    void setDisplayData(const juce::String& subLabel, bool active, bool editMode);

    void paint(juce::Graphics& g) override;
    void mouseEnter(const juce::MouseEvent&) override { hovered_ = true; repaint(); }
    void mouseExit(const juce::MouseEvent&) override  { hovered_ = false; repaint(); }
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    int  number_ = 1;
    bool bottomRow_ = false;
    bool active_ = false;
    bool editMode_ = false;
    bool hovered_ = false;
    bool down_ = false;
    juce::String subLabel_;
};

class Jx8pFaceplate : public juce::Component {
public:
    static constexpr int kLogicalW       = 1240;
    static constexpr int kLogicalH       = 588;
    static constexpr int kLogicalHPg800  = 860;

    explicit Jx8pFaceplate(OpenJX8PProcessor& proc);
    ~Jx8pFaceplate() override;

    void syncFromProcessor();
    void setInjectedSnapshot(const JX8PUiSnapshot& snap);
    void setShowPg800(bool show);
    bool isPg800Visible() const noexcept { return showPg800_; }
    void setScrollWheelEnabled(bool enabled);
    void setKeyHighlight(int note, bool down) { keyboard_.setExternalNoteHighlight(note, down); }
    void tickBlink() { vfd_.tickBlinkPhase(); }

    std::function<void()> onHeightModeChanged;
    std::function<void(const juce::String&, const juce::String&, int, bool, bool, const juce::String&)> onHoverInfo;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    struct FaderListener final : public juce::MouseListener {
        Jx8pFaceplate& owner;
        explicit FaderListener(Jx8pFaceplate& o) : owner(o) {}
        void mouseEnter(const juce::MouseEvent& e) override { owner.notifyFaderHover(e.eventComponent, true); }
        void mouseExit(const juce::MouseEvent& e) override  { owner.notifyFaderHover(e.eventComponent, false); }
        void mouseDown(const juce::MouseEvent& e) override {
            if (e.mods.isPopupMenu() || e.mods.isAltDown()) owner.openFaderMenu(e.eventComponent);
        }
    } faderListener_{ *this };

    void notifyFaderHover(juce::Component* comp, bool entered);
    void openFaderMenu(juce::Component* comp);
    void wireButtons();
    void openRomChooser();
    void applySnapshot(const JX8PUiSnapshot& s);
    void drawChassisAndSections(juce::Graphics& g);
    void drawTelemetryConsole(juce::Graphics& g, juce::Rectangle<float> area);

    OpenJX8PProcessor& proc_;
    JX8PLook look_;
    JX8PUiSnapshot snap_;
    bool showPg800_ = false;
    bool injected_ = false;

    VfdDisplay      vfd_;
    BenderPaddle    bender_;
    BendRangeSwitch bendRange_;
    Pg800Panel      pg800_;
    KeyboardView    keyboard_;

    juce::TextButton btnLoadRom_    { "LOAD ROM" };
    juce::TextButton btnPg800_      { "PG-800" };
    juce::TextButton btnAudition_   { "AUDITION" };
    juce::TextButton btnPanic_      { "PANIC" };
    juce::TextButton btnVersion_    { "v2.1" };
    juce::TextButton btnCart_       { "M-16C" };
    juce::TextButton btnProtect_    { "PROT" };

    std::array<std::unique_ptr<TonePadButton>, 32> tonePads_;

    juce::TextButton btnPoly_       { "POLY" };
    juce::TextButton btnUnison_     { "UNISON" };
    juce::TextButton btnSolo_       { "SOLO" };
    juce::TextButton btnBankCart_   { "CART" };
    juce::TextButton btnBankInt_    { "INT" };
    juce::TextButton btnBankPreset_ { "PRESET" };

    juce::TextButton btnAtVib_      { "VIBRATO" };
    juce::TextButton btnAtBrill_    { "BRILL" };
    juce::TextButton btnAtVol_      { "VOLUME" };
    juce::TextButton btnChainEnter_ { "CHAIN" };
    juce::TextButton btnChainDown_  { "<" };
    juce::TextButton btnChainUp_    { ">" };

    juce::TextButton btnWrite_      { "WRITE" };
    juce::TextButton btnLoad_       { "LOAD" };
    juce::TextButton btnSave_       { "SAVE" };
    juce::TextButton btnTune_       { "M.TUNE" };
    juce::TextButton btnMidi_       { "MIDI" };
    juce::TextButton btnName_       { "NAME" };
    juce::TextButton btnEdit_       { "EDIT" };

    juce::TextButton btnPortaOn_    { "PORTA" };
    juce::TextButton btnHold_       { "HOLD" };

    juce::Slider sldVolume_     { juce::Slider::LinearVertical, juce::Slider::NoTextBox };
    juce::Slider sldPortaTime_  { juce::Slider::LinearVertical, juce::Slider::NoTextBox };
    juce::Slider sldAftertouch_ { juce::Slider::LinearVertical, juce::Slider::NoTextBox };
    juce::Slider sldEdit_       { juce::Slider::LinearVertical, juce::Slider::NoTextBox };

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> volAttach_;
    std::unique_ptr<juce::FileChooser> fileChooser_;

    juce::Rectangle<int> telemRect_;
    juce::Rectangle<int> matrixFrameRect_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Jx8pFaceplate)
};

class OpenJX8PEditor : public juce::AudioProcessorEditor,
                       public juce::FileDragAndDropTarget,
                       private juce::Timer {
public:
    static constexpr int kToolbarH    = 28;
    static constexpr int kHoverH      = 20;
    static constexpr int kWidth       = Jx8pFaceplate::kLogicalW;
    static constexpr int kHeight      = Jx8pFaceplate::kLogicalH + kToolbarH + kHoverH;
    static constexpr int kHeightPg800 = Jx8pFaceplate::kLogicalHPg800 + kToolbarH + kHoverH;

    explicit OpenJX8PEditor(OpenJX8PProcessor& proc);
    ~OpenJX8PEditor() override;

    void syncFromProcessor();
    void setShowPg800(bool show);
    Jx8pFaceplate& faceplate() { return faceplate_; }
    void setBrowserOverlayVisible(bool show);
    void setSettingsOverlayVisible(bool show);

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;

    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int, int) override { dragHover_ = true; repaint(); }
    void fileDragExit(const juce::StringArray&) override { dragHover_ = false; repaint(); }
    void filesDropped(const juce::StringArray& files, int x, int y) override;
    bool keyPressed(const juce::KeyPress& key) override;
    bool keyStateChanged(bool isKeyDown) override;

private:
    void timerCallback() override;
    void updateAspectForMode(float targetScale);
    void applyUiPreferences(const suite::ExtendedSettings& s);
    void togglePatchBrowserOverlay();
    void toggleExtendedSettingsOverlay();

    OpenJX8PProcessor& proc_;
    Jx8pFaceplate faceplate_;
    std::unique_ptr<suite::SuiteToolbar> suiteToolbar_;
    suite::HoverInfoBar hoverBar_;
    std::unique_ptr<suite::PatchBrowserComponent> patchBrowser_;
    std::unique_ptr<suite::ExtendedSettingsDialog> settingsDialog_;
    std::unique_ptr<juce::FileChooser> fileChooser_;
    juce::TooltipWindow tooltipWindow_{ this, 550 };
    suite::UiTheme uiTheme_ = suite::UiTheme::Original;
    bool qwertyEnabled_ = false;
    bool showHoverBar_ = true;
    bool dragHover_ = false;
    bool qwertyHeld_[128]{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenJX8PEditor)
};
