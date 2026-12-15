/* SPDX-License-Identifier: MPL-2.0 */
#include "ui/KeyboardView.h"
#include <algorithm>
#include <cmath>

KeyboardView::KeyboardView() {
    localHeld_.fill(false);
    midiHeld_.fill(false);
}

bool KeyboardView::isBlackKey(int note) {
    int pc = note % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

void KeyboardView::setExternalNoteHighlight(int midiNote, bool active) {
    if (midiNote >= 0 && midiNote < 128 && localHeld_[size_t(midiNote)] != active) {
        localHeld_[size_t(midiNote)] = active;
        repaint();
    }
}

void KeyboardView::syncMidiNotes(const std::array<bool, 128>& activeNotes) {
    if (midiHeld_ != activeNotes) {
        midiHeld_ = activeNotes;
        repaint();
    }
}

void KeyboardView::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();

    // Recessed matte black keybed housing
    g.setColour(juce::Colour(0xff08090b));
    g.fillRoundedRectangle(r, 4.0f);

    // Iconic Roland crimson velvet felt strip along top keybed lip
    auto felt = r.reduced(2.0f, 2.0f).removeFromTop(6.0f);
    juce::ColourGradient feltGrad(juce::Colour(0xff8c1a28), felt.getTopLeft(),
                                  juce::Colour(0xff4c0c14), felt.getBottomLeft(), false);
    g.setGradientFill(feltGrad);
    g.fillRect(felt);

    auto inner = r.reduced(2.5f, 2.0f);
    inner.removeFromTop(6.0f);

    constexpr int kNumWhite = 36; // C2..C7
    float wkW = inner.getWidth() / float(kNumWhite);
    float wkH = inner.getHeight();
    float bkW = wkW * 0.60f;
    float bkH = wkH * 0.61f;

    // Pass 1: 3D Ivory White Keys
    int wIdx = 0;
    for (int n = kLowNote; n <= kHighNote; ++n) {
        if (isBlackKey(n)) continue;
        auto kr = juce::Rectangle<float>(inner.getX() + float(wIdx) * wkW, inner.getY(), wkW - 0.9f, wkH);
        bool down = localHeld_[size_t(n)] || midiHeld_[size_t(n)];

        if (down) {
            juce::ColourGradient dg(juce::Colour(0xff42d4ae), kr.getTopLeft(),
                                    juce::Colour(0xffa9fae3), kr.getBottomLeft(), false);
            g.setGradientFill(dg);
        } else {
            juce::ColourGradient wg(juce::Colour(0xffe7e4dc), kr.getTopLeft(),
                                    juce::Colour(0xfff9f7f2), kr.getBottomLeft(), false);
            wg.addColour(0.08, juce::Colour(0xfff4f2ec));
            wg.addColour(0.92, juce::Colour(0xffe5e1d7));
            g.setGradientFill(wg);
        }
        g.fillRoundedRectangle(kr, 2.2f);

        // Bottom front key-lip thickness shading
        auto lip = kr.withTop(kr.getBottom() - (down ? 3.0f : 6.0f));
        g.setColour(down ? juce::Colour(0xff1e8068).withAlpha(0.55f)
                         : juce::Colour(0xffb5afa3).withAlpha(0.65f));
        g.fillRoundedRectangle(lip, 1.8f);

        // Top cast shadow from crimson rail
        juce::ColourGradient railShade(juce::Colours::black.withAlpha(0.32f), kr.getTopLeft(),
                                       juce::Colours::transparentBlack, kr.getTopLeft().translated(0, 9.0f), false);
        g.setGradientFill(railShade);
        g.fillRect(kr.withHeight(9.0f));

        g.setColour(juce::Colour(0xff23262b).withAlpha(0.60f));
        g.drawRoundedRectangle(kr, 2.2f, 0.7f);

        if (n % 12 == 0) {
            g.setColour(down ? juce::Colour(0xff0b3a2e) : juce::Colour(0xff7d838e));
            g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
            g.drawText("C" + juce::String((n / 12) - 1),
                       kr.withTrimmedBottom(7.0f).removeFromBottom(12.0f), juce::Justification::centred);
        }
        ++wIdx;
    }

    // Pass 2: 3D Ebony Black Keys with realistic cast shadow onto white keys
    wIdx = 0;
    for (int n = kLowNote; n <= kHighNote; ++n) {
        if (!isBlackKey(n)) {
            ++wIdx;
            continue;
        }
        // Subtle authentic black-key optical offset within C#-D# and F#-G#-A# groups
        int pc = n % 12;
        float optBias = 0.0f;
        if (pc == 1 || pc == 6)  optBias = -0.06f * wkW;
        if (pc == 3 || pc == 10) optBias =  0.06f * wkW;

        float cx = inner.getX() + float(wIdx) * wkW + optBias;
        auto kr = juce::Rectangle<float>(cx - bkW * 0.5f, inner.getY(), bkW, bkH);
        bool down = localHeld_[size_t(n)] || midiHeld_[size_t(n)];

        // Cast shadow onto adjacent white keys
        g.setColour(juce::Colours::black.withAlpha(down ? 0.22f : 0.38f));
        g.fillRoundedRectangle(kr.translated(2.2f, 3.0f), 2.2f);

        // Main glossy ebony body
        juce::ColourGradient bg(down ? juce::Colour(0xff26b892) : juce::Colour(0xff2c3038), kr.getTopLeft(),
                                down ? juce::Colour(0xff105c49) : juce::Colour(0xff0e1014), kr.getBottomLeft(), false);
        g.setGradientFill(bg);
        g.fillRoundedRectangle(kr, 2.2f);

        // Raised chamfered top facet
        auto facet = kr.reduced(2.2f, 2.0f).withTrimmedBottom(down ? 5.0f : 9.0f);
        juce::ColourGradient fg(down ? juce::Colour(0xff5effd4) : juce::Colour(0xff3e444f), facet.getTopLeft(),
                                down ? juce::Colour(0xff249e7e) : juce::Colour(0xff1b1e24), facet.getBottomLeft(), false);
        g.setGradientFill(fg);
        g.fillRoundedRectangle(facet, 1.5f);

        // Specular edge glint on front chamfer
        g.setColour(juce::Colours::white.withAlpha(down ? 0.35f : 0.14f));
        g.drawHorizontalLine(int(facet.getBottom()), facet.getX() + 1.0f, facet.getRight() - 1.0f);

        g.setColour(juce::Colour(0xff050608));
        g.drawRoundedRectangle(kr, 2.2f, 0.9f);
    }

    // Crisp outer chassis bezel
    g.setColour(juce::Colour(0xff303640));
    g.drawRoundedRectangle(r.reduced(0.5f), 4.0f, 1.0f);
}

