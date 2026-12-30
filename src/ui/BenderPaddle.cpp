/* SPDX-License-Identifier: MPL-2.0 */
#include "ui/BenderPaddle.h"
#include <algorithm>
#include <cmath>

namespace jx8p_ui {

PerformanceWheelBay::PerformanceWheelBay(const JX8PLook& look) : look_(look) {
    setWantsKeyboardFocus(true);
    setTitle("Pitch and Modulation Bay");
    setTooltip("Pitch Bend & Modulation Wheels — Drag Pitch (spring-return) or Mod (CC 1; double-click Mod to reset)");
}

PerformanceWheelBay::~PerformanceWheelBay() {
    if (dragTarget_ == DragTarget::PitchWheel || dragTarget_ == DragTarget::ClassicBender || std::abs(pitchVal_) > 1e-4f) {
        releasePitchSpring();
    }
}

void PerformanceWheelBay::setClassicBenderMode(bool classic) {
    if (classicBender_ == classic) return;
    releasePitchSpring();
    classicBender_ = classic;
    setTooltip(classicBender_
                   ? "Classic Bender / LFO Lever — Drag left/right for Pitch Bend, push up for LFO Modulation (spring-return)"
                   : "Pitch Bend & Modulation Wheels — Drag Pitch (spring-return) or Mod (CC 1; double-click Mod to reset)");
    repaint();
}

void PerformanceWheelBay::setFromHost(float pitchBipolar, float modNorm01, bool modPushed) {
    bool changed = false;
    if (dragTarget_ != DragTarget::PitchWheel && dragTarget_ != DragTarget::ClassicBender) {
        const float p = std::clamp(pitchBipolar, -1.0f, 1.0f);
        if (std::abs(p - pitchVal_) > 0.002f) {
            pitchVal_ = p;
            changed = true;
        }
    }
    if (dragTarget_ != DragTarget::ModWheel) {
        const float m = std::clamp(modNorm01, 0.0f, 1.0f);
        if (std::abs(m - modVal_) > 0.002f) {
            modVal_ = m;
            changed = true;
        }
    }
    if (dragTarget_ != DragTarget::ClassicBender && modPushed_ != modPushed) {
        modPushed_ = modPushed;
        classicModY_ = modPushed ? 1.0f : 0.0f;
        changed = true;
    }
    if (changed) repaint();
}

void PerformanceWheelBay::releasePitchSpring() {
    const bool hadPitch = std::abs(pitchVal_) > 1e-5f || dragTarget_ == DragTarget::PitchWheel;
    const bool hadClassic = dragTarget_ == DragTarget::ClassicBender || modPushed_ || classicModY_ > 1e-4f;
    dragTarget_ = DragTarget::None;
    if (hadPitch) setPitchInternal(0.0f);
    if (hadClassic) {
        classicModY_ = 0.0f;
        setModTriggerInternal(false);
        setModInternal(0.0f);
    }
    repaint();
}

juce::Rectangle<float> PerformanceWheelBay::pitchWheelRect() const noexcept {
    const auto b = getLocalBounds().toFloat();
    return { b.getX() + 14.0f, b.getY() + 16.0f, 44.0f, std::max(80.0f, b.getHeight() - 42.0f) };
}

juce::Rectangle<float> PerformanceWheelBay::modWheelRect() const noexcept {
    const auto b = getLocalBounds().toFloat();
    return { b.getRight() - 58.0f, b.getY() + 16.0f, 44.0f, std::max(80.0f, b.getHeight() - 42.0f) };
}

juce::Rectangle<float> PerformanceWheelBay::classicTorusRect() const noexcept {
    const auto b = getLocalBounds().toFloat();
    const float sz = std::min(b.getWidth() - 10.0f, b.getHeight() - 42.0f);
    return { b.getCentreX() - sz * 0.5f, b.getY() + 26.0f, sz, sz };
}

void PerformanceWheelBay::setPitchInternal(float bipolar) {
    const float next = std::clamp(bipolar, -1.0f, 1.0f);
    if (std::abs(next - pitchVal_) < 1e-5f) return;
    pitchVal_ = next;
    if (onPitchChanged) onPitchChanged(pitchVal_);
    repaint();
}

void PerformanceWheelBay::setModInternal(float norm01) {
    const float next = std::clamp(norm01, 0.0f, 1.0f);
    if (std::abs(next - modVal_) < 1e-5f) return;
    modVal_ = next;
    if (onModWheelChanged) onModWheelChanged(modVal_);
    repaint();
}

void PerformanceWheelBay::setModTriggerInternal(bool pushed) {
    if (modPushed_ == pushed) return;
    modPushed_ = pushed;
    if (onModTriggerChanged) onModTriggerChanged(modPushed_);
    repaint();
}

void PerformanceWheelBay::paintWheel(juce::Graphics& g, juce::Rectangle<float> r, float pos01,
                                     bool isPitch, bool hovered, bool dragging) const {
    // JX-8P-inspired wheel trough: silver-rimmed dark well + white 10..5..0 ladder ticks.
    const auto well = r.reduced(7.0f, 2.0f);
    for (int i = 0; i <= 10; ++i) {
        const float ty = well.getBottom() - (float(i) / 10.0f) * well.getHeight();
        const bool major = (i == 0 || i == 5 || i == 10);
        const float tlen = major ? 5.0f : 2.8f;
        g.setColour(Palette::kSilverInk.withAlpha(major ? 0.82f : 0.45f));
        g.fillRect(well.getX() - 2.5f - tlen, ty - 0.5f, tlen, major ? 1.2f : 0.8f);
        g.fillRect(well.getRight() + 2.5f, ty - 0.5f, tlen, major ? 1.2f : 0.8f);
    }

    // Subtle 11 o'clock recessed well bezel
    g.setColour(Palette::kTroughRim.withAlpha(0.68f));
    g.drawRoundedRectangle(well.expanded(1.2f), 4.0f, 1.0f);
    g.setColour(Palette::kTroughDark);
    g.fillRoundedRectangle(well, 3.2f);

    // Matte-black ribbed cylindrical drum with cosine foreshortening under 11 o'clock lighting.
    const auto drum = well.reduced(3.0f, 4.0f);
    juce::ColourGradient cylGrad(juce::Colour(0xff141619), drum.getX(), drum.getY(),
                                 juce::Colour(0xff101215), drum.getX(), drum.getBottom(), false);
    cylGrad.addColour(0.28, juce::Colour(0xff383b42));
    cylGrad.addColour(0.50, juce::Colour(0xff2c2f35));
    cylGrad.addColour(0.76, juce::Colour(0xff1c1e22));
    g.setGradientFill(cylGrad);
    g.fillRoundedRectangle(drum, 2.6f);

    // Left-edge metallic catch-light along the curved wheel flank
    juce::ColourGradient flank(juce::Colour(0x28ffffff), drum.getX(), drum.getY(),
                               juce::Colour(0x00ffffff), drum.getX() + drum.getWidth() * 0.48f, drum.getY(), false);
    g.setGradientFill(flank);
    g.fillRoundedRectangle(drum, 2.6f);

    // Cosine-foreshortened tactile drum ribs that visibly scroll with wheel rotation!
    const float angleOffset = (pos01 - 0.5f) * 1.15f;
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(drum.toNearestInt());
        for (int i = -10; i <= 10; ++i) {
            const float theta = float(i) * 0.145f - angleOffset;
            if (theta < -1.42f || theta > 1.42f) continue;
            const float ny = 0.5f + 0.48f * std::sin(theta);
            const float ry = drum.getY() + ny * drum.getHeight();
            const float cosT = std::max(0.12f, std::cos(theta));
            g.setColour(juce::Colour(0xff0b0c0e).withAlpha(0.78f * cosT));
            g.fillRect(drum.getX() + 1.2f, ry, drum.getWidth() - 2.4f, 1.5f * cosT + 0.5f);
            g.setColour(juce::Colour(0x30ffffff).withAlpha(0.32f * cosT));
            g.fillRect(drum.getX() + 1.2f, ry - 1.0f, drum.getWidth() - 2.4f, 0.8f);
        }

        // Indicator bar: vermilion-orange on PITCH, emerald-VFD/cerulean on MOD with subtle optical halo!
        const float barY = drum.getBottom() - 8.0f - pos01 * (drum.getHeight() - 16.0f);
        const auto barRect = juce::Rectangle<float>(drum.getX() + 2.0f, barY - 2.6f, drum.getWidth() - 4.0f, 5.2f);
        const juce::Colour barCol = isPitch ? Palette::kSliderPip : Palette::kVfdEmerald;
        if (!isPitch) {
            g.setColour(Palette::kVfdEmerald.withAlpha(0.24f));
            g.fillRoundedRectangle(barRect.expanded(2.0f, 3.5f), 3.0f);
        }
        g.setColour(juce::Colour(0x96000000));
        g.fillRoundedRectangle(barRect.translated(0.0f, 1.8f), 1.4f);
        g.setColour(barCol);
        g.fillRoundedRectangle(barRect, 1.4f);
        g.setColour(juce::Colours::white.withAlpha(0.55f));
        g.fillRect(barRect.getX() + 1.5f, barRect.getY() + 0.7f, barRect.getWidth() - 3.0f, 1.1f);

        // Deep top & bottom trough shadow gradient curling the cylindrical wheel into the recessed slot
        juce::ColourGradient topCurl(juce::Colour(0xb0000000), drum.getX(), drum.getY(),
                                     juce::Colour(0x00000000), drum.getX(), drum.getY() + 18.0f, false);
        g.setGradientFill(topCurl);
        g.fillRect(drum.getX(), drum.getY(), drum.getWidth(), 18.0f);
        juce::ColourGradient botCurl(juce::Colour(0x00000000), drum.getX(), drum.getBottom() - 18.0f,
                                     juce::Colour(0xb8000000), drum.getX(), drum.getBottom(), false);
        g.setGradientFill(botCurl);
        g.fillRect(drum.getX(), drum.getBottom() - 18.0f, drum.getWidth(), 18.0f);
    }

