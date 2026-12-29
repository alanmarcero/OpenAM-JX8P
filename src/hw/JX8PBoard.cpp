/* SPDX-License-Identifier: MPL-2.0 */
#include "hw/JX8PBoard.h"
#include "hw/JX8PSysex.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace jx8p {

JX8PBoard::JX8PBoard() {
    romA_.fill(0xFF);
    romB_.fill(0xFF);
    workRam_.fill(0);
    patchRam_.fill(0);
    cartRam_.fill(0);
    xram8155_.fill(0);
    switchCols_.fill(0xFF);
    updateSwitchCol7();
    wireHardware();
}

void JX8PBoard::wireHardware() {
    cpuA_.setBus(
        [this](uint16_t addr) { return cpuARead(addr); },
        [this](uint16_t addr, uint8_t val) { cpuAWrite(addr, val); }
    );
    cpuA_.setFastMemory(romA_.data(), 0xC000u, static_cast<uint32_t>(romA_.size()),
                        workRam_.data(), 0x8000u, static_cast<uint32_t>(workRam_.size()));
    cpuA_.setPort1Callbacks(
        [this]() { return cpuAPort1Read(); },
        [this](uint8_t val, uint8_t ddr) { cpuAPort1Write(val, ddr); }
    );
    cpuA_.setPort2Callbacks(
        [this]() { return cpuAPort2Read(); },
        nullptr
    );
    // Inter-CPU 31.25 kbps serial link from CPU A SCI TX to CPU B 8031 UART RX.
    cpuA_.setSciTxCallback([this](uint8_t byte) {
        cpuB_.queueUartRx(byte);
    });

    cpuB_.setXDataBus(
        [this](uint16_t addr) { return cpuBXDataRead(addr); },
        [this](uint16_t addr, uint8_t val) { cpuBXDataWrite(addr, val); }
    );
    cpuB_.setFastXData(xram8155_.data(), 0x0000u, static_cast<uint32_t>(xram8155_.size()));
    cpuB_.setPort1Write([this](uint8_t p1) {
        analog_.writeMuxSelect(p1);
    });
    cpuB_.setPort3Callbacks(
        [this]() -> uint8_t {
            // P3.3 reads the DCO sawtooth amplitude calibration comparator.
            return analog_.readCalibrationComparator() ? 0xFF : 0xF7;
        },
        [this](uint8_t p3) {
            analog_.writeShStrobe((p3 & 0x04) != 0);
        }
    );
    cpuB_.setUartTxCallback([this](uint8_t byte) {
        const size_t next = (midiOutHead_ + 1) & (kMidiOutCap - 1);
        if (next == midiOutTail_) return;
        midiOutRing_[midiOutHead_] = byte;
        midiOutHead_ = next;
    });
}

static bool isPrintableAsciiSpan(const uint8_t* data, size_t len) noexcept {
    for (size_t i = 0; i < len; ++i) {
        if (data[i] < 0x20u || data[i] > 0x7Eu) return false;
    }
    return true;
}

bool JX8PBoard::isValidCpuARom(const uint8_t* romA, size_t sizeA) noexcept {
    if (!romA || sizeA != 16384) return false;
    // Require v2.1 reset ($C000) and IRQ1 ($FFE3) vectors to reject incompatible v3.1 ($ED22).
    if (romA[0x3FFE] != 0xC0 || romA[0x3FFF] != 0x00) return false;
    if (romA[0x3FF8] != 0xFF || romA[0x3FF9] != 0xE3) return false;
    // Check v2.1 Bank A/B first slot names are printable ASCII (allows localized ROMs).
    return isPrintableAsciiSpan(&romA[0x3121], 10) && isPrintableAsciiSpan(&romA[0x3881], 10);
}

bool JX8PBoard::isValidCpuBRom(const uint8_t* romB, size_t sizeB) noexcept {
    return romB != nullptr && sizeB == 8192 && romB[0x0000] == 0x21;
}

bool JX8PBoard::loadRoms(const uint8_t* romA, size_t sizeA, const uint8_t* romB, size_t sizeB) {
    if (!isValidCpuARom(romA, sizeA) || !isValidCpuBRom(romB, sizeB)) return false;

    std::memcpy(romA_.data(), romA, 16384);
    std::memcpy(romB_.data(), romB, 8192);
    cpuB_.loadRom(romB_.data(), romB_.size());
    romALoaded_ = true;
    romBLoaded_ = true;

    if (!sramInitialized_) {
        initFactoryInternalSram();
        sramInitialized_ = true;
    }

    reset(true);
    return true;
}

