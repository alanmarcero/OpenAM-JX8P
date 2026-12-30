/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "JX8PParams.h"
#include "hw/JX8PBoard.h"
#include "hw/JX8PStandaloneEngine.h"
#include "hw/JX8PSysex.h"
#include "suite/AbSlots.h"
#include "suite/AnalogUnisonEnsemble.h"
#include "suite/AnalogUnisonStrip.h"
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

    char vfdChars[16]{ ' ', ' ', 'C', '0', '1', ' ', 'B', 'A', ' ', 'J', 'P', '0', '8', ' ', '0', '2' };
    bool vfdBlink[16]{};
    int  vfdCursorCol = 0;
    bool vfdCursorBlink = false;

    jx8p::JX8PBoard::PanelLeds leds;
    uint8_t activeBank = 0;
    uint8_t activeToneNum = 0;
    uint8_t keyAssignMode = 0;
    uint8_t editMode = 0;
    uint8_t editParamIndex = 23;
    uint8_t aftertouchMask = 0;

    int currentProgram = 0;
    juce::String activeBankId = "alan_m_bank_a";
    juce::String activeBankName = "Alan M Bank A";
    juce::String activeProgramName = "BA JP08 02";
    std::array<char, 10> toneNameChars{ 'B', 'A', ' ', 'J', 'P', '0', '8', ' ', '0', '2' };
    juce::String activePatchUri = "alan_m_bank_a::01";
    bool patchDirty = false;

    std::array<uint8_t, 48> params{};
    std::array<juce::String, 32> bankToneNames{};
    std::array<bool, 128> activeNotes{};

    int   bendRangeIdx = 0;
    bool  portaOn = false;
    bool  holdPedal = false;
    bool  modPush = false;
    float portaTime = 0.0f;
    float editSlider = 0.5f;
    float pitchBend = 0.0f;
    float modWheel = 0.0f;
    float aftertouch = 0.0f;
    uint8_t bendLfoDepth = 40;
    uint8_t unisonDetune = 12;
    double masterTuneHz = 440.0;
    bool turboMidi = true;

    bool internalProtect = false;
    bool cartridgeInserted = true;
    bool cartridgeProtect = false;
    bool auditionChordActive = false;

    jx8p::JX8PAnalog::ChorusMode chorusMode = jx8p::JX8PAnalog::ChorusMode::Off;
    jx8p::JX8PAnalog::Wave dco1Wave = jx8p::JX8PAnalog::Wave::Saw;
    jx8p::JX8PAnalog::Wave dco2Wave = jx8p::JX8PAnalog::Wave::Saw;
    jx8p::JX8PAnalog::XMod xmodMode = jx8p::JX8PAnalog::XMod::Off;
    int hpfStep = 0;

    std::array<jx8p::JX8PAnalog::VoiceTelemetry, 24> voices{};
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
    char vfdChars[16]{ ' ', ' ', 'C', '0', '1', ' ', 'B', 'A', ' ', 'J', 'P', '0', '8', ' ', '0', '2' };
    bool vfdBlink[16]{};
    int  vfdCursorCol = 0;
    bool vfdCursorBlink = false;
    jx8p::JX8PBoard::PanelLeds leds;
    uint8_t activeBank = 0;
    uint8_t activeToneNum = 0;
    uint8_t keyAssignMode = 0;
    uint8_t editMode = 0;
    uint8_t editParamIndex = 23;
    uint8_t aftertouchMask = 0;
    int currentProgram = 0;
    char activeBankId[48] = "alan_m_bank_a";
    char activeBankName[48] = "Alan M Bank A";
    char activeProgramName[32] = "BA JP08 02";
    std::array<char, 10> toneNameChars{ 'B', 'A', ' ', 'J', 'P', '0', '8', ' ', '0', '2' };
    char activePatchUri[96] = "alan_m_bank_a::01";
    bool patchDirty = false;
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
    float modWheel = 0.0f;
    float aftertouch = 0.0f;
    uint8_t bendLfoDepth = 40;
    uint8_t unisonDetune = 12;
    double masterTuneHz = 440.0;
    bool turboMidi = true;
    bool internalProtect = false;
    bool cartridgeInserted = true;
    bool cartridgeProtect = false;
    bool auditionChordActive = false;
    jx8p::JX8PAnalog::ChorusMode chorusMode = jx8p::JX8PAnalog::ChorusMode::Off;
    jx8p::JX8PAnalog::Wave dco1Wave = jx8p::JX8PAnalog::Wave::Saw;
    jx8p::JX8PAnalog::Wave dco2Wave = jx8p::JX8PAnalog::Wave::Saw;
    jx8p::JX8PAnalog::XMod xmodMode = jx8p::JX8PAnalog::XMod::Off;
    int hpfStep = 0;
    std::array<jx8p::JX8PAnalog::VoiceTelemetry, 24> voices{};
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

