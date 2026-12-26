/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include "JX8PParams.h"
#include "PluginProcessor.h"
#include "ui/JX8PControl.h"
#include "ui/JX8PLook.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace jx8p_ui {

// Collapsible authentic May 1985 PG-800 Programmer Deck (all 46 hardware controls
// across 9 white-bordered pewter modules) + right-side Live Silicon Telemetry Bay.
class Pg800Panel : public juce::Component {
public:
    Pg800Panel(OpenJX8PProcessor& proc, const JX8PLook& look);
    ~Pg800Panel() override;

    std::function<void(const juce::String& paramId, juce::Component& anchor, const juce::MouseEvent& e)> onParamContextMenu;
    std::function<void(const juce::String& paramId, const juce::String& label, const juce::String& valueText, bool entered)> onParamHover;

    void syncFromSnapshot(const JX8PUiSnapshot& snap);
    void setScrollWheelEnabled(bool enabled);
    void cancelAllGestures();
    void setHoverReadout(const juce::String& text);
    const juce::String& hoverReadoutText() const noexcept { return hoverReadout_; }

    // Exposes all parametric controls for geometry non-overlap & every-slot MouseEvent verification.
    const std::vector<JX8PControl*>& allParamControls() const noexcept { return allControls_; }
    juce::Rectangle<int> manualButtonBounds() const noexcept { return manualBtn_.getBounds(); }
    juce::Rectangle<int> writeButtonBounds() const noexcept { return writeBtn_.getBounds(); }

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    struct ModuleBox {
        const char* title;
        juce::Rectangle<float> rect;
    };

    void wireControl(JX8PControl* ctrl, int specIdx);
    void wireLevel2Control(JX8PControl* ctrl);
    void paintTelemetryBay(juce::Graphics& g, juce::Rectangle<float> area) const;
    void paintModuleBox(juce::Graphics& g, const ModuleBox& box) const;

    OpenJX8PProcessor& proc_;
    const JX8PLook& look_;

    juce::OwnedArray<JX8PControl> ownedControls_;
    std::array<JX8PControl*, jx8p::kToneParamCount> toneControls_{};
    JX8PControl* bendLfoCtrl_ = nullptr;
    JX8PControl* uniDetuneCtrl_ = nullptr;
    JX8PControl* masterTuneCtrl_ = nullptr;
    std::vector<JX8PControl*> allControls_;

    // Authentic PG-800 FUNCTION pushbuttons (ignoring right-click/Alt-click)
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

    SafeHardwareButton manualBtn_{ "MANUAL" };
    SafeHardwareButton writeBtn_{ "WRITE" };
    SafeHardwareButton auditionBtn_{ "AUDITION" };
    SafeHardwareButton cartToggleBtn_{ "M-16C IN" };
    SafeHardwareButton protectBtn_{ "PROTECT" };

    std::array<ModuleBox, 9> moduleBoxes_{};
    juce::Rectangle<float> dcoSubDivider_;
    juce::Rectangle<float> dcoSharedBracket_;
    juce::Rectangle<float> pgBrandRect_;
    juce::Rectangle<float> telemetryRect_;

    JX8PUiSnapshot lastSnap_{};
    juce::String hoverReadout_{ "Hover any PG-800 control | Right-click / Alt-click: Lock, CC, Value" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Pg800Panel)
};

} // namespace jx8p_ui
