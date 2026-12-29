/* SPDX-License-Identifier: MPL-2.0 */
#include "hw/JX8PStandaloneEngine.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace jx8p {

namespace {

static constexpr double kTwoPi = 6.28318530717958647692;
// 8155 timer count: IC32a drops 1 DCO2 clock per count (Service Manual p. 28).
static constexpr int kDco2SwallowCount = 102;

uint8_t rangeStepToPortANibble(int step0to3) noexcept {
    static constexpr uint8_t kNib[4] = { 0x00u, 0x08u, 0x0Cu, 0x0Eu }; // 16', 8', 4', 2'
    return kNib[std::clamp(step0to3, 0, 3)];
}

double rangeStepToDcoClock(int step0to3) noexcept {
    static constexpr double kDiv[4] = { 8.0, 4.0, 2.0, 1.0 };
    return JX8PAnalog::kDcoMasterClockHz / kDiv[std::clamp(step0to3, 0, 3)];
}

uint8_t waveStepToPortCBits(int step0to3) noexcept {
    // Verified Manual p. 30 erratum: 0=Noise, 1=Square, 2=Pulse, 3=Saw
    if (step0to3 == 0) return 0u;
    if (step0to3 == 1) return 6u;
    return 5u; // Saw or Pulse selected via DCO saw charging DAC != 0x800 vs == 0x800
}

uint8_t xmodStepToPortBBits(int step0to3) noexcept {
    static constexpr uint8_t kBits[4] = { 0x02u, 0x03u, 0x01u, 0x00u }; // OFF, SNC1, SNC2, XMOD
    return kBits[std::clamp(step0to3, 0, 3)];
}

uint8_t chorusStepToPortBBits(int step0to2) noexcept {
    static constexpr uint8_t kBits[3] = { 0x40u, 0x00u, 0x80u }; // OFF, I, II
    return kBits[std::clamp(step0to2, 0, 2)];
}

} // namespace

JX8PStandaloneEngine::JX8PStandaloneEngine() {
    tone_ = JX8PSysex::makeInitTone();
    reset();
}

void JX8PStandaloneEngine::reset() {
    for (int b = 0; b < kNumBanks; ++b) {
        banks_[size_t(b)].reset();
        banks_[size_t(b)].setSampleRate(sampleRate_);
        banks_[size_t(b)].seedBankVariance(b);
    }
    bankActive_ = { true, false, false, false };
    for (auto& v : voices_) v = Voice{};
    monoStackSize_ = 0;
    voiceAgeCounter_ = 0;
    nextPolyRobin_ = 0;
    lfoPhase_ = 0.0;
    lfoRandVal_ = 0.0f;
    pitchBend_ = 0.0f;
    modWheel_ = 0.0f;
    modPush_ = false;
    channelPressure_ = 0.0f;
    holdPedal_ = false;
    editDisplayHoldSec_ = 0.0;
    ledBlinkPhaseSec_ = 0.0;
    controlLeft_ = 0;
    noteEventPending_ = false;
    pushStaticToneRegisters();
}

void JX8PStandaloneEngine::setSampleRate(double sr) {
    if (sr <= 8000.0 || sr > 384000.0) return;
    sampleRate_ = sr;
    for (auto& bank : banks_) bank.setSampleRate(sr);
}

void JX8PStandaloneEngine::setPolyphonyLimit(int limit) noexcept {
    polyphonyLimit_ = (limit <= 0) ? kMaxVoices : std::clamp(limit, 1, kMaxVoices);
}

const JX8PAnalog& JX8PStandaloneEngine::analogBank(int bankIndex) const noexcept {
    return banks_[size_t(std::clamp(bankIndex, 0, kNumBanks - 1))];
}

JX8PAnalog::VoiceTelemetry JX8PStandaloneEngine::getVoiceTelemetry(int voice) const noexcept {
    if (voice < 0 || voice >= kMaxVoices) return {};
    return banks_[size_t(voice / kVoicesPerBank)].getVoiceTelemetry(voice % kVoicesPerBank);
}

int JX8PStandaloneEngine::activeVoiceCount() const noexcept {
    int count = 0;
    for (const auto& v : voices_) {
        if (v.active) ++count;
    }
    return count;
}

void JX8PStandaloneEngine::loadTone59(const Tone59& tone, uint8_t bank0to3, uint8_t slot0to31) {
    tone_ = tone;
    JX8PSysex::sanitizeTone59(tone_);
    activeBank_ = bank0to3 & 0x03u;
    activeToneNum_ = slot0to31 & 0x1Fu;
    editDisplayHoldSec_ = 0.0;
    pushStaticToneRegisters();
}

void JX8PStandaloneEngine::setToneParam(uint8_t paramIndex, uint8_t val7) {
    if (paramIndex >= 48) return;
    const size_t idx = 11u + size_t(paramIndex);
    if (JX8PSysex::isUnusedToneByte(idx)) return;
    tone_[idx] = val7 & 0x7Fu;
    editParamIdx_ = paramIndex;
    editDisplayHoldSec_ = 2.0;
    pushStaticToneRegisters();
}

uint8_t JX8PStandaloneEngine::getToneParam(uint8_t paramIndex) const noexcept {
    if (paramIndex >= 48) return 0;
    return tone_[11u + size_t(paramIndex)] & 0x7Fu;
}

void JX8PStandaloneEngine::setToneNameChar(int idx0to9, char asciiChar) noexcept {
    if (idx0to9 < 0 || idx0to9 >= 10) return;
    const uint8_t raw = static_cast<uint8_t>(asciiChar) & 0x7Fu;
    tone_[size_t(idx0to9)] = (raw >= 0x20u && raw <= 0x7Eu) ? raw : uint8_t(' ');
}