struct BundledPresetBank {
    juce::String id;
    juce::String name;
    suite::BankKind kind = suite::BankKind::Factory;
    std::vector<jx8p::Tone59> tones;
};

class OpenJX8PProcessor : public juce::AudioProcessor {
public:
    static juce::String pg800ParamIdFor(uint8_t paramIndex);

    OpenJX8PProcessor();
    ~OpenJX8PProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "OpenAM-JX8P"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    // Standalone release 127 falls 60 dB in 133.1 s; the chorus has no feedback.
    double getTailLengthSeconds() const override { return 140.0; }

    int getNumPrograms() override { return 96; }
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // Test isolation seam so headless runs never touch ~/Documents or ~/Library.
    void setTestStorageRoot(const juce::File& rootDir);

    // ROM / SysEx / NVRAM / Cartridge I/O
    bool autoDiscoverAndLoadRoms();
    bool loadRomFromFile(const juce::File& file);
    bool loadSysexFromFile(const juce::File& file);
    bool exportCurrentToneSysex(const juce::File& file);
    bool exportCurrentBankSysex(const juce::File& file);
    bool exportNvramBackup(const juce::File& file);
    bool importNvramBackup(const juce::File& file);

    // Lock-free UI actions
    void pressButton(jx8p::JX8PBoard::Button btn, bool down);
    void tapButton(jx8p::JX8PBoard::Button btn);
    void selectEditMapParam(uint8_t paramIndex);
    void setBendRangeIndex(int idx);
    void setPortamentoOn(bool on);
    void setHoldPedal(bool down);
    void setModTrigger(bool pushed);
    void setModWheel(float norm01);
    void setPortamentoTime(float norm01);
    void setEditSlider(float norm01);
    void setPitchBend(float bipolar);
    void setAftertouch(float norm01);
    void setKeyPressure(float norm01);
    void setKeyAssignMode(int mode0to5);
    void setAftertouchMode(int mode0to3);
    void setBendLfoDepth(uint8_t val7);
    void setUnisonDetune(uint8_t val7);
    void setTurboMidi(bool enabled);
    void setToneNameChar(int idx0to9, char asciiChar);
    void setInternalProtect(bool protect);
    void setCartridgeInserted(bool inserted);
    void setCartridgeProtect(bool protect);
    void sendPg800Param(uint8_t paramIndex, uint8_t value7bit);
    void sendPg800ManualMode();
    void sendLocalKey(int midiNote, int velocity);
    void triggerAuditionChord(bool down);
    void triggerVersionBanner();
    void allNotesOff();
    void uiBeginParamGesture(const juce::String& id);
    void uiEndParamGesture(const juce::String& id);
    void pushUndoCheckpoint(const char* label = "edit");

    JX8PUiSnapshot getUiSnapshot() const;
    suite::HardwareRomInfo buildHardwareRomInfo() const;

    // Preset / Bank navigation across all 664+ bundled & user presets
    const std::vector<BundledPresetBank>& bundledBanks() const noexcept { return bundledBanks_; }
    bool selectBankAndSlot(const juce::String& bankId, int slotIdx);
    void stepPatch(int delta);
    void setDemoSnapshotState(bool frozen);

    // Shared Suite API
    MidiCcMapping& midiCc() { return midiCc_; }
    const suite::ExtendedSettings& getExtendedSettings() const noexcept { return extSettings_; }
    void applyExtendedSettings(const suite::ExtendedSettings& next);
    suite::PatchBankManager& patchManager() noexcept { return patchManager_; }
    void rebuildPatchManagerBanks();
    bool loadPatchRecord(const suite::PatchRecord& rec);
    bool saveCurrentPatchToUserBank(const juce::String& name, const juce::String& category,
                                    const juce::String& bankId = "user_default");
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
    bool isPg800Expanded() const noexcept { return pg800Expanded_.load(std::memory_order_relaxed); }
    void setPg800Expanded(bool expanded) noexcept { pg800Expanded_.store(expanded, std::memory_order_relaxed); }

    // Test-only lock helper used by headless verification to prove try_to_lock clears MIDI.
    std::unique_lock<std::mutex> acquireBoardLockForTest() { return std::unique_lock<std::mutex>(boardMutex_); }