void JX8PBoard::initFactoryInternalSram() {
    patchRam_.fill(0);
    cartRam_.fill(0);

    patchRam_[0x04B] = 0x2C; // Master Tune: A = 440 Hz
    patchRam_[0x04C] = 0x00; // Unison Detune: 0 cents
    patchRam_[0x04D] = 0x00; // MIDI Channel 1
    patchRam_[0x04E] = 0x7F; // Program Change: ON
    patchRam_[0x04F] = 0x7F; // Aftertouch: ON
    patchRam_[0x050] = 0x7F; // Pitch Bend: ON
    patchRam_[0x051] = 0x7F; // Mod Wheel: ON
    patchRam_[0x052] = 0x7F; // Portamento: ON
    patchRam_[0x053] = 0x7F; // Hold Pedal: ON
    patchRam_[0x054] = 0x7F; // Volume: ON
    patchRam_[0x055] = 0x00; // Mode: POLY (Omni OFF)
    patchRam_[0x056] = 0x00; // Mode Send: OFF
    patchRam_[0x057] = 0x7F; // Dynamics (Velocity): ON
    patchRam_[0x058] = 0x7F; // Local: ON
    patchRam_[0x059] = 0x00; // Active Sensing: OFF
    patchRam_[0x05A] = 0x7F; // SysEx Exclusive: ON

    if (!romALoaded_) return;
    constexpr size_t kBankBytes = 32 * 0x3B;
    std::memcpy(&patchRam_[0x060], &romA_[0x3121], kBankBytes);
    std::memcpy(&cartRam_[0x0A0], &romA_[0x3881], kBankBytes);
}

void JX8PBoard::reset(bool fastBoot, uint8_t holdCol0Mask) {
    workRam_.fill(0);
    xram8155_.fill(0);
    vfd_.reset();
    analog_.reset();
    ledLatch_ = 0xFF;
    midiOutHead_ = 0;
    midiOutTail_ = 0;

    switchCols_.fill(0xFF);
    switchCols_[0] = uint8_t(~holdCol0Mask);
    updateSwitchCol7();

    adcLastClk_ = true;
    adcLastCs_ = false;
    adcInShift_ = 0;
    adcInBits_ = 0;
    adcChan_ = 0;
    adcOutShift_ = 0;
    adcDoutBit_ = false;
    adcReading_ = false;

    pg800Queue_.clear();
    pg800Active_ = false;
    pg800Shift_ = 0;
    pg800BitsLeft_ = 0;
    pg800LastClk_ = true;
    pg800DataBit_ = true;

    cpuCycleAccum_ = 0.0;
    subBlockLeft_ = 0;
    cpuADebt_ = 0;
    cpuBDebt_ = 0;
    irq1CycleCounter_ = 0;

    cpuA_.reset();
    cpuB_.reset();

    if (!hasRoms() || !fastBoot) return;

    cpuA_.setTurboSerial(true);
    cpuB_.setTurboSerial(true);

    // Step past 12-DCO calibration and the 12-tick power-on countdown.
    for (int tick = 0; tick < 16; ++tick) {
        cpuA_.triggerIrq1();
        stepBothCpus(165000);
    }
    int guard = 0;
    while ((cpuB_.IE & 0x90) != 0x90 && guard < 100) {
        stepBothCpus(50000);
        ++guard;
    }
    switchCols_[0] = 0xFF;
    stepBothCpus(250000);

    // Discard power-on SysEx dump so DAW hosts do not receive stray startup bytes.
    midiOutHead_ = 0;
    midiOutTail_ = 0;
}

void JX8PBoard::setSampleRate(double sr) {
    if (sr <= 8000.0 || sr > 384000.0) return;
    sampleRate_ = sr;
    analog_.setSampleRate(sr);
}

void JX8PBoard::setTurboSerial(bool turbo) {
    cpuA_.setTurboSerial(turbo);
    cpuB_.setTurboSerial(turbo);
}

