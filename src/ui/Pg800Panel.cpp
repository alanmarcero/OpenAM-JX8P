/* SPDX-License-Identifier: MPL-2.0 */
#include "ui/Pg800Panel.h"
#include "ui/JX8PLook.h"

Pg800Panel::Pg800Panel(OpenJX8PProcessor& proc) : proc_(proc) {
    groups_ = {
        { "DCO-1",        0xfff2a83b, 0, {} },
        { "DCO-2",        0xffe85d2a, 0, {} },
        { "MIXER / HPF",  0xff34b3a0, 0, {} },
        { "VCF (IR3R05)", 0xffe85d2a, 1, {} },
        { "VCA / CHORUS", 0xffd9534f, 1, {} },
        { "LFO",          0xff4fa8e8, 1, {} },
        { "ENV-1",        0xff3ad69c, 1, {} },
        { "ENV-2",        0xff3ad69c, 1, {} }
    };
    buildControls();
}

void Pg800Panel::buildControls() {
    static const ControlDef kDefs[] = {
        // Row 0: DCO-1 (5), DCO-2 (7), MIXER (4) = 16 sliders
        {  0, 0, "RNG",  true,  { "16'", "8'", "4'", "2'" } },
        {  1, 0, "WAVE", true,  { "NOIS", "SQR", "PLS", "SAW" } },
        {  2, 0, "TUNE", false, {} },
        {  3, 0, "LFO",  false, {} },
        {  4, 0, "ENV",  false, {} },

        {  5, 1, "RNG",  true,  { "16'", "8'", "4'", "2'" } },
        {  6, 1, "WAVE", true,  { "NOIS", "SQR", "PLS", "SAW" } },
        {  7, 1, "XMOD", true,  { "OFF", "SNC1", "SNC2", "XMOD" } },
        {  8, 1, "TUNE", false, {} },
        {  9, 1, "FINE", false, {} },
        { 10, 1, "LFO",  false, {} },
        { 11, 1, "ENV",  false, {} },

        { 17, 2, "DCO1", false, {} },
        { 18, 2, "DCO2", false, {} },
        { 19, 2, "ENV",  false, {} },
        { 22, 2, "HPF",  true,  { "OFF", "1", "2", "3" } },

        // Row 1: VCF (5), VCA/CHORUS (3), LFO (3), ENV-1 (4), ENV-2 (4) = 19 sliders
        { 23, 3, "FREQ", false, {} },
        { 24, 3, "RES",  false, {} },
        { 25, 3, "LFO",  false, {} },
        { 26, 3, "ENV",  false, {} },
        { 27, 3, "KEY",  false, {} },

        { 30, 4, "LVL",  false, {} },
        { 47, 4, "MODE", true,  { "GATE", "GATE", "ENV2", "ENV2" } },
        { 32, 4, "CHOR", true,  { "OFF", "I", "II", "II" } },

        { 33, 5, "WAVE", true,  { "RND", "SQR", "SIN", "SIN" } },
        { 34, 5, "DLY",  false, {} },
        { 35, 5, "RATE", false, {} },

        { 36, 6, "ATT",  false, {} },
        { 37, 6, "DEC",  false, {} },
        { 38, 6, "SUS",  false, {} },
        { 39, 6, "REL",  false, {} },

        { 41, 7, "ATT",  false, {} },
        { 42, 7, "DEC",  false, {} },
        { 43, 7, "SUS",  false, {} },
        { 44, 7, "REL",  false, {} }
    };

    for (const auto& def : kDefs) {
        Item item;
        item.def = def;
        item.slider = std::make_unique<juce::Slider>(juce::Slider::LinearVertical, juce::Slider::NoTextBox);
        item.slider->getProperties().set("miniFader", true);
        item.slider->getProperties().set("accentHex", juce::Colour(groups_[size_t(def.groupIdx)].accentArgb).toString());
        if (def.isDiscrete4) {
            item.slider->setRange(0.0, 3.0, 1.0);
            item.slider->setDoubleClickReturnValue(true, 1.0);
        } else {
            item.slider->setRange(0.0, 127.0, 1.0);
            int defVal = 64;
            for (const auto& sp : OpenJX8PProcessor::pg800Specs())
                if (sp.paramId == def.paramId) { defVal = sp.defVal; break; }
            item.slider->setDoubleClickReturnValue(true, double(defVal));
        }
        item.slider->setTooltip(juce::String(groups_[size_t(def.groupIdx)].title) + " " + def.label + " (Double-click reset, right-click Lock/CC)");
        item.slider->addMouseListener(&sliderListener_, false);

        const uint8_t pid = def.paramId;
        const bool disc = def.isDiscrete4;
        const auto apvtsId = OpenJX8PProcessor::pg800ParamIdFor(pid);
        item.slider->onDragStart = [this, apvtsId]() {
            if (apvtsId.isNotEmpty()) proc_.uiBeginParamGesture(apvtsId);
        };
        item.slider->onDragEnd = [this, apvtsId]() {
            if (apvtsId.isNotEmpty()) proc_.uiEndParamGesture(apvtsId);
        };
        item.slider->onValueChange = [this, pid, disc, s = item.slider.get()]() {
            if (updatingFromSnap_) return;
            int raw = int(std::lround(s->getValue()));
            uint8_t val7 = disc ? uint8_t(raw * 32 + 16) : uint8_t(std::clamp(raw, 0, 127));
            proc_.sendPg800Param(pid, val7);
        };

        item.nameLabel = std::make_unique<juce::Label>("", def.label);
        item.nameLabel->setJustificationType(juce::Justification::centred);
        item.nameLabel->setFont(juce::FontOptions(8.5f, juce::Font::bold));
        item.nameLabel->setColour(juce::Label::textColourId, JX8PLook::silkIvory().withAlpha(0.85f));

        item.valLabel = std::make_unique<juce::Label>("", "00");
        item.valLabel->setJustificationType(juce::Justification::centred);
        item.valLabel->setFont(juce::FontOptions(8.5f, juce::Font::bold));
        item.valLabel->setColour(juce::Label::textColourId, JX8PLook::vfdCyan());

        addAndMakeVisible(*item.slider);
        addAndMakeVisible(*item.nameLabel);
        addAndMakeVisible(*item.valLabel);
        items_.push_back(std::move(item));
    }
}