std::string JX8PStandaloneEngine::getCurrentToneName() const {
    return JX8PSysex::toneNameString(tone_);
}

void JX8PStandaloneEngine::setKeyAssignMode(int mode0to5) noexcept {
    const int next = std::clamp(mode0to5, 0, 5);
    if (next == keyAssignMode_) return;
    keyAssignMode_ = next;
    allNotesOff();
}

void JX8PStandaloneEngine::setAftertouchMode(int mode0to3) noexcept {
    aftertouchMode_ = std::clamp(mode0to3, 0, 3);
}

uint8_t JX8PStandaloneEngine::getAftertouchMask() const noexcept {
    if (aftertouchMode_ == 1) return 0x01u;
    if (aftertouchMode_ == 2) return 0x02u;
    if (aftertouchMode_ == 3) return 0x04u;
    return 0x00u;
}

void JX8PStandaloneEngine::setBendRangeIndex(int idx0to3) noexcept {
    bendRangeIdx_ = std::clamp(idx0to3, 0, 3);
}

void JX8PStandaloneEngine::setPortamentoTime(float norm01) noexcept {
    portaTime_ = std::clamp(norm01, 0.0f, 1.0f);
}

void JX8PStandaloneEngine::setEditSlider(float norm01) noexcept {
    editSlider_ = std::clamp(norm01, 0.0f, 1.0f);
    if (editMode_ == 7) {
        setToneParam(editParamIdx_, uint8_t(std::lround(editSlider_ * 127.0f)));
    }
}

void JX8PStandaloneEngine::setPitchBend(float bipolar) noexcept {
    pitchBend_ = std::clamp(bipolar, -1.0f, 1.0f);
}

void JX8PStandaloneEngine::setModWheel(float norm01) noexcept {
    modWheel_ = std::clamp(norm01, 0.0f, 1.0f);
}

void JX8PStandaloneEngine::setAftertouchSlider(float norm01) noexcept {
    aftertouchSlider_ = std::clamp(norm01, 0.0f, 1.0f);
}

void JX8PStandaloneEngine::setChannelPressure(float norm01) noexcept {
    channelPressure_ = std::clamp(norm01, 0.0f, 1.0f);
}

void JX8PStandaloneEngine::setHoldPedal(bool down) noexcept {
    holdPedal_ = down;
    if (holdPedal_) return;
    for (auto& v : voices_) {
        if (!v.heldByPedal) continue;
        v.heldByPedal = false;
        v.gate = false;
        if (v.env1.stage != EnvStage::Idle) v.env1.stage = EnvStage::Release;
        if (v.env2.stage != EnvStage::Idle) v.env2.stage = EnvStage::Release;
    }
}

void JX8PStandaloneEngine::setMasterTuneHz(double hz) noexcept {
    masterTuneHz_ = std::clamp(hz, 436.0, 448.0);
}

void JX8PStandaloneEngine::setMidiVolume(float norm01) noexcept {
    midiVolume_ = std::clamp(norm01, 0.0f, 1.0f);
}

void JX8PStandaloneEngine::setEditMode(uint8_t mode, uint8_t paramIdx) noexcept {
    editMode_ = mode;
    if (paramIdx < 48) editParamIdx_ = paramIdx;
}

void JX8PStandaloneEngine::setBankAndSlot(uint8_t bank0to3, uint8_t slot0to31) noexcept {
    activeBank_ = bank0to3 & 0x03u;
    activeToneNum_ = slot0to31 & 0x1Fu;
}

void JX8PStandaloneEngine::writeSh(int bank, uint8_t muxChan, uint16_t val12) {
    if (bank < 0 || bank >= kNumBanks) return;
    const uint16_t clamped = std::min<uint16_t>(val12, 0x0FFFu);
    auto& an = banks_[size_t(bank)];
    an.writeMuxSelect(muxChan);
    an.writeDac12(uint8_t((clamped & 0x0Fu) << 4), uint8_t(clamped >> 4));
    an.writeShStrobe(true);
    an.writeShStrobe(false);
}

void JX8PStandaloneEngine::writeGlobalSh(uint8_t muxChan, uint16_t val12) {
    for (int b = 0; b < kNumBanks; ++b) writeSh(b, muxChan, val12);
}

void JX8PStandaloneEngine::writeVoicePit(int voice, int dco, double freqHz, double dcoClkHz) {
    if (voice < 0 || voice >= kMaxVoices) return;
    const double safeHz = std::clamp(freqHz, 8.0, sampleRate_ * 0.44);
    const int div = std::clamp(int(std::lround(dcoClkHz / safeHz)), 2, 65535);
    const int bank = voice / kVoicesPerBank;
    const int slot = voice % kVoicesPerBank;
    const int chip = (dco == 0 ? 0 : 2) + (slot >= 3 ? 1 : 0);
    const uint8_t ch = uint8_t(slot % 3);
    auto& an = banks_[size_t(bank)];
    an.write8253(chip, 3u, uint8_t((ch << 6) | 0x36u));
    an.write8253(chip, ch, uint8_t(div & 0xFF));
    an.write8253(chip, ch, uint8_t((div >> 8) & 0xFF));
}

