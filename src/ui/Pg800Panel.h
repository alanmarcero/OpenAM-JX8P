/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include <vector>

/**
 * Redesigned Roland PG-800 Hardware Programmer Deck.
 * Grouped into 8 authentic color-coded Roland modules (DCO-1, DCO-2, MIXER, VCF,
 * VCA/CHORUS, LFO, ENV-1, ENV-2) communicating over CPU A's bit-banged PG-800 serial pins.
 */
class Pg800Panel : public juce::Component {
public:
    explicit Pg800Panel(OpenJX8PProcessor& proc);

    void syncFromSnapshot(const JX8PUiSnapshot& snap);
    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    struct ControlDef {
        uint8_t paramId;
        int groupIdx; // 0..7
        const char* label;
        bool isDiscrete4;
        const char* optLabels[4];
    };

    struct GroupInfo {
        const char* title;
        uint32_t accentArgb;
        int row; // 0 = top, 1 = bottom
        juce::Rectangle<int> bounds;
    };

    OpenJX8PProcessor& proc_;
    bool updatingFromSnap_ = false;
    std::vector<GroupInfo> groups_;

    struct Item {
        ControlDef def;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::Label>  nameLabel;
        std::unique_ptr<juce::Label>  valLabel;
    };
    std::vector<Item> items_;

    void buildControls();
    static juce::String formatParamValue(const ControlDef& def, int val);
};