void JX8PBoard::updateSwitchCol7() {
    static constexpr uint8_t kBendBits[4] = { 0x0E, 0x0D, 0x0B, 0x07 };
    uint8_t v = kBendBits[std::clamp(bendRangeIdx_, 0, 3)];
    if (!portaOn_) v |= 0x10;
    if (pitchBendNorm_ >= 0.f) v |= 0x20;
    if (!modPush_) v |= 0x40;
    if (!holdPedal_) v |= 0x80;
    switchCols_[7] = v;
}

void JX8PBoard::stepBothCpus(int cycles) {
    int remA = cycles + cpuADebt_;
    int remB = cycles + cpuBDebt_;
    while (remA > 0 || remB > 0) {
        const int slice = std::min(64, std::max(remA, remB));
        int doneA = 0;
        while (doneA < slice && remA > 0) {
            const int c = cpuA_.step();
            doneA += c;
            remA -= c;
            irq1CycleCounter_ += c;
            if (irq1CycleCounter_ >= 100000) {
                irq1CycleCounter_ -= 100000;
                cpuA_.triggerIrq1();
            }
        }
        int doneB = 0;
        while (doneB < slice && remB > 0) {
            const int c = cpuB_.step();
            doneB += c;
            remB -= c;
        }
    }
    cpuADebt_ = remA;
    cpuBDebt_ = remB;
}

void JX8PBoard::runMilliseconds(double ms) {
    if (!hasRoms() || ms <= 0.0) return;
    const int cycles = int(std::lround(ms * 1000.0));
    stepBothCpus(cycles);
}

void JX8PBoard::processAudio(float* outL, float* outR, int numSamples, float masterGain) {
    processAudioWithExtraSum(outL, outR, numSamples, nullptr, masterGain);
}

void JX8PBoard::processAudioWithExtraSum(float* outL, float* outR, int numSamples,
                                         const float* extraVoiceSum, float masterGain) {
    if (!outL || numSamples <= 0) return;
    if (!hasRoms()) {
        std::memset(outL, 0, size_t(numSamples) * sizeof(float));
        if (outR && outR != outL) std::memset(outR, 0, size_t(numSamples) * sizeof(float));
        return;
    }

    const double cyclesPerSample = HD6303R::kEClockHz / sampleRate_;
    constexpr int kSubBlock = 16;
    int i = 0;
    while (i < numSamples) {
        // Keep the CPU grid across calls so the host block size cannot change the output
        if (subBlockLeft_ == 0) {
            cpuCycleAccum_ += cyclesPerSample * double(kSubBlock);
            const int runCyc = int(cpuCycleAccum_);
            if (runCyc > 0) {
                cpuCycleAccum_ -= double(runCyc);
                stepBothCpus(runCyc);
            }
            subBlockLeft_ = kSubBlock;
        }
        const int n = std::min(subBlockLeft_, numSamples - i);
        for (int s = 0; s < n; ++s) {
            float voiceSum = analog_.renderVoiceSum();
            if (extraVoiceSum != nullptr) voiceSum += extraVoiceSum[i + s];
            float l = 0.0f;
            float r = 0.0f;
            analog_.renderPostMix(voiceSum, l, r);
            outL[i + s] = std::clamp(l * masterGain, -1.0f, 1.0f);
            if (outR && outR != outL) outR[i + s] = std::clamp(r * masterGain, -1.0f, 1.0f);
        }
        subBlockLeft_ -= n;
        i += n;
    }
}

void JX8PBoard::processVoiceSum(float* voiceSumOut, int numSamples, bool accumulate) {
    if (!voiceSumOut || numSamples <= 0) return;
    if (!hasRoms()) {
        if (!accumulate) std::memset(voiceSumOut, 0, size_t(numSamples) * sizeof(float));
        return;
    }

    const double cyclesPerSample = HD6303R::kEClockHz / sampleRate_;
    constexpr int kSubBlock = 16;
    int i = 0;
    while (i < numSamples) {
        if (subBlockLeft_ == 0) {
            cpuCycleAccum_ += cyclesPerSample * double(kSubBlock);
            const int runCyc = int(cpuCycleAccum_);
            if (runCyc > 0) {
                cpuCycleAccum_ -= double(runCyc);
                stepBothCpus(runCyc);
            }
            subBlockLeft_ = kSubBlock;
        }
        const int n = std::min(subBlockLeft_, numSamples - i);
        if (!analog_.hasActiveOutput()) {
            analog_.snapGlobalSmoothing();
            if (!accumulate) std::memset(voiceSumOut + i, 0, size_t(n) * sizeof(float));
            subBlockLeft_ -= n;
            i += n;
            continue;
        }
        if (accumulate) {
            for (int s = 0; s < n; ++s) voiceSumOut[i + s] += analog_.renderVoiceSum();
        }
        if (!accumulate) {
            for (int s = 0; s < n; ++s) voiceSumOut[i + s] = analog_.renderVoiceSum();
        }
        subBlockLeft_ -= n;
        i += n;
    }
}