void JX8PStandaloneEngine::pushStaticToneRegisters() {
    const int dco1Range = (tone_[11] >> 5) & 3;
    const int dco1Wave  = (tone_[12] >> 5) & 3;
    const int dco2Range = (tone_[16] >> 5) & 3;
    const int dco2Wave  = (tone_[17] >> 5) & 3;
    const int xmodStep  = (tone_[18] >> 5) & 3;
    const int hpfStep   = (tone_[33] >> 5) & 3;
    const int chorStep  = (tone_[43] < 32) ? 0 : ((tone_[43] < 64) ? 1 : 2);

    const uint8_t portA = uint8_t(rangeStepToPortANibble(dco1Range) | (rangeStepToPortANibble(dco2Range) << 4));
    const uint8_t portB = uint8_t(xmodStepToPortBBits(xmodStep) | ((hpfStep & 3) << 4) | chorusStepToPortBBits(chorStep));
    const uint8_t portC = uint8_t(waveStepToPortCBits(dco1Wave) | (waveStepToPortCBits(dco2Wave) << 3));

    // DCO1/DCO2 saw-vs-pulse selector DACs (0x800 selects Pulse; != 0x800 selects Saw)
    const uint16_t dco1Dac = (dco1Wave == 2) ? 0x800u : 0x400u;
    const uint16_t dco2Dac = (dco2Wave == 2) ? 0x800u : 0x400u;

    for (int b = 0; b < kNumBanks; ++b) {
        auto& an = banks_[size_t(b)];
        an.write8155(1, portA);
        an.write8155(2, portB);
        an.write8155(3, portC);
        an.write8155(4, uint8_t(kDco2SwallowCount)); // fine tune is folded into the PIT divider
        an.write8155(5, 0xC0u);
        for (int v = 0; v < kVoicesPerBank; ++v) {
            writeSh(b, uint8_t(0xC0 + v), dco1Dac);
            writeSh(b, uint8_t(0xC8 + v), dco2Dac);
        }
    }

    const uint16_t mix1 = uint16_t(std::lround((float(tone_[28]) / 127.0f) * 4095.0f));
    const uint16_t res  = uint16_t(std::lround((float(tone_[35]) / 127.0f) * 4095.0f));
    const uint16_t vcaL = uint16_t(std::lround((float(tone_[41]) / 127.0f) * 4095.0f));
    writeGlobalSh(0xD6u, mix1);
    writeGlobalSh(0xD7u, res);
    writeGlobalSh(0xE7u, uint16_t(4095u - vcaL)); // Active-low VCA level
}

static float lerpCurveByte(float x, float x0, float y0, float x1, float y1) noexcept {
    return (y0 + (y1 - y0) * ((x - x0) / (x1 - x0))) * (1.0f / 255.0f);
}

float JX8PStandaloneEngine::velocityScale(float vel01, int dynStep) const noexcept {
    // Hardware piecewise-linear breakpoints for Dynamics 1/2/3 (normalized 0..255 -> 0..1).
    const float x = std::clamp(vel01, 0.0f, 1.0f) * 127.0f;
    if (dynStep <= 0) return 1.0f;
    if (dynStep == 1) {
        if (x <= 96.0f) return lerpCurveByte(x, 0.0f, 96.0f, 96.0f, 192.0f);
        return lerpCurveByte(x, 96.0f, 192.0f, 127.0f, 255.0f);
    }
    if (dynStep == 2) return lerpCurveByte(x, 0.0f, 0.0f, 127.0f, 255.0f);
    if (x <= 63.0f) return lerpCurveByte(x, 0.0f, 8.0f, 63.0f, 64.0f);
    if (x <= 111.0f) return lerpCurveByte(x, 63.0f, 64.0f, 111.0f, 162.0f);
    return lerpCurveByte(x, 111.0f, 162.0f, 127.0f, 255.0f);
}

double JX8PStandaloneEngine::envKeyFollowScale(int midiNote, int kfStep) noexcept {
    // Manual p. 14 Note 2:
    // OFF: uniform; 1: C7(96) is 0.5x C2(36); 2: midpoint is 0.5x; 3: quarter span is 0.5x
    if (kfStep <= 0) return 1.0;
    const double rel = std::max(0.0, double(midiNote - 36));
    if (kfStep == 1) return std::pow(2.0, -rel / 60.0);
    if (kfStep == 2) return std::pow(2.0, -rel / 30.0);
    return std::pow(2.0, -rel / 15.0);
}

float JX8PStandaloneEngine::rate7ToSeconds(uint8_t val7, bool isAttack) noexcept {
    // v2.1 firmware time constant: 10.6 ms at 0 to 23.2 s at 127. Attack 0 is instant.
    if (isAttack && val7 == 0) return 0.0f;
    return float(0.010625 * std::pow(2184.5, double(std::clamp<int>(val7, 0, 127)) / 127.0));
}

float JX8PStandaloneEngine::evaluateEnvSource(const Voice& v, int modeStep) const noexcept {
    // 0 = ENV-2 Inverted, 1 = ENV-2 Normal, 2 = ENV-1 Inverted, 3 = ENV-1 Normal
    if (modeStep == 0) return -v.env2.value;
    if (modeStep == 1) return v.env2.value;
    if (modeStep == 2) return -v.env1.value;
    return v.env1.value;
}

