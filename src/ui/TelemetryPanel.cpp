// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ui/TelemetryPanel.h"
#include <algorithm>
#include <cmath>

namespace jx8p_ui {

namespace {

void drawCardShell(juce::Graphics& g, juce::Rectangle<float> card, const char* title,
                   const juce::String& rightTag, const JX8PLook& look) {
    g.setColour(Palette::kSeamDark);
    g.fillRoundedRectangle(card, 4.0f);
    g.setColour(juce::Colour(0xff101413));
    g.fillRoundedRectangle(card.reduced(1.5f), 3.0f);
    g.setColour(Palette::kPewterHi.withAlpha(0.50f));
    g.drawRoundedRectangle(card.reduced(0.5f), 4.0f, 1.0f);

    const auto hdr = card.reduced(11.0f, 8.0f).removeFromTop(15.0f);
    g.setColour(Palette::kVfdEmerald);
    g.setFont(look.condensedBold(10.8f).withExtraKerningFactor(0.09f));
    g.drawText(title, hdr, juce::Justification::centredLeft, false);
    if (rightTag.isNotEmpty()) {
        g.setColour(Palette::kSilverInk.withAlpha(0.78f));
        g.setFont(look.monoMedium(9.4f));
        g.drawText(rightTag, hdr, juce::Justification::centredRight, false);
    }
}

void appendAdsrPath(juce::Path& path, juce::Rectangle<float> box,
                    uint8_t att7, uint8_t dec7, uint8_t sus7, uint8_t rel7) {
    const float aNorm = 0.04f + 0.24f * (float(att7) / 127.0f);
    const float dNorm = 0.05f + 0.24f * (float(dec7) / 127.0f);
    const float sLvl  = std::clamp(float(sus7) / 127.0f, 0.0f, 1.0f);
    const float rNorm = 0.05f + 0.25f * (float(rel7) / 127.0f);

    const float x0 = box.getX() + 4.0f;
    const float w  = box.getWidth() - 8.0f;
    const float yBot = box.getBottom() - 4.0f;
    const float h  = box.getHeight() - 8.0f;

    const float xPeak = x0 + w * aNorm;
    const float xSus0 = xPeak + w * dNorm;
    const float xSus1 = std::max(xSus0 + w * 0.16f, x0 + w * (1.0f - rNorm - 0.02f));
    const float xEnd  = std::min(box.getRight() - 4.0f, xSus1 + w * rNorm);
    const float ySus  = yBot - sLvl * h;

    path.startNewSubPath(x0, yBot);
    path.lineTo(xPeak, yBot - h);
    path.lineTo(xSus0, ySus);
    path.lineTo(xSus1, ySus);
    path.lineTo(xEnd, yBot);
}

} // namespace

TelemetryPanel::TelemetryPanel(OpenJX8PProcessor& proc, const JX8PLook& look)
    : proc_(proc), look_(look) {
    setOpaque(true);
    setTitle("Live Silicon Telemetry Deck");

    auto setupBtn = [this](SafeUtilityButton& b, const juce::String& tip) {
        b.setColour(juce::TextButton::buttonColourId, Palette::kTopBarSurface);
        b.setColour(juce::TextButton::textColourOffId, Palette::kSilverInk);
        b.setColour(juce::TextButton::textColourOnId, Palette::kVfdCore);
        b.setTooltip(tip);
        b.setWantsKeyboardFocus(false);
        addAndMakeVisible(b);
    };

    setupBtn(auditionBtn_, "Toggle C-Major-9 Audition Chord");
    auditionBtn_.setClickingTogglesState(true);
    auditionBtn_.onClick = [this]() { proc_.triggerAuditionChord(auditionBtn_.getToggleState()); };

    setupBtn(cartToggleBtn_, "Insert or Eject Virtual M-16C Memory Cartridge");
    cartToggleBtn_.setClickingTogglesState(true);
    cartToggleBtn_.setToggleState(true, juce::dontSendNotification);
    cartToggleBtn_.onClick = [this]() {
        const bool in = cartToggleBtn_.getToggleState();
        cartToggleBtn_.setButtonText(in ? "M-16C INSERTED" : "M-16C EJECTED");
        proc_.setCartridgeInserted(in);
    };

    setupBtn(protectBtn_, "Toggle Rear-Panel Memory Protect Switch");
    protectBtn_.setClickingTogglesState(true);
    protectBtn_.onClick = [this]() {
        const bool prot = protectBtn_.getToggleState();
        protectBtn_.setButtonText(prot ? "MEM PROTECT: ON" : "MEM PROTECT: OFF");
        proc_.setInternalProtect(prot);
    };
}

void TelemetryPanel::syncFromSnapshot(const JX8PUiSnapshot& snap) {
    auditionBtn_.setToggleState(snap.auditionChordActive, juce::dontSendNotification);
    cartToggleBtn_.setToggleState(snap.cartridgeInserted, juce::dontSendNotification);
    cartToggleBtn_.setButtonText(snap.cartridgeInserted ? "M-16C INSERTED" : "M-16C EJECTED");
    protectBtn_.setToggleState(snap.internalProtect, juce::dontSendNotification);
    protectBtn_.setButtonText(snap.internalProtect ? "MEM PROTECT: ON" : "MEM PROTECT: OFF");

    bool dirty = (snap.romLoaded != lastSnap_.romLoaded)
              || (snap.cartridgeInserted != lastSnap_.cartridgeInserted)
              || (snap.internalProtect != lastSnap_.internalProtect)
              || (snap.chorusMode != lastSnap_.chorusMode)
              || (snap.hpfStep != lastSnap_.hpfStep)
              || (snap.dco1Wave != lastSnap_.dco1Wave)
              || (snap.dco2Wave != lastSnap_.dco2Wave)
              || (snap.xmodMode != lastSnap_.xmodMode)
              || (snap.params != lastSnap_.params)
              || (std::abs(snap.peakL - lastSnap_.peakL) > 0.002f)
              || (std::abs(snap.peakR - lastSnap_.peakR) > 0.002f);
    if (!dirty) {
        size_t v = 0;
        while (v < snap.voices.size()) {
            if (snap.voices[v].active || lastSnap_.voices[v].active
                || std::abs(snap.voices[v].vcaCv - lastSnap_.voices[v].vcaCv) > 0.01f) {
                dirty = true;
                break;
            }
            ++v;
        }
    }
    lastSnap_ = snap;
    if (dirty) repaint();
}

void TelemetryPanel::resized() {
    scopeCard_   = { 16.0f,   12.0f, 384.0f, 248.0f };
    contourCard_ = { 412.0f,  12.0f, 404.0f, 248.0f };
    voiceCard_   = { 828.0f,  12.0f, 344.0f, 248.0f };
    routingCard_ = { 1184.0f, 12.0f, 240.0f, 248.0f };

    auditionBtn_.setBounds(1196, 162, 216, 26);
    cartToggleBtn_.setBounds(1196, 193, 216, 26);
    protectBtn_.setBounds(1196, 224, 216, 26);
}

void TelemetryPanel::paintScopeCard(juce::Graphics& g, juce::Rectangle<float> card) const {
    const juce::String eng = lastSnap_.romLoaded ? "DUAL-CPU v2.1" : "24x IR3R05 SILICON";
    drawCardShell(g, card, "STEREO OUTPUT OSCILLOSCOPE", eng, look_);

    const auto plot = card.reduced(12.0f, 10.0f).withTrimmedTop(22.0f);
    g.setColour(Palette::kVfdCavity);
    g.fillRoundedRectangle(plot, 3.0f);
    g.setColour(Palette::kVfdUnlit);
    g.drawLine(plot.getX() + 4.0f, plot.getCentreY(), plot.getRight() - 4.0f, plot.getCentreY(), 0.8f);
    int div = 1;
    while (div < 6) {
        const float gx = plot.getX() + plot.getWidth() * (float(div) / 6.0f);
        g.drawLine(gx, plot.getY() + 4.0f, gx, plot.getBottom() - 4.0f, 0.7f);
        ++div;
    }

    juce::Path wave;
    constexpr int kPts = 220;
    int i = 0;
    while (i < kPts) {
        const size_t idx = (size_t(i) * lastSnap_.scope.size()) / size_t(kPts);
        const float s = std::clamp(lastSnap_.scope[idx], -1.0f, 1.0f);
        const float px = plot.getX() + 5.0f + (float(i) / float(kPts - 1)) * (plot.getWidth() - 10.0f);
        const float py = plot.getCentreY() - s * (plot.getHeight() * 0.42f);
        if (i == 0) wave.startNewSubPath(px, py);
        if (i > 0) wave.lineTo(px, py);
        ++i;
    }
    g.setColour(Palette::kVfdEmerald.withAlpha(0.24f));
    g.strokePath(wave, juce::PathStrokeType(4.2f));
    g.setColour(Palette::kVfdEmerald);
    g.strokePath(wave, juce::PathStrokeType(1.7f));
    g.setColour(Palette::kVfdCore.withAlpha(0.75f));
    g.strokePath(wave, juce::PathStrokeType(0.8f));
    g.setColour(juce::Colour(0xff233630));
    g.drawRoundedRectangle(plot, 3.0f, 1.0f);
}

void TelemetryPanel::paintFilterAndEnvCard(juce::Graphics& g, juce::Rectangle<float> card) const {
    const int cutDisp = (int(lastSnap_.params[23]) * 100) >> 7;
    const int resDisp = (int(lastSnap_.params[24]) * 100) >> 7;
    const juce::String tag = "CUT " + juce::String(cutDisp) + " / RES " + juce::String(resDisp);
    drawCardShell(g, card, "IR3R05 4-POLE VCF & ENV-1 / ENV-2", tag, look_);

    auto inner = card.reduced(12.0f, 10.0f).withTrimmedTop(22.0f);
    const auto vcfBox = inner.removeFromTop(100.0f);
    inner.removeFromTop(8.0f);
    const auto envBox = inner;

    // Top sub-plot: IC50/IC58 4-step HPF + IR3R05 24 dB/oct resonant low-pass response.
    g.setColour(Palette::kVfdCavity);
    g.fillRoundedRectangle(vcfBox, 3.0f);
    g.setColour(Palette::kVfdUnlit);
    int dg = 1;
    while (dg < 4) {
        const float gx = vcfBox.getX() + vcfBox.getWidth() * (float(dg) / 4.0f);
        g.drawLine(gx, vcfBox.getY() + 4.0f, gx, vcfBox.getBottom() - 4.0f, 0.7f);
        ++dg;
    }
    const float zeroDbY = vcfBox.getY() + vcfBox.getHeight() * 0.36f;
    g.drawLine(vcfBox.getX() + 4.0f, zeroDbY, vcfBox.getRight() - 4.0f, zeroDbY, 0.7f);

    const float cutNorm = float(lastSnap_.params[23]) / 127.0f;
    const float resNorm = float(lastSnap_.params[24]) / 127.0f;
    const float logFc = 1.45f + cutNorm * 2.75f; // 28 Hz .. 15.8 kHz across log10(20..20000)
    static constexpr float kHpfHz[4] = { 0.0f, 72.1f, 225.8f, 720.5f };
    const float hpfFc = kHpfHz[std::clamp(lastSnap_.hpfStep, 0, 3)];

    juce::Path vcfPath;
    juce::Path vcfFill;
    constexpr int kBins = 140;
    const float xStart = vcfBox.getX() + 5.0f;
    const float xSpan  = vcfBox.getWidth() - 10.0f;
    const float yBase  = vcfBox.getBottom() - 4.0f;
    int b = 0;
    while (b < kBins) {
        const float xNorm = float(b) / float(kBins - 1);
        const float logF = 1.301f + xNorm * 3.0f; // 20 Hz .. 20 kHz
        const float freqHz = std::pow(10.0f, logF);
        const float fcHz = std::pow(10.0f, logFc);
        const float ratio = freqHz / fcHz;
        const float lpfMag2 = 1.0f / (1.0f + std::pow(ratio, 8.0f));
        float db = 10.0f * std::log10(std::max(1e-6f, lpfMag2));
        const float resBell = std::exp(-0.5f * std::pow((logF - logFc) / 0.085f, 2.0f));
        db += resNorm * 18.0f * resBell;
        if (lastSnap_.hpfStep == 0) {
            const float shelf = 1.0f / (1.0f + std::pow(freqHz / 130.0f, 2.0f));
            db += 4.5f * shelf;
        }
        if (hpfFc > 0.0f) {
            const float hRatio = hpfFc / freqHz;
            db += 10.0f * std::log10(std::max(1e-6f, 1.0f / (1.0f + hRatio * hRatio)));
        }
        const float yNorm = std::clamp((db + 34.0f) / 54.0f, 0.04f, 0.95f);
        const float px = xStart + xNorm * xSpan;
        const float py = yBase - yNorm * (vcfBox.getHeight() - 8.0f);
        if (b == 0) {
            vcfPath.startNewSubPath(px, py);
            vcfFill.startNewSubPath(px, yBase);
            vcfFill.lineTo(px, py);
        }
        if (b > 0) {
            vcfPath.lineTo(px, py);
            vcfFill.lineTo(px, py);
        }
        ++b;
    }
    vcfFill.lineTo(xStart + xSpan, yBase);
    vcfFill.closeSubPath();
    g.setColour(Palette::kCeruleanInk.withAlpha(0.14f));
    g.fillPath(vcfFill);

    const float cutMarkerX = xStart + std::clamp((logFc - 1.301f) / 3.0f, 0.0f, 1.0f) * xSpan;
    g.setColour(Palette::kCeruleanInk.withAlpha(0.38f));
    g.drawLine(cutMarkerX, vcfBox.getY() + 4.0f, cutMarkerX, yBase, 0.9f);

    g.setColour(Palette::kCeruleanInk.withAlpha(0.28f));
    g.strokePath(vcfPath, juce::PathStrokeType(3.6f));
    g.setColour(Palette::kCeruleanInk);
    g.strokePath(vcfPath, juce::PathStrokeType(1.6f));
    g.setFont(look_.monoMedium(7.8f));
    g.setColour(Palette::kTopBarMuted.withAlpha(0.76f));
    g.drawText("100Hz", vcfBox.getX() + 97.0f,  vcfBox.getY() + 4.0f, 36.0f, 10.0f, juce::Justification::centredLeft, false);
    g.drawText("1kHz",  vcfBox.getX() + 192.0f, vcfBox.getY() + 4.0f, 34.0f, 10.0f, juce::Justification::centredLeft, false);
    g.drawText("10kHz", vcfBox.getX() + 287.0f, vcfBox.getY() + 4.0f, 38.0f, 10.0f, juce::Justification::centredLeft, false);
    g.setColour(juce::Colour(0xff233630));
    g.drawRoundedRectangle(vcfBox, 3.0f, 1.0f);

    // Bottom sub-plot: Dual overlaid ENV-1 (cerulean) & ENV-2 (emerald) ADSR contours.
    g.setColour(Palette::kVfdCavity);
    g.fillRoundedRectangle(envBox, 3.0f);
    juce::Path env1, env2;
    appendAdsrPath(env1, envBox, lastSnap_.params[36], lastSnap_.params[37],
                   lastSnap_.params[38], lastSnap_.params[39]);
    appendAdsrPath(env2, envBox, lastSnap_.params[41], lastSnap_.params[42],
                   lastSnap_.params[43], lastSnap_.params[44]);
    juce::Path env2Fill = env2;
    env2Fill.closeSubPath();
    g.setColour(Palette::kVfdEmerald.withAlpha(0.10f));
    g.fillPath(env2Fill);
    g.setColour(Palette::kCeruleanInk.withAlpha(0.90f));
    g.strokePath(env1, juce::PathStrokeType(1.6f));
    g.setColour(Palette::kVfdEmerald.withAlpha(0.92f));
    g.strokePath(env2, juce::PathStrokeType(1.6f));

    g.setFont(look_.monoMedium(8.2f));
    g.setColour(Palette::kCeruleanInk);
    g.drawText("ENV-1", envBox.getRight() - 84.0f, envBox.getY() + 3.0f, 38.0f, 11.0f,
               juce::Justification::centredRight, false);
    g.setColour(Palette::kVfdEmerald);
    g.drawText("ENV-2", envBox.getRight() - 42.0f, envBox.getY() + 3.0f, 36.0f, 11.0f,
               juce::Justification::centredRight, false);
    g.setColour(juce::Colour(0xff233630));
    g.drawRoundedRectangle(envBox, 3.0f, 1.0f);
}

void TelemetryPanel::paintVoiceMatrixCard(juce::Graphics& g, juce::Rectangle<float> card) const {
    int activeVoices = 0;
    for (const auto& vt : lastSnap_.voices) {
        if (vt.active) ++activeVoices;
    }
    drawCardShell(g, card, "24-VOICE IR3R05 VCF / VCA", juce::String(activeVoices) + "/24 ACTIVE", look_);

    const auto voiceBox = card.reduced(12.0f, 10.0f).withTrimmedTop(22.0f);
    constexpr float kColGap = 10.0f;
    const float colW = (voiceBox.getWidth() - kColGap) * 0.5f;
    const float rowH = voiceBox.getHeight() / 12.0f;
    int v = 0;
    while (v < 24) {
        const int col = v / 12;
        const int r = v % 12;
        const juce::Rectangle<float> cell(
            voiceBox.getX() + float(col) * (colW + kColGap),
            voiceBox.getY() + float(r) * rowH,
            colW, rowH - 1.5f);
        const auto& vt = lastSnap_.voices[size_t(v)];
        g.setColour(vt.active ? Palette::kVfdEmerald : Palette::kTopBarMuted);
        g.setFont(look_.monoMedium(8.2f));
        g.drawText(juce::String::formatted("V%02d", v + 1), cell.getX(), cell.getY(), 24.0f, cell.getHeight(),
                   juce::Justification::centredLeft, false);

        const float barX = cell.getX() + 25.0f;
        const float barW = cell.getWidth() - 26.0f;
        const float subH = (cell.getHeight() - 2.0f) * 0.5f;

        g.setColour(juce::Colour(0xff141c1a));
        g.fillRoundedRectangle(barX, cell.getY() + 0.5f, barW, subH, 1.0f);
        g.setColour(Palette::kCeruleanInk);
        g.fillRoundedRectangle(barX, cell.getY() + 0.5f, barW * std::clamp(vt.vcfCv, 0.0f, 1.0f), subH, 1.0f);

        g.setColour(juce::Colour(0xff141c1a));
        g.fillRoundedRectangle(barX, cell.getY() + subH + 1.5f, barW, subH, 1.0f);
        g.setColour(Palette::kVfdEmerald);
        g.fillRoundedRectangle(barX, cell.getY() + subH + 1.5f, barW * std::clamp(vt.vcaCv, 0.0f, 1.0f), subH, 1.0f);
        ++v;
    }
}

void TelemetryPanel::paintRoutingAndIoCard(juce::Graphics& g, juce::Rectangle<float> card) const {
    drawCardShell(g, card, "SILICON ROUTING & I/O", {}, look_);

    static constexpr const char* kWaveNames[4] = { "NOISE", "SQUARE", "PULSE", "SAWTOOTH" };
    static constexpr const char* kXModNames[4] = { "OFF", "SYNC 1", "SYNC 2", "X-MOD" };
    static constexpr const char* kChNames[3]   = { "OFF", "CHORUS I", "CHORUS II" };
    const juce::String badges[5] = {
        "DCO-1: " + juce::String(kWaveNames[std::clamp(int(lastSnap_.dco1Wave), 0, 3)]),
        "DCO-2: " + juce::String(kWaveNames[std::clamp(int(lastSnap_.dco2Wave), 0, 3)]),
        "X-MOD: " + juce::String(kXModNames[std::clamp(int(lastSnap_.xmodMode), 0, 3)]),
        "IC50 HPF: STEP " + juce::String(std::clamp(lastSnap_.hpfStep, 0, 3)),
        "MN3009 BBD: " + juce::String(kChNames[std::clamp(int(lastSnap_.chorusMode), 0, 2)])
    };

    auto inner = card.reduced(12.0f, 10.0f).withTrimmedTop(22.0f);
    g.setFont(look_.monoMedium(9.2f));
    int i = 0;
    while (i < 5) {
        const auto row = inner.removeFromTop(21.0f);
        g.setColour(juce::Colour(0xff18201d));
        g.fillRoundedRectangle(row.reduced(0.0f, 1.5f), 2.5f);
        g.setColour(Palette::kSilverInk.withAlpha(0.90f));
        g.drawText(badges[i], row.reduced(7.0f, 0.0f), juce::Justification::centredLeft, false);
        ++i;
    }
}

void TelemetryPanel::paint(juce::Graphics& g) {
    const auto b = getLocalBounds().toFloat();
    JX8PLook::drawPewterPanel(g, b, look_.pewterGrainTile(), 0.0f, true);
    JX8PLook::drawHorizontalSeam(g, 0.0f, b.getWidth(), 0.0f, true);

    paintScopeCard(g, scopeCard_);
    paintFilterAndEnvCard(g, contourCard_);
    paintVoiceMatrixCard(g, voiceCard_);
    paintRoutingAndIoCard(g, routingCard_);
}

} // namespace jx8p_ui
