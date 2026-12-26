/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include "ui/JX8PLook.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace jx8p_ui {

// Lower-left performance bay beside C2 supporting BOTH:
//  - Default: JX-8P-inspired twin vertical PITCH (spring-return vermilion bar)
//    & MOD (latching continuous CC 1 emerald/cerulean bar) wheels.
//  - Extended Settings toggle: Classic 1985 circular pewter PITCH BENDER / LFO torus.
class PerformanceWheelBay : public juce::Component,
                            public juce::SettableTooltipClient {
public:
    explicit PerformanceWheelBay(const JX8PLook& look);
    ~PerformanceWheelBay() override;

    std::function<void(float bipolar)> onPitchChanged;
    std::function<void(float norm01)>  onModWheelChanged;
    std::function<void(bool pushed)>   onModTriggerChanged;

    void setClassicBenderMode(bool classic);
    bool isClassicBenderMode() const noexcept { return classicBender_; }
    void setScrollWheelEnabled(bool enabled) noexcept { scrollEnabled_ = enabled; }

    void setFromHost(float pitchBipolar, float modNorm01, bool modPushed);
    void releasePitchSpring();

    float pitchValue() const noexcept { return pitchVal_; }
    float modValue() const noexcept { return modVal_; }
    bool  modTriggerValue() const noexcept { return modPushed_; }

    juce::Rectangle<float> pitchWheelRect() const noexcept;
    juce::Rectangle<float> modWheelRect() const noexcept;
    juce::Rectangle<float> classicTorusRect() const noexcept;

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void focusLost(FocusChangeType cause) override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    enum class DragTarget : uint8_t { None = 0, PitchWheel, ModWheel, ClassicBender };

    void paintWheel(juce::Graphics& g, juce::Rectangle<float> r, float pos01,
                    bool isPitch, bool hovered, bool dragging) const;
    void paintClassicBender(juce::Graphics& g, juce::Rectangle<float> r) const;
    void setPitchInternal(float bipolar);
    void setModInternal(float norm01);
    void setModTriggerInternal(bool pushed);

    const JX8PLook& look_;
    bool classicBender_ = false;
    bool scrollEnabled_ = true;

    float pitchVal_ = 0.0f;
    float modVal_ = 0.0f;
    bool  modPushed_ = false;
    float classicModY_ = 0.0f;

    DragTarget dragTarget_ = DragTarget::None;
    float dragLastX_ = 0.0f;
    float dragLastY_ = 0.0f;
    float dragAccumVal_ = 0.0f;
    int hoverZone_ = 0; // 0=none, 1=pitch, 2=mod, 3=classic

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PerformanceWheelBay)
};

} // namespace jx8p_ui