void JX8PStandaloneEngine::triggerVoice(int idx, int midiNote, float vel01,
                                        float detuneCents, bool retriggerEnv) {
    if (idx < 0 || idx >= kMaxVoices) return;
    auto& v = voices_[size_t(idx)];
    const bool wasActive = v.active;
    v.active = true;
    v.gate = true;
    v.heldByPedal = false;
    v.note = midiNote;
    v.velocity = std::clamp(vel01, 0.01f, 1.0f);
    v.targetNote = double(midiNote);
    v.unisonOffsetCents = detuneCents;
    v.age = ++voiceAgeCounter_;

    if (!portaOn_ || (!wasActive && !retriggerEnv)) {
        v.currentNote = portaOn_ ? lastTriggeredNote_ : double(midiNote);
    }
    if (!portaOn_) {
        v.currentNote = double(midiNote);
    }
    lastTriggeredNote_ = double(midiNote);

    if (retriggerEnv || !wasActive || v.env2.stage == EnvStage::Idle || v.env2.stage == EnvStage::Release) {
        v.env1.stage = EnvStage::Attack;
        v.env2.stage = EnvStage::Attack;
        v.lfoDelaySec = 0.0;
    }
}

int JX8PStandaloneEngine::allocatePolyVoice(int midiNote, bool reuseSameNote) {
    const int limit = std::clamp(polyphonyLimit_, 1, kMaxVoices);
    if (reuseSameNote) {
        for (int i = 0; i < limit; ++i) {
            if (voices_[size_t(i)].active && voices_[size_t(i)].note == midiNote) return i;
        }
    }
    // Pack bank 0 first so <=6 voices keep expansion banks 1..3 idle, spilling up to 24 voices seamlessly.
    for (int b = 0; b < kNumBanks; ++b) {
        const int base = b * kVoicesPerBank;
        if (base >= limit) break;
        const int count = std::min(kVoicesPerBank, limit - base);
        for (int step = 0; step < count; ++step) {
            const int idx = base + ((nextPolyRobin_ + step) % count);
            if (!voices_[size_t(idx)].active) {
                nextPolyRobin_ = (idx + 1) % kVoicesPerBank;
                return idx;
            }
        }
    }
    // Prefer oldest releasing voice, otherwise oldest active voice
    int bestRelease = -1;
    uint64_t oldestRelAge = UINT64_MAX;
    int bestAny = 0;
    uint64_t oldestAnyAge = UINT64_MAX;
    for (int i = 0; i < limit; ++i) {
        const auto& v = voices_[size_t(i)];
        if (!v.gate && v.age < oldestRelAge) {
            oldestRelAge = v.age;
            bestRelease = i;
        }
        if (v.age < oldestAnyAge) {
            oldestAnyAge = v.age;
            bestAny = i;
        }
    }
    const int chosen = (bestRelease >= 0) ? bestRelease : bestAny;
    nextPolyRobin_ = (chosen + 1) % kVoicesPerBank;
    return chosen;
}

void JX8PStandaloneEngine::noteOn(int midiNote, int velocity) {
    noteEventPending_ = true;
    if (velocity <= 0) {
        noteOff(midiNote);
        return;
    }
    const int note = std::clamp(midiNote, 0, 127);
    const float vel01 = float(std::clamp(velocity, 1, 127)) / 127.0f;

    // Solo-1 (mode 2) & Solo-2 (mode 5)
    if (keyAssignMode_ == 2 || keyAssignMode_ == 5) {
        const bool hadNotes = (monoStackSize_ > 0);
        if (monoStackSize_ < int(monoNoteStack_.size())) {
            monoNoteStack_[size_t(monoStackSize_)] = note;
            monoVelStack_[size_t(monoStackSize_)] = velocity;
            ++monoStackSize_;
        }
        const bool retrigger = (keyAssignMode_ == 2) || !hadNotes;
        triggerVoice(0, note, vel01, 0.0f, retrigger);
        for (int i = 1; i < kMaxVoices; ++i) {
            voices_[size_t(i)].gate = false;
            voices_[size_t(i)].heldByPedal = false;
            if (voices_[size_t(i)].env2.stage != EnvStage::Idle) {
                voices_[size_t(i)].env1.stage = EnvStage::Release;
                voices_[size_t(i)].env2.stage = EnvStage::Release;
            }
        }
        return;
    }

    // Unison-1 (mode 1) & Unison-2 (mode 4): 2 voices per note -> up to 12 pairs (24 voices)
    if (keyAssignMode_ == 1 || keyAssignMode_ == 4) {
        const float spreadCents = 4.0f + (float(unisonDetune_) / 127.0f) * 32.0f;
        const int numPairs = std::max(1, std::clamp(polyphonyLimit_, 2, kMaxVoices) / 2);
        int chosenPair = -1;
        for (int p = 0; p < numPairs; ++p) {
            if (keyAssignMode_ == 4 && voices_[size_t(p * 2)].active && voices_[size_t(p * 2)].note == note) {
                chosenPair = p;
                break;
            }
        }
        if (chosenPair < 0) {
            for (int p = 0; p < numPairs; ++p) {
                if (!voices_[size_t(p * 2)].active && !voices_[size_t(p * 2 + 1)].active) {
                    chosenPair = p;
                    break;
                }
            }
        }
        if (chosenPair < 0) {
            uint64_t oldestRel = UINT64_MAX;
            uint64_t oldestAny = UINT64_MAX;
            int bestRel = -1;
            int bestAny = 0;
            for (int p = 0; p < numPairs; ++p) {
                const auto& v = voices_[size_t(p * 2)];
                if (!v.gate && v.age < oldestRel) {
                    oldestRel = v.age;
                    bestRel = p;
                }
                if (v.age < oldestAny) {
                    oldestAny = v.age;
                    bestAny = p;
                }
            }
            chosenPair = (bestRel >= 0) ? bestRel : bestAny;
        }
        const bool retrigger = (keyAssignMode_ == 1) || !voices_[size_t(chosenPair * 2)].gate;
        triggerVoice(chosenPair * 2,     note, vel01, -spreadCents * 0.5f, retrigger);
        triggerVoice(chosenPair * 2 + 1, note, vel01, +spreadCents * 0.5f, retrigger);
        return;
    }

    // Poly-1 (mode 0) & Poly-2 (mode 3)
    const bool reuse = (keyAssignMode_ == 3);
    const int vIdx = allocatePolyVoice(note, reuse);
    triggerVoice(vIdx, note, vel01, 0.0f, true);
}

