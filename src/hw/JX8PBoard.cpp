/* SPDX-License-Identifier: MPL-2.0 */
#include "hw/JX8PBoard.h"
#include <algorithm>
#include <cmath>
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
    // ---- CPU A (HD6303R) Bus & Peripherals ----
    cpuA_.setBus(
        [this](uint16_t addr) { return cpuARead(addr); },
        [this](uint16_t addr, uint8_t val) { cpuAWrite(addr, val); }
    );
    cpuA_.setPort1Callbacks(
        [this]() { return cpuAPort1Read(); },
        [this](uint8_t val, uint8_t ddr) { cpuAPort1Write(val, ddr); }
    );
    cpuA_.setPort2Callbacks(
        [this]() { return cpuAPort2Read(); },
        nullptr
    );
    // Inter-CPU Serial Link: CPU A SCI TXD -> CPU B 8031 RXD!
    cpuA_.setSciTxCallback([this](uint8_t byte) {
        cpuB_.queueUartRx(byte);
    });

    // ---- CPU B (Intel 8031) Bus & Peripherals ----
    cpuB_.setXDataBus(
        [this](uint16_t addr) { return cpuBXDataRead(addr); },
        [this](uint16_t addr, uint8_t val) { cpuBXDataWrite(addr, val); }
    );
    cpuB_.setPort1Write([this](uint8_t p1) {
        analog_.writeMuxSelect(p1);
    });
    cpuB_.setPort3Callbacks(
        [this]() -> uint8_t {
            // P3.3 = DCO sawtooth amplitude calibration comparator
            return analog_.readCalibrationComparator() ? 0xFF : 0xF7;
        },
        [this](uint8_t p3) {
            // P3.2 = S&H DEMUX enable/strobe
            analog_.writeShStrobe((p3 & 0x04) != 0);
        }
    );
    // MIDI OUT: CPU B UART TXD forwards MIDI messages emitted by CPU A after 0xF5
    cpuB_.setUartTxCallback([this](uint8_t byte) {
        const size_t next = (midiOutHead_ + 1) & (kMidiOutCap - 1);
        if (next == midiOutTail_) return;
        midiOutRing_[midiOutHead_] = byte;
        midiOutHead_ = next;
    });
}

bool JX8PBoard::loadRoms(const uint8_t* romA, size_t sizeA, const uint8_t* romB, size_t sizeB) {
    if (!romA || sizeA != 16384 || !romB || sizeB != 8192)
        return false;

    // Validate CPU A reset vector ($FFFE-$FFFF == $C000) & CPU B AJMP entry
    if (romA[0x3FFE] != 0xC0 || romA[0x3FFF] != 0x00)
        return false;
    if (romB[0x0000] != 0x21)
        return false;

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

    // Factory system settings in Internal SRAM ($A000-$A7FF)
    patchRam_[0x04B] = 0x2C; // Master Tune: A = 440 Hz
    patchRam_[0x04C] = 0x00; // Unison Detune: 0 cents
    patchRam_[0x04D] = 0x00; // MIDI Channel 1 (bits 6..3)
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

    // Seed Internal Bank I 1..32 ($A060) with Preset A ($F121 -> ROM offset 0x3121)
    if (romALoaded_) {
        constexpr size_t kBankBytes = 32 * 0x3B; // 1888 bytes
        std::memcpy(&patchRam_[0x060], &romA_[0x3121], kBankBytes);
        // Seed Virtual M-16C Cartridge C 1..32 ($20A0) with Preset B ($F881 -> ROM offset 0x3881)
        std::memcpy(&cartRam_[0x0A0], &romA_[0x3881], kBankBytes);
    }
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
    adcLastCs_  = false;
    adcInShift_ = 0;
    adcInBits_  = 0;
    adcChan_    = 0;
    adcOutShift_ = 0;
    adcDoutBit_ = false;
    adcReading_ = false;

    pg800Queue_.clear();
    pg800Active_ = false;
    pg800Shift_  = 0;
    pg800BitsLeft_ = 0;
    pg800LastClk_ = true;
    pg800DataBit_ = true;

    cpuCycleAccum_ = 0.0;
    irq1CycleCounter_ = 0;

    cpuA_.reset();
    cpuB_.reset();

    if (!hasRoms()) return;

    if (fastBoot) {
        // Temporarily enable turbo serial during cold boot so all 48 tone params settle rapidly
        cpuA_.setTurboSerial(true);
        cpuB_.setTurboSerial(true);

        // Run CPU B through its real 12-DCO power-on hardware calibration (~2.1M cycles)
        // while CPU A runs its real 12-tick power-on warmup countdown (ROLAND JX-8P 12..00)!
        for (int tick = 0; tick < 16; ++tick) {
            cpuA_.triggerIrq1();
            stepBothCpus(165000);
        }
        // Wait until CPU B has enabled its Serial Interrupt (IE.7 & IE.4 = calibration complete!)
        int guard = 0;
        while ((cpuB_.IE & 0x90) != 0x90 && guard < 100) {
            stepBothCpus(50000);
            ++guard;
        }
        // Release any power-on held button and finish initial tone transmit + VFD refresh
        switchCols_[0] = 0xFF;
        stepBothCpus(250000);

        midiOutHead_ = 0;
        midiOutTail_ = 0; // Don't spam DAW with power-on SysEx dump
    }
}

