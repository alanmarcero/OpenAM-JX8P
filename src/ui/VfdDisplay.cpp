/* SPDX-License-Identifier: MPL-2.0 */
#include "ui/VfdDisplay.h"
#include "ui/JX8PLook.h"
#include <algorithm>
#include <cctype>

namespace jx8p_ui {

namespace {
// 14-segment bit assignments (A..N):
//  0:A(top)   1:B(top-R)   2:C(bot-R)  3:D(bot)    4:E(bot-L)  5:F(top-L)
//  6:G1(mid-L) 7:G2(mid-R) 8:H(diag-TL) 9:I(vert-T) 10:J(diag-TR)
// 11:K(diag-BL) 12:L(vert-B) 13:M(diag-BR)
constexpr uint16_t kSegA  = 1u << 0;
constexpr uint16_t kSegB  = 1u << 1;
constexpr uint16_t kSegC  = 1u << 2;
constexpr uint16_t kSegD  = 1u << 3;
constexpr uint16_t kSegE  = 1u << 4;
constexpr uint16_t kSegF  = 1u << 5;
constexpr uint16_t kSegG1 = 1u << 6;
constexpr uint16_t kSegG2 = 1u << 7;
constexpr uint16_t kSegH  = 1u << 8;
constexpr uint16_t kSegI  = 1u << 9;
constexpr uint16_t kSegJ  = 1u << 10;
constexpr uint16_t kSegK  = 1u << 11;
constexpr uint16_t kSegL  = 1u << 12;
constexpr uint16_t kSegM  = 1u << 13;
constexpr uint16_t kAll14 = 0x3FFFu;
} // namespace

VfdDisplay::VfdDisplay() {
    setOpaque(false);
    setInterceptsMouseClicks(false, false);
    setText("  C01 BA JP08 02");
}

void VfdDisplay::setState(const char chars[16], const bool blink[16], int cursorCol, bool cursorBlink) {
    bool changed = (cursorCol_ != cursorCol) || (cursorBlink_ != cursorBlink);
    for (size_t i = 0; i < 16; ++i) {
        const char c = (chars[i] >= 0x20 && chars[i] < 0x7F) ? chars[i] : ' ';
        if (chars_[i] != c || blink_[i] != blink[i]) changed = true;
        chars_[i] = c;
        blink_[i] = blink[i];
    }
    cursorCol_ = cursorCol;
    cursorBlink_ = cursorBlink;
    if (changed) repaint();
}

void VfdDisplay::setText(const juce::String& text16) {
    char buf[16];
    bool bl[16]{};
    std::memset(buf, ' ', 16);
    const int n = std::min(16, text16.length());
    for (int i = 0; i < n; ++i) buf[i] = char(text16[i] & 0x7F);
    setState(buf, bl, 0, false);
}

void VfdDisplay::setBlinkPhase(bool phaseOn) {
    if (blinkPhaseOn_ == phaseOn) return;
    blinkPhaseOn_ = phaseOn;
    bool anyBlink = cursorBlink_;
    for (bool b : blink_) {
        if (b) anyBlink = true;
    }
    if (anyBlink) repaint();
}

juce::String VfdDisplay::currentText() const {
    return juce::String::fromUTF8(chars_.data(), 16);
}

uint16_t VfdDisplay::glyphMask14(char ch) noexcept {
    // Roland JX-8P VFD envelope polarity symbols (normal 'j' and inverted 'k').
    if (ch == 'j') return kSegK | kSegJ | kSegM;
    if (ch == 'k') return kSegH | kSegK | kSegM;

    const char u = char(std::toupper(static_cast<unsigned char>(ch)));
    switch (u) {
        case ' ': return 0;
        case '0': return kSegA | kSegB | kSegC | kSegD | kSegE | kSegF | kSegJ | kSegK;
        case '1': return kSegB | kSegC | kSegJ;
        case '2': return kSegA | kSegB | kSegG1 | kSegG2 | kSegE | kSegD;
        case '3': return kSegA | kSegB | kSegG2 | kSegC | kSegD;
        case '4': return kSegF | kSegG1 | kSegG2 | kSegB | kSegC;
        case '5': return kSegA | kSegF | kSegG1 | kSegM | kSegD;
        case '6': return kSegA | kSegF | kSegE | kSegD | kSegC | kSegG1 | kSegG2;
        case '7': return kSegA | kSegB | kSegC;
        case '8': return kSegA | kSegB | kSegC | kSegD | kSegE | kSegF | kSegG1 | kSegG2;
        case '9': return kSegA | kSegB | kSegC | kSegD | kSegF | kSegG1 | kSegG2;
        case 'A': return kSegA | kSegB | kSegC | kSegE | kSegF | kSegG1 | kSegG2;
        case 'B': return kSegA | kSegB | kSegC | kSegD | kSegI | kSegL | kSegG2;
        case 'C': return kSegA | kSegF | kSegE | kSegD;
        case 'D': return kSegA | kSegB | kSegC | kSegD | kSegI | kSegL;
        case 'E': return kSegA | kSegF | kSegE | kSegD | kSegG1 | kSegG2;
        case 'F': return kSegA | kSegF | kSegE | kSegG1;
        case 'G': return kSegA | kSegF | kSegE | kSegD | kSegC | kSegG2;
        case 'H': return kSegF | kSegE | kSegB | kSegC | kSegG1 | kSegG2;
        case 'I': return kSegA | kSegD | kSegI | kSegL;
        case 'J': return kSegB | kSegC | kSegD | kSegE;
        case 'K': return kSegF | kSegE | kSegG1 | kSegJ | kSegM;
        case 'L': return kSegF | kSegE | kSegD;
        case 'M': return kSegF | kSegE | kSegB | kSegC | kSegH | kSegJ;
        case 'N': return kSegF | kSegE | kSegB | kSegC | kSegH | kSegM;
        case 'O': return kSegA | kSegB | kSegC | kSegD | kSegE | kSegF;
        case 'P': return kSegA | kSegB | kSegF | kSegE | kSegG1 | kSegG2;
        case 'Q': return kSegA | kSegB | kSegC | kSegD | kSegE | kSegF | kSegM;
        case 'R': return kSegA | kSegB | kSegF | kSegE | kSegG1 | kSegG2 | kSegM;
        case 'S': return kSegA | kSegF | kSegG1 | kSegG2 | kSegC | kSegD;
        case 'T': return kSegA | kSegI | kSegL;
        case 'U': return kSegF | kSegE | kSegD | kSegC | kSegB;
        case 'V': return kSegF | kSegE | kSegK | kSegJ;
        case 'W': return kSegF | kSegE | kSegB | kSegC | kSegK | kSegM;
        case 'X': return kSegH | kSegJ | kSegK | kSegM;
        case 'Y': return kSegH | kSegJ | kSegL;
        case 'Z': return kSegA | kSegJ | kSegK | kSegD;
        case '-': return kSegG1 | kSegG2;
        case '+': return kSegG1 | kSegG2 | kSegI | kSegL;
        case '/': return kSegK | kSegJ;
        case '\\': return kSegH | kSegM;
        case '*': return kSegG1 | kSegG2 | kSegI | kSegL | kSegH | kSegJ | kSegK | kSegM;
        case '.': return kSegL;
        case ',': return kSegK;
        case ':': return kSegI | kSegL;
        case '=': return kSegG1 | kSegG2 | kSegD;
        case '_': return kSegD;
        case '\'': return kSegI;
        case '[': return kSegA | kSegF | kSegE | kSegD;
        case ']': return kSegA | kSegB | kSegC | kSegD;
        case '<': return kSegJ | kSegM;
        case '>': return kSegH | kSegK;
        case '!': return kSegB | kSegC;
        case '?': return kSegA | kSegB | kSegG2 | kSegL;
        default: return kSegG1 | kSegG2;
    }
}

void VfdDisplay::add14SegmentPaths(juce::Path& p, uint16_t mask,
                                   float x, float y, float w, float h, float slant) {
    // NEC FIP16A5 right-slanted geometry (~9 degrees).
    auto pt = [&](float nx, float ny) -> juce::Point<float> {
        return { x + nx * w + (1.0f - ny) * slant, y + ny * h };
    };
    const auto tl = pt(0.08f, 0.04f);
    const auto tc = pt(0.50f, 0.04f);
    const auto tr = pt(0.92f, 0.04f);
    const auto ml = pt(0.08f, 0.50f);
    const auto mc = pt(0.50f, 0.50f);
    const auto mr = pt(0.92f, 0.50f);
    const auto bl = pt(0.08f, 0.96f);
    const auto bc = pt(0.50f, 0.96f);
    const auto br = pt(0.92f, 0.96f);

    auto seg = [&](uint16_t bit, juce::Point<float> a, juce::Point<float> b) {
        if ((mask & bit) == 0) return;
        const auto d = b - a;
        const float len = std::hypot(d.x, d.y);
        if (len < 1.0f) return;
        const float inset = std::min(1.1f, len * 0.14f);
        const auto u = d / len;
        p.startNewSubPath(a + u * inset);
        p.lineTo(b - u * inset);
    };

    seg(kSegA,  tl, tr);
    seg(kSegB,  tr, mr);
    seg(kSegC,  mr, br);
    seg(kSegD,  bl, br);
    seg(kSegE,  ml, bl);
    seg(kSegF,  tl, ml);
    seg(kSegG1, ml, mc);
    seg(kSegG2, mc, mr);
    seg(kSegH,  pt(0.18f, 0.14f), pt(0.45f, 0.44f));
    seg(kSegI,  tc, mc);
    seg(kSegJ,  pt(0.82f, 0.14f), pt(0.55f, 0.44f));
    seg(kSegK,  pt(0.18f, 0.86f), pt(0.45f, 0.56f));
    seg(kSegL,  mc, bc);
    seg(kSegM,  pt(0.82f, 0.86f), pt(0.55f, 0.56f));
}

void VfdDisplay::paint(juce::Graphics& g) {
    const auto bounds = getLocalBounds().toFloat();

    // Flush smoked jet-black acrylic window inset seamlessly into the satin pewter deck (zero protruding bezel!).
    g.setColour(Palette::kSeamDark);
    g.fillRoundedRectangle(bounds, 3.0f);
    g.setColour(Palette::kVfdGlass);
    g.fillRoundedRectangle(bounds.reduced(1.2f), 2.2f);

    // Subtle interior glass cavity recessed behind the smoked acrylic.
    const auto cavity = bounds.reduced(5.0f, 6.0f);
    juce::ColourGradient cavGrad(Palette::kVfdCavity.brighter(0.05f), cavity.getX(), cavity.getY(),
                                 Palette::kVfdGlass, cavity.getX(), cavity.getBottom(), false);
    g.setGradientFill(cavGrad);
    g.fillRoundedRectangle(cavity, 2.0f);

    const float padX = 14.0f;
    const float innerW = std::max(80.0f, cavity.getWidth() - padX * 2.0f);
    const float cellW = innerW / 16.0f;
    const float glyphW = cellW * 0.72f;
    const float glyphH = std::clamp(cavity.getHeight() * 0.58f, 18.0f, 32.0f);
    const float glyphY = cavity.getCentreY() - glyphH * 0.5f;
    const float slant = glyphH * 0.14f;

    juce::Path unlitPaths;
    juce::Path litPaths;
    std::array<float, 16> litX{};
    int litCount = 0;

    for (int i = 0; i < 16; ++i) {
        const float cx = cavity.getX() + padX + float(i) * cellW + (cellW - glyphW) * 0.5f;
        add14SegmentPaths(unlitPaths, kAll14, cx, glyphY, glyphW, glyphH, slant);

        const bool hiddenByBlink = blink_[size_t(i)] && !blinkPhaseOn_;
        const uint16_t mask = hiddenByBlink ? uint16_t(0) : glyphMask14(chars_[size_t(i)]);
        if (mask != 0) {
            add14SegmentPaths(litPaths, mask, cx, glyphY, glyphW, glyphH, slant);
            litX[size_t(litCount++)] = cx + glyphW * 0.5f;
        }
    }

    // Faint unlit vacuum-tube phosphor grid (zero "8" ghost boxes!).
    g.setColour(Palette::kVfdUnlit.withAlpha(0.55f));
    g.strokePath(unlitPaths, juce::PathStrokeType(1.35f, juce::PathStrokeType::mitered,
                                                  juce::PathStrokeType::rounded));

    // Authentic NEC FIP16A5 warm horizontal cathode filament wires spanning the tube.
    g.setColour(juce::Colour(0x1680ffd8));
    g.fillRect(cavity.getX() + 4.0f, glyphY + glyphH * 0.28f, cavity.getWidth() - 8.0f, 0.7f);
    g.fillRect(cavity.getX() + 4.0f, glyphY + glyphH * 0.72f, cavity.getWidth() - 8.0f, 0.7f);

    if (litCount > 0) {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(cavity.toNearestInt());

        // Tier 3 (Atmospheric Tube Cavity Spill): wide emerald halo illuminating the cavity interior & glass rim.
        for (int k = 0; k < litCount; ++k) {
            const float gx = litX[size_t(k)];
            const float gy = cavity.getCentreY();
            juce::ColourGradient spill(Palette::kVfdSpill.withAlpha(0.22f), gx, gy,
                                       Palette::kVfdSpill.withAlpha(0.0f), gx, gy + 26.0f, true);
            g.setGradientFill(spill);
            g.fillEllipse(gx - 26.0f, gy - 26.0f, 52.0f, 52.0f);
        }

        // Tier 2 (Saturated Emerald Phosphor Aura): layered glowing phosphor strokes.
        g.setColour(Palette::kVfdEmerald.withAlpha(0.22f));
        g.strokePath(litPaths, juce::PathStrokeType(8.2f, juce::PathStrokeType::curved,
                                                    juce::PathStrokeType::rounded));
        g.setColour(Palette::kVfdEmerald.withAlpha(0.48f));
        g.strokePath(litPaths, juce::PathStrokeType(4.6f, juce::PathStrokeType::curved,
                                                    juce::PathStrokeType::rounded));
        g.setColour(Palette::kVfdEmerald.withAlpha(0.92f));
        g.strokePath(litPaths, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved,
                                                    juce::PathStrokeType::rounded));

        // Tier 1 (Incandescent Filament Core): crisp pale-mint hot center inside every lit segment.
        g.setColour(Palette::kVfdCore.withAlpha(0.94f));
        g.strokePath(litPaths, juce::PathStrokeType(1.1f, juce::PathStrokeType::curved,
                                                    juce::PathStrokeType::rounded));

        // Subtle feathered radial phosphor reflection along the lower smoked-glass cavity lip.
        const float bounceCx = cavity.getCentreX() + 18.0f;
        const float bounceCy = cavity.getBottom() - 1.0f;
        juce::ColourGradient floorBounce(Palette::kVfdEmerald.withAlpha(0.15f), bounceCx, bounceCy,
                                         Palette::kVfdEmerald.withAlpha(0.0f), bounceCx + 150.0f, bounceCy, true);
        g.setGradientFill(floorBounce);
        g.fillEllipse(bounceCx - 155.0f, bounceCy - 14.0f, 310.0f, 26.0f);
    }

