/* SPDX-License-Identifier: MPL-2.0 */
#include "ui/JX8PLook.h"
#include "Jx8pFontData.h"
#include <algorithm>
#include <cmath>
#include <mutex>

namespace jx8p_ui {

struct JX8PLook::Store {
    juce::Typeface::Ptr archivoCondensedBold;
    juce::Typeface::Ptr archivoSemiCondensedBold;
    juce::Typeface::Ptr jostBold;
    juce::Typeface::Ptr jostSemiBold;
    juce::Typeface::Ptr jostMedium;
    juce::Typeface::Ptr jetBrainsMonoMedium;
    juce::Image pewterGrain;

    Store() {
        archivoCondensedBold = juce::Typeface::createSystemTypefaceFor(
            Jx8pFontData::ArchivoCondensedBold_ttf, Jx8pFontData::ArchivoCondensedBold_ttfSize);
        archivoSemiCondensedBold = juce::Typeface::createSystemTypefaceFor(
            Jx8pFontData::ArchivoSemiCondensedBold_ttf, Jx8pFontData::ArchivoSemiCondensedBold_ttfSize);
        jostBold = juce::Typeface::createSystemTypefaceFor(
            Jx8pFontData::JostBold_ttf, Jx8pFontData::JostBold_ttfSize);
        jostSemiBold = juce::Typeface::createSystemTypefaceFor(
            Jx8pFontData::JostSemiBold_ttf, Jx8pFontData::JostSemiBold_ttfSize);
        jostMedium = juce::Typeface::createSystemTypefaceFor(
            Jx8pFontData::JostMedium_ttf, Jx8pFontData::JostMedium_ttfSize);
        jetBrainsMonoMedium = juce::Typeface::createSystemTypefaceFor(
            Jx8pFontData::JetBrainsMonoMedium_ttf, Jx8pFontData::JetBrainsMonoMedium_ttfSize);

        // Fixed-seed deterministic anodized metallic pewter micro-grain tile (256x256).
        pewterGrain = juce::Image(juce::Image::ARGB, 256, 256, true);
        juce::Image::BitmapData bd(pewterGrain, juce::Image::BitmapData::writeOnly);
        uint32_t rng = 0x19850800u;
        auto nextRand = [&]() noexcept -> uint32_t {
            rng ^= rng << 13;
            rng ^= rng >> 17;
            rng ^= rng << 5;
            return rng;
        };
        for (int y = 0; y < 256; ++y) {
            const float rowStreak = (float(nextRand() & 255u) / 255.0f - 0.5f) * 0.45f;
            for (int x = 0; x < 256; ++x) {
                const float fine = (float(nextRand() & 255u) / 255.0f - 0.5f) * 0.55f;
                const float v = std::clamp(rowStreak + fine, -1.0f, 1.0f);
                const uint8_t alpha = uint8_t(std::clamp(int(std::abs(v) * 18.0f), 0, 22));
                const uint8_t lum = (v >= 0.0f) ? uint8_t(248) : uint8_t(12);
                bd.setPixelColour(x, y, juce::Colour::fromRGBA(lum, uint8_t(lum > 100 ? 242 : 10),
                                                               uint8_t(lum > 100 ? 236 : 8), alpha));
            }
        }
    }
};

JX8PLook::Store* JX8PLook::store_ = nullptr;
std::atomic<int> JX8PLook::refCount_{ 0 };

namespace {
std::mutex gStoreMutex;
}

JX8PLook::Store& JX8PLook::ensureStore() {
    std::lock_guard<std::mutex> lock(gStoreMutex);
    if (store_ == nullptr) store_ = new Store();
    return *store_;
}

JX8PLook::JX8PLook() {
    refCount_.fetch_add(1, std::memory_order_acq_rel);
    (void)ensureStore();

    setColour(juce::ResizableWindow::backgroundColourId, Palette::kTopBarBg);
    setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff1d1c1a));
    setColour(juce::PopupMenu::textColourId, Palette::kTopBarInk);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, juce::Colour(0xff174738));
    setColour(juce::PopupMenu::highlightedTextColourId, Palette::kVfdCore);
    setColour(juce::ComboBox::backgroundColourId, Palette::kTopBarSurface);
    setColour(juce::ComboBox::textColourId, Palette::kTopBarInk);
    setColour(juce::ComboBox::outlineColourId, Palette::kTopBarBorder);
    setColour(juce::TextButton::buttonColourId, Palette::kTopBarSurface);
    setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff1e5645));
    setColour(juce::TextButton::textColourOffId, Palette::kTopBarInk);
    setColour(juce::TextButton::textColourOnId, Palette::kVfdCore);
    setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff181715));
    setColour(juce::TextEditor::textColourId, Palette::kTopBarInk);
    setColour(juce::TextEditor::outlineColourId, Palette::kTopBarBorder);
    setColour(juce::ListBox::backgroundColourId, juce::Colour(0xff181715));
    setColour(juce::ListBox::textColourId, Palette::kTopBarInk);
    setColour(juce::Label::textColourId, Palette::kTopBarInk);
    setColour(juce::ToggleButton::textColourId, Palette::kTopBarInk);
}