    // Focus/hover rim feedback
    const bool litBorder = hovered || dragging;
    g.setColour(litBorder ? Palette::kVfdEmerald.withAlpha(0.65f) : juce::Colour(0x38000000));
    g.drawRoundedRectangle(drum, 2.6f, litBorder ? 1.2f : 0.8f);

    // Crisp silkscreen label below each wheel
    g.setColour(Palette::kSilverInk.withAlpha(0.92f));
    g.setFont(look_.condensedBold(11.0f).withExtraKerningFactor(0.08f));
    g.drawText(isPitch ? "PITCH" : "MOD", r.getX() - 4.0f, r.getBottom() + 5.0f,
               r.getWidth() + 8.0f, 14.0f, juce::Justification::centred, false);
}

void PerformanceWheelBay::paintClassicBender(juce::Graphics& g, juce::Rectangle<float> r) const {
    // Classic 1985 JX-8P sculpted circular pewter PITCH BENDER / LFO torus dish (sm_015).
    g.setColour(Palette::kSilverInk.withAlpha(0.90f));
    g.setFont(look_.condensedBold(10.5f).withExtraKerningFactor(0.08f));
    g.drawText("LFO", r.getCentreX() - 26.0f, r.getY() - 18.0f, 40.0f, 13.0f, juce::Justification::centredRight, false);
    juce::Path upTri;
    upTri.addTriangle(r.getCentreX() + 20.0f, r.getY() - 15.0f,
                      r.getCentreX() + 15.0f, r.getY() - 7.0f,
                      r.getCentreX() + 25.0f, r.getY() - 7.0f);
    g.fillPath(upTri);

    const float rad = r.getWidth() * 0.5f;

    // Outer pewter torus rim
    g.setColour(juce::Colour(0x66000000));
    g.fillEllipse(r.translated(2.5f, 3.5f));
    juce::ColourGradient rim(Palette::kPewterHi.brighter(0.08f), r.getX(), r.getY(),
                             Palette::kPewterBevel, r.getRight(), r.getBottom(), false);
    g.setGradientFill(rim);
    g.fillEllipse(r);
    g.setColour(Palette::kSeamDark);
    g.drawEllipse(r, 1.2f);

    // Deep concave black dish cavity
    const auto dish = r.reduced(rad * 0.24f);
    juce::ColourGradient cavity(juce::Colour(0xff0b0c0e), dish.getX(), dish.getY(),
                                juce::Colour(0xff23252a), dish.getRight(), dish.getBottom(), false);
    g.setGradientFill(cavity);
    g.fillEllipse(dish);

    // Sculpted charcoal thumb dome + raised horizontal finger ridge shifting with bend/LFO
    const float dx = pitchVal_ * (rad * 0.22f);
    const float dy = -classicModY_ * (rad * 0.16f);
    const auto dome = dish.reduced(rad * 0.12f).translated(dx, dy);

    g.setColour(juce::Colour(0x88000000));
    g.fillEllipse(dome.translated(2.0f, 3.0f));
    juce::ColourGradient domeGrad(juce::Colour(0xff42454c), dome.getX() + 6.0f, dome.getY() + 4.0f,
                                  juce::Colour(0xff191b1f), dome.getRight(), dome.getBottom(), true);
    g.setGradientFill(domeGrad);
    g.fillEllipse(dome);

    // Raised horizontal finger ridge
    const auto ridge = juce::Rectangle<float>(dome.getX() + 6.0f, dome.getCentreY() - 3.5f,
                                              dome.getWidth() - 12.0f, 7.0f);
    g.setColour(juce::Colour(0xff303339));
    g.fillRoundedRectangle(ridge, 2.4f);
    g.setColour(modPushed_ ? Palette::kVfdEmerald : Palette::kSliderPip);
    g.fillRect(ridge.getCentreX() - 1.5f, ridge.getY() + 1.0f, 3.0f, ridge.getHeight() - 2.0f);

    g.setColour(Palette::kSilverInk.withAlpha(0.90f));
    g.setFont(look_.condensedBold(10.5f).withExtraKerningFactor(0.08f));
    g.drawText("PITCH BENDER", r.getX() - 6.0f, r.getBottom() + 5.0f,
               r.getWidth() + 12.0f, 14.0f, juce::Justification::centred, false);
}

