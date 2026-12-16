/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "hw/JX8PBoard.h"
#include "suite/AbSlots.h"
#include "suite/ExtendedSettings.h"
#include "suite/ExtendedSettingsDialog.h"
#include "suite/LastSessionState.h"
#include "suite/LockFreeQueue.h"
#include "suite/MidiCcMapping.h"
#include "suite/MidiOutFramer.h"
#include "suite/ParameterUndo.h"
#include "suite/PatchBankManager.h"
#include "suite/SafetyLimiter.h"
#include "suite/StandaloneAudioBridge.h"
#include <array>
#include <atomic>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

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
    float limiterGrDb = 0.0f;
    bool  clipped = false;
    float cpuLoadPct = 0.0f;

    uint64_t cpuACycles = 0;
    uint64_t cpuBCycles = 0;
    juce::String statusToast;
};

struct JX8PUiSnapshotPod {
    bool romLoaded = false;
    char romSource[96]{};
    char vfdChars[16]{};
    bool vfdBlink[16]{};
    int  vfdCursorCol = 0;
    bool vfdCursorBlink = false;
    jx8p::JX8PBoard::PanelLeds leds;
    uint8_t activeBank = 2;
    uint8_t activeToneNum = 0;
    uint8_t keyAssignMode = 0;
    uint8_t editMode = 0;
    uint8_t editParamIndex = 0;
    uint8_t aftertouchMask = 0;
    std::array<uint8_t, 48> params{};
    char bankToneNames[32][12]{};
    std::array<bool, 128> activeNotes{};
    int   bendRangeIdx = 0;
    bool  portaOn = false;
    bool  holdPedal = false;
    bool  modPush = false;
    float portaTime = 0.0f;
    float editSlider = 0.5f;
    float pitchBend = 0.0f;
    float aftertouch = 0.0f;
    bool internalProtect = false;
    bool cartridgeInserted = true;
    bool cartridgeProtect = false;
    jx8p::JX8PAnalog::ChorusMode chorusMode = jx8p::JX8PAnalog::ChorusMode::Off;
    jx8p::JX8PAnalog::Wave dco1Wave = jx8p::JX8PAnalog::Wave::Saw;
    jx8p::JX8PAnalog::Wave dco2Wave = jx8p::JX8PAnalog::Wave::Saw;
    jx8p::JX8PAnalog::XMod xmodMode = jx8p::JX8PAnalog::XMod::Off;
    int hpfStep = 0;
    std::array<jx8p::JX8PAnalog::VoiceTelemetry, 6> voices{};
    std::array<float, 1024> scope{};
    float peakL = 0.0f;
    float peakR = 0.0f;
    float limiterGrDb = 0.0f;
    bool  clipped = false;
    float cpuLoadPct = 0.0f;
    uint64_t cpuACycles = 0;
    uint64_t cpuBCycles = 0;
    char statusToast[128]{};
};

class OpenJX8PProcessor : public juce::AudioProcessor, private juce::Timer {
public:
    struct Pg800ParamSpec {
        uint8_t paramId;
        const char* id;
        const char* name;
        const char* group;
        int defVal;
    };
    static const std::array<Pg800ParamSpec, 35>& pg800Specs() noexcept;
    static juce::String pg800ParamIdFor(uint8_t paramIndex);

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

    // ROM / SysEx / NVRAM / Cartridge I/O
    bool autoDiscoverAndLoadRoms();
    bool loadRomFromFile(const juce::File& file);
    bool loadSysexFromFile(const juce::File& file);
    bool exportCurrentToneSysex(const juce::File& file);
    bool exportNvramBackup(const juce::File& file);
    bool importNvramBackup(const juce::File& file);

    // Lock-free UI actions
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
    void uiBeginParamGesture(const juce::String& id);
    void uiEndParamGesture(const juce::String& id);

    JX8PUiSnapshot getUiSnapshot() const;
    suite::HardwareRomInfo buildHardwareRomInfo() const;