JX8PLook::~JX8PLook() {
    if (refCount_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        std::lock_guard<std::mutex> lock(gStoreMutex);
        if (refCount_.load(std::memory_order_acquire) == 0 && store_ != nullptr) {
            delete store_;
            store_ = nullptr;
        }
    }
}

juce::Font JX8PLook::condensedBold(float heightPx) const {
    return juce::Font(juce::FontOptions(ensureStore().archivoCondensedBold).withHeight(heightPx));
}

juce::Font JX8PLook::semiCondensedBold(float heightPx) const {
    return juce::Font(juce::FontOptions(ensureStore().archivoSemiCondensedBold).withHeight(heightPx));
}

juce::Font JX8PLook::displayBold(float heightPx) const {
    return juce::Font(juce::FontOptions(ensureStore().jostBold).withHeight(heightPx));
}

juce::Font JX8PLook::displaySemiBold(float heightPx) const {
    return juce::Font(juce::FontOptions(ensureStore().jostSemiBold).withHeight(heightPx));
}

juce::Font JX8PLook::displayMedium(float heightPx) const {
    return juce::Font(juce::FontOptions(ensureStore().jostMedium).withHeight(heightPx));
}

juce::Font JX8PLook::monoMedium(float heightPx) const {
    return juce::Font(juce::FontOptions(ensureStore().jetBrainsMonoMedium).withHeight(heightPx));
}

const juce::Image& JX8PLook::pewterGrainTile() const {
    return ensureStore().pewterGrain;
}

void JX8PLook::drawPewterPanel(juce::Graphics& g, juce::Rectangle<float> area,
                               const juce::Image& grainTile, float cornerRadius, bool darkerSlope) {
    const juce::Colour topCol = darkerSlope ? Palette::kPewterMid : Palette::kPewterFace;
    const juce::Colour botCol = darkerSlope ? Palette::kPewterBevel : Palette::kPewterLow;
    juce::ColourGradient grad(topCol.brighter(0.08f), area.getX(), area.getY(),
                              botCol, area.getRight() * 0.72f, area.getBottom(), false);
    grad.addColour(0.32, darkerSlope ? Palette::kPewterLow : Palette::kPewterMid);
    grad.addColour(0.68, darkerSlope ? Palette::kPewterBevel.brighter(0.05f) : Palette::kPewterMid.darker(0.08f));
    g.setGradientFill(grad);
    if (cornerRadius > 0.5f) g.fillRoundedRectangle(area, cornerRadius);
    if (cornerRadius <= 0.5f) g.fillRect(area);

    // Soft 11 o'clock anodized specular sweep across the folded steel sheet.
    juce::ColourGradient spec(juce::Colour(0x22fff8f0), area.getX() + area.getWidth() * 0.14f, area.getY(),
                              juce::Colour(0x00ffffff), area.getX() + area.getWidth() * 0.65f, area.getBottom(), false);
    spec.addColour(0.45, juce::Colour(0x0dfff5ec));
    g.setGradientFill(spec);
    if (cornerRadius > 0.5f) g.fillRoundedRectangle(area, cornerRadius);
    if (cornerRadius <= 0.5f) g.fillRect(area);

    if (grainTile.isValid()) {
        juce::Graphics::ScopedSaveState ss(g);
        if (cornerRadius > 0.5f) {
            juce::Path clip;
            clip.addRoundedRectangle(area, cornerRadius);
            g.reduceClipRegion(clip);
        }
        if (cornerRadius <= 0.5f) g.reduceClipRegion(area.toNearestInt());
        g.setTiledImageFill(grainTile, int(area.getX()), int(area.getY()), 0.78f);
        g.fillRect(area);
    }

    // Crisp top bevel catch-light from 11 o'clock light source.
    g.setColour(juce::Colour(0x28ffffff));
    g.fillRect(area.getX(), area.getY(), area.getWidth(), 1.2f);
    g.setColour(juce::Colour(0x30000000));
    g.fillRect(area.getX(), area.getBottom() - 1.5f, area.getWidth(), 1.5f);
}

void JX8PLook::drawVerticalSeam(juce::Graphics& g, float x, float y0, float y1) {
    g.setColour(Palette::kSeamDark);
    g.fillRect(x - 1.5f, y0, 2.5f, y1 - y0);
    g.setColour(Palette::kSeamHighlight.withAlpha(0.55f));
    g.fillRect(x + 1.0f, y0, 1.0f, y1 - y0);
}

void JX8PLook::drawHorizontalSeam(juce::Graphics& g, float x0, float x1, float y, bool brightTop) {
    g.setColour(Palette::kSeamDark.withAlpha(0.85f));
    g.fillRect(x0, y, x1 - x0, 1.5f);
    g.setColour(brightTop ? Palette::kSeamHighlight.withAlpha(0.50f) : juce::Colour(0x18ffffff));
    g.fillRect(x0, y + 1.5f, x1 - x0, 1.0f);
}