uint8_t JX8PBoard::cpuARead(uint16_t addr) {
    if (addr >= 0xC000) return romA_[addr - 0xC000];
    if (addr >= 0xA000) return patchRam_[addr & 0x07FF];
    if (addr >= 0x8000) return workRam_[addr & 0x07FF];
    if (addr >= 0x6000) return ledLatch_;
    if (addr >= 0x4000) return switchCols_[addr & 0x07];
    if (addr >= 0x2000) return cartridgeInserted_ ? cartRam_[addr & 0x07FF] : 0xFF;
    return 0xFF;
}

void JX8PBoard::cpuAWrite(uint16_t addr, uint8_t val) {
    if (addr >= 0xC000) return;
    if (addr >= 0xA000) {
        if (!internalProtected_) patchRam_[addr & 0x07FF] = val;
        return;
    }
    if (addr >= 0x8000) {
        workRam_[addr & 0x07FF] = val;
        return;
    }
    if (addr >= 0x6000) {
        ledLatch_ = val;
        return;
    }
    if (addr >= 0x2000 && addr < 0x4000) {
        if (cartridgeInserted_ && !cartridgeProtected_) cartRam_[addr & 0x07FF] = val;
    }
}

uint8_t JX8PBoard::cpuAPort1Read() {
    uint8_t v = 0xFE;
    if (!adcLastCs_ && adcDoutBit_) v |= 0x01;
    return v;
}

void JX8PBoard::cpuAPort1Write(uint8_t val, uint8_t /*ddr*/) {
    vfd_.onPort1Write(val);

    const bool adcClk = (val & 0x02) != 0;
    const bool adcDin = (val & 0x04) != 0;
    const bool adcCs = (val & 0x08) != 0;

    if (!adcLastCs_ && adcCs) {
        adcChan_ = adcInShift_ & 0x03;
        adcOutShift_ = adcValues_[adcChan_];
        adcInBits_ = 0;
        adcReading_ = false;
    }
    if (adcLastCs_ && !adcCs) adcReading_ = true;

    if (!adcCs && !adcReading_ && !adcLastClk_ && adcClk) {
        adcInShift_ = uint8_t((adcInShift_ << 1) | (adcDin ? 1 : 0));
        ++adcInBits_;
    }
    if (!adcCs && adcReading_ && adcLastClk_ && !adcClk) {
        adcDoutBit_ = (adcOutShift_ & 0x80) != 0;
        adcOutShift_ = uint8_t(adcOutShift_ << 1);
    }
    adcLastClk_ = adcClk;
    adcLastCs_ = adcCs;

    const bool pgClk = (val & 0x80) != 0;
    if (pg800LastClk_ && !pgClk) {
        if (!pg800Active_ && !pg800Queue_.empty()) {
            pg800Shift_ = pg800Queue_.front();
            pg800Queue_.pop_front();
            pg800BitsLeft_ = 8;
            pg800Active_ = true;
        }
        if (pg800Active_) {
            pg800DataBit_ = (pg800Shift_ & 0x80) != 0;
            pg800Shift_ = uint8_t(pg800Shift_ << 1);
            if (--pg800BitsLeft_ <= 0) pg800Active_ = false;
        }
    }
    pg800LastClk_ = pgClk;
}

uint8_t JX8PBoard::cpuAPort2Read() {
    uint8_t v = 0xFC;
    if (pg800DataBit_) v |= 0x01;
    const bool reqActive = pg800Active_ || !pg800Queue_.empty();
    if (!reqActive) v |= 0x02;
    return v;
}

uint8_t JX8PBoard::cpuBXDataRead(uint16_t addr) {
    const uint8_t page = uint8_t(addr >> 8);
    const uint8_t off = uint8_t(addr & 0xFF);
    if (page == 0x00) return xram8155_[off];
    if (page == 0x01) return analog_.read8155(off);
    if (page >= 0x02 && page <= 0x05) return analog_.read8253(page - 2, off);
    return 0xFF;
}

