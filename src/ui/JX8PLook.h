/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include <cstdint>

namespace jx8p_ui {

// Unified 11 o'clock studio light direction shared across all surfaces, shadows, and bevels.
inline constexpr float kLightX = -0.354f;
inline constexpr float kLightY = -0.612f;
inline constexpr float kLightZ = 0.707f;

inline bool isMenuTrigger(const juce::MouseEvent& e) noexcept {
    return e.mods.isPopupMenu() || e.mods.isAltDown();
}

// Calibrated 1985 Roland JX-8P & May 1985 PG-800 palette (sampled from SynthMania macros).
namespace Palette {
    inline const juce::Colour kTopBarBg      { 0xff161514 };
    inline const juce::Colour kTopBarBorder  { 0xff2d2a27 };
    inline const juce::Colour kTopBarSurface { 0xff22201e };
    inline const juce::Colour kTopBarInk     { 0xffeae7e2 };
    inline const juce::Colour kTopBarMuted   { 0xff9b958e };

    // Folded satin metallic warm taupe-bronze / gunmetal-pewter chassis
    inline const juce::Colour kPewterHi      { 0xff77706a };
    inline const juce::Colour kPewterFace    { 0xff655f59 };
    inline const juce::Colour kPewterMid     { 0xff5a544f };
    inline const juce::Colour kPewterLow     { 0xff494440 };
    inline const juce::Colour kPewterBevel   { 0xff3b3733 };
    inline const juce::Colour kSeamDark      { 0xff1e1b19 };
    inline const juce::Colour kSeamHighlight { 0xff8b847d };

    // Branding & silkscreen ink
    inline const juce::Colour kSilverInk     { 0xffe4e2de };
    inline const juce::Colour kMutedInk      { 0xffbab6b0 };
    inline const juce::Colour kVermilion     { 0xffe63729 };
    inline const juce::Colour kSliderPip     { 0xfff05230 };

    // VFD emerald phosphor (3-tier bloom)
    inline const juce::Colour kVfdGlass      { 0xff060908 };
    inline const juce::Colour kVfdCavity     { 0xff081410 };
    inline const juce::Colour kVfdUnlit      { 0xff142822 };
    inline const juce::Colour kVfdCore       { 0xffd8fff0 };
    inline const juce::Colour kVfdEmerald    { 0xFF28F0B4 };
    inline const juce::Colour kVfdSpill      { 0xff18c894 };

    // Single-band flat tactile membrane fascia
    inline const juce::Colour kMembraneBg    { 0xff373a3f };
    inline const juce::Colour kMembraneTop   { 0xff3f4248 };
    inline const juce::Colour kMembraneBot   { 0xff2f3237 };
    inline const juce::Colour kMembraneRule  { 0xffc8c7c4 };
    inline const juce::Colour kCoralPad      { 0xffec4e49 };
    inline const juce::Colour kCoralInk      { 0xff222327 };
    inline const juce::Colour kYellowPad     { 0xfff4bb28 };
    inline const juce::Colour kYellowInk     { 0xff22201c };
    inline const juce::Colour kSkyBluePad    { 0xff5cb6ea };
    inline const juce::Colour kSkyBlueInk    { 0xff1c252c };
    inline const juce::Colour kCeruleanInk   { 0xff4da2dc };
    inline const juce::Colour kOffWhitePad   { 0xffe2e1dc };
    inline const juce::Colour kEditPad       { 0xffdcdbd8 };
    inline const juce::Colour kPadDarkInk    { 0xff27292d };
    inline const juce::Colour kEditMapInk    { 0xffc4c7cb };

    // Hardware 6x GL5HD5 ruby-red slit LEDs (3-tier bloom)
    inline const juce::Colour kLedOff        { 0xff3a0c10 };
    inline const juce::Colour kLedCore       { 0xffffe0e6 };
    inline const juce::Colour kLedRuby       { 0xffff2430 };
    inline const juce::Colour kLedSpill      { 0xffd81420 };

