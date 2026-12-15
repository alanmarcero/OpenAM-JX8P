/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "hw/JX8PBoard.h"
#include <array>
#include <atomic>
#include <mutex>

struct JX8PUiSnapshot {
    bool romLoaded = false;
    juce::String romSource;

    char vfdChars[16]{};
    bool vfdBlink[16]{};
    int  vfdCursorCol = 0;
    bool vfdCursorBlink = false;

    jx8p::JX8PBoard::PanelLeds leds;
    uint8_t activeBank     = 2;
    uint8_t activeToneNum  = 0;
    uint8_t keyAssignMode  = 0;
    uint8_t editMode       = 0;
    uint8_t editParamIndex = 0;
    uint8_t aftertouchMask = 0;

    std::array<uint8_t, 48> params{};
    std::array<juce::String, 32> bankToneNames{};
    std::array<bool, 128> activeNotes{};

    int   bendRangeIdx = 0;
    bool  portaOn      = false;
    bool  holdPedal    = false;
    bool  modPush      = false;
    float portaTime    = 0.0f;
    float editSlider   = 0.5f;
    float pitchBend    = 0.0f;
    float aftertouch   = 0.0f;

    bool internalProtect   = false;
    bool cartridgeInserted = true;
    bool cartridgeProtect  = false;

    jx8p::JX8PAnalog::ChorusMode chorusMode = jx8p::JX8PAnalog::ChorusMode::Off;
    jx8p::JX8PAnalog::Wave dco1Wave = jx8p::JX8PAnalog::Wave::Saw;
    jx8p::JX8PAnalog::Wave dco2Wave = jx8p::JX8PAnalog::Wave::Saw;
    jx8p::JX8PAnalog::XMod xmodMode = jx8p::JX8PAnalog::XMod::Off;
    int hpfStep = 0;

    std::array<jx8p::JX8PAnalog::VoiceTelemetry, 6> voices{};
    std::array<float, 1024> scope{};
    float peakL = 0.0f;
    float peakR = 0.0f;

    uint64_t cpuACycles = 0;
    uint64_t cpuBCycles = 0;
    juce::String statusToast;
};

class OpenJX8PProcessor : public juce::AudioProcessor {
public:
    OpenJX8PProcessor();
    ~OpenJX8PProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "OpenAM-JX8P"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }

    int getNumPrograms() override { return 96; }
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // ---- ROM / SysEx loading ----
    bool autoDiscoverAndLoadRoms();
    bool loadRomFromFile(const juce::File& file);
    bool loadSysexFromFile(const juce::File& file);

    // ---- Thread-safe UI actions ----
    void pressButton(jx8p::JX8PBoard::Button btn, bool down);
    void tapButton(jx8p::JX8PBoard::Button btn);
    void setBendRangeIndex(int idx);
    void setPortamentoOn(bool on);
    void setHoldPedal(bool down);
    void setModTrigger(bool pushed);
    void setPortamentoTime(float norm01);
    void setEditSlider(float norm01);
    void setPitchBend(float bipolar);
    void setAftertouch(float norm01);
    void setInternalProtect(bool protect);
    void setCartridgeInserted(bool inserted);
    void setCartridgeProtect(bool protect);

    void sendPg800Param(uint8_t paramIndex, uint8_t value7bit);
    void sendLocalKey(int midiNote, int velocity);
    void triggerAuditionChord(bool down);
    void triggerVersionBanner();
    void allNotesOff();

    JX8PUiSnapshot getUiSnapshot() const;

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    mutable std::mutex boardMutex_;
    jx8p::JX8PBoard board_;

    mutable std::mutex snapMutex_;
    JX8PUiSnapshot uiSnap_;

    std::atomic<float> peakL_{ 0.0f };
    std::atomic<float> peakR_{ 0.0f };
    std::array<bool, 128> midiActiveNotes_{};

    juce::String romSourceName_;
    juce::String statusToast_;
    int toastFramesRemaining_ = 0;

    void setToastLocked(const juce::String& msg, double seconds = 3.0);
    void refreshSnapshotLocked();
    bool tryLoadZip(const juce::File& zipFile);
    bool tryLoadDirectory(const juce::File& dir);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenJX8PProcessor)
};