    juce::AudioProcessorValueTreeState apvts;

private:
    struct UiCmd {
        enum class Type : uint8_t {
            PressBtn, BendRange, PortaOn, HoldPedal, ModTrig, ModWheel, PortaTime, EditSlider,
            PitchBend, Aftertouch, KeyPressure, KeyAssign, AtMode, BendLfo, UniDetune, ToneNameChar,
            IntProtect, CartIns, CartProt, Pg800, PgManual, SelectEditParam, LocalKey, Audition, Panic
        } type = Type::Panic;
        int i1 = 0;
        int i2 = 0;
        float f1 = 0.0f;
    };

    struct ApvtsSyncBundle {
        std::array<int, jx8p::kToneParamCount> toneVals{};
        int bendRange = 0;
        bool portaOn = false;
        float portaTime = 0.0f;
        float editSlider = 0.5f;
        float aftertouch = 0.0f;
        int keyAssign = 0;
        int atMode = 0;
        int bendLfo = 40;
        int uniDetune = 12;
        float masterTuneHz = 440.0f;
    };

    struct InternalProgNamesPod {
        std::array<std::array<char, 16>, 32> formatted{};
    };

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void loadBundledPresetBanks();
    bool seedAlanMCartridgeLocked();
    void applyStandalonePanelButtonLocked(jx8p::JX8PBoard::Button btn, bool down);
    void enqueueCmd(const UiCmd& cmd) noexcept;
    void drainUiCommandsLocked();
    void tickPendingEditTapsLocked(double elapsedMs);
    void syncApvtsToEngineLocked();
    ApvtsSyncBundle captureEngineToApvtsLocked();
    void applyApvtsBundleUnlocked(const ApvtsSyncBundle& b, bool preserveLocked);
    void emitMidiClockIfNeededLocked(int numSamples, double bpm, bool playing, bool forwardClock);
    void setToastLocked(const juce::String& msg, double seconds = 3.0);
    void refreshSnapshotLocked();
    bool tryLoadZip(const juce::File& zipFile);
    bool tryLoadDirectory(const juce::File& dir);
    juce::MemoryBlock capturePatchStateBlock();
    void applyPatchStateBlock(const juce::MemoryBlock& mb, bool preserveLocked = false);
    void sendMidiToActiveEngineLocked(const juce::MidiMessage& msg, const suite::RtSettings& rt);
    void sendPanicLocked();

    static constexpr int kHwBoardCount = 4;
    static constexpr int kHwVoicesPerBoard = 6;
    static constexpr int kTotalVoices = kHwBoardCount * kHwVoicesPerBoard;

    template <typename Fn>
    void forEachBoardLocked(Fn&& fn) {
        for (auto& b : boards_) fn(*b);
    }
    void wakeExpansionBoardsLocked(double ms = 50.0) noexcept;
    bool shouldStepExpansionBoardLocked(int boardIdx) const noexcept;
    int  chooseHwBoardForNoteOnLocked(bool isUnison, int maxBoards) noexcept;
    void routeHwNoteOnLocked(uint8_t statusByte, int note, uint8_t vel, bool isLocalKey, int polyLimit);
    void routeHwNoteOffLocked(uint8_t statusByte, int note, uint8_t vel, bool isLocalKey);
    void releaseHwSustainedNotesLocked();
    void releaseExpansionBoardNotesLocked();
    void clearHwVoiceRoutingLocked() noexcept;

    mutable std::mutex boardMutex_;
    std::array<std::unique_ptr<jx8p::JX8PBoard>, kHwBoardCount> boards_;
    jx8p::JX8PBoard& board_;
    jx8p::JX8PStandaloneEngine standalone_;
    std::array<int8_t, 128> hwNoteBoard_{};
    std::array<bool, 128> hwNoteHeld_{};
    std::array<bool, 128> hwNoteSustained_{};
    std::array<int, kHwBoardCount> hwBoardNoteCount_{};
    std::array<int, kHwBoardCount> hwBoardSyncSamples_{};
    int hwStealRobin_ = 0;
    bool hwHoldPedal_ = false;
    std::vector<BundledPresetBank> bundledBanks_;
    std::array<jx8p::Tone59, 32> internalSramTones_{};
    std::array<jx8p::Tone59, 32> cartSramTones_{};