void JX8PLook::drawRolandJx8pEmblem(juce::Graphics& g, juce::Rectangle<float> area, const JX8PLook& look) {
#ifdef JX8P_TRADEMARK_FREE
    g.setColour(Palette::kSilverInk);
    g.setFont(look.displayBold(34.0f));
    g.drawText("OpenAM", area.getX(), area.getY() + 10.0f, area.getWidth(), 34.0f,
               juce::Justification::centredLeft, false);
    g.setFont(look.displayBold(50.0f).withHorizontalScale(1.18f));
    g.drawText("JX-8P", area.getX(), area.getY() + 42.0f, area.getWidth(), 52.0f,
               juce::Justification::centredLeft, false);
#else
    // Authentic 1985 8-stripe Roland "R" emblem with clean rounded bowl & angled leg (sm_015.jpg).
    const float rx = area.getX() + 2.0f;
    const float ry = area.getY() + 6.0f;
    const float rw = 28.0f;
    const float rh = 28.0f;
    g.setColour(Palette::kSilverInk);
    static constexpr float kBowlW[8] = { 0.80f, 0.90f, 0.94f, 0.90f, 0.78f, 0.0f, 0.0f, 0.0f };
    for (int i = 0; i < 8; ++i) {
        const float sy = ry + float(i) * (rh / 8.0f);
        const float sh = 2.05f;
        if (i == 0 || i == 1 || i == 4) {
            g.fillRect(rx, sy, rw * kBowlW[i], sh);
            continue;
        }
        if (i == 2 || i == 3) {
            g.fillRect(rx, sy, 8.2f, sh);
            g.fillRect(rx + rw * 0.62f, sy, rw * (kBowlW[i] - 0.62f), sh);
            continue;
        }
        g.fillRect(rx, sy, 8.2f, sh);
        const float legX = rx + 11.2f + float(i - 5) * 3.1f;
        g.fillRect(legX, sy, 8.4f, sh);
    }

    g.setColour(Palette::kSilverInk);
    g.setFont(look.displayBold(33.0f).withExtraKerningFactor(-0.02f));
    g.drawText("Roland", rx + rw + 7.0f, ry - 5.0f, 180.0f, 38.0f, juce::Justification::centredLeft, false);

    // Bold ultra-wide geometric JX-8P wordmark matching sm_015.jpg.
    g.setFont(look.displayBold(49.0f).withHorizontalScale(1.24f).withExtraKerningFactor(0.03f));
    g.drawText("JX-8P", rx - 1.0f, ry + 33.0f, area.getWidth(), 50.0f, juce::Justification::centredLeft, false);
#endif

    // Crisp vermilion-red POLYPHONIC SYNTHESIZER subtitle directly beneath JX-8P.
    g.setColour(Palette::kVermilion);
    g.setFont(look.semiCondensedBold(14.5f).withExtraKerningFactor(0.11f));
    g.drawText("POLYPHONIC SYNTHESIZER", area.getX() + 1.0f, area.getY() + 92.0f,
               area.getWidth() + 30.0f, 18.0f, juce::Justification::centredLeft, false);
}

void JX8PLook::drawPg800Emblem(juce::Graphics& g, juce::Rectangle<float> area, const JX8PLook& look) {
    // Authentic May 1985 Roland PG-800 top-right badge with red underline (Roland_PG800.jpg).
    const float x = area.getX();
    const float y = area.getY();

    // Small "▲ SYNTH" alignment mark above logo
    juce::Path tri;
    tri.addTriangle(x + 12.0f, y + 6.0f, x + 7.0f, y + 14.0f, x + 17.0f, y + 14.0f);
    g.setColour(Palette::kSilverInk);
    g.fillPath(tri);
    g.setFont(look.condensedBold(11.0f).withExtraKerningFactor(0.10f));
    g.drawText("SYNTH", x + 22.0f, y + 4.0f, 64.0f, 13.0f, juce::Justification::centredLeft, false);

#ifdef JX8P_TRADEMARK_FREE
    g.setColour(Palette::kSilverInk);
    g.setFont(look.displayBold(17.0f));
    g.drawText("OpenAM", x + 8.0f, y + 22.0f, 110.0f, 20.0f, juce::Justification::centredLeft, false);
#else
    g.setColour(Palette::kSilverInk);
    g.setFont(look.displayBold(18.0f));
    g.drawText("Roland", x + 8.0f, y + 22.0f, 100.0f, 20.0f, juce::Justification::centredLeft, false);
#endif

    g.setFont(look.displayBold(31.0f).withHorizontalScale(1.16f));
    g.drawText("PG-800", x + 74.0f, y + 15.0f, 190.0f, 34.0f, juce::Justification::centredLeft, false);

    g.setColour(Palette::kVermilion);
    g.fillRect(x + 8.0f, y + 51.0f, std::min(256.0f, area.getWidth() - 16.0f), 2.5f);

    g.setColour(Palette::kSilverInk.withAlpha(0.88f));
    g.setFont(look.semiCondensedBold(11.5f).withExtraKerningFactor(0.11f));
    g.drawText("SYNTHESIZER PROGRAMMER", x + 8.0f, y + 56.0f, 256.0f, 15.0f,
               juce::Justification::centredLeft, false);
}

