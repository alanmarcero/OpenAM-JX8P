/* SPDX-License-Identifier: MPL-2.0 */
#include "ui/KeyboardView.h"
#include <algorithm>
#include <cmath>

namespace jx8p_ui {

namespace {
// Optical staggered black-key offsets per pitch class (OpenAM-SP SHIFT[12] standard).
constexpr float kBlackShift[12] = {
    0.0f, -0.07f, 0.0f, +0.07f, 0.0f, 0.0f, -0.09f, 0.0f, 0.0f, +0.09f, 0.0f, 0.0f
};
} // namespace

KeyboardView::KeyboardView(const JX8PLook& look) : look_(look) {
    setOpaque(true);
    setTitle("61-Key Velocity Keybed (C2-C7)");
}

KeyboardView::~KeyboardView() {
    releaseMouseNote();
}

bool KeyboardView::isBlackNote(int midiNote) noexcept {
    const int pc = ((midiNote % 12) + 12) % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

int KeyboardView::whiteIndexBefore(int midiNote) noexcept {
    int count = 0;
    for (int n = kFirstNote; n < midiNote; ++n) {
        if (!isBlackNote(n)) ++count;
    }
    return count;
}

void KeyboardView::setActiveNotes(const std::array<bool, 128>& notes) {
    if (activeNotes_ == notes) return;
    activeNotes_ = notes;
    repaint();
}

void KeyboardView::releaseMouseNote() {
    if (mouseNote_ < 0) return;
    const int oldNote = mouseNote_;
    mouseNote_ = -1;
    activeNotes_[size_t(oldNote)] = false;
    if (onNoteEvent) onNoteEvent(oldNote, 0);
    if (pressureSent_ && onAftertouchDrag) onAftertouchDrag(0.0f);
    pressureSent_ = false;
    repaint();
}

juce::Rectangle<float> KeyboardView::keyBoundsForNote(int midiNote) const noexcept {
    if (midiNote < kFirstNote || midiNote > kLastNote) return {};
    const auto b = getLocalBounds().toFloat();
    constexpr float kFeltH = 8.0f;
    const float keyTop = b.getY() + kFeltH;
    const float keyH = std::max(40.0f, b.getHeight() - kFeltH - 4.0f);
    const float ww = b.getWidth() / float(kWhiteKeys);

    if (!isBlackNote(midiNote)) {
        const int wi = whiteIndexBefore(midiNote);
        return { b.getX() + float(wi) * ww, keyTop, ww, keyH };
    }

    const int wi = whiteIndexBefore(midiNote);
    const float bw = ww * 0.62f;
    const float bh = keyH * 0.625f;
    const int pc = midiNote % 12;
    const float bx = b.getX() + float(wi) * ww - bw * 0.5f + kBlackShift[pc] * ww;
    return { bx, keyTop, bw, bh };
}

int KeyboardView::hitTestNote(juce::Point<float> p) const noexcept {
    const auto b = getLocalBounds().toFloat();
    if (!b.contains(p)) return -1;

    // Check elevated black keys first so overlapping boundary hits always resolve accurately.
    for (int n = kFirstNote; n <= kLastNote; ++n) {
        if (!isBlackNote(n)) continue;
        if (keyBoundsForNote(n).contains(p)) return n;
    }
    for (int n = kFirstNote; n <= kLastNote; ++n) {
        if (isBlackNote(n)) continue;
        if (keyBoundsForNote(n).contains(p)) return n;
    }
    return -1;
}

int KeyboardView::velocityForPoint(int midiNote, juce::Point<float> p) const noexcept {
    const auto kr = keyBoundsForNote(midiNote);
    if (kr.getHeight() <= 1.0f) return 100;
    const float frac = std::clamp((p.y - kr.getY()) / kr.getHeight(), 0.0f, 1.0f);
    return std::clamp(int(std::lround(44.0f + frac * 83.0f)), 44, 127);
}

void KeyboardView::paint(juce::Graphics& g) {
    const auto b = getLocalBounds().toFloat();
    g.fillAll(juce::Colour(0xff0b0c0e));

    // Authentic 1985 JX-8P DARK BLACK dust felt under pewter overhang (NO crimson felt!).
    constexpr float kFeltH = 8.0f;
    g.setColour(Palette::kBlackFelt);
    g.fillRect(b.getX(), b.getY(), b.getWidth(), kFeltH);
    juce::ColourGradient feltShade(juce::Colour(0x9a000000), b.getX(), b.getY(),
                                   juce::Colour(0x00000000), b.getX(), b.getY() + kFeltH, false);
    g.setGradientFill(feltShade);
    g.fillRect(b.getX(), b.getY(), b.getWidth(), kFeltH);

    // 1) Sculpted warm ivory white keys
    for (int n = kFirstNote; n <= kLastNote; ++n) {
        if (isBlackNote(n)) continue;
        const auto kr = keyBoundsForNote(n);
        const bool down = activeNotes_[size_t(n)] || (n == mouseNote_);
        const auto body = kr.reduced(0.65f, 0.0f).withTrimmedBottom(down ? 1.0f : 3.0f);

        juce::ColourGradient ivory(
            down ? juce::Colour(0xffddd8ce) : juce::Colour(0xfff5f3ec),
            body.getX(), body.getY(),
            down ? juce::Colour(0xffccc6ba) : juce::Colour(0xffe7e3d9),
            body.getX(), body.getBottom(), false);
        ivory.addColour(0.10, down ? juce::Colour(0xffd6d1c7) : juce::Colour(0xfffaf8f2));
        g.setGradientFill(ivory);
        g.fillRoundedRectangle(body, 2.0f);

        // Top cast shadow under dark black dust felt overhang
        juce::ColourGradient topSh(juce::Colour(down ? 0x62000000 : 0x42000000), body.getX(), body.getY(),
                                   juce::Colour(0x00000000), body.getX(), body.getY() + 14.0f, false);
        g.setGradientFill(topSh);
        g.fillRect(body.getX(), body.getY(), body.getWidth(), 14.0f);

        // Front lip thickness
        g.setColour(down ? juce::Colour(0xff8e897f) : juce::Colour(0xffb5b0a5));
        g.fillRect(body.getX() + 0.5f, body.getBottom() - 3.0f, body.getWidth() - 1.0f, 3.0f);

        // Subtle emerald/amber active-key indicator lip (never solid neon fill!).
        if (down) {
            g.setColour(Palette::kVfdEmerald.withAlpha(0.88f));
            g.fillRoundedRectangle(body.getX() + 3.0f, body.getBottom() - 8.5f, body.getWidth() - 6.0f, 3.6f, 1.5f);
        }

        // Subtle octave C markers
        if (n % 12 == 0) {
            g.setColour(juce::Colour(0x55403d38));
            g.setFont(look_.monoMedium(8.5f));
            const int oct = (n / 12) - 1;
            g.drawText("C" + juce::String(oct), body.getX(), body.getBottom() - 21.0f,
                       body.getWidth(), 11.0f, juce::Justification::centred, false);
        }

        // Inter-key divider shadow
        g.setColour(juce::Colour(0xff2a2926));
        g.drawRect(body, 0.7f);
    }

    // 2) Glossy beveled ebony black keys with 11 o'clock cast shadows onto adjacent white keys
    for (int n = kFirstNote; n <= kLastNote; ++n) {
        if (!isBlackNote(n)) continue;
        const auto kr = keyBoundsForNote(n);
        const bool down = activeNotes_[size_t(n)] || (n == mouseNote_);

        // Grounded 11 o'clock shadow falling down-right onto the white keys
        g.setColour(juce::Colour(down ? 0x38000000 : 0x58000000));
        g.fillRoundedRectangle(kr.translated(2.4f, 3.4f), 2.2f);

        // Side skirt
        g.setColour(juce::Colour(0xff0c0e11));
        g.fillRoundedRectangle(kr, 2.2f);

        // Raised glossy ebony keytop
        const auto topFace = kr.reduced(2.0f, 1.5f).withTrimmedBottom(down ? 4.5f : 9.0f);
        juce::ColourGradient ebony(
            down ? juce::Colour(0xff23262c) : juce::Colour(0xff383c44),
            topFace.getX(), topFace.getY(),
            down ? juce::Colour(0xff14161a) : juce::Colour(0xff1a1c21),
            topFace.getRight(), topFace.getBottom(), false);
        g.setGradientFill(ebony);
        g.fillRoundedRectangle(topFace, 1.6f);

        // Crisp 11 o'clock left-top specular highlight on glossy ebony
        g.setColour(juce::Colour(down ? 0x16ffffff : 0x36ffffff));
        g.fillRect(topFace.getX() + 1.0f, topFace.getY() + 1.0f, topFace.getWidth() * 0.42f, 1.2f);
        g.fillRect(topFace.getX() + 0.8f, topFace.getY() + 1.0f, 1.0f, topFace.getHeight() * 0.78f);

        // Sloped front nose of black key
        const auto nose = juce::Rectangle<float>(topFace.getX(), topFace.getBottom(),
                                                 topFace.getWidth(), kr.getBottom() - topFace.getBottom() - 1.5f);
        juce::ColourGradient noseGrad(juce::Colour(0xff181a1f), nose.getX(), nose.getY(),
                                      juce::Colour(0xff2f333a), nose.getX(), nose.getBottom(), false);
        g.setGradientFill(noseGrad);
        g.fillRoundedRectangle(nose, 1.2f);

        if (down) {
            g.setColour(Palette::kVfdEmerald.withAlpha(0.92f));
            g.fillRoundedRectangle(topFace.getX() + 2.0f, topFace.getBottom() - 5.0f,
                                   topFace.getWidth() - 4.0f, 3.0f, 1.2f);
        }
    }
}

void KeyboardView::mouseDown(const juce::MouseEvent& e) {
    if (isMenuTrigger(e)) return;
    const int n = hitTestNote(e.position);
    if (n < 0) return;
    pressStartY_ = e.position.y;
    const int vel = velocityForPoint(n, e.position);
    mouseNote_ = n;
    activeNotes_[size_t(n)] = true;
    if (onNoteEvent) onNoteEvent(n, vel);
    repaint();
}

void KeyboardView::mouseDrag(const juce::MouseEvent& e) {
    if (isMenuTrigger(e)) return;
    const int n = hitTestNote(e.position);
    if (n < 0) {
        // Off-keybed glissando release so dragging outside never strands a note.
        releaseMouseNote();
        return;
    }
    if (n != mouseNote_) {
        if (mouseNote_ >= 0) {
            const int prev = mouseNote_;
            activeNotes_[size_t(prev)] = false;
            if (onNoteEvent) onNoteEvent(prev, 0);
        }
        mouseNote_ = n;
        pressStartY_ = e.position.y;
        const int vel = velocityForPoint(n, e.position);
        activeNotes_[size_t(n)] = true;
        if (onNoteEvent) onNoteEvent(n, vel);
        repaint();
        return;
    }
    // Optional vertical drag aftertouch expression while holding the same key.
    if (onAftertouchDrag && std::abs(e.position.y - pressStartY_) > 8.0f) {
        const float delta = std::clamp((e.position.y - pressStartY_) / 70.0f, 0.0f, 1.0f);
        onAftertouchDrag(delta);
        pressureSent_ = true;
    }
}

void KeyboardView::mouseUp(const juce::MouseEvent& e) {
    if (e.mods.isRightButtonDown() && !e.mods.isLeftButtonDown()) return;
    releaseMouseNote();
}

} // namespace jx8p_ui