void JX8PBoard::setSampleRate(double sr) {
    if (sr > 8000.0 && sr < 384000.0) {
        sampleRate_ = sr;
        analog_.setSampleRate(sr);
    }
}

void JX8PBoard::setTurboSerial(bool turbo) {
    cpuA_.setTurboSerial(turbo);
    cpuB_.setTurboSerial(turbo);
}

void JX8PBoard::updateSwitchCol7() {
    static constexpr uint8_t kBendBits[4] = { 0x0E, 0x0D, 0x0B, 0x07 };
    uint8_t v = kBendBits[std::clamp(bendRangeIdx_, 0, 3)];
    if (!portaOn_)            v |= 0x10; // active low
    if (pitchBendNorm_ >= 0.f) v |= 0x20; // 1 = UP, 0 = DOWN
    if (!modPush_)            v |= 0x40; // active low
    if (!holdPedal_)          v |= 0x80; // active low
    switchCols_[7] = v;
}

void JX8PBoard::stepBothCpus(int cycles) {
    int remA = cycles;
    int remB = cycles;
    // Interleave in small slices (~64 cycles = 64 us) so serial & S&H stay tightly synchronized
    while (remA > 0 || remB > 0) {
        int slice = std::min(64, std::max(remA, remB));
        int doneA = 0;
        while (doneA < slice && remA > 0) {
            int c = cpuA_.step();
            doneA += c;
            remA  -= c;
            irq1CycleCounter_ += c;
            if (irq1CycleCounter_ >= 100000) { // 10 Hz hardware IRQ1 tick
                irq1CycleCounter_ -= 100000;
                cpuA_.triggerIrq1();
            }
        }
        int doneB = 0;
        while (doneB < slice && remB > 0) {
            int c = cpuB_.step();
            doneB += c;
            remB  -= c;
        }
    }
}

void JX8PBoard::runMilliseconds(double ms) {
    if (!hasRoms() || ms <= 0.0) return;
    int cycles = int(std::lround(ms * 1000.0)); // 1.0 MHz = 1000 cycles/ms
    stepBothCpus(cycles);
}

void JX8PBoard::processAudio(float* outL, float* outR, int numSamples, float masterGain) {
    if (!hasRoms()) {
        std::memset(outL, 0, size_t(numSamples) * sizeof(float));
        if (outR && outR != outL)
            std::memset(outR, 0, size_t(numSamples) * sizeof(float));
        return;
    }

    const double cyclesPerSample = HD6303R::kEClockHz / sampleRate_;
    // Sub-block CPU execution every 16 samples (~0.33 ms) for crisp envelope timing and high throughput
    constexpr int kSubBlock = 16;
    int i = 0;
    while (i < numSamples) {
        int n = std::min(kSubBlock, numSamples - i);
        cpuCycleAccum_ += cyclesPerSample * double(n);
        int runCyc = int(cpuCycleAccum_);
        if (runCyc > 0) {
            cpuCycleAccum_ -= double(runCyc);
            stepBothCpus(runCyc);
        }
        for (int s = 0; s < n; ++s) {
            float l = 0.0f, r = 0.0f;
            analog_.renderSample(l, r);
            outL[i + s] = std::clamp(l * masterGain, -1.0f, 1.0f);
            if (outR && outR != outL)
                outR[i + s] = std::clamp(r * masterGain, -1.0f, 1.0f);
        }
        i += n;
    }
}