void JX8PStandaloneEngine::noteOff(int midiNote) {
    noteEventPending_ = true;
    const int note = std::clamp(midiNote, 0, 127);

    // Solo modes: pop note stack and return to previous held note if present
    if (keyAssignMode_ == 2 || keyAssignMode_ == 5) {
        for (int i = 0; i < monoStackSize_; ++i) {
            if (monoNoteStack_[size_t(i)] != note) continue;
            for (int j = i + 1; j < monoStackSize_; ++j) {
                monoNoteStack_[size_t(j - 1)] = monoNoteStack_[size_t(j)];
                monoVelStack_[size_t(j - 1)] = monoVelStack_[size_t(j)];
            }
            --monoStackSize_;
            break;
        }
        if (monoStackSize_ > 0) {
            const int prevNote = monoNoteStack_[size_t(monoStackSize_ - 1)];
            const float prevVel = float(monoVelStack_[size_t(monoStackSize_ - 1)]) / 127.0f;
            triggerVoice(0, prevNote, prevVel, 0.0f, keyAssignMode_ == 2);
            return;
        }
        if (holdPedal_) {
            voices_[0].heldByPedal = true;
            return;
        }
        voices_[0].gate = false;
        if (voices_[0].env1.stage != EnvStage::Idle) voices_[0].env1.stage = EnvStage::Release;
        if (voices_[0].env2.stage != EnvStage::Idle) voices_[0].env2.stage = EnvStage::Release;
        return;
    }

    for (auto& v : voices_) {
        if (!v.active || !v.gate || v.note != note) continue;
        if (holdPedal_) {
            v.heldByPedal = true;
            continue;
        }
        v.gate = false;
        if (v.env1.stage != EnvStage::Idle) v.env1.stage = EnvStage::Release;
        if (v.env2.stage != EnvStage::Idle) v.env2.stage = EnvStage::Release;
    }
}

void JX8PStandaloneEngine::allNotesOff() {
    monoStackSize_ = 0;
    holdPedal_ = false;
    for (int i = 0; i < kMaxVoices; ++i) {
        voices_[size_t(i)].gate = false;
        voices_[size_t(i)].heldByPedal = false;
        voices_[size_t(i)].active = false;
        voices_[size_t(i)].env1 = AdsrState{};
        voices_[size_t(i)].env2 = AdsrState{};
        voices_[size_t(i)].gateSmooth = 0.0f;
        writeSh(i / kVoicesPerBank, uint8_t(0xE0 + (i % kVoicesPerBank)), 0u);
    }
}

void JX8PStandaloneEngine::resetAllControllers() {
    pitchBend_ = 0.0f;
    modWheel_ = 0.0f;
    modPush_ = false;
    channelPressure_ = 0.0f;
    midiVolume_ = 1.0f;
    setHoldPedal(false);
}

void JX8PStandaloneEngine::stepAdsr(AdsrState& env, float aSec, float dSec, float sus,
                                    float rSec, double dtSec) {
    if (env.stage == EnvStage::Idle) {
        env.value = 0.0f;
        return;
    }
    if (env.stage == EnvStage::Attack) {
        // Firmware: RC charge toward 1.246 x full scale, linear below a quarter.
        const float step = float(dtSec / std::max(0.001, double(aSec))) * std::min(0.996f, 1.246f - env.value);
        env.value += step;
        if (env.value >= 1.0f) {
            env.value = 1.0f;
            env.stage = EnvStage::Decay;
        }
        return;
    }
    if (env.stage == EnvStage::Decay) {
        const float coeff = float(1.0 - std::exp(-dtSec / std::max(0.002, double(dSec))));
        env.value += (sus - env.value) * coeff;
        if (std::abs(env.value - sus) < 0.002f) {
            env.value = sus;
            env.stage = EnvStage::Sustain;
        }
        return;
    }
    if (env.stage == EnvStage::Sustain) {
        env.value = sus;
        return;
    }
    const float coeff = float(1.0 - std::exp(-dtSec / std::max(0.003, double(rSec))));
    env.value -= env.value * coeff;
    if (env.value < 1.5e-5f) {
        env.value = 0.0f;
        env.stage = EnvStage::Idle;
    }
}

