/* SPDX-License-Identifier: MPL-2.0 */
#include "ui/BenderPaddle.h"
#include <algorithm>
#include <cmath>

BenderPaddle::BenderPaddle() {
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void BenderPaddle::setVisualState(float bend, bool modActive) {
    if (!dragging_) {
        if (std::abs(bend_ - bend) > 0.002f || mod_ != modActive) {
            bend_ = bend;
            mod_  = modActive;
            repaint();
        }
    }
}

void BenderPaddle::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();

    // Recessed escutcheon plate
    g.setColour(juce::Colour(0xff0b0d10));
    g.fillRoundedRectangle(r, 5.0f);
    g.setColour(juce::Colour(0xff2c323c));
    g.drawRoundedRectangle(r.reduced(0.5f), 5.0f, 1.0f);

    // Top silkscreen ticks & MOD label
    g.setColour(mod_ ? juce::Colour(0xfff2a83b) : juce::Colour(0xff7f8a9a));
    g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
    g.drawText(mod_ ? "MOD ACTIVE" : "MOD ^",
               juce::Rectangle<float>(r.getX(), r.getY() + 2.0f, r.getWidth(), 11.0f),
               juce::Justification::centred);

    // Horizontal slot track
    auto slot = juce::Rectangle<float>(r.getX() + 14.0f, r.getCentreY() - 2.0f, r.getWidth() - 28.0f, 12.0f);
    g.setColour(juce::Colour(0xff050608));
    g.fillRoundedRectangle(slot, 4.0f);
    g.setColour(juce::Colour(0xff242932));
    g.drawRoundedRectangle(slot, 4.0f, 1.0f);

    // Calibrated tick marks (- / 0 / +)
    float cx = slot.getCentreX();
    for (int i = -4; i <= 4; ++i) {
        float tx = cx + (slot.getWidth() * 0.44f) * (float(i) / 4.0f);
        float th = (i == 0) ? 6.0f : 3.5f;
        g.setColour(i == 0 ? juce::Colour(0xffe85d2a) : juce::Colour(0xff5b6472));
        g.drawVerticalLine(int(tx), slot.getBottom() + 2.0f, slot.getBottom() + 2.0f + th);
    }

    // 3D Sculpted Roland Bender Lever Paddle
    float travel = slot.getWidth() * 0.38f;
    float px = cx + bend_ * travel;
    float py = slot.getCentreY() - (mod_ ? 5.5f : 0.0f);

    // Cast shadow
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillRoundedRectangle(px - 10.0f, py - 11.0f, 22.0f, 26.0f, 4.0f);

    // Metallic bevel body
    auto paddle = juce::Rectangle<float>(px - 10.0f, py - 13.0f, 20.0f, 26.0f);
    juce::ColourGradient grad(juce::Colour(0xff4c5460), paddle.getTopLeft(),
                              juce::Colour(0xff1e2228), paddle.getBottomRight(), false);
    g.setGradientFill(grad);
    g.fillRoundedRectangle(paddle, 4.0f);

    // Concave finger groove + vermilion center stripe
    g.setColour(juce::Colour(0xff14171c));
    g.fillRoundedRectangle(paddle.reduced(3.0f, 3.0f), 2.5f);
    g.setColour(mod_ ? juce::Colour(0xfff2a83b) : juce::Colour(0xffe85d2a));
    g.fillRoundedRectangle(px - 1.5f, paddle.getY() + 4.0f, 3.0f, paddle.getHeight() - 8.0f, 1.0f);

    g.setColour(juce::Colour(0xff7b8594).withAlpha(0.65f));
    g.drawRoundedRectangle(paddle, 4.0f, 1.0f);
}

void BenderPaddle::updateFromMouse(juce::Point<float> pt) {
    auto r = getLocalBounds().toFloat();
    float halfW = std::max(10.0f, r.getWidth() * 0.36f);
    float b = std::clamp((pt.x - r.getCentreX()) / halfW, -1.0f, 1.0f);
    if (std::abs(b) < 0.05f) b = 0.0f;
    bool m = (pt.y < r.getY() + r.getHeight() * 0.36f);

    if (std::abs(b - bend_) > 0.004f) {
        bend_ = b;
        if (onBendChanged) onBendChanged(bend_);
    }
    if (m != mod_) {
        mod_ = m;
        if (onModChanged) onModChanged(mod_);
    }
    repaint();
}

void BenderPaddle::mouseDown(const juce::MouseEvent& e) {
    dragging_ = true;
    updateFromMouse(e.position);
}

void BenderPaddle::mouseDrag(const juce::MouseEvent& e) {
    if (dragging_) updateFromMouse(e.position);
}

void BenderPaddle::mouseUp(const juce::MouseEvent&) {
    dragging_ = false;
    bend_ = 0.0f;
    mod_  = false;
    if (onBendChanged) onBendChanged(0.0f);
    if (onModChanged)  onModChanged(false);
    repaint();
}

// ============================================================================
// BendRangeSwitch (4-step hardware slide switch: 2 / 3 / 4 / 7)
// ============================================================================
void BendRangeSwitch::setIndex(int idx) {
    int clamped = std::clamp(idx, 0, 3);
    if (clamped != index_) {
        index_ = clamped;
        repaint();
    }
}

void BendRangeSwitch::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    static constexpr const char* kLabels[4] = { "2", "3", "4", "7" };

    // Top labels
    float stepW = r.getWidth() / 4.0f;
    for (int i = 0; i < 4; ++i) {
        auto lr = juce::Rectangle<float>(r.getX() + i * stepW, r.getY(), stepW, 11.0f);
        g.setColour(i == index_ ? juce::Colour(0xfff2a83b) : juce::Colour(0xff8a94a4));
        g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
        g.drawText(kLabels[i], lr, juce::Justification::centred);
    }

    // Recessed slide track
    auto track = juce::Rectangle<float>(r.getX() + 4.0f, r.getY() + 13.0f, r.getWidth() - 8.0f, r.getHeight() - 15.0f);
    g.setColour(juce::Colour(0xff090b0e));
    g.fillRoundedRectangle(track, 3.0f);
    g.setColour(juce::Colour(0xff2e3540));
    g.drawRoundedRectangle(track, 3.0f, 1.0f);

    // Stepped thumb knob
    float tw = track.getWidth() / 4.0f;
    auto knob = juce::Rectangle<float>(track.getX() + float(index_) * tw + 1.5f,
                                       track.getY() + 1.5f, tw - 3.0f, track.getHeight() - 3.0f);
    juce::ColourGradient kg(juce::Colour(0xff525a66), knob.getTopLeft(),
                            juce::Colour(0xff232830), knob.getBottomLeft(), false);
    g.setGradientFill(kg);
    g.fillRoundedRectangle(knob, 2.0f);
    g.setColour(juce::Colour(0xffe85d2a));
    g.fillRect(knob.getCentreX() - 1.0f, knob.getY() + 2.0f, 2.0f, knob.getHeight() - 4.0f);
}

void BendRangeSwitch::pickAtX(float x) {
    float frac = std::clamp(x / std::max(1.0f, float(getWidth())), 0.0f, 0.999f);
    int idx = std::clamp(int(frac * 4.0f), 0, 3);
    if (idx != index_) {
        index_ = idx;
        if (onIndexChanged) onIndexChanged(index_);
        repaint();
    }
}

void BendRangeSwitch::mouseDown(const juce::MouseEvent& e) { pickAtX(e.position.x); }
void BendRangeSwitch::mouseDrag(const juce::MouseEvent& e) { pickAtX(e.position.x); }