    // Sliders & wheels
    inline const juce::Colour kTroughDark    { 0xff0a0b0d };
    inline const juce::Colour kTroughRim     { 0xffb8b5b0 };
    inline const juce::Colour kCapDark       { 0xff212327 };
    inline const juce::Colour kCapTop        { 0xff3a3d43 };
    inline const juce::Colour kBlackFelt     { 0xff0a0b0d };
}

class JX8PLook : public juce::LookAndFeel_V4 {
public:
    JX8PLook();
    ~JX8PLook() override;

    // Embedded SIL OFL font helpers (plain-pointer cached Store, zero leaks).
    juce::Font condensedBold(float heightPx) const;
    juce::Font semiCondensedBold(float heightPx) const;
    juce::Font displayBold(float heightPx) const;
    juce::Font displaySemiBold(float heightPx) const;
    juce::Font displayMedium(float heightPx) const;
    juce::Font monoMedium(float heightPx) const;

    // Deterministic fixed-seed brushed metallic pewter grain tile.
    const juce::Image& pewterGrainTile() const;

    // Studio surface and hardware widget drawing primitives.
    static void drawPewterPanel(juce::Graphics& g, juce::Rectangle<float> area,
                                const juce::Image& grainTile, float cornerRadius = 0.0f,
                                bool darkerSlope = false);
    static void drawVerticalSeam(juce::Graphics& g, float x, float y0, float y1);
    static void drawHorizontalSeam(juce::Graphics& g, float x0, float x1, float y, bool brightTop = true);
    static void drawRolandJx8pEmblem(juce::Graphics& g, juce::Rectangle<float> area, const JX8PLook& look);
    static void drawPg800Emblem(juce::Graphics& g, juce::Rectangle<float> area, const JX8PLook& look);
    static void drawRedSlitLed(juce::Graphics& g, juce::Rectangle<float> slit, bool lit);
    static void drawSliderTroughAndCap(juce::Graphics& g, juce::Rectangle<float> area,
                                       float norm01, bool drawScaleTicks, bool compact = false,
                                       bool highlighted = false);
    static void drawDetentedSlideSwitch(juce::Graphics& g, juce::Rectangle<float> area,
                                        int numSteps, int currentStep,
                                        const char* const* stepLabels, const JX8PLook& look,
                                        bool highlighted = false);
    static void drawFlutedRotaryKnob(juce::Graphics& g, juce::Rectangle<float> area,
                                     float norm01, const JX8PLook& look,
                                     bool highlighted = false);
    static void drawMembranePad(juce::Graphics& g, juce::Rectangle<float> r,
                                juce::Colour fill, juce::Colour textCol,
                                const juce::String& line1, const juce::String& line2,
                                const juce::String& cornerGlyph, const JX8PLook& look,
                                bool pressed = false, bool activeRing = false, bool hovered = false);

    // JUCE LookAndFeel overrides (PopupMenu, Buttons, ComboBox, CornerResizer).
    void drawPopupMenuBackground(juce::Graphics& g, int width, int height) override;
    void drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area,
                           bool isSeparator, bool isActive, bool isHighlighted,
                           bool isTicked, bool hasSubMenu,
                           const juce::String& text, const juce::String& shortcutKeyText,
                           const juce::Drawable* icon, const juce::Colour* textColour) override;
    void getIdealPopupMenuItemSize(const juce::String& text, bool isSeparator,
                                   int standardMenuItemHeight, int& idealWidth, int& idealHeight) override;
    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour& bg,
                              bool highlighted, bool down) override;
    void drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown,
                      int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox& box) override;
    void drawCornerResizer(juce::Graphics& g, int w, int h, bool isMouseOver, bool isMouseDragging) override;
    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;

private:
    struct Store;
    static Store* store_;
    static std::atomic<int> refCount_;
    static Store& ensureStore();
};

} // namespace jx8p_ui
