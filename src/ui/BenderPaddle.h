/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <functional>

/**
 * Authentic Roland JX-8P spring-loaded Pitch Bender / Push-Forward LFO Modulation Paddle.
 * Drag left/right for pitch bend (-1..+1); drag up to push forward for LFO vibrato modulation.
 */
class BenderPaddle : public juce::Component {
public:
    std::function<void(float bendMinus1To1)> onBendChanged;
    std::function<void(bool modActive)>      onModChanged;

    BenderPaddle();

    void setVisualState(float bend, bool modActive);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

private:
    void updateFromMouse(juce::Point<float> pt);

    float bend_ = 0.0f;
    bool  mod_  = false;
    bool  dragging_ = false;
};

/**
 * Authentic 4-step physical Roland Bend Range slide switch (2 / 3 / 4 / 7 semitones).
 */
class BendRangeSwitch : public juce::Component {
public:
    std::function<void(int idx0to3)> onIndexChanged;

    void setIndex(int idx);
    int  getIndex() const { return index_; }

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;

private:
    void pickAtX(float x);
    int index_ = 0;
};