void JX8PStandaloneEngine::stepControlTick(double dtSec) {
    if (editDisplayHoldSec_ > 0.0) {
        editDisplayHoldSec_ = std::max(0.0, editDisplayHoldSec_ - dtSec);
    }
    ledBlinkPhaseSec_ += dtSec;
    if (ledBlinkPhaseSec_ >= 1.0) ledBlinkPhaseSec_ -= 1.0;

    // Step global LFO (0.15 Hz .. 18 Hz exponential mapping)
    const double lfoHz = 0.15 * std::pow(120.0, double(tone_[46]) / 127.0);
    const double prevPhase = lfoPhase_;
    lfoPhase_ += lfoHz * dtSec;
    if (lfoPhase_ >= 1.0) {
        lfoPhase_ -= 1.0;
        lfoRng_ = lfoRng_ * 1664525u + 1013904223u;
        lfoRandVal_ = float(int32_t(lfoRng_)) * (1.0f / 2147483648.0f);
    }
    const int lfoWaveStep = (tone_[44] < 32) ? 0 : ((tone_[44] < 64) ? 1 : 2); // 0=RND, 1=SQR, 2=SIN
    float lfoVal = float(std::sin(lfoPhase_ * kTwoPi));
    if (lfoWaveStep == 0) lfoVal = lfoRandVal_;
    if (lfoWaveStep == 1) lfoVal = (lfoPhase_ < 0.5) ? 1.0f : -1.0f;
    (void)prevPhase;

    const double lfoDelayTarget = (double(tone_[45]) / 127.0) * 3.0;

    // Effective aftertouch: combine left-cheek slider & MIDI channel pressure (mutually exclusive target)
    const float atIntensity = std::clamp(std::max(aftertouchSlider_, channelPressure_), 0.0f, 1.0f);
    const float atVib   = (aftertouchMode_ == 1) ? atIntensity : 0.0f;
    const float atBrill = (aftertouchMode_ == 2) ? atIntensity : 0.0f;
    const float atVol   = (aftertouchMode_ == 3) ? atIntensity : 0.0f;

    // Master Volume * Aftertouch Volume -> S&H 0xE6 (0x800 nominal unity, up to 0xFFF with AT Vol)
    const float masterNorm = std::clamp(midiVolume_ * (0.5f + 0.5f * atVol), 0.0f, 1.0f);
    writeSh(0, 0xE6u, uint16_t(std::lround(masterNorm * 4095.0f)));

    // Tone parameters
    const int dco1Range = (tone_[11] >> 5) & 3;
    const int dco2Range = (tone_[16] >> 5) & 3;
    const double dco1Clk = rangeStepToDcoClock(dco1Range);
    const double dco2Clk = rangeStepToDcoClock(dco2Range);

    // TUNE and FINE as the v2.1 firmware plays them, from a sweep of all 128 values.
    // TUNE steps a semitone every 4 values, with wide detents at -12, -7, 0, +7 and +12.
    static constexpr int8_t kTuneSemi[128] = {
        -12, -12, -12, -12, -12, -12, -12, -12, -11, -11, -11, -11, -10, -10, -10, -10,
        -9, -9, -9, -9, -8, -8, -8, -8, -7, -7, -7, -7, -7, -7, -7, -7,
        -6, -6, -6, -6, -5, -5, -5, -5, -4, -4, -4, -4, -3, -3, -3, -3,
        -2, -2, -2, -2, -1, -1, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 6, 6, 6, 6,
        7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 9, 9, 9, 9,
        10, 10, 10, 10, 11, 11, 11, 11, 12, 12, 12, 12, 12, 12, 12, 12
    };
    // FINE in cents, with a dead zone from 48 to 79.
    static constexpr float kFineCents[128] = {
        -51.15f, -50.38f, -49.60f, -48.82f, -48.04f, -47.26f, -46.48f, -45.70f, -44.92f, -44.14f, -43.25f, -42.47f,
        -41.69f, -40.91f, -40.12f, -39.34f, -38.56f, -37.77f, -36.99f, -36.21f, -35.42f, -34.64f, -33.85f, -33.07f,
        -32.17f, -31.38f, -30.60f, -29.81f, -29.02f, -28.23f, -27.45f, -26.66f, -25.87f, -25.08f, -24.29f, -23.50f,
        -22.71f, -21.92f, -21.02f, -20.23f, -19.43f, -18.64f, -17.85f, -17.06f, -16.26f, -15.47f, -14.68f, -13.88f,
        -0.67f, -0.67f, -0.67f, -0.67f, -0.67f, -0.67f, -0.67f, -0.67f, -0.67f, -0.67f, -0.67f, -0.67f,
        -0.67f, -0.67f, -0.67f, -0.67f, -0.67f, -0.67f, -0.67f, -0.67f, -0.67f, -0.67f, -0.67f, -0.67f,
        -0.67f, -0.67f, -0.67f, -0.67f, -0.67f, -0.67f, -0.67f, -0.67f, 11.50f, 12.30f, 13.11f, 13.80f,
        14.61f, 15.41f, 16.11f, 16.92f, 17.72f, 18.42f, 19.23f, 20.04f, 20.73f, 21.54f, 22.35f, 23.05f,
        23.86f, 24.67f, 25.37f, 26.18f, 27.00f, 27.69f, 28.51f, 29.32f, 30.02f, 30.83f, 31.65f, 32.35f,
        33.16f, 33.98f, 34.68f, 35.50f, 36.32f, 37.02f, 37.83f, 38.65f, 39.47f, 40.17f, 40.99f, 41.81f,
        42.52f, 43.34f, 44.16f, 44.86f, 45.69f, 46.51f, 47.21f, 48.04f
    };
    const double dco1TuneSemi = kTuneSemi[tone_[13] & 0x7F];
    const double dco2TuneSemi = kTuneSemi[tone_[19] & 0x7F];
    const double dco2FineCents = kFineCents[tone_[20] & 0x7F];
    const float dco1LfoAmt = float(tone_[14]) / 127.0f;
    const float dco1EnvAmt = float(tone_[15]) / 127.0f;
    const float dco2LfoAmt = float(tone_[21]) / 127.0f;
    const float dco2EnvAmt = float(tone_[22]) / 127.0f;
    const int dcoDynStep   = (tone_[26] >> 5) & 3;
    const int dcoEnvMode   = (tone_[27] >> 5) & 3;

    const float mix2Base   = float(tone_[29]) / 127.0f;
    const float mixEnvAmt  = float(tone_[30]) / 127.0f;
    const int mixDynStep   = (tone_[31] >> 5) & 3;
    const int mixEnvMode   = (tone_[32] >> 5) & 3;

    const int vcfDynStep   = (tone_[39] >> 5) & 3;
    const int vcfEnvMode   = (tone_[40] >> 5) & 3;
    const int vcaDynStep   = (tone_[42] >> 5) & 3;
    const bool vcaUseEnv2  = (tone_[58] >= 64);

    const float e1A = rate7ToSeconds(tone_[47], true);
    const float e1D = rate7ToSeconds(tone_[48], false);
    const float e1S = float(tone_[49]) / 127.0f;
    const float e1R = rate7ToSeconds(tone_[50], false);
    const int   e1Kf = (tone_[51] >> 5) & 3;

    const float e2A = rate7ToSeconds(tone_[52], true);
    const float e2D = rate7ToSeconds(tone_[53], false);
    const float e2S = float(tone_[54]) / 127.0f;
    const float e2R = rate7ToSeconds(tone_[55], false);
    const int   e2Kf = (tone_[56] >> 5) & 3;

    const double bendSemi = double(pitchBend_) * double(bendRangeSemitones(bendRangeIdx_));
    const float bendLfoScale = (0.25f + 0.75f * (float(bendLfoDepth_) / 127.0f));
    const float perfVibAmt = std::clamp(modWheel_ * bendLfoScale + (modPush_ ? bendLfoScale : 0.0f) + atVib * 0.75f, 0.0f, 1.5f);

    const double portaSec = 0.005 + double(portaTime_) * double(portaTime_) * 1.4;
    const double portaAlpha = portaOn_ ? (1.0 - std::exp(-dtSec / portaSec)) : 1.0;

    for (int i = 0; i < kMaxVoices; ++i) {
        const int bank = i / kVoicesPerBank;
        const int slot = i % kVoicesPerBank;
        auto& v = voices_[size_t(i)];
        if (!v.active) {
            writeSh(bank, uint8_t(0xE0 + slot), 0u);
            continue;
        }

        v.currentNote += (v.targetNote - v.currentNote) * portaAlpha;
        v.lfoDelaySec += dtSec;
        const float lfoEnv = (lfoDelayTarget > 0.005)
            ? float(std::clamp(v.lfoDelaySec / lfoDelayTarget, 0.0, 1.0))
            : 1.0f;

        const double k1 = envKeyFollowScale(v.note, e1Kf);
        const double k2 = envKeyFollowScale(v.note, e2Kf);
        stepAdsr(v.env1, float(e1A * k1), float(e1D * k1), e1S, float(e1R * k1), dtSec);
        stepAdsr(v.env2, float(e2A * k2), float(e2D * k2), e2S, float(e2R * k2), dtSec);

        const float gateTarget = v.gate ? 1.0f : 0.0f;
        const float gateAlpha = float(1.0 - std::exp(-dtSec / (v.gate ? 0.003 : 0.012)));
        v.gateSmooth += (gateTarget - v.gateSmooth) * gateAlpha;

        const float vcaEnvRaw = vcaUseEnv2 ? v.env2.value : v.gateSmooth;
        const float vcaOut = std::clamp(vcaEnvRaw * velocityScale(v.velocity, vcaDynStep), 0.0f, 1.0f);
        if (!v.gate && vcaOut < 1.5e-5f && v.env2.stage == EnvStage::Idle) {
            v.active = false;
            writeSh(bank, uint8_t(0xE0 + slot), 0u);
            continue;
        }

        // Pitch modulation (LFO + ENV + Pitch Bend + Performance Vibrato)
        const float dcoEnvVal = evaluateEnvSource(v, dcoEnvMode) * velocityScale(v.velocity, dcoDynStep);
        const double lfoVoice = double(lfoVal) * double(lfoEnv);
        const double vibSemi1 = lfoVoice * (double(dco1LfoAmt) * 2.0 + double(perfVibAmt) * 1.2);
        const double vibSemi2 = lfoVoice * (double(dco2LfoAmt) * 2.0 + double(perfVibAmt) * 1.2);
        const double envSemi1 = double(dcoEnvVal) * double(dco1EnvAmt) * 12.0;
        const double envSemi2 = double(dcoEnvVal) * double(dco2EnvAmt) * 12.0;

        // Hardware DCO range offsets: 8' is unity; 16' is -1 oct, 4' is +1 oct, 2' is +2 oct via Port A!
        // Because Port A already applies the octave divider to dco1Clk/dco2Clk, compute base 8' Hz here:
        const double baseNote1 = v.currentNote + dco1TuneSemi + bendSemi + vibSemi1 + envSemi1 + double(v.unisonOffsetCents) * 0.01;
        const double baseNote2 = v.currentNote + dco2TuneSemi + bendSemi + vibSemi2 + envSemi2 + (dco2FineCents + double(v.unisonOffsetCents)) * 0.01;
        const double hz1 = masterTuneHz_ * std::pow(2.0, (baseNote1 - 69.0) / 12.0) * (dco1Clk / 1000000.0);
        const double hz2 = masterTuneHz_ * std::pow(2.0, (baseNote2 - 69.0) / 12.0) * (dco2Clk / 1000000.0);
        writeVoicePit(i, 0, hz1, dco1Clk);
        writeVoicePit(i, 1, hz2, dco2Clk * (1.0 - 1.0 / kDco2SwallowCount));

        // DCO2 Mixer modulation
        const float mixEnvVal = evaluateEnvSource(v, mixEnvMode) * velocityScale(v.velocity, mixDynStep);
        const float mix2Out = std::clamp(mix2Base + mixEnvVal * mixEnvAmt * 0.65f, 0.0f, 1.0f);
        writeSh(bank, uint8_t(0xD0 + slot), uint16_t(std::lround(mix2Out * 4095.0f)));

        // VCF Cutoff CV matches CPU B (jx8-21b.rom 0x14EC..0x1580): 32 codes/step, C2 key-follow anchor, 320 codes/oct at KEY 83.
        const float vcfEnvVal = evaluateEnvSource(v, vcfEnvMode) * velocityScale(v.velocity, vcfDynStep);
        const float baseAndKey = std::min(4095.0f,
            32.0f * float(tone_[34])
            + 0.25f * float(std::max(0.0, v.currentNote - 36.0)) * float(tone_[38])
            + 1016.0f * atBrill);
        const float afterLfo = std::clamp(baseAndKey + float(lfoVoice) * (191.0f / 16.0f) * float(tone_[36]), 0.0f, 4095.0f);
        const float vcfDac = std::clamp(afterLfo + vcfEnvVal * 31.875f * float(tone_[37]), 0.0f, 4095.0f);
        writeSh(bank, uint8_t(0xD8 + slot), uint16_t(std::lround(vcfDac)));
        writeSh(bank, uint8_t(0xE0 + slot), uint16_t(std::lround(vcaOut * 4095.0f)));
    }
}

