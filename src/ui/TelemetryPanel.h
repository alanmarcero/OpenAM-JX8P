// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "PluginProcessor.h"
#include "ui/JX8PLook.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace jx8p_ui {

// Collapsible bottom Live Silicon Telemetry & Analog Monitor Deck beneath the 61-key keybed.
// Renders the stereo emerald phosphor oscilloscope, live IR3R05 4-pole VCF / IC50 HPF & dual
// ENV-1 / ENV-2 ADSR contour plots, 24-voice VCF/VCA activity matrix, and hardware utility toggles.
class TelemetryPanel : public juce::Component {
public:
    static constexpr int kDeckHeight = 272;

    TelemetryPanel(OpenJX8PProcessor& proc, const JX8PLook& look);
    ~TelemetryPanel() override = default;

    void syncFromSnapshot(const JX8PUiSnapshot& snap);

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    class SafeUtilityButton final : public juce::TextButton {
    public:
        explicit SafeUtilityButton(const juce::String& text) : juce::TextButton(text) {}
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

    void paintScopeCard(juce::Graphics& g, juce::Rectangle<float> card) const;
    void paintFilterAndEnvCard(juce::Graphics& g, juce::Rectangle<float> card) const;
    void paintVoiceMatrixCard(juce::Graphics& g, juce::Rectangle<float> card) const;
    void paintRoutingAndIoCard(juce::Graphics& g, juce::Rectangle<float> card) const;

    OpenJX8PProcessor& proc_;
    const JX8PLook& look_;

    SafeUtilityButton auditionBtn_{ "AUDITION CHORD" };
    SafeUtilityButton cartToggleBtn_{ "M-16C INSERTED" };
    SafeUtilityButton protectBtn_{ "MEM PROTECT: OFF" };

    juce::Rectangle<float> scopeCard_;
    juce::Rectangle<float> contourCard_;
    juce::Rectangle<float> voiceCard_;
    juce::Rectangle<float> routingCard_;

    JX8PUiSnapshot lastSnap_{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TelemetryPanel)
};

} // namespace jx8p_ui
