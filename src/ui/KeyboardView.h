/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <functional>

/**
 * Museum-grade playable 61-key Roland JX-8P velocity-sensitive keyboard (C2..C7, MIDI 36..96).
 * Features authentic Roland crimson velvet key-rail, 3D ivory/ebony key sculpting,
 * black-key cast shadows, and live highlighting of mouse, QWERTY, and incoming DAW MIDI notes.
 */
class KeyboardView : public juce::Component {
public:
    static constexpr int kLowNote  = 36; // C2
    static constexpr int kHighNote = 96; // C7

    std::function<void(int midiNote, int velocity)> onKeyEvent;

    KeyboardView();

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

    void setExternalNoteHighlight(int midiNote, bool active);
    void syncMidiNotes(const std::array<bool, 128>& activeNotes);

private:
    static bool isBlackKey(int note);
    int hitTestNote(juce::Point<float> pt, int& outVelocity) const;

    std::array<bool, 128> localHeld_{};
    std::array<bool, 128> midiHeld_{};
    int mouseNote_ = -1;
};
