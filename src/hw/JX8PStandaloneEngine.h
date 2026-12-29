/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include "JX8PParams.h"
#include "hw/JX8PAnalog.h"
#include "hw/JX8PBoard.h"
#include "hw/JX8PSysex.h"
#include <array>
#include <cstdint>
#include <string>

namespace jx8p {

// Pure C++17 standalone voice engine driving 4x6 (24-voice) JX8PAnalog silicon banks
// directly from any 59-byte JX-8P tone when proprietary firmware EPROMs are not loaded.
class JX8PStandaloneEngine {
public:
    static constexpr int kVoicesPerBank = 6;
    static constexpr int kNumBanks = 4;
    static constexpr int kMaxVoices = kNumBanks * kVoicesPerBank;

    JX8PStandaloneEngine();

    void reset();
    void setSampleRate(double sr);
    double getSampleRate() const noexcept { return sampleRate_; }
    void setPolyphonyLimit(int limit) noexcept;
    int  getPolyphonyLimit() const noexcept { return polyphonyLimit_; }

    void loadTone59(const Tone59& tone, uint8_t bank0to3 = 2, uint8_t slot0to31 = 0);
    const Tone59& currentTone() const noexcept { return tone_; }
    void setToneParam(uint8_t paramIndex, uint8_t val7);
    uint8_t getToneParam(uint8_t paramIndex) const noexcept;
    void setToneNameChar(int idx0to9, char asciiChar) noexcept;
    std::string getCurrentToneName() const;

    // Level 2 & front-panel performance state
    void setKeyAssignMode(int mode0to5) noexcept;
    int  getKeyAssignMode() const noexcept { return keyAssignMode_; }
    void setAftertouchMode(int mode0to3) noexcept; // 0=OFF, 1=Vib, 2=Brill, 3=Vol (mutually exclusive)
    int  getAftertouchMode() const noexcept { return aftertouchMode_; }
    uint8_t getAftertouchMask() const noexcept;
    void setBendRangeIndex(int idx0to3) noexcept;
    int  getBendRangeIndex() const noexcept { return bendRangeIdx_; }
    void setPortamentoOn(bool on) noexcept { portaOn_ = on; }
    bool getPortamentoOn() const noexcept { return portaOn_; }
    void setPortamentoTime(float norm01) noexcept;
    float getPortamentoTime() const noexcept { return portaTime_; }
    void setEditSlider(float norm01) noexcept;
    float getEditSlider() const noexcept { return editSlider_; }
    void setPitchBend(float bipolar) noexcept;
    float getPitchBend() const noexcept { return pitchBend_; }
    void setModWheel(float norm01) noexcept;
    float getModWheel() const noexcept { return modWheel_; }
    void setModPush(bool pushed) noexcept { modPush_ = pushed; }
    bool getModPush() const noexcept { return modPush_; }
    void setAftertouchSlider(float norm01) noexcept;
    float getAftertouchSlider() const noexcept { return aftertouchSlider_; }
    void setChannelPressure(float norm01) noexcept;
    float getChannelPressure() const noexcept { return channelPressure_; }
    void setHoldPedal(bool down) noexcept;
    bool getHoldPedal() const noexcept { return holdPedal_; }
    void setBendLfoDepth(uint8_t val7) noexcept { bendLfoDepth_ = val7 & 0x7Fu; }
    uint8_t getBendLfoDepth() const noexcept { return bendLfoDepth_; }
    void setUnisonDetune(uint8_t val7) noexcept { unisonDetune_ = val7 & 0x7Fu; }
    uint8_t getUnisonDetune() const noexcept { return unisonDetune_; }
    void setMasterTuneHz(double hz) noexcept;
    double getMasterTuneHz() const noexcept { return masterTuneHz_; }
    void setMidiVolume(float norm01) noexcept;
    void setEditMode(uint8_t mode, uint8_t paramIdx = 0) noexcept;
    uint8_t getEditMode() const noexcept { return editMode_; }
    uint8_t getEditParamIndex() const noexcept { return editParamIdx_; }
    void setBankAndSlot(uint8_t bank0to3, uint8_t slot0to31) noexcept;
    uint8_t getActiveBank() const noexcept { return activeBank_; }
    uint8_t getActiveToneNum() const noexcept { return activeToneNum_; }

    // MIDI performance events
    void noteOn(int midiNote, int velocity);
    void noteOff(int midiNote);
    void allNotesOff();
    void resetAllControllers(); // CC 121

    // Audio rendering through real JX8PAnalog silicon
    void processAudio(float* outL, float* outR, int numSamples, float masterGain = 1.0f);

