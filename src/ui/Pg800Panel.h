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
    void setScrollWheelEnabled(bool enabled);
    std::function<void(const juce::String&, const juce::String&, int, bool, bool, const juce::String&)> onHoverInfo;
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

    struct SliderInteractListener final : public juce::MouseListener {
        Pg800Panel& owner;
        explicit SliderInteractListener(Pg800Panel& o) : owner(o) {}
        void mouseEnter(const juce::MouseEvent& e) override { owner.notifyHover(e.eventComponent, true); }
        void mouseExit(const juce::MouseEvent& e) override  { owner.notifyHover(e.eventComponent, false); }
        void mouseDown(const juce::MouseEvent& e) override {
            if (e.mods.isPopupMenu() || e.mods.isAltDown()) owner.openContextMenu(e.eventComponent);
        }
    } sliderListener_{ *this };

    void notifyHover(juce::Component* comp, bool entered);
    void openContextMenu(juce::Component* comp);
    void buildControls();
    static juce::String formatParamValue(const ControlDef& def, int val);
};