void JX8PLook::drawRedSlitLed(juce::Graphics& g, juce::Rectangle<float> slit, bool lit) {
    // Recessed dark charcoal collar around the GL 5HD5 rectangular red slit LED.
    g.setColour(juce::Colour(0xff141517));
    g.fillRoundedRectangle(slit.expanded(1.4f, 1.2f), 1.6f);

    if (!lit) {
        g.setColour(Palette::kLedOff);
        g.fillRoundedRectangle(slit, 1.0f);
        g.setColour(juce::Colour(0x28ffffff));
        g.fillRect(slit.getX() + 1.0f, slit.getY() + 0.5f, slit.getWidth() - 2.0f, 0.8f);
        return;
    }

    // 3-tier optical bloom pass:
    // Tier 3: Wide crimson atmospheric spill softly tinting the membrane and top edge of the golden-yellow pad.
    const auto cx = slit.getCentreX();
    const auto cy = slit.getCentreY();
    {
        juce::ColourGradient spill(Palette::kLedSpill.withAlpha(0.42f), cx, cy,
                                   Palette::kLedSpill.withAlpha(0.0f), cx, cy + 16.5f, true);
        g.setGradientFill(spill);
        g.fillEllipse(cx - 17.0f, cy - 12.5f, 34.0f, 27.0f);
    }
    // Tier 2: Tight saturated ruby-red aura around the lens.
    {
        juce::ColourGradient aura(Palette::kLedRuby.withAlpha(0.82f), cx, cy,
                                  Palette::kLedRuby.withAlpha(0.0f), cx + 9.0f, cy, true);
        g.setGradientFill(aura);
        g.fillRoundedRectangle(slit.expanded(5.2f, 4.0f), 4.6f);
    }
    // Tier 1: Emissive ruby lens with incandescent hot pink-white core.
    g.setColour(Palette::kLedRuby);
    g.fillRoundedRectangle(slit, 1.0f);
    g.setColour(Palette::kLedCore.withAlpha(0.95f));
    g.fillRoundedRectangle(slit.reduced(1.3f, 0.7f), 0.7f);
}

void JX8PLook::drawSliderTroughAndCap(juce::Graphics& g, juce::Rectangle<float> area,
                                      float norm01, bool drawScaleTicks, bool compact,
                                      bool highlighted) {
    const float v = std::clamp(norm01, 0.0f, 1.0f);
    const float cx = area.getCentreX();
    const float trackTop = area.getY() + (compact ? 7.0f : 9.0f);
    const float trackBot = area.getBottom() - (compact ? 7.0f : 9.0f);
    const float trackH = std::max(12.0f, trackBot - trackTop);

    // Calibrated 10..5..0 white ladder ticks flanking the silver-rimmed trough.
    if (drawScaleTicks) {
        for (int i = 0; i <= 10; ++i) {
            const float ty = trackBot - (float(i) / 10.0f) * trackH;
            const bool major = (i == 0 || i == 5 || i == 10);
            const float tickLen = major ? 5.5f : 3.2f;
            g.setColour(Palette::kSilverInk.withAlpha(major ? 0.88f : 0.52f));
            g.fillRect(cx - 9.5f - tickLen, ty - 0.5f, tickLen, major ? 1.2f : 0.9f);
            g.fillRect(cx + 9.5f, ty - 0.5f, tickLen, major ? 1.2f : 0.9f);
        }
    }

    // Recessed silver-rimmed dark slot (matches sm_015 / Roland_PG800.jpg).
    const float slotW = compact ? 5.0f : 6.0f;
    const juce::Rectangle<float> slot(cx - slotW * 0.5f, trackTop - 2.0f, slotW, trackH + 4.0f);
    g.setColour(Palette::kTroughRim.withAlpha(0.68f));
    g.drawRoundedRectangle(slot.expanded(1.2f, 1.2f), 2.0f, 1.0f);
    g.setColour(Palette::kTroughDark);
    g.fillRoundedRectangle(slot, 1.5f);
    g.setColour(juce::Colour(0xff1b1d20));
    g.fillRect(cx - 0.8f, trackTop, 1.6f, trackH);

    // Grounded 11 o'clock cast shadow below & right of the thumb cap.
    const float capW = compact ? 15.0f : 18.0f;
    const float capH = compact ? 11.0f : 14.0f;
    const float capCy = trackBot - v * trackH;
    const juce::Rectangle<float> cap(cx - capW * 0.5f, capCy - capH * 0.5f, capW, capH);

    g.setColour(juce::Colour(0x78000000));
    g.fillRoundedRectangle(cap.translated(2.4f, 3.6f), 2.2f);
    g.setColour(juce::Colour(0x3a000000));
    g.fillRoundedRectangle(cap.translated(4.2f, 5.8f), 2.8f);

    // Matte-black sculpted Roland fader thumb cap with concave center finger dish.
    juce::ColourGradient capGrad(Palette::kCapTop, cap.getX(), cap.getY(),
                                 Palette::kCapDark, cap.getRight(), cap.getBottom(), false);
    g.setGradientFill(capGrad);
    g.fillRoundedRectangle(cap, 2.0f);

    // Concave saddle shadow band across middle of cap
    g.setColour(juce::Colour(0xff141619));
    g.fillRect(cap.getX() + 1.5f, capCy - 2.0f, cap.getWidth() - 3.0f, 4.0f);
    g.setColour(juce::Colour(0x32ffffff));
    g.fillRect(cap.getX() + 1.2f, cap.getY() + 0.8f, cap.getWidth() - 2.4f, 1.1f);
    g.setColour(highlighted ? Palette::kVfdEmerald.withAlpha(0.75f) : juce::Colour(0xff0b0c0e));
    g.drawRoundedRectangle(cap, 2.0f, highlighted ? 1.2f : 0.9f);

    // Authentic 1985 Roland vermilion-orange pip offset right-of-center (~75% X)!
    const float pipW = compact ? 3.2f : 3.8f;
    const float pipH = compact ? 2.4f : 2.8f;
    const float pipX = cap.getX() + cap.getWidth() * 0.72f - pipW * 0.5f;
    const float pipY = capCy - pipH * 0.5f;
    g.setColour(Palette::kSliderPip);
    g.fillRoundedRectangle(pipX, pipY, pipW, pipH, 0.6f);
    g.setColour(juce::Colour(0x55ffd0c0));
    g.fillRect(pipX + 0.4f, pipY + 0.3f, pipW - 0.8f, 0.7f);
}