juce::String Pg800Panel::formatParamValue(const ControlDef& def, int val) {
    if (def.isDiscrete4) {
        int q = std::clamp(val >> 5, 0, 3);
        return def.optLabels[q];
    }
    int disp = (std::clamp(val, 0, 127) * 100) >> 7;
    return juce::String(disp).paddedLeft('0', 2);
}

void Pg800Panel::setScrollWheelEnabled(bool enabled) {
    for (auto& it : items_)
        if (it.slider) it.slider->setScrollWheelEnabled(enabled);
}

void Pg800Panel::notifyHover(juce::Component* comp, bool entered) {
    if (!onHoverInfo) return;
    if (!entered) {
        onHoverInfo({}, {}, -1, false, false, {});
        return;
    }
    for (const auto& it : items_) {
        if (it.slider.get() != comp) continue;
        const auto id = OpenJX8PProcessor::pg800ParamIdFor(it.def.paramId);
        const int raw = int(std::lround(it.slider->getValue()));
        const int val7 = it.def.isDiscrete4 ? (raw * 32 + 16) : raw;
        onHoverInfo(juce::String(groups_[size_t(it.def.groupIdx)].title) + " " + it.def.label,
                    formatParamValue(it.def, val7),
                    id.isNotEmpty() ? proc_.midiCc().assignment(id) : -1,
                    id.isNotEmpty() && proc_.midiCc().isLocked(id),
                    id.isNotEmpty() && proc_.midiCc().isLearning(id),
                    "PG-800 parameter (Double-click reset, right-click or Alt-click for Lock / CC)");
        return;
    }
}

void Pg800Panel::openContextMenu(juce::Component* comp) {
    for (const auto& it : items_) {
        if (it.slider.get() != comp) continue;
        const auto id = OpenJX8PProcessor::pg800ParamIdFor(it.def.paramId);
        if (id.isNotEmpty()) proc_.midiCc().showMenu(id, *it.slider);
        return;
    }
}

void Pg800Panel::syncFromSnapshot(const JX8PUiSnapshot& snap) {
    updatingFromSnap_ = true;
    for (auto& it : items_) {
        int v = snap.params[it.def.paramId];
        if (!it.slider->isMouseButtonDown()) {
            it.slider->setValue(it.def.isDiscrete4 ? double(v >> 5) : double(v), juce::dontSendNotification);
        }
        it.valLabel->setText(formatParamValue(it.def, v), juce::dontSendNotification);
    }
    updatingFromSnap_ = false;
}