void JX8PBoard::cpuBXDataWrite(uint16_t addr, uint8_t val) {
    const uint8_t page = uint8_t(addr >> 8);
    const uint8_t off = uint8_t(addr & 0xFF);
    if (page == 0x00) {
        xram8155_[off] = val;
        return;
    }
    if (page == 0x01) {
        analog_.write8155(off, val);
        return;
    }
    if (page >= 0x02 && page <= 0x05) {
        analog_.write8253(page - 2, off, val);
        return;
    }
    if (page == 0x06) analog_.writeDac12(off, val);
}

void JX8PBoard::sendMidiBytes(const uint8_t* data, size_t len) {
    if (!data) return;
    for (size_t i = 0; i < len; ++i) cpuA_.queueSciRx(data[i]);
}

void JX8PBoard::sendMidiNoteOn(int ch, int note, int vel) {
    const uint8_t msg[3] = {
        uint8_t(0x90 | (ch & 0x0F)),
        uint8_t(note & 0x7F),
        uint8_t(vel & 0x7F)
    };
    sendMidiBytes(msg, 3);
}

void JX8PBoard::sendMidiNoteOff(int ch, int note) {
    const uint8_t msg[3] = {
        uint8_t(0x80 | (ch & 0x0F)),
        uint8_t(note & 0x7F),
        0x00
    };
    sendMidiBytes(msg, 3);
}

void JX8PBoard::sendMidiProgramChange(int ch, int program) {
    const uint8_t msg[2] = {
        uint8_t(0xC0 | (ch & 0x0F)),
        uint8_t(program & 0x7F)
    };
    sendMidiBytes(msg, 2);
}

bool JX8PBoard::popMidiOutByte(uint8_t& out) noexcept {
    if (midiOutHead_ == midiOutTail_) return false;
    out = midiOutRing_[midiOutTail_];
    midiOutTail_ = (midiOutTail_ + 1) & (kMidiOutCap - 1);
    return true;
}

std::vector<uint8_t> JX8PBoard::drainMidiOut() {
    std::vector<uint8_t> out;
    uint8_t b = 0;
    while (popMidiOutByte(b)) out.push_back(b);
    return out;
}

void JX8PBoard::pushTone59ToHardware(const std::array<uint8_t, 59>& tone) {
    if (!hasRoms()) {
        restoreEditTone59(tone);
        return;
    }
    // Drain any in-flight/queued PG-800 writes before restoring so CPU A stays byte-aligned
    // and stale writes cannot overwrite the restored tone.
    for (int i = 0; i < 20 && (!pg800Queue_.empty() || pg800Active_); ++i)
        runMilliseconds(5.0);
    restoreEditTone59(tone);

    // Temporarily enable SysEx receive so CPU A accepts the APR dump even when SYSEX is OFF.
    const uint8_t prevSysex = patchRam_[0x05A];
    const uint8_t prevWorkSysex = workRam_[0x0780];
    patchRam_[0x05A] = 0x7F;
    workRam_[0x0780] = 0x7F;

    const auto apr = JX8PSysex::encodeToneApr(tone, static_cast<uint8_t>(getBasicMidiChannel()));
    sendMidiBytes(apr.data(), apr.size());
    runMilliseconds(75.0);

    // Push any remaining parameter diffs over PG-800 so CPU B mirrors every tone byte.
    for (int p = 0; p < 48; ++p) {
        const uint8_t want = tone[11 + size_t(p)] & 0x7Fu;
        if (want != getCurrentParamValue(p)) sendPg800Param(uint8_t(p), want);
    }
    if (!pg800Queue_.empty()) runMilliseconds(60.0);

    // Keep the exact 10-byte tone name in edit RAM if firmware overwrote it.
    for (int i = 0; i < 10; ++i) workRam_[0x0700 + i] = tone[size_t(i)] & 0x7Fu;
    patchRam_[0x05A] = prevSysex;
    workRam_[0x0780] = prevWorkSysex;
}

void JX8PBoard::setToneNameChar(int idx0to9, uint8_t ascii7) {
    if (idx0to9 < 0 || idx0to9 >= 10) return;
    const uint8_t ch = (ascii7 >= 0x20u && ascii7 <= 0x7Eu) ? (ascii7 & 0x7Fu) : uint8_t(' ');
    workRam_[0x0700 + idx0to9] = ch;
    if (hasRoms() && getEditMode() == 0)
        vfd_.chars[6 + idx0to9] = static_cast<char>(ch);
}