void JX8PLook::drawDetentedSlideSwitch(juce::Graphics& g, juce::Rectangle<float> area,
                                       int numSteps, int currentStep,
                                       const char* const* stepLabels, const JX8PLook& look,
                                       bool highlighted) {
    const int steps = std::clamp(numSteps, 2, 4);
    const int active = std::clamp(currentStep, 0, steps - 1);
    const float slotX = area.getX() + 8.0f;
    const float slotW = 7.0f;
    const float trackTop = area.getY() + 6.0f;
    const float trackBot = area.getBottom() - 6.0f;
    const float trackH = std::max(16.0f, trackBot - trackTop);

    // Recessed vertical 15 mm slide switch trough
    const juce::Rectangle<float> trough(slotX - slotW * 0.5f, trackTop - 2.0f, slotW, trackH + 4.0f);
    g.setColour(Palette::kTroughRim.withAlpha(0.55f));
    g.drawRoundedRectangle(trough.expanded(1.0f, 1.0f), 1.6f, 0.9f);
    g.setColour(Palette::kTroughDark);
    g.fillRoundedRectangle(trough, 1.4f);

    // Detent tick marks + crisp silkscreen step labels right of the switch (bottom=0 .. top=steps-1)
    g.setFont(look.condensedBold(9.2f));
    for (int s = 0; s < steps; ++s) {
        const float norm = (steps > 1) ? float(s) / float(steps - 1) : 0.0f;
        const float y = trackBot - norm * trackH;
        g.setColour(Palette::kSilverInk.withAlpha(s == active ? 1.0f : 0.62f));
        g.fillRect(slotX + 5.5f, y - 0.5f, 3.8f, 1.0f);
        if (stepLabels != nullptr && stepLabels[s] != nullptr) {
            g.drawText(stepLabels[s], slotX + 11.0f, y - 6.0f, std::max(18.0f, area.getRight() - (slotX + 11.0f)),
                       12.0f, juce::Justification::centredLeft, false);
        }
    }

    // Small matte-black click switch nib with subtle top-left bevel and shadow
    const float activeNorm = (steps > 1) ? float(active) / float(steps - 1) : 0.0f;
    const float capY = trackBot - activeNorm * trackH;
    const juce::Rectangle<float> nib(slotX - 6.0f, capY - 4.2f, 12.0f, 8.4f);
    g.setColour(juce::Colour(0x70000000));
    g.fillRoundedRectangle(nib.translated(1.8f, 2.4f), 1.6f);
    juce::ColourGradient nibGrad(Palette::kCapTop, nib.getX(), nib.getY(),
                                 Palette::kCapDark, nib.getRight(), nib.getBottom(), false);
    g.setGradientFill(nibGrad);
    g.fillRoundedRectangle(nib, 1.6f);
    g.setColour(Palette::kSliderPip);
    g.fillRect(nib.getX() + 2.0f, capY - 0.7f, nib.getWidth() - 4.0f, 1.4f);
    g.setColour(highlighted ? Palette::kVfdEmerald.withAlpha(0.85f) : juce::Colour(0xff0b0c0e));
    g.drawRoundedRectangle(nib, 1.6f, highlighted ? 1.2f : 0.8f);
}