    MidiCcMapping midiCc_{ apvts };
    const MidiCcMapping::Entry* ccMasterVol_ = nullptr;
    const MidiCcMapping::Entry* ccTurboMidi_ = nullptr;
    const MidiCcMapping::Entry* ccPortaTime_ = nullptr;
    const MidiCcMapping::Entry* ccEditSlider_ = nullptr;
    const MidiCcMapping::Entry* ccAftertouch_ = nullptr;
    const MidiCcMapping::Entry* ccBendRange_ = nullptr;
    const MidiCcMapping::Entry* ccPortaOn_ = nullptr;
    const MidiCcMapping::Entry* ccKeyAssign_ = nullptr;
    const MidiCcMapping::Entry* ccAtMode_ = nullptr;
    const MidiCcMapping::Entry* ccBendLfo_ = nullptr;
    const MidiCcMapping::Entry* ccUniDetune_ = nullptr;
    const MidiCcMapping::Entry* ccMasterTune_ = nullptr;
    const MidiCcMapping::Entry* ccUnisonOn_ = nullptr;
    const MidiCcMapping::Entry* ccUnisonModel_ = nullptr;
    const MidiCcMapping::Entry* ccUnisonVoices_ = nullptr;
    const MidiCcMapping::Entry* ccUnisonDetune_ = nullptr;
    const MidiCcMapping::Entry* ccUnisonSpread_ = nullptr;
    const MidiCcMapping::Entry* ccUnisonBody_ = nullptr;
    const MidiCcMapping::Entry* ccUnisonVintage_ = nullptr;
    std::array<const MidiCcMapping::Entry*, jx8p::kToneParamCount> ccTone_{};
    suite::StateUndoManager undo_;
    suite::AbCompareSlots abSlots_;
    suite::ExtendedSettings extSettings_;
    mutable suite::TripleBuffer<suite::RtSettings> rtSettings_;
    suite::AnalogUnisonEnsemble unisonEnsemble_;
    suite::SafetyLimiter safetyLimiter_;
    suite::MidiOutFramer<16384> midiOutFramer_;
    suite::PatchBankManager patchManager_{ "OpenAM-JX8P" };
    juce::File userBanksRoot_;
    juce::MemoryBlock lastSavedBlock_;
    juce::MemoryBlock clipboardBlock_;

    suite::SpscRing<UiCmd, 256> uiCmdFifo_;
    std::array<jx8p::JX8PBoard::Button, 4> pendingEditTaps_{};
    int pendingEditTapHead_ = 0;
    int pendingEditTapCount_ = 0;
    double pendingEditTapWaitMs_ = 0.0;
    juce::MidiBuffer deferredMidi_; // MIDI from blocks that missed boardMutex_ or had zero samples, played at the next block
    mutable suite::TripleBuffer<JX8PUiSnapshotPod> snapPodBuf_;
    mutable suite::TripleBuffer<InternalProgNamesPod> internalProgNamesBuf_;
    mutable std::mutex internalProgNamesReadMutex_;
    std::atomic<int> currentProgramAtomic_{ 0 };

    std::atomic<float> peakL_{ 0.0f };
    std::atomic<float> peakR_{ 0.0f };
    std::array<bool, 128> midiActiveNotes_{};
    std::array<int8_t, 128> mappedNoteForInput_{};
    std::array<int, jx8p::kToneParamCount> lastToneVal_{};
    float lastPortaTimeApvts_ = 0.0f;
    float lastEditSliderApvts_ = 0.5f;
    float lastAftertouchApvts_ = 0.0f;
    int lastBendRangeApvts_ = 0;
    bool lastPortaOnApvts_ = false;
    int lastKeyAssignApvts_ = 0;
    int lastAtModeApvts_ = 0;
    int lastBendLfoApvts_ = 40;
    int lastUniDetuneApvts_ = 12;
    float lastMasterTuneApvts_ = 440.0f;
    float modWheelNorm_ = 0.0f;

    juce::String activeBankId_{ "alan_m_bank_a" };
    juce::String activeBankName_{ "Alan M Bank A" };
    juce::String activePatchUri_{ "alan_m_bank_a::01" };
    int activeBankSlot_ = 0;

    juce::String loadedRomPath_;
    juce::String romSourceName_;
    std::string loadedRomSha256_;
    uint32_t loadedRomCrc32_ = 0;
    char statusToastBuf_[128]{};
    int toastFramesRemaining_ = 0;
    double sampleRate_ = 48000.0;
    float masterGainSm_ = -1.0f; // smoothed master_volume, -1 before the first block
    bool bypassReleased_ = false;
    bool auditionChordActive_ = false;
    bool hostWasPlaying_ = false;
    double midiClockPhase_ = 0.0;
    float lastCpuPct_ = 0.0f;
    bool demoFrozen_ = false;
    std::atomic<bool> patchDirty_{ false };
    std::atomic<int> savedEditorW_{ 0 };
    std::atomic<int> savedEditorH_{ 0 };
    std::atomic<bool> pg800Expanded_{ false };

    suite::LastSessionState lastSession_{ *this, "OpenAM-JX8P" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenJX8PProcessor)
};