void JX8PBoard::selectCartridgeSlot(int slot0to31) {
    if (!hasRoms()) return;
    cartridgeInserted_ = true;
    const int slot = std::clamp(slot0to31, 0, 31);
    const uint8_t prevPc = patchRam_[0x04E];
    patchRam_[0x04E] = 0x7F;
    sendMidiProgramChange(getBasicMidiChannel(), 32 + slot);
    runMilliseconds(140.0);
    patchRam_[0x04E] = prevPc;
}

void JX8PBoard::setLocalKey(int midiNote, int velocity) {
    const int idx = midiNote - 0x21;
    if (idx < 0 || idx >= 88) return;
    const uint16_t offset = uint16_t(0x0174 + idx);
    workRam_[offset] = (velocity > 0) ? uint8_t(0x80 | std::clamp(velocity, 1, 127)) : uint8_t(0x00);
}

void JX8PBoard::releaseAllLocalKeys() {
    for (int i = 0; i < 88; ++i) workRam_[0x0174 + i] = 0x00;
}

void JX8PBoard::setButton(Button btn, bool pressed) {
    const int id = static_cast<int>(btn);
    if (id < 0 || id >= 56) return;
    const int col = id / 8;
    const int bit = id % 8;
    if (pressed) {
        switchCols_[col] &= uint8_t(~(1u << bit));
        return;
    }
    switchCols_[col] |= uint8_t(1u << bit);
}

void JX8PBoard::tapButton(Button btn, double holdMs) {
    setButton(btn, true);
    runMilliseconds(holdMs);
    setButton(btn, false);
    runMilliseconds(18.0);
}

void JX8PBoard::setBendRangeIndex(int idx) {
    bendRangeIdx_ = std::clamp(idx, 0, 3);
    updateSwitchCol7();
}

void JX8PBoard::setPortamentoOn(bool on) {
    portaOn_ = on;
    updateSwitchCol7();
}

void JX8PBoard::setHoldPedal(bool down) {
    holdPedal_ = down;
    updateSwitchCol7();
}

void JX8PBoard::setModTrigger(bool pushed) {
    modPush_ = pushed;
    updateSwitchCol7();
}

void JX8PBoard::setPortamentoTime(float norm01) {
    adcValues_[0] = uint8_t(std::lround(std::clamp(norm01, 0.0f, 1.0f) * 255.0f));
}

void JX8PBoard::setEditSlider(float norm01) {
    adcValues_[1] = uint8_t(std::lround(std::clamp(norm01, 0.0f, 1.0f) * 255.0f));
}

void JX8PBoard::setPitchBend(float bipolarMinus1To1) {
    pitchBendNorm_ = std::clamp(bipolarMinus1To1, -1.0f, 1.0f);
    adcValues_[2] = uint8_t(std::lround(std::abs(pitchBendNorm_) * 255.0f));
    updateSwitchCol7();
}

void JX8PBoard::setAftertouch(float norm01) {
    adcValues_[3] = uint8_t(std::lround(std::clamp(norm01, 0.0f, 1.0f) * 255.0f));
}

void JX8PBoard::sendPg800Param(uint8_t paramIndex, uint8_t value7bit) {
    if (paramIndex >= 48) return;
    const uint8_t cmd = uint8_t(0x80 | (paramIndex & 0x3F));
    // Update a queued write for this parameter, so automation cannot fill the queue and drop the last value.
    for (size_t i = 0; i + 1 < pg800Queue_.size(); ++i)
        if (pg800Queue_[i] == cmd) { pg800Queue_[i + 1] = uint8_t(value7bit & 0x7F); return; }
    if (pg800Queue_.size() >= 1020) return;
    pg800Queue_.push_back(cmd);
    pg800Queue_.push_back(uint8_t(value7bit & 0x7F));
}

void JX8PBoard::sendPg800ManualMode() {
    pg800Queue_.push_back(0xE0);
}

void JX8PBoard::sendPg800Exit() {
    pg800Queue_.push_back(0xE1);
}

JX8PBoard::PanelLeds JX8PBoard::getPanelLeds() const {
    const uint8_t lit = uint8_t(~ledLatch_);
    PanelLeds leds;
    leds.poly = (lit & 0x04) != 0;
    leds.unison = (lit & 0x02) != 0;
    leds.solo = (lit & 0x01) != 0;
    leds.atVibrato = (lit & 0x20) != 0;
    leds.atBrilliance = (lit & 0x10) != 0;
    leds.atVolume = (lit & 0x08) != 0;
    return leds;
}