    // Shared Suite API
    MidiCcMapping& midiCc() { return midiCc_; }
    const suite::ExtendedSettings& getExtendedSettings() const noexcept { return extSettings_; }
    void applyExtendedSettings(const suite::ExtendedSettings& next);
    suite::MtsEspClient& mtsClient() noexcept { return mtsEsp_; }
    suite::PatchBankManager& patchManager() noexcept { return patchManager_; }
    void rebuildPatchManagerBanks();
    bool loadPatchRecord(const suite::PatchRecord& rec);
    bool saveCurrentPatchToUserBank(const juce::String& name, const juce::String& bankId);
    void revertToSavedPatch();
    void initPatch();
    void mutateCurrentPatch(float amount);
    void copyPatchToClipboard();
    bool pastePatchFromClipboard();
    bool importPatchFile(const juce::File& file);
    bool exportPatchPackZip(const juce::File& destZip);
    bool createUserPatchBank(const juce::String& name);
    bool renameUserPatchBank(const juce::String& bankId, const juce::String& newName);
    bool duplicateUserPatchBank(const juce::String& bankId);
    bool deleteUserPatchBank(const juce::String& bankId);
    bool performUndo();
    bool performRedo();
    bool canUndo() const;
    bool canRedo() const;
    void selectAbSlot(int slot);
    void copyActiveAbSlot();
    int abActiveSlot() const noexcept { return abSlots_.activeSlot(); }
    bool isPatchDirty() const noexcept { return patchDirty_.load(std::memory_order_relaxed); }
    juce::File renderPreviewWav();

    int savedEditorWidth() const noexcept { return savedEditorW_.load(std::memory_order_relaxed); }
    int savedEditorHeight() const noexcept { return savedEditorH_.load(std::memory_order_relaxed); }
    void setSavedEditorSize(int w, int h) noexcept {
        savedEditorW_.store(w, std::memory_order_relaxed);
        savedEditorH_.store(h, std::memory_order_relaxed);
    }

    juce::AudioProcessorValueTreeState apvts;

private:
    struct UiCmd {
        enum class Type : uint8_t {
            PressBtn, BendRange, PortaOn, HoldPedal, ModTrig, PortaTime, EditSlider,
            PitchBend, Aftertouch, IntProtect, CartIns, CartProt, Pg800, LocalKey, Audition, Panic
        } type = Type::Panic;
        int i1 = 0;
        int i2 = 0;
        float f1 = 0.0f;
    };

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void timerCallback() override;
    void enqueueCmd(const UiCmd& cmd) noexcept;
    void drainUiCommandsLocked();
    void syncApvtsToBoardLocked();
    void syncBoardToApvtsLocked();
    void emitMidiClockIfNeededLocked(int numSamples, double bpm, bool playing);
    void setToastLocked(const juce::String& msg, double seconds = 3.0);
    void refreshSnapshotLocked();
    bool tryLoadZip(const juce::File& zipFile);
    bool tryLoadDirectory(const juce::File& dir);
    juce::MemoryBlock capturePatchStateBlock();
    void applyPatchStateBlock(const juce::MemoryBlock& mb, bool preserveLocked = false);

    mutable std::mutex boardMutex_;
    jx8p::JX8PBoard board_;

    MidiCcMapping midiCc_{ apvts };
    suite::StateUndoManager undo_;
    suite::AbCompareSlots abSlots_;
    suite::ExtendedSettings extSettings_;
    mutable suite::TripleBuffer<suite::RtSettings> rtSettings_;
    suite::MtsEspClient mtsEsp_;
    suite::SafetyLimiter safetyLimiter_;
    suite::MidiOutFramer<> midiOutFramer_;
    suite::PatchBankManager patchManager_{ "OpenAM-JX8P" };
    juce::File userBanksRoot_;
    juce::MemoryBlock lastSavedBlock_;
    juce::MemoryBlock clipboardBlock_;

    suite::SpscRing<UiCmd, 256> uiCmdFifo_;
    mutable suite::TripleBuffer<JX8PUiSnapshotPod> snapPodBuf_;

    std::atomic<float> peakL_{ 0.0f };
    std::atomic<float> peakR_{ 0.0f };
    std::array<bool, 128> midiActiveNotes_{};
    std::array<int, 35> lastPg800Val_{};

    juce::String loadedRomPath_;
    juce::String romSourceName_;
    std::string loadedRomSha256_;
    uint32_t loadedRomCrc32_ = 0;
    char statusToastBuf_[128]{};
    int toastFramesRemaining_ = 0;
    double sampleRate_ = 48000.0;
    bool hostWasPlaying_ = false;
    double midiClockPhase_ = 0.0;
    float lastCpuPct_ = 0.0f;
    std::atomic<bool> patchDirty_{ false };
    std::atomic<int> savedEditorW_{ 0 };
    std::atomic<int> savedEditorH_{ 0 };

    suite::LastSessionState lastSession_{ *this, "OpenAM-JX8P" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenJX8PProcessor)
};
