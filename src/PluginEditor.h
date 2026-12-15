/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "ui/JX8PLook.h"
#include "ui/VfdDisplay.h"
#include "ui/BenderPaddle.h"
#include "ui/Pg800Panel.h"
#include "ui/KeyboardView.h"
#include <array>
#include <functional>
#include <memory>

/**
 * Custom tactile Roland JX-8P Membrane Touch-Pad (1..32).
 * Renders the iconic dark-graphite membrane switch with silkscreened numeral,
 * dynamic Preset/Internal/Cartridge tone name (or Edit parameter code),
 * subtle color-coded accent bar, and glowing vermilion active indicator.
 */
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

class OpenJX8PEditor : public juce::AudioProcessorEditor,
                       public juce::FileDragAndDropTarget,
                       private juce::Timer {
public:
    static constexpr int kWidth       = 1240;
    static constexpr int kHeight      = 588;
    static constexpr int kHeightPg800 = 860;

    explicit OpenJX8PEditor(OpenJX8PProcessor& proc);
    ~OpenJX8PEditor() override;

    void syncFromProcessor();
    void setShowPg800(bool show);

    void paint(juce::Graphics& g) override;
    void resized() override;

    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int, int) override { dragHover_ = true; repaint(); }
    void fileDragExit(const juce::StringArray&) override { dragHover_ = false; repaint(); }
    void filesDropped(const juce::StringArray& files, int x, int y) override;
    bool keyPressed(const juce::KeyPress& key) override;
    bool keyStateChanged(bool isKeyDown) override;

private:
    void timerCallback() override;
    void wireButtons();
    void openRomChooser();
    void drawChassisAndSections(juce::Graphics& g);
    void drawTelemetryConsole(juce::Graphics& g, juce::Rectangle<float> area);

    OpenJX8PProcessor& proc_;
    JX8PLook look_;
    JX8PUiSnapshot snap_;
    bool showPg800_ = false;
    bool dragHover_ = false;

    VfdDisplay      vfd_;
    BenderPaddle    bender_;
    BendRangeSwitch bendRange_;
    Pg800Panel      pg800_;
    KeyboardView    keyboard_;

    // Top bar utilities
    juce::TextButton btnLoadRom_    { "LOAD ROM" };
    juce::TextButton btnPg800_      { "PG-800" };
    juce::TextButton btnAudition_   { "AUDITION" };
    juce::TextButton btnPanic_      { "PANIC" };
    juce::TextButton btnVersion_    { "v2.1" };
    juce::TextButton btnCart_       { "M-16C" };
    juce::TextButton btnProtect_    { "PROT" };

    // 32 Sculpted Roland Membrane Tone Pads (1..32)
    std::array<std::unique_ptr<TonePadButton>, 32> tonePads_;

    // Key Assign, Bank, Aftertouch, Chain, Mode buttons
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

    // Left performance switches & vertical faders
    juce::TextButton btnPortaOn_    { "PORTA" };
    juce::TextButton btnHold_       { "HOLD" };

    juce::Slider sldVolume_     { juce::Slider::LinearVertical, juce::Slider::NoTextBox };
    juce::Slider sldPortaTime_  { juce::Slider::LinearVertical, juce::Slider::NoTextBox };
    juce::Slider sldAftertouch_ { juce::Slider::LinearVertical, juce::Slider::NoTextBox };
    juce::Slider sldEdit_       { juce::Slider::LinearVertical, juce::Slider::NoTextBox };

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> volAttach_;
    std::unique_ptr<juce::FileChooser> fileChooser_;

    // Cached layout rectangles for painted frames/telemetry
    juce::Rectangle<int> telemRect_;
    juce::Rectangle<int> matrixFrameRect_;

    bool qwertyHeld_[128]{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenJX8PEditor)
};