void JX8PStandaloneEngine::processAudio(float* outL, float* outR, int numSamples, float masterGain) {
    if (outL == nullptr || numSamples <= 0) return;
    constexpr int kControlBlock = 32;
    int pos = 0;
    while (pos < numSamples) {
        // Keep the control grid across calls so the host block size cannot change the output.
        // A note event starts a new tick at its own sample. That tick steps the time since the last tick.
        if (controlLeft_ == 0 || noteEventPending_) {
            stepControlTick(double(kControlBlock - controlLeft_) / sampleRate_);
            for (int b = 1; b < kNumBanks; ++b) {
                const bool activeNow = banks_[size_t(b)].hasActiveOutput();
                if (activeNow && !bankActive_[size_t(b)]) banks_[size_t(b)].syncGlobalsFrom(banks_[0]);
                bankActive_[size_t(b)] = activeNow;
            }
            controlLeft_ = kControlBlock;
            noteEventPending_ = false;
        }
        const int n = std::min(controlLeft_, numSamples - pos);
        for (int s = 0; s < n; ++s) {
            float voiceSum = banks_[0].renderVoiceSum();
            if (bankActive_[1]) voiceSum += banks_[1].renderVoiceSum();
            if (bankActive_[2]) voiceSum += banks_[2].renderVoiceSum();
            if (bankActive_[3]) voiceSum += banks_[3].renderVoiceSum();
            float l = 0.0f;
            float r = 0.0f;
            banks_[0].renderPostMix(voiceSum, l, r);
            outL[pos + s] = std::clamp(l * masterGain, -1.0f, 1.0f);
            if (outR != nullptr && outR != outL) {
                outR[pos + s] = std::clamp(r * masterGain, -1.0f, 1.0f);
            }
        }
        controlLeft_ -= n;
        pos += n;
    }
}