// ---- CPU A External Bus ----
uint8_t JX8PBoard::cpuARead(uint16_t addr) {
    if (addr >= 0xC000) {
        return romA_[addr - 0xC000];
    }
    if (addr >= 0xA000) {
        return patchRam_[addr & 0x07FF];
    }
    if (addr >= 0x8000) {
        return workRam_[addr & 0x07FF];
    }
    if (addr >= 0x6000) {
        return ledLatch_;
    }
    if (addr >= 0x4000) {
        return switchCols_[addr & 0x07];
    }
    if (addr >= 0x2000) {
        return cartridgeInserted_ ? cartRam_[addr & 0x07FF] : 0xFF;
    }
    return 0xFF;
}

void JX8PBoard::cpuAWrite(uint16_t addr, uint8_t val) {
    if (addr >= 0xC000) return; // ROM
    if (addr >= 0xA000) {
        if (!internalProtected_)
            patchRam_[addr & 0x07FF] = val;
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
        if (cartridgeInserted_ && !cartridgeProtected_)
            cartRam_[addr & 0x07FF] = val;
        return;
    }
}

// ---- CPU A Port 1 (uPD7001 Serial ADC + FIP16A5 VFD + PG-800 CLK) ----
uint8_t JX8PBoard::cpuAPort1Read() {
    // Bit 0 = uPD7001 DOUT / EOC (0 when CS/START=1 meaning conversion complete; data bit during shift out)
    uint8_t v = 0xFE;
    if (!adcLastCs_ && adcDoutBit_)
        v |= 0x01;
    return v;
}

void JX8PBoard::cpuAPort1Write(uint8_t val, uint8_t /*ddr*/) {
    // 1) NEC FIP16A5 VFD serial interface (P1.4 = CLK, P1.5 = DATA)
    vfd_.onPort1Write(val);

    // 2) NEC uPD7001 4-channel Serial ADC (P1.1 = CLK, P1.2 = DIN, P1.3 = CS/START)
    const bool adcClk = (val & 0x02) != 0;
    const bool adcDin = (val & 0x04) != 0;
    const bool adcCs  = (val & 0x08) != 0;

    if (!adcLastCs_ && adcCs) {
        // Rising edge of CS/START: latch selected channel (0..3) and finish conversion
        adcChan_ = adcInShift_ & 0x03;
        adcOutShift_ = adcValues_[adcChan_];
        adcInBits_ = 0;
        adcReading_ = false;
    } else if (adcLastCs_ && !adcCs) {
        // Falling edge of CS: begin data shift-out phase (8 bits MSB-first on falling CLK)
        adcReading_ = true;
    }

    if (!adcCs) {
        if (!adcReading_) {
            // Shifting in 8-bit channel address on rising edge of CLK
            if (!adcLastClk_ && adcClk) {
                adcInShift_ = uint8_t((adcInShift_ << 1) | (adcDin ? 1 : 0));
                ++adcInBits_;
            }
        } else {
            // Shifting out 8-bit conversion result MSB-first: CPU A drops CLK, reads P1.0, raises CLK
            if (adcLastClk_ && !adcClk) {
                adcDoutBit_ = (adcOutShift_ & 0x80) != 0;
                adcOutShift_ = uint8_t(adcOutShift_ << 1);
            }
        }
    }
    adcLastClk_ = adcClk;
    adcLastCs_  = adcCs;

    // 3) Roland PG-800 bit-banged serial programmer (P1.7 = CLK, active low pulse)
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
            if (--pg800BitsLeft_ <= 0) {
                pg800Active_ = false;
            }
        }
    }
    pg800LastClk_ = pgClk;
}

uint8_t JX8PBoard::cpuAPort2Read() {
    // P2.0 = PG-800 DATA, P2.1 = PG-800 /REQ (LOW when a byte is waiting!)
    uint8_t v = 0xFC;
    if (pg800DataBit_) v |= 0x01;
    bool reqActive = pg800Active_ || !pg800Queue_.empty();
    if (!reqActive) v |= 0x02;
    return v;
}