void PerformanceWheelBay::paint(juce::Graphics& g) {
    if (classicBender_) {
        paintClassicBender(g, classicTorusRect());
        return;
    }
    const float pitchNorm = (pitchVal_ + 1.0f) * 0.5f;
    paintWheel(g, pitchWheelRect(), pitchNorm, true, hoverZone_ == 1, dragTarget_ == DragTarget::PitchWheel);
    paintWheel(g, modWheelRect(), modVal_, false, hoverZone_ == 2, dragTarget_ == DragTarget::ModWheel);
}

void PerformanceWheelBay::mouseDown(const juce::MouseEvent& e) {
    if (isMenuTrigger(e)) return;
    if (isShowing()) grabKeyboardFocus();
    const auto pt = e.position;
    dragLastX_ = pt.x;
    dragLastY_ = pt.y;

    if (classicBender_) {
        if (!classicTorusRect().expanded(8.0f).contains(pt)) return;
        dragTarget_ = DragTarget::ClassicBender;
        dragAccumVal_ = pitchVal_;
        repaint();
        return;
    }
    if (pitchWheelRect().expanded(6.0f).contains(pt)) {
        dragTarget_ = DragTarget::PitchWheel;
        dragAccumVal_ = pitchVal_;
        repaint();
        return;
    }
    if (modWheelRect().expanded(6.0f).contains(pt)) {
        dragTarget_ = DragTarget::ModWheel;
        dragAccumVal_ = modVal_;
        repaint();
    }
}