uint8_t JX8PBoard::getCurrentParamValue(int paramIndex) const {
    if (paramIndex < 0 || paramIndex >= 48) return 0;
    return workRam_[0x070B + paramIndex] & 0x7F;
}

std::string JX8PBoard::getCurrentToneName() const {
    char buf[11]{};
    for (int i = 0; i < 10; ++i) {
        const uint8_t c = workRam_[0x0700 + i] & 0x7F;
        buf[i] = (c >= 0x20 && c < 0x7F) ? char(c) : ' ';
    }
    return std::string(buf, 10);
}

std::string JX8PBoard::getBankSlotName(uint8_t bank0to3, int slot0to31) const {
    const int slot = std::clamp(slot0to31, 0, 31);
    const uint8_t* ptr = nullptr;
    switch (bank0to3 & 0x03) {
        case 0: ptr = cartridgeInserted_ ? &cartRam_[0x0A0 + slot * 0x3B] : nullptr; break;
        case 1: ptr = &patchRam_[0x060 + slot * 0x3B]; break;
        case 2: ptr = romALoaded_ ? &romA_[0x3121 + slot * 0x3B] : nullptr; break;
        case 3: ptr = romALoaded_ ? &romA_[0x3881 + slot * 0x3B] : nullptr; break;
        default: break;
    }
    if (!ptr) return "----------";
    char buf[11]{};
    for (int i = 0; i < 10; ++i) {
        const uint8_t c = ptr[i] & 0x7F;
        buf[i] = (c >= 0x20 && c < 0x7F) ? char(c) : ' ';
    }
    return std::string(buf, 10);
}

std::string JX8PBoard::getProgramName(int prog0to95) const {
    const int p = std::clamp(prog0to95, 0, 95);
    const uint8_t* ptr = nullptr;
    const char* prefix = "I-";
    const int slot = p % 32;
    if (p < 32) {
        prefix = "PA-";
        if (romALoaded_) ptr = &romA_[0x3121 + slot * 0x3B];
    }
    if (p >= 32 && p < 64) {
        prefix = "PB-";
        if (romALoaded_) ptr = &romA_[0x3881 + slot * 0x3B];
    }
    if (p >= 64) {
        prefix = "I-";
        ptr = &patchRam_[0x060 + slot * 0x3B];
    }
    char name[11]{};
    std::memcpy(name, "INIT TONE ", 10);
    if (ptr) {
        for (int i = 0; i < 10; ++i) {
            const uint8_t c = ptr[i] & 0x7F;
            name[i] = (c >= 0x20 && c < 0x7F) ? char(c) : ' ';
        }
    }
    char out[32];
    std::snprintf(out, sizeof(out), "%s%02d %s", prefix, slot + 1, name);
    return std::string(out);
}

void JX8PBoard::selectProgram(int prog0to95) {
    if (!hasRoms()) return;
    const int p = std::clamp(prog0to95, 0, 95);
    // CPU A $CF11 map: 0..31=Internal, 32..63=Cartridge, 64..95=Preset A, 96..127=Preset B.
    int midiPc = p - 64;
    if (p < 32) midiPc = 64 + p;
    if (p >= 32 && p < 64) midiPc = 96 + (p - 32);

    const uint8_t prevPc = patchRam_[0x04E];
    patchRam_[0x04E] = 0x7F;
    sendMidiProgramChange(getBasicMidiChannel(), midiPc);
    runMilliseconds(140.0);
    patchRam_[0x04E] = prevPc;
}

static constexpr uint32_t kStateMagic = 0x4A583850u;
static constexpr uint32_t kStateVersion = 1;

