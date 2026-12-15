/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>

/**
 * Museum-grade 1985 Roland JX-8P industrial design LookAndFeel.
 * Renders machined anodized Roland faders with tick ladders, sculpted membrane
 * touch buttons with recessed crimson/amber LEDs, and brushed metallic accents.
 */
class JX8PLook : public juce::LookAndFeel_V4 {
public:
    JX8PLook();

    // Shared Roland JX-8P palette
    static juce::Colour chassisTop()      { return juce::Colour(0xff23272e); }
    static juce::Colour chassisBot()      { return juce::Colour(0xff15181d); }
    static juce::Colour wellDark()        { return juce::Colour(0xff0d0f13); }
    static juce::Colour rolandOrange()    { return juce::Colour(0xffe85d2a); }
    static juce::Colour rolandAmber()     { return juce::Colour(0xfff2a83b); }
    static juce::Colour rolandTeal()      { return juce::Colour(0xff34b3a0); }
    static juce::Colour vfdCyan()         { return juce::Colour(0xff4efac9); }
    static juce::Colour ledRed()          { return juce::Colour(0xffff382e); }
    static juce::Colour silkIvory()       { return juce::Colour(0xffeae5db); }
    static juce::Colour silkMuted()       { return juce::Colour(0xff8e97a6); }

    static void drawHardwareLed(juce::Graphics& g, float cx, float cy, float radius,
                                juce::Colour litCol, bool isLit);

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float minSliderPos, float maxSliderPos,
                          juce::Slider::SliderStyle style, juce::Slider& slider) override;

    void drawButtonBackground(juce::Graphics& g, juce::Button& button,
                              const juce::Colour& backgroundColour,
                              bool shouldDrawButtonAsHighlighted,
                              bool shouldDrawButtonAsDown) override;

    void drawButtonText(juce::Graphics& g, juce::TextButton& button,
                        bool shouldDrawButtonAsHighlighted,
                        bool shouldDrawButtonAsDown) override;
};
