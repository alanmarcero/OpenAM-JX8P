/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include "ui/JX8PLook.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace jx8p_ui {

// Unified hardware control widget for both the JX-8P left-cheek sliders/switches
// and all 44 parametric PG-800 sliders, detented switches, and fluted rotary knobs.
// Guarantees 1:1 beginChangeGesture/endChangeGesture pairing, incremental Shift-fine
// drag without jump, boundary-safe scroll wheel, and non-mutating Right/Alt-click menus.
class JX8PControl : public juce::Component,
                    public juce::SettableTooltipClient {
public:
    enum class Style : uint8_t {
        Slider = 0,
        CompactSlider = 1,
        RotaryKnob = 2,
        DetentedSwitch = 3
    };

    JX8PControl(const JX8PLook& look,
                juce::String paramId,
                juce::String label,
                Style style,
                float defaultNorm01 = 0.5f,
                int numSteps = 0,
                std::array<const char*, 6> stepLabels = {})
        : look_(look),
          paramId_(std::move(paramId)),
          label_(std::move(label)),
          style_(style),
          defaultNorm_(std::clamp(defaultNorm01, 0.0f, 1.0f)),
          normVal_(defaultNorm_),
          numSteps_(numSteps),
          stepLabels_(stepLabels) {
        setRepaintsOnMouseActivity(false);
        setTitle(label_);
        setTooltip(label_ + " — Double-click to reset; right-click or Alt-click for Lock / CC / Value");
    }

    JX8PControl(const JX8PLook& look,
                juce::String paramId,
                juce::String label,
                Style style,
                float defaultNorm01,
                int numSteps,
                std::array<const char*, 4> stepLabels4)
        : JX8PControl(look, std::move(paramId), std::move(label), style, defaultNorm01, numSteps,
                      std::array<const char*, 6>{ stepLabels4[0], stepLabels4[1], stepLabels4[2], stepLabels4[3], nullptr, nullptr }) {}

    ~JX8PControl() override {
        cancelActiveGesture();
    }

    std::function<void(const juce::String& paramId)> onBeginGesture;
    std::function<void(const juce::String& paramId)> onEndGesture;
    std::function<void(const juce::String& paramId, float norm01)> onValueChanged;
    std::function<void(const juce::String& paramId, juce::Component& anchor, const juce::MouseEvent& e)> onContextMenu;
    std::function<void(const juce::String& paramId, const juce::String& label, bool entered)> onHoverChanged;
    std::function<void(const juce::String& paramId)> onPeekInspect;

    const juce::String& paramId() const noexcept { return paramId_; }
    const juce::String& label() const noexcept { return label_; }
    Style style() const noexcept { return style_; }
    int numSteps() const noexcept { return numSteps_; }
    float normValue() const noexcept { return normVal_; }
    bool isDragging() const noexcept { return dragging_; }
    bool isPeekMode() const noexcept { return peekMode_; }

    void setScrollWheelEnabled(bool enabled) noexcept { scrollEnabled_ = enabled; }
    void setDrawScaleTicks(bool draw) noexcept { drawTicks_ = draw; }
    void setShowBottomLabel(bool show) noexcept { showLabel_ = show; }
    void setPeekMode(bool peek) {
        if (peek) cancelActiveGesture();
        peekMode_ = peek;
    }

    void setNormValueFromHost(float norm01) {
        if (dragging_) return;
        const float clamped = std::clamp(norm01, 0.0f, 1.0f);
        if (std::abs(clamped - normVal_) < 1e-4f) return;
        normVal_ = clamped;
        repaint();
    }

    void cancelActiveGesture() {
        dragging_ = false;
        if (!gestureActive_) return;
        gestureActive_ = false;
        if (onEndGesture) onEndGesture(paramId_);
    }

    void visibilityChanged() override {
        if (!isVisible()) cancelActiveGesture();
    }

    void paint(juce::Graphics& g) override {
        auto area = getLocalBounds().toFloat();
        juce::Rectangle<float> labelRect;
        if (showLabel_) {
            labelRect = area.removeFromBottom(14.0f);
        }

        if (style_ == Style::Slider || style_ == Style::CompactSlider) {
            JX8PLook::drawSliderTroughAndCap(g, area, normVal_, drawTicks_,
                                             style_ == Style::CompactSlider, hovered_ || dragging_);
        }
        if (style_ == Style::RotaryKnob) {
            JX8PLook::drawFlutedRotaryKnob(g, area, normVal_, look_, hovered_ || dragging_);
        }
        if (style_ == Style::DetentedSwitch) {
            const int steps = std::clamp(numSteps_, 2, 6);
            const int curStep = std::clamp(int(std::lround(normVal_ * float(steps - 1))), 0, steps - 1);
            JX8PLook::drawDetentedSlideSwitch(g, area, steps, curStep, stepLabels_.data(),
                                              look_, hovered_ || dragging_);
        }

        if (showLabel_ && label_.isNotEmpty()) {
            g.setColour(Palette::kSilverInk.withAlpha(0.92f));
            g.setFont(look_.condensedBold(9.5f).withExtraKerningFactor(0.05f));
            g.drawText(label_, labelRect.expanded(4.0f, 0.0f), juce::Justification::centred, false);
        }
    }

    void mouseEnter(const juce::MouseEvent&) override {
        if (hovered_) return;
        hovered_ = true;
        if (onHoverChanged) onHoverChanged(paramId_, label_, true);
        repaint();
    }

    void mouseExit(const juce::MouseEvent&) override {
        if (!hovered_) return;
        hovered_ = false;
        if (onHoverChanged) onHoverChanged(paramId_, label_, false);
        repaint();
    }

    void mouseDown(const juce::MouseEvent& e) override {
        // Unified right-click / Alt-click guard: NEVER mutate values or start gestures on menu open.
        if (isMenuTrigger(e)) {
            if (onContextMenu) onContextMenu(paramId_, *this, e);
            return;
        }
        if (!e.mods.isLeftButtonDown()) return;
        if (peekMode_) {
            if (onPeekInspect) onPeekInspect(paramId_);
            return;
        }

        dragging_ = true;
        dragLastY_ = e.position.y;
        dragAccumNorm_ = normVal_;
        beginGestureIfNeeded();

        if (style_ == Style::DetentedSwitch) {
            const float target = stepNormForY(e.position.y);
            commitNorm(target);
        }
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override {
        if (peekMode_) {
            if (onPeekInspect) onPeekInspect(paramId_);
            return;
        }
        if (!dragging_) return;
        if (style_ == Style::DetentedSwitch) {
            commitNorm(stepNormForY(e.position.y));
            return;
        }
        const float dy = dragLastY_ - e.position.y;
        dragLastY_ = e.position.y;
        const float trackH = std::max(40.0f, float(getHeight()) - (showLabel_ ? 24.0f : 14.0f));
        const float baseSens = (style_ == Style::RotaryKnob) ? (1.0f / 120.0f) : (1.0f / trackH);
        const float fineMul = e.mods.isShiftDown() ? 0.22f : 1.0f;
        dragAccumNorm_ = std::clamp(dragAccumNorm_ + dy * baseSens * fineMul, 0.0f, 1.0f);
        commitNorm(dragAccumNorm_);
    }

    void mouseUp(const juce::MouseEvent& e) override {
        if (e.mods.isRightButtonDown() && !e.mods.isLeftButtonDown()) return;
        if (!dragging_ && !gestureActive_) return;
        dragging_ = false;
        endGestureIfNeeded();
        repaint();
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if (isMenuTrigger(e)) return;
        if (peekMode_) {
            if (onPeekInspect) onPeekInspect(paramId_);
            return;
        }
        beginGestureIfNeeded();
        normVal_ = std::clamp(defaultNorm_, 0.0f, 1.0f);
        if (onValueChanged) onValueChanged(paramId_, normVal_);
        endGestureIfNeeded();
        repaint();
    }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override {
        if (!scrollEnabled_ || wheel.deltaY == 0.0f) return;
        if (peekMode_) {
            if (onPeekInspect) onPeekInspect(paramId_);
            return;
        }
        const float dir = (wheel.deltaY > 0.0f) ? 1.0f : -1.0f;
        float next = normVal_;
        if (style_ == Style::DetentedSwitch) {
            const int steps = std::clamp(numSteps_, 2, 6);
            const int cur = std::clamp(int(std::lround(normVal_ * float(steps - 1))), 0, steps - 1);
            const int nxt = std::clamp(cur + (dir > 0.0f ? 1 : -1), 0, steps - 1);
            next = float(nxt) / float(steps - 1);
        }
        if (style_ != Style::DetentedSwitch) {
            const float delta = e.mods.isShiftDown() ? (1.0f / 127.0f) : 0.04f;
            next = std::clamp(normVal_ + dir * delta, 0.0f, 1.0f);
        }
        if (std::abs(next - normVal_) < 1e-5f) return;
        beginGestureIfNeeded();
        commitNorm(next);
        endGestureIfNeeded();
    }

private:
    float stepNormForY(float y) const noexcept {
        const int steps = std::clamp(numSteps_, 2, 6);
        const float areaH = std::max(16.0f, float(getHeight()) - (showLabel_ ? 14.0f : 0.0f));
        const float maxTrack = (steps >= 5) ? 124.0f : ((steps == 2) ? 68.0f : ((steps == 3) ? 84.0f : 102.0f));
        const float trackH = std::max(16.0f, std::min(maxTrack, areaH - 16.0f));
        const float top = areaH * 0.5f - trackH * 0.5f;
        const float bot = top + trackH;
        const float frac = std::clamp((bot - y) / trackH, 0.0f, 1.0f);
        const int step = std::clamp(int(std::lround(frac * float(steps - 1))), 0, steps - 1);
        return float(step) / float(steps - 1);
    }

    void beginGestureIfNeeded() {
        if (gestureActive_) return;
        gestureActive_ = true;
        if (onBeginGesture) onBeginGesture(paramId_);
    }

    void endGestureIfNeeded() {
        if (!gestureActive_) return;
        gestureActive_ = false;
        if (onEndGesture) onEndGesture(paramId_);
    }

    void commitNorm(float next) {
        const float clamped = std::clamp(next, 0.0f, 1.0f);
        if (std::abs(clamped - normVal_) < 1e-5f) return;
        normVal_ = clamped;
        if (onValueChanged) onValueChanged(paramId_, normVal_);
        repaint();
    }

    const JX8PLook& look_;
    juce::String paramId_;
    juce::String label_;
    Style style_;
    float defaultNorm_ = 0.5f;
    float normVal_ = 0.5f;
    int numSteps_ = 0;
    std::array<const char*, 6> stepLabels_{};
    bool scrollEnabled_ = true;
    bool drawTicks_ = true;
    bool showLabel_ = true;
    bool peekMode_ = false;
    bool hovered_ = false;
    bool dragging_ = false;
    bool gestureActive_ = false;
    float dragLastY_ = 0.0f;
    float dragAccumNorm_ = 0.5f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(JX8PControl)
};

} // namespace jx8p_ui