    // Authentic 16-char VFD readout, 6 hardware LED states, and 24-voice telemetry
    std::string getVfdText() const;
    JX8PBoard::PanelLeds getPanelLeds() const noexcept;
    const JX8PAnalog& analog() const noexcept { return banks_[0]; }
    JX8PAnalog& analogMut() noexcept { return banks_[0]; }
    const JX8PAnalog& analogBank(int bankIndex) const noexcept;
    JX8PAnalog::VoiceTelemetry getVoiceTelemetry(int voice) const noexcept;
    int activeVoiceCount() const noexcept;

private:
    enum class EnvStage : uint8_t { Idle = 0, Attack, Decay, Sustain, Release };

    struct AdsrState {
        EnvStage stage = EnvStage::Idle;
        float value = 0.0f;
    };

    struct Voice {
        bool active = false;
        bool gate = false;
        bool heldByPedal = false;
        int note = 60;
        float velocity = 1.0f;
        double currentNote = 60.0;
        double targetNote = 60.0;
        float unisonOffsetCents = 0.0f;
        uint64_t age = 0;
        AdsrState env1{};
        AdsrState env2{};
        float gateSmooth = 0.0f;
        double lfoDelaySec = 0.0;
    };

    void pushStaticToneRegisters();
    void writeSh(int bank, uint8_t muxChan, uint16_t val12);
    void writeGlobalSh(uint8_t muxChan, uint16_t val12);
    void writeVoicePit(int voice, int dco, double freqHz, double dcoClkHz);
    void triggerVoice(int idx, int midiNote, float vel01, float detuneCents, bool retriggerEnv);
    int  allocatePolyVoice(int midiNote, bool reuseSameNote);
    void stepControlTick(double dtSec);
    void stepAdsr(AdsrState& env, float aSec, float dSec, float sus, float rSec, double dtSec);
    float evaluateEnvSource(const Voice& v, int modeStep) const noexcept;
    float velocityScale(float vel01, int dynStep) const noexcept;
    static double envKeyFollowScale(int midiNote, int kfStep) noexcept;
    static float rate7ToSeconds(uint8_t val7, bool isAttack) noexcept;

    std::array<JX8PAnalog, kNumBanks> banks_{};
    std::array<bool, kNumBanks> bankActive_{ { true, false, false, false } };
    Tone59 tone_{};
    double sampleRate_ = 48000.0;
    int polyphonyLimit_ = kMaxVoices;

    std::array<Voice, kMaxVoices> voices_{};
    std::array<int, 32> monoNoteStack_{};
    std::array<int, 32> monoVelStack_{};
    int monoStackSize_ = 0;
    uint64_t voiceAgeCounter_ = 0;
    int nextPolyRobin_ = 0;
    double lastTriggeredNote_ = 60.0;

    // Global LFO
    double lfoPhase_ = 0.0;
    float lfoRandVal_ = 0.0f;
    uint32_t lfoRng_ = 0x5A17C931u;

    // Panel / Level 2 state
    uint8_t activeBank_ = 2;     // 0=Cart, 1=Int, 2=Preset A, 3=Preset B
    uint8_t activeToneNum_ = 16; // 0..31 (default P17 SOUNDTRACK)
    int keyAssignMode_ = 0;      // 0..5 -> Poly1, Uni1, Solo1, Poly2, Uni2, Solo2
    int aftertouchMode_ = 0;     // 0=OFF, 1=Vib, 2=Brill, 3=Vol
    int bendRangeIdx_ = 0;       // 0=2, 1=3, 2=4, 3=7 semitones
    bool portaOn_ = false;
    float portaTime_ = 0.0f;
    float editSlider_ = 0.5f;
    float pitchBend_ = 0.0f;
    float modWheel_ = 0.0f;
    bool modPush_ = false;
    float aftertouchSlider_ = 0.0f;
    float channelPressure_ = 0.0f;
    bool holdPedal_ = false;
    uint8_t bendLfoDepth_ = 40;
    uint8_t unisonDetune_ = 12;
    double masterTuneHz_ = 440.0;
    float midiVolume_ = 1.0f;

    uint8_t editMode_ = 0;      // 0=Play, 4=Tune, 5=MIDI, 6=Name, 7=Parameter Edit
    uint8_t editParamIdx_ = 23; // Active param in edit mode
    double editDisplayHoldSec_ = 0.0;
    double ledBlinkPhaseSec_ = 0.0;
    int controlLeft_ = 0;
    bool noteEventPending_ = false;
};

} // namespace jx8p
