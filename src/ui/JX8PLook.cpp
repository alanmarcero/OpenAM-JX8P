/* SPDX-License-Identifier: MPL-2.0 */
#include "ui/JX8PLook.h"

JX8PLook::JX8PLook() {
    setColour(juce::ResizableWindow::backgroundColourId, chassisBot());
    setColour(juce::TextButton::buttonColourId,          juce::Colour(0xff23272f));
    setColour(juce::TextButton::buttonOnColourId,        juce::Colour(0xff2d333d));
    setColour(juce::TextButton::textColourOffId,         silkIvory());
    setColour(juce::TextButton::textColourOnId,          juce::Colours::white);
}

void JX8PLook::drawHardwareLed(juce::Graphics& g, float cx, float cy, float r,
                               juce::Colour litCol, bool isLit) {
    // Dark recessed metal bezel ring
    g.setColour(juce::Colour(0xff08090c));
    g.fillEllipse(cx - r - 1.5f, cy - r - 1.5f, (r + 1.5f) * 2.0f, (r + 1.5f) * 2.0f);
    g.setColour(juce::Colour(0xff3e4551));
    g.drawEllipse(cx - r - 1.2f, cy - r - 1.2f, (r + 1.2f) * 2.0f, (r + 1.2f) * 2.0f, 0.8f);

    if (isLit) {
        // Outer radial bloom
        juce::ColourGradient glow(litCol.withAlpha(0.55f), cx, cy,
                                  litCol.withAlpha(0.0f), cx + r * 3.0f, cy, true);
        g.setGradientFill(glow);
        g.fillEllipse(cx - r * 3.0f, cy - r * 3.0f, r * 6.0f, r * 6.0f);

        // Bright LED dome
        juce::ColourGradient dome(juce::Colours::white.interpolatedWith(litCol, 0.35f), cx - r * 0.3f, cy - r * 0.3f,
                                  litCol.darker(0.35f), cx + r, cy + r, true);
        g.setGradientFill(dome);
        g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
    } else {
        // Unlit dark ruby/amber glass dome
        juce::ColourGradient offDome(litCol.withMultipliedBrightness(0.26f), cx - r * 0.25f, cy - r * 0.25f,
                                     litCol.withMultipliedBrightness(0.10f), cx + r, cy + r, true);
        g.setGradientFill(offDome);
        g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
    }
}