std::string JX8PStandaloneEngine::getVfdText() const {
    char out[17]{};
    std::memset(out, ' ', 16);

    if (editMode_ == 7 || editDisplayHoldSec_ > 0.0) {
        const int specIdx = findToneSpecIndexByParam(editParamIdx_);
        if (specIdx >= 0) {
            const auto& sp = toneParamSpecs()[size_t(specIdx)];
            const std::string valStr = formatToneParamValue(sp, int(getToneParam(editParamIdx_)));
            std::snprintf(out, sizeof(out), "%-12.12s%4.4s", sp.vfdTag, valStr.c_str());
            return std::string(out, 16);
        }
    }

    // Authentic 1985 JX-8P VFD bank prefix format ("  P17 SOUNDTRACK", "..P01 PIANO 4   ")
    const int num1to32 = int(activeToneNum_ & 0x1Fu) + 1;
    char prefix[7]{};
    if (activeBank_ == 0) std::snprintf(prefix, sizeof(prefix), "  C%02d ", num1to32);
    if (activeBank_ == 1) std::snprintf(prefix, sizeof(prefix), "  I%02d ", num1to32);
    if (activeBank_ == 2) std::snprintf(prefix, sizeof(prefix), "  P%02d ", num1to32);
    if (activeBank_ == 3) std::snprintf(prefix, sizeof(prefix), "..P%02d ", num1to32);

    std::memcpy(out, prefix, 6);
    for (int i = 0; i < 10; ++i) {
        const uint8_t c = tone_[size_t(i)] & 0x7Fu;
        out[6 + i] = (c >= 0x20u && c <= 0x7Eu) ? char(c) : ' ';
    }
    return std::string(out, 16);
}

JX8PBoard::PanelLeds JX8PStandaloneEngine::getPanelLeds() const noexcept {
    JX8PBoard::PanelLeds leds;
    const bool blinkOn = ledBlinkPhaseSec_ < 0.55;
    leds.poly   = (keyAssignMode_ == 0) || (keyAssignMode_ == 3 && blinkOn);
    leds.unison = (keyAssignMode_ == 1) || (keyAssignMode_ == 4 && blinkOn);
    leds.solo   = (keyAssignMode_ == 2) || (keyAssignMode_ == 5 && blinkOn);
    leds.atVibrato    = (aftertouchMode_ == 1);
    leds.atBrilliance = (aftertouchMode_ == 2);
    leds.atVolume     = (aftertouchMode_ == 3);
    return leds;
}

} // namespace jx8p
