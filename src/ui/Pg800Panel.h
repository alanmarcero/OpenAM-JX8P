// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "JX8PParams.h"
#include "PluginProcessor.h"
#include "ui/JX8PControl.h"
#include "ui/JX8PLook.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <vector>

namespace jx8p_ui {

// Permanently mounted May 1985 PG-800 Hardware Synthesizer Programmer above the 61-key keybed.
// Exposes all 44 Tone parameters across 11 white-bordered pewter modules plus all 6 Level-2 & System
// parameters (74 Bend LFO, Key Assign 6-mode, Aftertouch 4-mode, Unison Detune, Master A4 Tune,
// Low-Latency Serial), interactive 10-character Tone Name strip, non-destructive PEEK mode,
// MANUAL / WRITE / INIT / RAND hardware buttons, and live emerald parameter readout.
class Pg800Panel : public juce::Component,
                   public juce::SettableTooltipClient {
public:
    static constexpr int kDeckHeight = 452;
    static constexpr int kToneNameLen = 10;

    Pg800Panel(OpenJX8PProcessor& proc, const JX8PLook& look);
    ~Pg800Panel() override;

    std::function<void(const juce::String& paramId, juce::Component& anchor, const juce::MouseEvent& e)> onParamContextMenu;
    std::function<void(const juce::String& paramId, const juce::String& label, const juce::String& valueText, bool entered)> onParamHover;
    std::function<void()> onPatchMutated;

    void syncFromSnapshot(const JX8PUiSnapshot& snap);
    void setScrollWheelEnabled(bool enabled);
    void setPeekMode(bool enabled);
    bool isPeekMode() const noexcept { return peekMode_; }
    void cancelAllGestures();
    void setHoverReadout(const juce::String& text);
    const juce::String& hoverReadoutText() const noexcept { return hoverReadout_; }

    // Geometry & automated verification accessors
    const std::vector<JX8PControl*>& allParamControls() const noexcept { return allControls_; }
    juce::Rectangle<int> manualButtonBounds() const noexcept { return manualBtn_.getBounds(); }
    juce::Rectangle<int> writeButtonBounds() const noexcept { return writeBtn_.getBounds(); }
    juce::Rectangle<int> peekButtonBounds() const noexcept { return peekBtn_.getBounds(); }
    juce::Rectangle<int> initButtonBounds() const noexcept { return initBtn_.getBounds(); }
    juce::Rectangle<int> randButtonBounds() const noexcept { return randBtn_.getBounds(); }
    juce::Rectangle<float> toneNameCellBounds(int idx0to9) const noexcept;
    void stepToneNameCell(int idx0to9, int delta);

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;

private:
    struct ModuleBox {
        const char* title;
        juce::Rectangle<float> rect;
    };

    class SafeHardwareButton final : public juce::TextButton {
    public:
        explicit SafeHardwareButton(const juce::String& text) : juce::TextButton(text) {}
        void mouseDown(const juce::MouseEvent& e) override {
            menuGesture_ = isMenuTrigger(e);
            if (menuGesture_) return;
            juce::TextButton::mouseDown(e);
        }
        void mouseDrag(const juce::MouseEvent& e) override {
            if (menuGesture_ || isMenuTrigger(e)) return;
            juce::TextButton::mouseDrag(e);
        }
        void mouseUp(const juce::MouseEvent& e) override {
            if (menuGesture_ || isMenuTrigger(e)) {
                menuGesture_ = false;
                setState(juce::Button::buttonNormal);
                return;
            }
            juce::TextButton::mouseUp(e);
        }
        bool menuGesture_ = false;
    };

    void wireControl(JX8PControl* ctrl, int specIdx);
    void wireAuxControl(JX8PControl* ctrl);
    juce::String formatAuxReadout(const juce::String& id) const;
    int hitTestToneNameCell(juce::Point<float> pt) const noexcept;
    void paintModuleBox(juce::Graphics& g, const ModuleBox& box) const;
    void paintConsoleBay(juce::Graphics& g) const;

    OpenJX8PProcessor& proc_;
    const JX8PLook& look_;

    juce::OwnedArray<JX8PControl> ownedControls_;
    std::array<JX8PControl*, jx8p::kToneParamCount> toneControls_{};
    JX8PControl* bendLfoCtrl_ = nullptr;
    JX8PControl* keyAssignCtrl_ = nullptr;
    JX8PControl* atModeCtrl_ = nullptr;
    JX8PControl* uniDetuneCtrl_ = nullptr;
    JX8PControl* masterTuneCtrl_ = nullptr;
    JX8PControl* turboMidiCtrl_ = nullptr;
    std::vector<JX8PControl*> allControls_;

    SafeHardwareButton manualBtn_{ "MANUAL" };
    SafeHardwareButton writeBtn_{ "WRITE" };
    SafeHardwareButton peekBtn_{ "PEEK" };
    SafeHardwareButton initBtn_{ "INIT" };
    SafeHardwareButton randBtn_{ "RAND" };

    std::array<ModuleBox, 12> moduleBoxes_{};
    juce::Rectangle<float> dcoLinkBracket_;
    juce::Rectangle<float> consoleBrandRect_;
    juce::Rectangle<float> consoleDisplayRect_;
    juce::Rectangle<float> readoutTextRect_;
    std::array<juce::Rectangle<float>, kToneNameLen> toneNameCells_{};

    JX8PUiSnapshot lastSnap_{};
    bool peekMode_ = false;
    bool wasLearningReadout_ = false;
    bool scrollEnabled_ = true;
    int hoveredNameCell_ = -1;
    juce::String hoverReadout_{ "PG-800 READY | Hover or drag any control" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Pg800Panel)
};

} // namespace jx8p_ui