void JX8PLook::drawFlutedRotaryKnob(juce::Graphics& g, juce::Rectangle<float> area,
                                    float norm01, const JX8PLook& look, bool highlighted) {
    const float v = std::clamp(norm01, 0.0f, 1.0f);
    const float cx = area.getCentreX();
    const float cy = area.getCentreY();
    const float r = std::min(area.getWidth(), area.getHeight()) * 0.35f;

    constexpr float kStartAng = -2.3561945f; // -135 deg
    constexpr float kEndAng = 2.3561945f;    // +135 deg

    // Radial bipolar calibration ticks (-..0..+)
    for (int i = 0; i <= 10; ++i) {
        const float frac = float(i) / 10.0f;
        const float ang = kStartAng + frac * (kEndAng - kStartAng) - juce::MathConstants<float>::halfPi;
        const bool major = (i == 0 || i == 5 || i == 10);
        const float r0 = r + 2.8f;
        const float r1 = r + (major ? 6.8f : 4.6f);
        g.setColour(Palette::kSilverInk.withAlpha(major ? 0.92f : 0.55f));
        g.drawLine(cx + std::cos(ang) * r0, cy + std::sin(ang) * r0,
                   cx + std::cos(ang) * r1, cy + std::sin(ang) * r1, major ? 1.3f : 0.9f);
    }
    g.setColour(Palette::kSilverInk.withAlpha(0.75f));
    g.setFont(look.monoMedium(7.2f));
    g.drawText("-", juce::Rectangle<float>(cx - r - 8.5f, cy + r * 0.58f, 8.0f, 8.0f), juce::Justification::centred, false);
    g.drawText("+", juce::Rectangle<float>(cx + r + 0.5f, cy + r * 0.58f, 8.0f, 8.0f), juce::Justification::centred, false);

    // 11 o'clock cast shadow
    g.setColour(juce::Colour(0x7c000000));
    g.fillEllipse(cx - r + 2.8f, cy - r + 4.0f, r * 2.0f, r * 2.0f);

    // Outer fluted skirt
    g.setColour(juce::Colour(0xff141619));
    g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
    for (int f = 0; f < 16; ++f) {
        const float a = float(f) * (juce::MathConstants<float>::twoPi / 16.0f);
        const float shade = 0.5f + 0.5f * (std::cos(a) * kLightX + std::sin(a) * kLightY);
        g.setColour(juce::Colour::fromFloatRGBA(0.20f + 0.16f * shade, 0.21f + 0.16f * shade,
                                                0.23f + 0.16f * shade, 0.92f));
        g.drawLine(cx + std::cos(a) * (r * 0.76f), cy + std::sin(a) * (r * 0.76f),
                   cx + std::cos(a) * (r * 0.98f), cy + std::sin(a) * (r * 0.98f), 1.45f);
    }

    // Brushed dark charcoal cap face with subtle metallic bevel ring
    const float capR = r * 0.78f;
    juce::ColourGradient capGrad(juce::Colour(0xff464950), cx - capR * 0.55f, cy - capR * 0.65f,
                                 juce::Colour(0xff1c1e22), cx + capR * 0.65f, cy + capR * 0.65f, true);
    g.setGradientFill(capGrad);
    g.fillEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);
    g.setColour(highlighted ? Palette::kVfdEmerald.withAlpha(0.85f) : juce::Colour(0x42ffffff));
    g.drawEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f, highlighted ? 1.3f : 0.9f);

    // Crisp white Roland pointer line
    const float ang = kStartAng + v * (kEndAng - kStartAng) - juce::MathConstants<float>::halfPi;
    g.setColour(Palette::kSilverInk);
    g.drawLine(cx + std::cos(ang) * (capR * 0.14f), cy + std::sin(ang) * (capR * 0.14f),
               cx + std::cos(ang) * (capR * 0.92f), cy + std::sin(ang) * (capR * 0.92f), 2.3f);
}