void JX8PBoard::saveStateToBuffer(uint8_t* dst) const noexcept {
    auto writeU32 = [](uint8_t* p, uint32_t v) noexcept {
        p[0] = uint8_t(v & 0xFF);
        p[1] = uint8_t((v >> 8) & 0xFF);
        p[2] = uint8_t((v >> 16) & 0xFF);
        p[3] = uint8_t((v >> 24) & 0xFF);
    };
    writeU32(dst + 0, kStateMagic);
    writeU32(dst + 4, kStateVersion);
    writeU32(dst + 8, uint32_t(patchRam_.size()));
    writeU32(dst + 12, uint32_t(cartRam_.size()));
    std::memcpy(dst + 16, patchRam_.data(), 2048);
    std::memcpy(dst + 16 + 2048, cartRam_.data(), 2048);

    const size_t metaOff = 16 + 2048 + 2048;
    dst[metaOff + 0] = getActiveBank();
    dst[metaOff + 1] = getActiveToneNum();
    dst[metaOff + 2] = uint8_t(bendRangeIdx_);
    uint8_t flags = portaOn_ ? 1u : 0u;
    if (internalProtected_) flags |= 2u;
    if (cartridgeInserted_) flags |= 4u;
    if (cartridgeProtected_) flags |= 8u;
    dst[metaOff + 3] = flags;
    dst[metaOff + 4] = adcValues_[0];
    dst[metaOff + 5] = adcValues_[1];
    std::memcpy(dst + metaOff + 6, workRam_.data() + 0x700, 0x3B);
    // Extended tail preserving aftertouch ADC, hold pedal, and bender mod trigger.
    dst[metaOff + 6 + 0x3B + 0] = adcValues_[3];
    dst[metaOff + 6 + 0x3B + 1] = holdPedal_ ? 1 : 0;
    dst[metaOff + 6 + 0x3B + 2] = modPush_ ? 1 : 0;
}

std::vector<uint8_t> JX8PBoard::saveState() const {
    std::vector<uint8_t> blob(kSavedStateSize);
    saveStateToBuffer(blob.data());
    return blob;
}

bool JX8PBoard::loadState(const uint8_t* data, size_t size) {
    if (!data || size < 16 + 2048 + 2048 + 6) return false;
    auto readU32 = [&](size_t off) -> uint32_t {
        return uint32_t(data[off]) | (uint32_t(data[off + 1]) << 8) |
               (uint32_t(data[off + 2]) << 16) | (uint32_t(data[off + 3]) << 24);
    };
    if (readU32(0) != kStateMagic || readU32(4) != kStateVersion) return false;
    if (readU32(8) != 2048 || readU32(12) != 2048) return false;

    std::memcpy(patchRam_.data(), data + 16, 2048);
    std::memcpy(cartRam_.data(), data + 16 + 2048, 2048);
    sramInitialized_ = true;

    const size_t metaOff = 16 + 2048 + 2048;
    const uint8_t bank = data[metaOff + 0] & 0x03;
    const uint8_t tone = data[metaOff + 1] & 0x1F;
    bendRangeIdx_ = std::clamp(int(data[metaOff + 2]), 0, 3);
    const uint8_t flags = data[metaOff + 3];
    portaOn_ = (flags & 1) != 0;
    internalProtected_ = (flags & 2) != 0;
    cartridgeInserted_ = (flags & 4) != 0;
    cartridgeProtected_ = (flags & 8) != 0;
    adcValues_[0] = data[metaOff + 4];
    adcValues_[1] = data[metaOff + 5];

    if (size >= metaOff + 6 + 0x3B + 3) {
        adcValues_[3] = data[metaOff + 6 + 0x3B + 0];
        holdPedal_ = data[metaOff + 6 + 0x3B + 1] != 0;
        modPush_ = data[metaOff + 6 + 0x3B + 2] != 0;
    }
    updateSwitchCol7();

    if (!hasRoms()) {
        if (size >= metaOff + 6 + 0x3B) {
            std::array<uint8_t, 59> editTone{};
            std::memcpy(editTone.data(), data + metaOff + 6, 59);
            restoreEditTone59(editTone);
        }
        return true;
    }

    // Temporarily allow Program Change during recall even when user saved PC OFF.
    const uint8_t savedPcEnable = patchRam_[0x04E];
    patchRam_[0x04E] = 0x7F;
    reset(true);

    static constexpr int kBankBasePc[4] = { 32, 0, 64, 96 };
    sendMidiProgramChange(getBasicMidiChannel(), kBankBasePc[bank] + int(tone));
    runMilliseconds(140.0);
    patchRam_[0x04E] = savedPcEnable;

    if (size >= metaOff + 6 + 0x3B) {
        std::array<uint8_t, 59> editTone{};
        std::memcpy(editTone.data(), data + metaOff + 6, 59);
        pushTone59ToHardware(editTone);
    }
    return true;
}

} // namespace jx8p