// ---- CPU B External XDATA Bus (P2-paged) ----
uint8_t JX8PBoard::cpuBXDataRead(uint16_t addr) {
    uint8_t page = uint8_t(addr >> 8);
    uint8_t off  = uint8_t(addr & 0xFF);
    if (page == 0x00) return xram8155_[off];
    if (page == 0x01) return analog_.read8155(off);
    if (page >= 0x02 && page <= 0x05) return analog_.read8253(page - 2, off);
    return 0xFF;
}

void JX8PBoard::cpuBXDataWrite(uint16_t addr, uint8_t val) {
    uint8_t page = uint8_t(addr >> 8);
    uint8_t off  = uint8_t(addr & 0xFF);
    if (page == 0x00) { xram8155_[off] = val; return; }
    if (page == 0x01) { analog_.write8155(off, val); return; }
    if (page >= 0x02 && page <= 0x05) { analog_.write8253(page - 2, off, val); return; }
    if (page == 0x06) { analog_.writeDac12(off, val); return; }
}

// ---- External MIDI ----
void JX8PBoard::sendMidiBytes(const uint8_t* data, size_t len) {
    if (!data) return;
    for (size_t i = 0; i < len; ++i)
        cpuA_.queueSciRx(data[i]);
}

void JX8PBoard::sendMidiNoteOn(int ch, int note, int vel) {
    uint8_t msg[3] = {
        uint8_t(0x90 | (ch & 0x0F)),
        uint8_t(note & 0x7F),
        uint8_t(vel & 0x7F)
    };
    sendMidiBytes(msg, 3);
}

void JX8PBoard::sendMidiNoteOff(int ch, int note) {
    uint8_t msg[3] = {
        uint8_t(0x80 | (ch & 0x0F)),
        uint8_t(note & 0x7F),
        0x00
    };
    sendMidiBytes(msg, 3);
}