void JX8PLook::drawMembranePad(juce::Graphics& g, juce::Rectangle<float> r,
                               juce::Colour fill, juce::Colour textCol,
                               const juce::String& line1, const juce::String& line2,
                               const juce::String& cornerGlyph, const JX8PLook& look,
                               bool pressed, bool activeRing, bool hovered) {
    // Tactile dome embossing on the flat 1985 Roland polycarbonate membrane overlay.
    const auto pad = pressed ? r.reduced(0.6f) : r;
    const juce::Colour topShade = pressed ? fill.darker(0.14f) : fill.brighter(0.09f);
    const juce::Colour botShade = pressed ? fill.darker(0.22f) : fill.darker(0.10f);

    // Subtle dark groove border surrounding each membrane dome
    g.setColour(juce::Colour(0xff1e2024));
    g.fillRoundedRectangle(r.expanded(0.8f), 2.2f);

    juce::ColourGradient dome(topShade, pad.getX(), pad.getY(),
                              botShade, pad.getRight(), pad.getBottom(), false);
    dome.addColour(0.42, fill);
    g.setGradientFill(dome);
    g.fillRoundedRectangle(pad, 1.8f);

    // Tactile satin highlight across upper-left rim (11 o'clock light)
    g.setColour(juce::Colour(pressed ? 0x10ffffff : 0x38ffffff));
    g.drawLine(pad.getX() + 1.5f, pad.getY() + 1.0f, pad.getRight() - 1.5f, pad.getY() + 1.0f, 1.0f);
    g.drawLine(pad.getX() + 1.0f, pad.getY() + 1.5f, pad.getX() + 1.0f, pad.getBottom() - 1.5f, 0.9f);
    g.setColour(juce::Colour(0x34000000));
    g.drawLine(pad.getX() + 1.5f, pad.getBottom() - 0.8f, pad.getRight() - 1.5f, pad.getBottom() - 0.8f, 1.0f);

    if (hovered || activeRing) {
        g.setColour(activeRing ? juce::Colour(0x661a2420) : juce::Colour(0x52ffffff));
        g.drawRoundedRectangle(pad.reduced(0.6f), 1.8f, activeRing ? 1.4f : 1.0f);
    }

    // Crisp vector symbols for special Roland membrane pads (COPY ▼/▲, PATCH CHAIN ◀/▶, ENTER ␣)
    g.setColour(textCol);
    if (line1 == "<" || line1 == ">") {
        const float cx = pad.getCentreX();
        const float cy = pad.getCentreY();
        const float dir = (line1 == ">") ? 1.0f : -1.0f;
        juce::Path tri;
        tri.addTriangle(cx - dir * 4.5f, cy - 4.8f, cx - dir * 4.5f, cy + 4.8f, cx + dir * 4.8f, cy);
        g.fillPath(tri);
    }
    if (line1 != "<" && line1 != ">") {
        const bool twoLines = line2.isNotEmpty();
        const bool copyDown = (line1 == "CART_DN");
        const bool copyUp   = (line1 == "CART_UP");
        if (copyDown || copyUp) {
            g.setFont(look.condensedBold(7.2f));
            g.drawText("CARTRIDGE", juce::Rectangle<float>(pad.getX() + 1.0f, pad.getY() + 2.5f, pad.getWidth() - 2.0f, 9.0f),
                       juce::Justification::centred, false);
            const float cx = pad.getCentreX();
            const float cy = pad.getCentreY();
            juce::Path arrow;
            if (copyDown) arrow.addTriangle(cx - 4.0f, cy - 2.2f, cx + 4.0f, cy - 2.2f, cx, cy + 3.2f);
            if (copyUp)   arrow.addTriangle(cx - 4.0f, cy + 3.0f, cx + 4.0f, cy + 3.0f, cx, cy - 2.6f);
            g.fillPath(arrow);
            g.drawText("MEMORY", juce::Rectangle<float>(pad.getX() + 1.0f, pad.getBottom() - 11.5f, pad.getWidth() - 2.0f, 9.0f),
                       juce::Justification::centred, false);
        }
        if (!copyDown && !copyUp) {
            const float fontH = twoLines ? 7.6f
                                         : (pad.getWidth() < 30.0f ? 10.6f
                                         : (line1.length() >= 9 ? 6.2f
                                         : (line1.length() >= 7 ? 7.4f : 8.6f)));
            g.setFont(look.condensedBold(fontH));
            if (!twoLines) {
                g.drawText(line1, pad.reduced(1.0f, 1.0f), juce::Justification::centred, false);
            }
            if (twoLines) {
                const float mid = pad.getCentreY();
                g.drawText(line1, juce::Rectangle<float>(pad.getX() + 1.0f, pad.getY() + 3.0f,
                                                         pad.getWidth() - 2.0f, mid - pad.getY() - 2.0f),
                           juce::Justification::centredBottom, false);
                g.drawText(line2, juce::Rectangle<float>(pad.getX() + 1.0f, mid,
                                                         pad.getWidth() - 2.0f, pad.getBottom() - mid - 3.0f),
                           juce::Justification::centredTop, false);
            }
        }
    }

    // Small Roland lower-right corner alpha/edit glyph (1..9, 0, A..V, W..Z, *, -, ',', or vector space-bracket)
    if (cornerGlyph == "SPACE") {
        const float sx = pad.getRight() - 10.5f;
        const float sy = pad.getBottom() - 6.0f;
        juce::Path sp;
        sp.startNewSubPath(sx, sy);
        sp.lineTo(sx, sy + 2.6f);
        sp.lineTo(sx + 6.5f, sy + 2.6f);
        sp.lineTo(sx + 6.5f, sy);
        g.setColour(textCol.withAlpha(0.78f));
        g.strokePath(sp, juce::PathStrokeType(1.1f));
        return;
    }
    if (cornerGlyph.isNotEmpty()) {
        g.setColour(textCol.withAlpha(0.74f));
        g.setFont(look.monoMedium(7.6f));
        g.drawText(cornerGlyph,
                   juce::Rectangle<float>(pad.getRight() - 12.0f, pad.getBottom() - 10.5f, 10.5f, 9.5f),
                   juce::Justification::centredRight, false);
    }
}

void JX8PLook::drawPopupMenuBackground(juce::Graphics& g, int width, int height) {
    const auto r = juce::Rectangle<float>(0.0f, 0.0f, float(width), float(height));
    g.setColour(juce::Colour(0xff1e1c1a));
    g.fillRoundedRectangle(r, 4.0f);
    g.setColour(Palette::kPewterHi.withAlpha(0.75f));
    g.drawRoundedRectangle(r.reduced(0.5f), 4.0f, 1.0f);
}

