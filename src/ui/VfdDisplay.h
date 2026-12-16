/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <cstdint>
#include <cstring>

namespace jx8p_ui {

// Flush glossy smoked-black 16-character slanted 14-segment NEC FIP16A5 VFD
// with 3-tier vacuum-tube emerald phosphor optical bloom.
class VfdDisplay : public juce::Component {
public:
    VfdDisplay();

    void setState(const char chars[16], const bool blink[16], int cursorCol, bool cursorBlink);
    void setText(const juce::String& text16);
    void setBlinkPhase(bool phaseOn);
    juce::String currentText() const;

    void paint(juce::Graphics& g) override;

private:
    static uint16_t glyphMask14(char ch) noexcept;
    static void add14SegmentPaths(juce::Path& p, uint16_t mask,
                                  float x, float y, float w, float h, float slant);

    std::array<char, 16> chars_{};
    std::array<bool, 16> blink_{};
    int cursorCol_ = 0;
    bool cursorBlink_ = false;
    bool blinkPhaseOn_ = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VfdDisplay)
};

} // namespace jx8p_ui