void JX8PLook::drawLinearSlider(juce::Graphics& g, int x, int y, int w, int h,
                                float sliderPos, float /*minSliderPos*/, float /*maxSliderPos*/,
                                juce::Slider::SliderStyle style, juce::Slider& slider) {
    auto bounds = juce::Rectangle<float>(float(x), float(y), float(w), float(h));
    bool isVert = (style == juce::Slider::LinearVertical);
    bool isMini = slider.getProperties().getWithDefault("miniFader", false);

    if (isVert) {
        float cx = bounds.getCentreX();
        float pad = isMini ? 7.0f : 9.0f;
        float topY = bounds.getY() + pad;
        float botY = bounds.getBottom() - pad;
        float span = std::max(12.0f, botY - topY);
        float thumbY = juce::jlimit(topY, botY, sliderPos);

        // Calibrated silkscreen tick ladder flanking both sides of the slot
        int numTicks = isMini ? 6 : 10;
        for (int i = 0; i <= numTicks; ++i) {
            float ty = topY + span * (float(i) / float(numTicks));
            bool major = (i == 0 || i == numTicks || i * 2 == numTicks);
            float tickW = major ? (isMini ? 4.5f : 7.5f) : (isMini ? 2.8f : 4.5f);
            float gap = isMini ? 4.5f : 6.5f;
            g.setColour((i * 2 == numTicks) ? rolandOrange().withAlpha(0.90f)
                                            : (major ? silkIvory().withAlpha(0.55f) : silkMuted().withAlpha(0.32f)));
            g.drawHorizontalLine(int(std::lround(ty)), cx - gap - tickW, cx - gap);
            g.drawHorizontalLine(int(std::lround(ty)), cx + gap, cx + gap + tickW);
        }

        // Recessed dark dust-felt slot
        float slotW = isMini ? 4.4f : 6.0f;
        auto track = juce::Rectangle<float>(cx - slotW * 0.5f, topY - 3.0f, slotW, span + 6.0f);
        g.setColour(juce::Colour(0xff060709));
        g.fillRoundedRectangle(track, 2.0f);
        g.setColour(juce::Colour(0xff343a44));
        g.drawRoundedRectangle(track, 2.0f, 0.9f);

        // Subtle glowing level trail below fader cap
        if (thumbY < botY) {
            auto accent = slider.getProperties().contains("accentHex")
                ? juce::Colour::fromString(slider.getProperties()["accentHex"].toString())
                : rolandOrange();
            g.setColour(accent.withAlpha(0.55f));
            g.fillRect(cx - 1.0f, thumbY, 2.0f, botY - thumbY);
        }

        // 3D Machined Concave Roland Fader Cap
        float capW = isMini ? 17.0f : 24.0f;
        float capH = isMini ? 10.5f : 14.5f;
        auto cap = juce::Rectangle<float>(cx - capW * 0.5f, thumbY - capH * 0.5f, capW, capH);

        // Drop shadow
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillRoundedRectangle(cap.translated(0.0f, 2.2f), 2.4f);

        // Top & bottom beveled aluminum body
        juce::ColourGradient capGrad(juce::Colour(0xff5f6876), cap.getTopLeft(),
                                     juce::Colour(0xff232830), cap.getBottomLeft(), false);
        g.setGradientFill(capGrad);
        g.fillRoundedRectangle(cap, 2.2f);

        // Recessed dark center grip trough
        auto trough = cap.reduced(2.0f, capH * 0.24f);
        g.setColour(juce::Colour(0xff13161b));
        g.fillRect(trough);

        // Crisp Roland ivory/orange indicator hairline
        g.setColour(isMini ? silkIvory() : rolandOrange());
        g.fillRect(cap.getX() + 2.5f, thumbY - 1.0f, cap.getWidth() - 5.0f, 2.0f);

        // Top specular rim
        g.setColour(juce::Colours::white.withAlpha(0.30f));
        g.drawHorizontalLine(int(cap.getY()) + 1, cap.getX() + 2.0f, cap.getRight() - 2.0f);
        g.setColour(juce::Colour(0xff0a0c0f));
        g.drawRoundedRectangle(cap, 2.2f, 0.8f);
    } else {
        float cy = bounds.getCentreY();
        auto track = juce::Rectangle<float>(bounds.getX() + 4.0f, cy - 3.0f, bounds.getWidth() - 8.0f, 6.0f);
        g.setColour(juce::Colour(0xff07080a));
        g.fillRoundedRectangle(track, 2.0f);
        auto cap = juce::Rectangle<float>(sliderPos - 7.0f, cy - 10.0f, 14.0f, 20.0f);
        juce::ColourGradient cg(juce::Colour(0xff525a66), cap.getTopLeft(),
                                juce::Colour(0xff23272f), cap.getBottomLeft(), false);
        g.setGradientFill(cg);
        g.fillRoundedRectangle(cap, 2.0f);
        g.setColour(rolandOrange());
        g.fillRect(sliderPos - 1.0f, cap.getY() + 3.0f, 2.0f, cap.getHeight() - 6.0f);
    }
}