void JX8PLook::drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area,
                                 bool isSeparator, bool isActive, bool isHighlighted,
                                 bool isTicked, bool hasSubMenu,
                                 const juce::String& text, const juce::String& shortcutKeyText,
                                 const juce::Drawable*, const juce::Colour* textColour) {
    if (isSeparator) {
        auto sep = area.reduced(8, 0).withHeight(1).withCentre(area.getCentre());
        g.setColour(Palette::kPewterLow.withAlpha(0.7f));
        g.fillRect(sep);
        return;
    }

    auto r = area.reduced(3, 1);
    if (isHighlighted && isActive) {
        g.setColour(juce::Colour(0xff1b5140));
        g.fillRoundedRectangle(r.toFloat(), 3.0f);
    }

    const juce::Colour ink = !isActive ? Palette::kTopBarMuted.withAlpha(0.45f)
                           : (isHighlighted ? Palette::kVfdCore
                           : (textColour != nullptr ? *textColour : Palette::kTopBarInk));
    g.setColour(ink);

    // Checkmark indicator for "Lock Param" / selected items (zero padlock icons!)
    auto tickBox = r.removeFromLeft(18);
    if (isTicked) {
        juce::Path tick;
        const float cx = float(tickBox.getCentreX());
        const float cy = float(tickBox.getCentreY());
        tick.startNewSubPath(cx - 4.0f, cy);
        tick.lineTo(cx - 1.0f, cy + 3.2f);
        tick.lineTo(cx + 4.5f, cy - 3.5f);
        g.setColour(Palette::kVfdEmerald);
        g.strokePath(tick, juce::PathStrokeType(1.7f));
        g.setColour(ink);
    }

    // Submenu arrow clearance (14 px right gutter so chevron never crowds text).
    auto arrowArea = r.removeFromRight(14);
    if (hasSubMenu) {
        juce::Path tri;
        const float ax = float(arrowArea.getCentreX());
        const float ay = float(arrowArea.getCentreY());
        tri.addTriangle(ax - 2.5f, ay - 3.5f, ax - 2.5f, ay + 3.5f, ax + 3.0f, ay);
        g.fillPath(tri);
    }

    g.setFont(getPopupMenuFont());
    g.drawFittedText(text, r.reduced(2, 0), juce::Justification::centredLeft, 1);
    if (shortcutKeyText.isNotEmpty()) {
        g.setColour(Palette::kTopBarMuted);
        g.drawFittedText(shortcutKeyText, r.reduced(2, 0), juce::Justification::centredRight, 1);
    }
}

void JX8PLook::getIdealPopupMenuItemSize(const juce::String& text, bool isSeparator,
                                         int standardMenuItemHeight, int& idealWidth, int& idealHeight) {
    if (isSeparator) {
        idealWidth = 50;
        idealHeight = 8;
        return;
    }
    const auto font = getPopupMenuFont();
    juce::GlyphArrangement ga;
    ga.addLineOfText(font, text, 0.0f, 0.0f);
    idealHeight = std::max(24, standardMenuItemHeight);
    idealWidth = std::max(148, int(std::ceil(ga.getBoundingBox(0, -1, true).getWidth())) + 52);
}

void JX8PLook::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour& bg,
                                    bool highlighted, bool down) {
    const auto r = b.getLocalBounds().toFloat().reduced(0.5f);
    juce::Colour fill = bg;
    if (b.getToggleState()) fill = b.findColour(juce::TextButton::buttonOnColourId);
    if (down) fill = fill.darker(0.14f);
    if (!down && highlighted) fill = fill.brighter(0.12f);

    // Subtle 11 o'clock bevel gradient + shadow for physical hardware pushbuttons
    const bool isHardwareCap = (b.getButtonText() == "MANUAL" || b.getButtonText() == "WRITE");
    if (isHardwareCap) {
        g.setColour(juce::Colour(0x66000000));
        g.fillRoundedRectangle(r.translated(1.8f, 2.4f), 3.0f);
    }
    juce::ColourGradient grad(fill.brighter(0.10f), r.getX(), r.getY(),
                              fill.darker(0.10f), r.getX(), r.getBottom(), false);
    g.setGradientFill(grad);
    g.fillRoundedRectangle(r, 3.0f);
    g.setColour(juce::Colour(0x28ffffff));
    g.drawLine(r.getX() + 2.0f, r.getY() + 0.8f, r.getRight() - 2.0f, r.getY() + 0.8f, 0.9f);
    g.setColour(highlighted ? Palette::kSilverInk.withAlpha(0.55f) : Palette::kTopBarBorder.brighter(0.22f));
    g.drawRoundedRectangle(r, 3.0f, 0.9f);
}

void JX8PLook::drawComboBox(juce::Graphics& g, int width, int height, bool,
                            int, int, int, int, juce::ComboBox& box) {
    const auto r = juce::Rectangle<float>(0.5f, 0.5f, float(width) - 1.0f, float(height) - 1.0f);
    g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle(r, 3.0f);
    g.setColour(box.findColour(juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle(r, 3.0f, 0.9f);

    juce::Path arrow;
    const float ax = float(width) - 11.0f;
    const float ay = float(height) * 0.5f;
    arrow.addTriangle(ax - 3.5f, ay - 2.0f, ax + 3.5f, ay - 2.0f, ax, ay + 2.8f);
    g.setColour(Palette::kTopBarMuted);
    g.fillPath(arrow);
}

void JX8PLook::drawCornerResizer(juce::Graphics& g, int w, int h, bool isMouseOver, bool isMouseDragging) {
    const juce::Colour c = (isMouseOver || isMouseDragging) ? Palette::kVfdEmerald : Palette::kSilverInk.withAlpha(0.45f);
    g.setColour(c);
    for (int i = 0; i < 3; ++i) {
        const float off = float(i) * 4.0f + 3.0f;
        g.drawLine(float(w) - off, float(h) - 2.0f, float(w) - 2.0f, float(h) - off, 1.3f);
    }
}

juce::Font JX8PLook::getTextButtonFont(juce::TextButton&, int buttonHeight) {
    return semiCondensedBold(std::clamp(float(buttonHeight) * 0.56f, 10.5f, 13.0f));
}

juce::Font JX8PLook::getComboBoxFont(juce::ComboBox&) {
    return displayMedium(12.0f);
}

juce::Font JX8PLook::getPopupMenuFont() {
    return displayMedium(13.0f);
}

} // namespace jx8p_ui