    // Active edit cursor underline (if firmware enables cursorBlink).
    if (cursorBlink_ && blinkPhaseOn_ && cursorCol_ >= 0 && cursorCol_ < 16) {
        const float cx = cavity.getX() + padX + float(cursorCol_) * cellW + (cellW - glyphW) * 0.5f;
        const float cy = glyphY + glyphH + 4.5f;
        g.setColour(Palette::kVfdEmerald.withAlpha(0.45f));
        g.fillRoundedRectangle(cx - 2.0f, cy - 1.5f, glyphW + 4.0f, 4.5f, 2.0f);
        g.setColour(Palette::kVfdCore);
        g.fillRect(cx, cy, glyphW, 1.8f);
    }

    // Subtle 11 o'clock diagonal smoked-acrylic glass reflection + flush edge rim.
    juce::ColourGradient gloss(juce::Colour(0x1affffff), bounds.getX() + 18.0f, bounds.getY(),
                               juce::Colour(0x00ffffff), bounds.getX() + bounds.getWidth() * 0.55f,
                               bounds.getBottom() * 0.88f, false);
    gloss.addColour(0.38, juce::Colour(0x0bffffff));
    g.setGradientFill(gloss);
    g.fillRoundedRectangle(bounds.reduced(1.5f), 2.0f);

    g.setColour(juce::Colour(0x28ffffff));
    g.drawLine(bounds.getX() + 2.0f, bounds.getBottom() - 0.8f,
               bounds.getRight() - 2.0f, bounds.getBottom() - 0.8f, 0.9f);
}

} // namespace jx8p_ui