void JX8PBoard::sendMidiProgramChange(int ch, int program) {
    uint8_t msg[2] = {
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

void JX8PBoard::selectCartridgeSlot(int slot0to31) {
    if (!hasRoms()) return;
    cartridgeInserted_ = true;
    const int slot = std::clamp(slot0to31, 0, 31);
    const int ch = (workRam_[0x0773] >> 3) & 0x0F;
    sendMidiProgramChange(ch, 32 + slot);
    runMilliseconds(140.0);
}

// ---- Local 61-Key Keyboard ($8174 Keyscan Gate Array) ----
void JX8PBoard::setLocalKey(int midiNote, int velocity) {
    int idx = midiNote - 0x21; // MIDI 33 = A1 -> idx 0; 61-key C2..C7 = MIDI 36..96 -> idx 3..63
    if (idx < 0 || idx >= 88) return;
    uint16_t offset = uint16_t(0x0174 + idx);
    if (velocity > 0) {
        workRam_[offset] = uint8_t(0x80 | std::clamp(velocity, 1, 127));
    } else {
        workRam_[offset] = 0x00;
    }
}

void JX8PBoard::releaseAllLocalKeys() {
    for (int i = 0; i < 88; ++i)
        workRam_[0x0174 + i] = 0x00;
}

// ---- Front Panel Buttons & Hardware Controls ----
void JX8PBoard::setButton(Button btn, bool pressed) {
    int id = static_cast<int>(btn);
    if (id < 0 || id >= 56) return;
    int col = id / 8;
    int bit = id % 8;
    if (pressed) switchCols_[col] &= uint8_t(~(1u << bit));
    else         switchCols_[col] |= uint8_t(1u << bit);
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

// ---- PG-800 Hardware Programmer Serial Queue ----
void JX8PBoard::sendPg800Param(uint8_t paramIndex, uint8_t value7bit) {
    if (paramIndex >= 48) return;
    if (pg800Queue_.size() < 256) {
        pg800Queue_.push_back(uint8_t(0x80 | (paramIndex & 0x3F)));
        pg800Queue_.push_back(uint8_t(value7bit & 0x7F));
    }
}

void JX8PBoard::sendPg800ManualMode() {
    pg800Queue_.push_back(0xE0);
}

void JX8PBoard::sendPg800Exit() {
    pg800Queue_.push_back(0xE1);
}

// ---- Readback & Program Selection ----
JX8PBoard::PanelLeds JX8PBoard::getPanelLeds() const {
    uint8_t lit = uint8_t(~ledLatch_);
    PanelLeds leds;
    leds.poly         = (lit & 0x04) != 0;
    leds.unison       = (lit & 0x02) != 0;
    leds.solo         = (lit & 0x01) != 0;
    leds.atVibrato    = (lit & 0x20) != 0;
    leds.atBrilliance = (lit & 0x10) != 0;
    leds.atVolume     = (lit & 0x08) != 0;
    return leds;
}

uint8_t JX8PBoard::getCurrentParamValue(int paramIndex) const {
    if (paramIndex < 0 || paramIndex >= 48) return 0;
    return workRam_[0x070B + paramIndex] & 0x7F;
}

std::string JX8PBoard::getCurrentToneName() const {
    char buf[11]{};
    for (int i = 0; i < 10; ++i) {
        uint8_t c = workRam_[0x0700 + i] & 0x7F;
        buf[i] = (c >= 0x20 && c < 0x7F) ? char(c) : ' ';
    }
    return std::string(buf, 10);
}

std::string JX8PBoard::getBankSlotName(uint8_t bank0to3, int slot0to31) const {
    int slot = std::clamp(slot0to31, 0, 31);
    const uint8_t* ptr = nullptr;
    switch (bank0to3 & 0x03) {
        case 0: ptr = cartridgeInserted_ ? &cartRam_[0x0A0 + slot * 0x3B] : nullptr; break;
        case 1: ptr = &patchRam_[0x060 + slot * 0x3B]; break;
        case 2: ptr = romALoaded_ ? &romA_[0x3121 + slot * 0x3B] : nullptr; break;
        case 3: ptr = romALoaded_ ? &romA_[0x3881 + slot * 0x3B] : nullptr; break;
    }
    if (!ptr) return "----------";
    char buf[11]{};
    for (int i = 0; i < 10; ++i) {
        uint8_t c = ptr[i] & 0x7F;
        buf[i] = (c >= 0x20 && c < 0x7F) ? char(c) : ' ';
    }
    return std::string(buf, 10);
}

std::string JX8PBoard::getProgramName(int prog0to95) const {
    int p = std::clamp(prog0to95, 0, 95);
    const uint8_t* ptr = nullptr;
    const char* prefix = "P-";
    int slot = p % 32;
    if (p < 32) {
        prefix = "PA-";
        if (romALoaded_) ptr = &romA_[0x3121 + slot * 0x3B];
    } else if (p < 64) {
        prefix = "PB-";
        if (romALoaded_) ptr = &romA_[0x3881 + slot * 0x3B];
    } else {
        prefix = "I-";
        ptr = &patchRam_[0x060 + slot * 0x3B];
    }
    char name[11]{};
    if (ptr) {
        for (int i = 0; i < 10; ++i) {
            uint8_t c = ptr[i] & 0x7F;
            name[i] = (c >= 0x20 && c < 0x7F) ? char(c) : ' ';
        }
    } else {
        std::memcpy(name, "INIT TONE ", 10);
    }
    char out[32];
    std::snprintf(out, sizeof(out), "%s%02d %s", prefix, slot + 1, name);
    return std::string(out);
}

void JX8PBoard::selectProgram(int prog0to95) {
    if (!hasRoms()) return;
    int p = std::clamp(prog0to95, 0, 95);
    // Verified from CPU A $CF11 table [01 00 02 03]:
    // MIDI PC 0..31 = Internal (Bank 1), 32..63 = Cartridge (Bank 0),
    // 64..95 = Preset A (Bank 2), 96..127 = Preset B (Bank 3)
    int midiPc = 0;
    if (p < 32)      midiPc = 64 + p;       // Preset A 1..32
    else if (p < 64) midiPc = 96 + (p - 32);// Preset B 1..32
    else             midiPc = (p - 64);     // Internal 1..32

    int ch = (workRam_[0x0773] >> 3) & 0x0F;
    sendMidiProgramChange(ch, midiPc);
    // Allow CPU A's 5 ms/byte VFD OCF shift-out (21 bytes = 105 ms) & CPU B param upload to complete
    runMilliseconds(140.0);
}

// ---- Serialization ----
static constexpr uint32_t kStateMagic   = 0x4A583850u; // "JX8P"
static constexpr uint32_t kStateVersion = 1;

std::vector<uint8_t> JX8PBoard::saveState() const {
    // Header (16 bytes) + patchRam (2048) + cartRam (2048) + control flags/sliders (32 bytes)
    std::vector<uint8_t> blob;
    blob.reserve(16 + 2048 + 2048 + 32);

    auto pushU32 = [&](uint32_t v) {
        blob.push_back(uint8_t(v & 0xFF));
        blob.push_back(uint8_t((v >> 8) & 0xFF));
        blob.push_back(uint8_t((v >> 16) & 0xFF));
        blob.push_back(uint8_t((v >> 24) & 0xFF));
    };

    pushU32(kStateMagic);
    pushU32(kStateVersion);
    pushU32(uint32_t(patchRam_.size()));
    pushU32(uint32_t(cartRam_.size()));

    blob.insert(blob.end(), patchRam_.begin(), patchRam_.end());
    blob.insert(blob.end(), cartRam_.begin(), cartRam_.end());

    // Live selection & switches
    blob.push_back(getActiveBank());
    blob.push_back(getActiveToneNum());
    blob.push_back(uint8_t(bendRangeIdx_));
    blob.push_back(uint8_t((portaOn_ ? 1 : 0) | (internalProtected_ ? 2 : 0) |
                           (cartridgeInserted_ ? 4 : 0) | (cartridgeProtected_ ? 8 : 0)));
    blob.push_back(adcValues_[0]);
    blob.push_back(adcValues_[1]);
    // Save live edit buffer ($8700..$873A = 59 bytes) so unsaved tweaks survive DAW reload!
    blob.insert(blob.end(), workRam_.begin() + 0x700, workRam_.begin() + 0x700 + 0x3B);

    return blob;
}

bool JX8PBoard::loadState(const uint8_t* data, size_t size) {
    if (!data || size < 16 + 2048 + 2048 + 6) return false;
    auto readU32 = [&](size_t off) -> uint32_t {
        return uint32_t(data[off]) | (uint32_t(data[off+1]) << 8) |
               (uint32_t(data[off+2]) << 16) | (uint32_t(data[off+3]) << 24);
    };
    if (readU32(0) != kStateMagic || readU32(4) != kStateVersion) return false;
    if (readU32(8) != 2048 || readU32(12) != 2048) return false;

    std::memcpy(patchRam_.data(), data + 16, 2048);
    std::memcpy(cartRam_.data(),  data + 16 + 2048, 2048);
    sramInitialized_ = true;

    size_t metaOff = 16 + 2048 + 2048;
    uint8_t bank  = data[metaOff + 0] & 0x03;
    uint8_t tone  = data[metaOff + 1] & 0x1F;
    bendRangeIdx_ = std::clamp(int(data[metaOff + 2]), 0, 3);
    uint8_t flags = data[metaOff + 3];
    portaOn_            = (flags & 1) != 0;
    internalProtected_  = (flags & 2) != 0;
    cartridgeInserted_  = (flags & 4) != 0;
    cartridgeProtected_ = (flags & 8) != 0;
    adcValues_[0] = data[metaOff + 4];
    adcValues_[1] = data[metaOff + 5];

    if (hasRoms()) {
        reset(true);
        // Restore active bank & tone via hardware MIDI Program Change ($CF11: 0=Int, 32=Cart, 64=PA, 96=PB)
        static constexpr int kBankBasePc[4] = { 32, 0, 64, 96 };
        int midiPc = kBankBasePc[bank] + int(tone);
        int ch = (workRam_[0x0773] >> 3) & 0x0F;
        sendMidiProgramChange(ch, midiPc);
        runMilliseconds(140.0);

        // If unsaved edit buffer was persisted, push any diffs via PG-800 protocol
        if (size >= metaOff + 6 + 0x3B) {
            const uint8_t* editBuf = data + metaOff + 6;
            for (int p = 0; p < 48; ++p) {
                uint8_t want = editBuf[11 + p] & 0x7F;
                if (want != getCurrentParamValue(p)) {
                    sendPg800Param(uint8_t(p), want);
                }
            }
            if (!pg800Queue_.empty())
                runMilliseconds(60.0);
        }
    }
    return true;
}

} // namespace jx8p