void PerformanceWheelBay::mouseDrag(const juce::MouseEvent& e) {
    if (dragTarget_ == DragTarget::None) return;
    const float dx = e.position.x - dragLastX_;
    const float dy = dragLastY_ - e.position.y;
    dragLastX_ = e.position.x;
    dragLastY_ = e.position.y;
    const float fineScale = e.mods.isShiftDown() ? 0.22f : 1.0f;

    if (dragTarget_ == DragTarget::PitchWheel) {
        dragAccumVal_ = std::clamp(dragAccumVal_ + dy * 0.015f * fineScale, -1.0f, 1.0f);
        setPitchInternal(dragAccumVal_);
        return;
    }
    if (dragTarget_ == DragTarget::ModWheel) {
        dragAccumVal_ = std::clamp(dragAccumVal_ + dy * 0.009f * fineScale, 0.0f, 1.0f);
        setModInternal(dragAccumVal_);
        return;
    }
    if (dragTarget_ == DragTarget::ClassicBender) {
        dragAccumVal_ = std::clamp(dragAccumVal_ + dx * 0.018f * fineScale, -1.0f, 1.0f);
        setPitchInternal(dragAccumVal_);
        classicModY_ = std::clamp(classicModY_ + dy * 0.016f * fineScale, 0.0f, 1.0f);
        setModTriggerInternal(classicModY_ > 0.35f);
        setModInternal(classicModY_);
    }
}

