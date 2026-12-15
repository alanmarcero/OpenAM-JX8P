/* SPDX-License-Identifier: MPL-2.0 */
#include "ui/VfdDisplay.h"

VfdDisplay::VfdDisplay() {
    std::memcpy(chars_, "LOAD JX-8P ROM  ", 16);
    std::memset(blink_, 0, sizeof(blink_));
}

void VfdDisplay::update(const char chars[16], const bool blink[16],
                        int cursorCol, bool cursorBlink, bool romLoaded) {
    std::memcpy(chars_, chars, 16);
    std::memcpy(blink_, blink, 16);
    cursorCol_   = cursorCol;
    cursorBlink_ = cursorBlink;
    romLoaded_   = romLoaded;
    repaint();
}

void VfdDisplay::tickBlinkPhase() {
    if (++blinkDiv_ >= 10) {
        blinkDiv_ = 0;
        blinkOn_ = !blinkOn_;
        repaint();
    }
}

void VfdDisplay::drawEnvelopeGlyph(juce::Graphics& g, juce::Rectangle<float> cell, bool inverted) {
    auto r = cell.reduced(cell.getWidth() * 0.22f, cell.getHeight() * 0.24f);
    juce::Path p;
    if (!inverted) {
        p.startNewSubPath(r.getX(), r.getBottom());
        p.lineTo(r.getX() + r.getWidth() * 0.35f, r.getY());
        p.lineTo(r.getX() + r.getWidth() * 0.70f, r.getCentreY());
        p.lineTo(r.getRight(), r.getBottom());
    } else {
        p.startNewSubPath(r.getX(), r.getY());
        p.lineTo(r.getX() + r.getWidth() * 0.35f, r.getBottom());
        p.lineTo(r.getX() + r.getWidth() * 0.70f, r.getCentreY());
        p.lineTo(r.getRight(), r.getY());
    }
    g.setColour(juce::Colour(0xff2af5b5).withAlpha(0.32f));
    g.strokePath(p, juce::PathStrokeType(4.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
    g.setColour(juce::Colour(0xff72ffe0));
    g.strokePath(p, juce::PathStrokeType(1.8f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
}

void VfdDisplay::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();

    // Recessed brushed gunmetal outer bezel
    g.setColour(juce::Colour(0xff080b0d));
    g.fillRoundedRectangle(r, 5.0f);
    g.setColour(juce::Colour(0xff38404b));
    g.drawRoundedRectangle(r.reduced(0.5f), 5.0f, 1.0f);

    // Inner smoked teal-black VFD vacuum glass cavity
    auto glass = r.reduced(3.5f, 3.5f);
    juce::ColourGradient bg(juce::Colour(0xff04100d), glass.getTopLeft(),
                            juce::Colour(0xff071b16), glass.getBottomLeft(), false);
    g.setGradientFill(bg);
    g.fillRoundedRectangle(glass, 3.5f);

    // Subtle inner top drop shadow from bezel
    juce::ColourGradient topShade(juce::Colours::black.withAlpha(0.65f), glass.getTopLeft(),
                                  juce::Colours::transparentBlack, glass.getTopLeft().translated(0, 10.0f), false);
    g.setGradientFill(topShade);
    g.fillRoundedRectangle(glass.withHeight(12.0f), 3.0f);

    // Bottom subtle column legend bar inside glass
    auto legendBar = glass.removeFromBottom(11.0f).reduced(8.0f, 0.0f);
    auto inner = glass.reduced(8.0f, 3.0f);
    float cellW = inner.getWidth() / 16.0f;

    // Subtle horizontal cathode heater filament lines across VFD tube
    g.setColour(juce::Colour(0xff3cf5c4).withAlpha(0.035f));
    for (float fy = inner.getY() + 3.0f; fy < inner.getBottom(); fy += 3.0f) {
        g.drawHorizontalLine(int(fy), inner.getX(), inner.getRight());
    }

    auto font = juce::FontOptions(juce::Font::getDefaultMonospacedFontName(),
                                  juce::jlimit(18.0f, 32.0f, inner.getHeight() * 0.84f),
                                  juce::Font::bold);
    g.setFont(font);

    const char* text = romLoaded_ ? chars_ : "LOAD JX-8P ROM  ";
    for (int i = 0; i < 16; ++i) {
        auto cell = juce::Rectangle<float>(inner.getX() + float(i) * cellW, inner.getY(), cellW, inner.getHeight());

        // Dim unlit VFD phosphor grid cell background
        g.setColour(juce::Colour(0xff0d2922).withAlpha(0.68f));
        g.fillRoundedRectangle(cell.reduced(1.4f, 1.5f), 1.8f);

        // Faint unlit ghost "8" phosphor anode behind active glyph
        g.setColour(juce::Colour(0xff13382e).withAlpha(0.32f));
        g.drawText("8", cell, juce::Justification::centred, false);

        bool hide = romLoaded_ && blink_[i] && !blinkOn_;
        if (!hide) {
            char c = text[i];
            if (c == 'j' || c == 'k') {
                drawEnvelopeGlyph(g, cell, c == 'k');
            } else if (c != ' ') {
                juce::String s = juce::String::charToString(juce::juce_wchar(c));

                // Wide soft phosphor bloom
                g.setColour(juce::Colour(0xff1fe8b0).withAlpha(0.18f));
                g.drawText(s, cell.translated(-1.0f, 0.0f), juce::Justification::centred, false);
                g.drawText(s, cell.translated( 1.0f, 0.0f), juce::Justification::centred, false);
                g.drawText(s, cell.translated( 0.0f, 1.0f), juce::Justification::centred, false);

                // Tight inner halo
                g.setColour(juce::Colour(0xff38f8c4).withAlpha(0.45f));
                g.drawText(s, cell.translated(0.0f, 0.5f), juce::Justification::centred, false);

                // Incandescent phosphor core
                g.setColour(juce::Colour(0xff9cffea));
                g.drawText(s, cell, juce::Justification::centred, false);
            }
        }

        // Hardware cursor underline (in Name / Edit / MIDI entry)
        if (romLoaded_ && cursorBlink_ && i == cursorCol_ && blinkOn_) {
            g.setColour(juce::Colour(0xff6effdb));
            g.fillRect(cell.getX() + 3.0f, cell.getBottom() - 2.5f, cell.getWidth() - 6.0f, 2.2f);
        }
    }

    // Subtle column captions aligned exactly under the 16 VFD cells
    g.setColour(juce::Colour(0xff3cf5c4).withAlpha(0.42f));
    g.setFont(juce::FontOptions(7.5f, juce::Font::bold));
    g.drawText("CH",   juce::Rectangle<float>(legendBar.getX(), legendBar.getY(), cellW * 1.0f, 10.0f), juce::Justification::centred);
    g.drawText("BANK", juce::Rectangle<float>(legendBar.getX() + cellW * 1.0f, legendBar.getY(), cellW * 2.0f, 10.0f), juce::Justification::centred);
    g.drawText("NO.",  juce::Rectangle<float>(legendBar.getX() + cellW * 3.0f, legendBar.getY(), cellW * 2.0f, 10.0f), juce::Justification::centred);
    g.drawText("TONE NAME  /  PARAMETER & VALUE",
               juce::Rectangle<float>(legendBar.getX() + cellW * 6.0f, legendBar.getY(), cellW * 10.0f, 10.0f),
               juce::Justification::centred);

    // Smoked-glass diagonal highlight glint
    juce::Path sheen;
    sheen.startNewSubPath(glass.getX(), glass.getY());
    sheen.lineTo(glass.getRight(), glass.getY());
    sheen.lineTo(glass.getRight(), glass.getY() + glass.getHeight() * 0.24f);
    sheen.lineTo(glass.getX(), glass.getY() + glass.getHeight() * 0.42f);
    sheen.closeSubPath();
    g.setColour(juce::Colours::white.withAlpha(0.032f));
    g.fillPath(sheen);

    // Crisp dark glass inner rim
    g.setColour(juce::Colour(0xff14392f).withAlpha(0.65f));
    g.drawRoundedRectangle(r.reduced(3.5f), 3.5f, 0.9f);
}