void Pg800Panel::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();

    // Brushed PG-800 deck plate
    juce::ColourGradient deck(juce::Colour(0xff1e2229), r.getTopLeft(),
                              juce::Colour(0xff14171c), r.getBottomLeft(), false);
    g.setGradientFill(deck);
    g.fillRoundedRectangle(r, 6.0f);
    g.setColour(juce::Colour(0xff3a424f));
    g.drawRoundedRectangle(r.reduced(0.5f), 6.0f, 1.0f);

    // Header strip
    g.setColour(JX8PLook::rolandOrange());
    g.fillRoundedRectangle(r.getX() + 10.0f, r.getY() + 6.0f, 4.0f, 12.0f, 1.5f);
    g.setColour(JX8PLook::silkIvory());
    g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
    g.drawText("ROLAND PG-800 PROGRAMMER", int(r.getX()) + 20, int(r.getY()) + 5, 220, 14, juce::Justification::centredLeft);
    g.setColour(JX8PLook::silkMuted());
    g.setFont(juce::FontOptions(9.0f, juce::Font::plain));
    g.drawText("REAL-TIME BIT-BANGED HARDWARE SERIAL INTERFACE (CPU A P1.7 / P2.0-2.1)",
               int(r.getX()) + 225, int(r.getY()) + 6, 480, 12, juce::Justification::centredLeft);

    // 8 color-coded Roland module cards
    for (const auto& grp : groups_) {
        auto gb = grp.bounds.toFloat();
        if (gb.isEmpty()) continue;

        g.setColour(juce::Colour(0xff101318));
        g.fillRoundedRectangle(gb, 4.0f);
        g.setColour(juce::Colour(0xff2c333f));
        g.drawRoundedRectangle(gb, 4.0f, 1.0f);

        // Colored Roland section header strip
        auto hdr = gb.withHeight(15.0f);
        auto accent = juce::Colour(grp.accentArgb);
        g.setColour(accent.withAlpha(0.22f));
        g.fillRoundedRectangle(hdr, 3.5f);
        g.setColour(accent);
        g.fillRect(hdr.getX(), hdr.getY(), hdr.getWidth(), 2.0f);
        g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
        g.drawText(grp.title, hdr.reduced(5.0f, 1.0f), juce::Justification::centredLeft);
    }
}

void Pg800Panel::resized() {
    auto area = getLocalBounds().reduced(10, 6);
    area.removeFromTop(18); // Header bar

    const int gap = 7;
    auto topRow = area.removeFromTop(area.getHeight() / 2 - 3);
    area.removeFromTop(6);
    auto botRow = area;

    auto layoutRow = [&](juce::Rectangle<int> rowBounds, int rowIdx) {
        int totalItems = 0;
        int numGroups = 0;
        for (size_t gIdx = 0; gIdx < groups_.size(); ++gIdx) {
            if (groups_[gIdx].row != rowIdx) continue;
            ++numGroups;
            for (const auto& it : items_)
                if (it.def.groupIdx == int(gIdx)) ++totalItems;
        }
        if (totalItems <= 0) return;

        int availW = rowBounds.getWidth() - gap * (numGroups - 1);
        int x = rowBounds.getX();

        for (size_t gIdx = 0; gIdx < groups_.size(); ++gIdx) {
            if (groups_[gIdx].row != rowIdx) continue;
            int cnt = 0;
            for (const auto& it : items_)
                if (it.def.groupIdx == int(gIdx)) ++cnt;

            int gw = int(std::lround(double(availW) * double(cnt) / double(totalItems)));
            groups_[gIdx].bounds = juce::Rectangle<int>(x, rowBounds.getY(), gw, rowBounds.getHeight());
            x += gw + gap;

            auto inner = groups_[gIdx].bounds.reduced(5, 3);
            inner.removeFromTop(15); // Module title
            int cw = inner.getWidth() / std::max(1, cnt);
            for (auto& it : items_) {
                if (it.def.groupIdx != int(gIdx)) continue;
                auto cell = inner.removeFromLeft(cw);
                it.nameLabel->setBounds(cell.removeFromTop(12));
                it.valLabel->setBounds(cell.removeFromBottom(12));
                it.slider->setBounds(cell.reduced(1, 0));
            }
        }
    };

    layoutRow(topRow, 0);
    layoutRow(botRow, 1);
}
