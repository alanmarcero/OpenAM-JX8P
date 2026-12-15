/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <cstring>

/**
 * Museum-grade NEC FIP16A5 16-character Vacuum Fluorescent Display (VFD).
 * Features deep smoked-acrylic glass housing, unlit phosphor matrix ghost cells,
 * realistic cyan-emerald phosphor bloom, custom Roland envelope icons, and glass sheen.
 */
class VfdDisplay : public juce::Component {
public:
    VfdDisplay();

    void update(const char chars[16], const bool blink[16],
                int cursorCol, bool cursorBlink, bool romLoaded);
    void tickBlinkPhase();

    void paint(juce::Graphics& g) override;

private:
    char chars_[16]{};
    bool blink_[16]{};
    int  cursorCol_ = 0;
    bool cursorBlink_ = false;
    bool romLoaded_ = false;
    bool blinkOn_ = true;
    int  blinkDiv_ = 0;

    static void drawEnvelopeGlyph(juce::Graphics& g, juce::Rectangle<float> cell, bool inverted);
};