void JX8PLook::drawButtonBackground(juce::Graphics& g, juce::Button& button,
                                    const juce::Colour& /*bg*/,
                                    bool highlighted, bool down) {
    auto r = button.getLocalBounds().toFloat().reduced(0.5f);
    const auto style = button.getProperties().getWithDefault("jxStyle", "mode").toString();
    const bool toggled = button.getToggleState();

    // Base button gradient
    juce::Colour topCol(0xff2b303a);
    juce::Colour botCol(0xff1c2027);

    if (style == "util") {
        topCol = toggled ? juce::Colour(0xff3c3024) : juce::Colour(0xff232830);
        botCol = toggled ? juce::Colour(0xff2a1f16) : juce::Colour(0xff171a20);
    } else if (style == "pg800") {
        topCol = toggled ? rolandOrange().brighter(0.08f) : juce::Colour(0xff272c35);
        botCol = toggled ? rolandOrange().darker(0.32f)  : juce::Colour(0xff191d24);
    } else if (style == "audition") {
        topCol = down ? rolandTeal().brighter(0.10f) : juce::Colour(0xff1d3632);
        botCol = down ? rolandTeal().darker(0.30f)   : juce::Colour(0xff132422);
    } else if (style == "write") {
        topCol = toggled ? juce::Colour(0xff522220) : juce::Colour(0xff322123);
        botCol = toggled ? juce::Colour(0xff361514) : juce::Colour(0xff211517);
    }

    if (down) {
        topCol = topCol.darker(0.18f);
        botCol = botCol.darker(0.12f);
    } else if (highlighted) {
        topCol = topCol.brighter(0.10f);
        botCol = botCol.brighter(0.08f);
    }

    // Subtle recessed border shadow
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.fillRoundedRectangle(r.translated(0.0f, 1.0f), 3.5f);

    juce::ColourGradient body(topCol, r.getTopLeft(), botCol, r.getBottomLeft(), false);
    g.setGradientFill(body);
    g.fillRoundedRectangle(r, 3.5f);

    // Top inner bevel highlight
    g.setColour(juce::Colours::white.withAlpha(down ? 0.05f : 0.14f));
    g.drawHorizontalLine(int(r.getY()) + 1, r.getX() + 3.0f, r.getRight() - 3.0f);

    // Style-specific Roland stripe or hardware LED!
    if (style == "led" || style == "ledAmber") {
        auto ledCol = (style == "ledAmber") ? rolandAmber() : ledRed();
        drawHardwareLed(g, r.getCentreX(), r.getY() + 6.5f, 2.8f, ledCol, toggled);
    } else if (style == "write") {
        g.setColour(juce::Colour(0xffe54238));
        g.fillRoundedRectangle(r.getX() + 3.0f, r.getY() + 2.5f, r.getWidth() - 6.0f, 3.0f, 1.2f);
    } else if (style == "edit") {
        auto c = toggled ? rolandAmber().brighter(0.25f) : rolandAmber().withAlpha(0.80f);
        g.setColour(c);
        g.fillRoundedRectangle(r.getX() + 3.0f, r.getY() + 2.5f, r.getWidth() - 6.0f, 3.0f, 1.2f);
    } else if (style == "mode") {
        auto stripe = button.getProperties().contains("stripeHex")
            ? juce::Colour::fromString(button.getProperties()["stripeHex"].toString())
            : rolandTeal();
        g.setColour(toggled ? stripe.brighter(0.35f) : stripe.withAlpha(0.75f));
        g.fillRoundedRectangle(r.getX() + 3.0f, r.getY() + 2.5f, r.getWidth() - 6.0f, 2.5f, 1.0f);
    }

    // Crisp outer rim
    juce::Colour rimCol = juce::Colour(0xff424a57).withAlpha(0.65f);
    if (toggled && (style == "util" || style == "edit" || style == "mode"))
        rimCol = rolandAmber().withAlpha(0.85f);
    else if (toggled && style == "pg800")
        rimCol = rolandOrange().brighter(0.35f);
    else if (style == "audition")
        rimCol = rolandTeal().withAlpha(0.75f);

    g.setColour(rimCol);
    g.drawRoundedRectangle(r, 3.5f, 1.0f);
}

void JX8PLook::drawButtonText(juce::Graphics& g, juce::TextButton& button,
                              bool, bool) {
    const auto style = button.getProperties().getWithDefault("jxStyle", "mode").toString();
    const bool toggled = button.getToggleState();

    auto r = button.getLocalBounds().reduced(2, 1);
    if (style == "led" || style == "ledAmber") {
        r.removeFromTop(10); // Make room for top LED
    } else if (style == "write" || style == "edit" || style == "mode") {
        r.removeFromTop(4);  // Make room for top Roland accent bar
    }

    juce::Colour txtCol = silkIvory();
    if (style == "pg800" && toggled) txtCol = juce::Colours::white;
    else if (style == "util" && toggled) txtCol = rolandAmber();
    else if (style == "audition") txtCol = vfdCyan();
    else if (toggled) txtCol = juce::Colours::white;

    g.setColour(txtCol);
    float fontH = (style == "util" || style == "pg800" || style == "audition")
        ? 10.0f
        : juce::jlimit(8.5f, 10.8f, float(r.getHeight()) * 0.56f);
    g.setFont(juce::FontOptions(fontH, juce::Font::bold));
    g.drawFittedText(button.getButtonText(), r, juce::Justification::centred, 1, 0.85f);
}