void PerformanceWheelBay::mouseUp(const juce::MouseEvent& e) {
    if (e.mods.isRightButtonDown() && !e.mods.isLeftButtonDown()) return;
    if (dragTarget_ == DragTarget::PitchWheel || dragTarget_ == DragTarget::ClassicBender) {
        releasePitchSpring();
        return;
    }
    dragTarget_ = DragTarget::None;
    repaint();
}

void PerformanceWheelBay::mouseDoubleClick(const juce::MouseEvent& e) {
    if (isMenuTrigger(e)) return;
    if (!classicBender_ && modWheelRect().expanded(6.0f).contains(e.position)) {
        setModInternal(0.0f);
        return;
    }
    releasePitchSpring();
}

void PerformanceWheelBay::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    if (!scrollEnabled_ || wheel.deltaY == 0.0f || classicBender_) return;
    // Pitch wheel intentionally ignores scroll wheel so pitch bend never latches.
    if (!modWheelRect().expanded(8.0f).contains(e.position)) return;
    const float step = e.mods.isShiftDown() ? 0.01f : 0.05f;
    const float dir = (wheel.deltaY > 0.0f) ? 1.0f : -1.0f;
    setModInternal(modVal_ + dir * step);
}

void PerformanceWheelBay::mouseMove(const juce::MouseEvent& e) {
    int next = 0;
    if (classicBender_ && classicTorusRect().contains(e.position)) next = 3;
    if (!classicBender_ && pitchWheelRect().contains(e.position)) next = 1;
    if (!classicBender_ && modWheelRect().contains(e.position)) next = 2;
    if (hoverZone_ != next) {
        hoverZone_ = next;
        if (next == 1)
            setTooltip("Pitch Bend Wheel — Drag vertically (spring-return to center; Shift for fine bend)");
        else if (next == 2)
            setTooltip("Modulation Wheel (CC 1, " + juce::String(juce::roundToInt(modVal_ * 100.0f))
                       + "%) — Drag or scroll wheel; double-click to reset to 0%");
        else if (next == 3)
            setTooltip("Classic Bender / LFO Lever — Drag left/right for Pitch Bend, push up for LFO Modulation (spring-return)");
        else
            setTooltip(classicBender_
                           ? "Classic Bender / LFO Lever — Drag left/right for Pitch Bend, push up for LFO Modulation (spring-return)"
                           : "Pitch Bend & Modulation Wheels — Drag Pitch (spring-return) or Mod (CC 1; double-click Mod to reset)");
        repaint();
    }
}

void PerformanceWheelBay::mouseExit(const juce::MouseEvent&) {
    if (hoverZone_ != 0) {
        hoverZone_ = 0;
        repaint();
    }
}

void PerformanceWheelBay::focusLost(FocusChangeType) {
    if (dragTarget_ == DragTarget::PitchWheel || dragTarget_ == DragTarget::ClassicBender || std::abs(pitchVal_) > 1e-4f) {
        releasePitchSpring();
    }
}

bool PerformanceWheelBay::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress::escapeKey) {
        releasePitchSpring();
        return false;
    }
    return false;
}

} // namespace jx8p_ui