int KeyboardView::hitTestNote(juce::Point<float> pt, int& outVelocity) const {
    auto inner = getLocalBounds().toFloat().reduced(2.5f, 2.0f);
    inner.removeFromTop(6.0f);
    if (!inner.contains(pt)) return -1;

    constexpr int kNumWhite = 36;
    float wkW = inner.getWidth() / float(kNumWhite);
    float wkH = inner.getHeight();
    float bkW = wkW * 0.60f;
    float bkH = wkH * 0.61f;

    // Check black keys first
    int wIdx = 0;
    for (int n = kLowNote; n <= kHighNote; ++n) {
        if (!isBlackKey(n)) { ++wIdx; continue; }
        int pc = n % 12;
        float optBias = (pc == 1 || pc == 6) ? -0.06f * wkW : ((pc == 3 || pc == 10) ? 0.06f * wkW : 0.0f);
        float cx = inner.getX() + float(wIdx) * wkW + optBias;
        auto kr = juce::Rectangle<float>(cx - bkW * 0.5f, inner.getY(), bkW, bkH);
        if (kr.contains(pt)) {
            float frac = std::clamp((pt.y - kr.getY()) / kr.getHeight(), 0.0f, 1.0f);
            outVelocity = std::clamp(int(std::lround(48.0f + frac * 79.0f)), 1, 127);
            return n;
        }
    }

    // Check white keys
    wIdx = 0;
    for (int n = kLowNote; n <= kHighNote; ++n) {
        if (isBlackKey(n)) continue;
        auto kr = juce::Rectangle<float>(inner.getX() + float(wIdx) * wkW, inner.getY(), wkW, wkH);
        if (kr.contains(pt)) {
            float frac = std::clamp((pt.y - kr.getY()) / kr.getHeight(), 0.0f, 1.0f);
            outVelocity = std::clamp(int(std::lround(40.0f + frac * 87.0f)), 1, 127);
            return n;
        }
        ++wIdx;
    }
    return -1;
}

void KeyboardView::mouseDown(const juce::MouseEvent& e) {
    int vel = 100;
    int note = hitTestNote(e.position, vel);
    if (note >= 0) {
        mouseNote_ = note;
        localHeld_[size_t(note)] = true;
        if (onKeyEvent) onKeyEvent(note, vel);
        repaint();
    }
}

void KeyboardView::mouseDrag(const juce::MouseEvent& e) {
    int vel = 100;
    int note = hitTestNote(e.position, vel);
    if (note != mouseNote_) {
        if (mouseNote_ >= 0) {
            localHeld_[size_t(mouseNote_)] = false;
            if (onKeyEvent) onKeyEvent(mouseNote_, 0);
        }
        mouseNote_ = note;
        if (mouseNote_ >= 0) {
            localHeld_[size_t(mouseNote_)] = true;
            if (onKeyEvent) onKeyEvent(mouseNote_, vel);
        }
        repaint();
    }
}

void KeyboardView::mouseUp(const juce::MouseEvent&) {
    if (mouseNote_ >= 0) {
        localHeld_[size_t(mouseNote_)] = false;
        if (onKeyEvent) onKeyEvent(mouseNote_, 0);
        mouseNote_ = -1;
        repaint();
    }
}
