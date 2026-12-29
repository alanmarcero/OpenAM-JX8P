/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include "hw/ByteRing.h"
#include "hw/FipVfd.h"
#include "hw/HD6303R.h"
#include "hw/Intel8031.h"
#include "hw/JX8PAnalog.h"
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace jx8p {

/**
 * Complete hardware-level JX-8P dual-CPU motherboard emulator:
 *   - CPU A: Hitachi HD6303R @ 1.0 MHz executing 16 KB jx8p21a.rom
 *   - CPU B: Intel 8031 @ 12.0 MHz (1.0 MHz cycles) executing 8 KB jx8-21b.rom
 *   - Inter-CPU 31,250 bps serial link (CPU A SCI TX -> CPU B UART RX)
 *   - Hardware MIDI IN (CPU A SCI RX) & MIDI OUT (CPU B UART TX)
 *   - NEC FIP16A5 16-char Vacuum Fluorescent Display (P1.4/P1.5)
 *   - NEC uPD7001 4-channel 8-bit serial ADC (P1.0-P1.3)
 *   - PG-800 bit-banged hardware programmer interface (P1.7/P2.0/P2.1)
 *   - 8x8 Front Panel switch matrix ($4000-$4007) & active-low LED latch ($6000)
 *   - 2 KB Working/Keyscan RAM ($8000-$87FF), 2 KB Battery-Backed Patch SRAM ($A000-$A7FF),
 *     2 KB Virtual M-16C Memory Cartridge ($2000-$27FF)
 *   - 6-voice analog voice board (4x 8253, uPD8155H, 12-bit DAC + 36 S&H MUX, IR3R05, BBD Chorus)
 */
class JX8PBoard {
public:
    // Front panel button IDs corresponding directly to CPU A switch matrix ($4000-$4006)
    enum class Button : int {
        // $4000-$4003: Tone Select Membrane Pads 1..32
        Tone1 = 0, Tone2, Tone3, Tone4, Tone5, Tone6, Tone7, Tone8,
        Tone9, Tone10, Tone11, Tone12, Tone13, Tone14, Tone15, Tone16,
        Tone17, Tone18, Tone19, Tone20, Tone21, Tone22, Tone23, Tone24,
        Tone25, Tone26, Tone27, Tone28, Tone29, Tone30, Tone31, Tone32,

        // $4004: Key Assign & Bank Select
        Poly = 32, Unison = 33, Solo = 34,
        Cartridge = 35, Internal = 36, Preset = 37,

        // $4005: Aftertouch Destinations & Patch Chain
        AtVibrato = 40, AtBrilliance = 41, AtVolume = 42,
        ChainEnter = 43, ChainDown = 44, ChainUp = 45,

        // $4006: Mode & Memory Functions
        Write = 48, Load = 49, Save = 50,
        MasterTune = 51, Midi = 52, Name = 53, Edit = 54,

        Count = 56
    };

    struct PanelLeds {
        bool poly = false;
        bool unison = false;
        bool solo = false;
        bool atVibrato = false;
        bool atBrilliance = false;
        bool atVolume = false;
    };

    JX8PBoard();

    // Validate v2.1 CPU A (16 KB HD6303R) and CPU B (8 KB Intel 8031) ROM images.
    static bool isValidCpuARom(const uint8_t* romA, size_t sizeA) noexcept;
    static bool isValidCpuBRom(const uint8_t* romB, size_t sizeB) noexcept;

    // Load both 16 KB CPU A ROM and 8 KB CPU B ROM. Returns true if valid JX-8P v2.1 images.
    bool loadRoms(const uint8_t* romA, size_t sizeA, const uint8_t* romB, size_t sizeB);
    bool hasRoms() const { return romALoaded_ && romBLoaded_; }

    // Cold reset and boot both CPUs cleanly past DCO calibration & power-on warmup
    void reset(bool fastBoot = true, uint8_t holdCol0Mask = 0x00);

    void setSampleRate(double sr);
    double getSampleRate() const { return sampleRate_; }

    void setTurboSerial(bool turbo);

    // ---- Audio + Dual-CPU Execution ----
    void processAudio(float* outL, float* outR, int numSamples, float masterGain = 1.0f);
    void processAudioWithExtraSum(float* outL, float* outR, int numSamples,
                                  const float* extraVoiceSum, float masterGain = 1.0f);
    void processVoiceSum(float* voiceSumOut, int numSamples, bool accumulate = false);
    void runMilliseconds(double ms);
    bool hasPendingControlWork() const noexcept {
        return cpuA_.pendingRxCount() > 0 || cpuB_.pendingRxCount() > 0
            || pg800Active_ || !pg800Queue_.empty();
    }
    bool hasActiveVoiceAudio() const noexcept { return analog_.hasActiveOutput(); }

    // ---- External MIDI IN / OUT ----
    void sendMidiBytes(const uint8_t* data, size_t len);
    void sendMidiNoteOn(int ch, int note, int vel);
    void sendMidiNoteOff(int ch, int note);
    void sendMidiProgramChange(int ch, int program);
    bool popMidiOutByte(uint8_t& out) noexcept;
    std::vector<uint8_t> drainMidiOut();
    void selectCartridgeSlot(int slot0to31);
    const std::array<uint8_t, 2048>& patchRam() const noexcept { return patchRam_; }
    const std::array<uint8_t, 2048>& cartRam() const noexcept { return cartRam_; }
    void loadPatchRam(const uint8_t* data, size_t len) noexcept {
        if (data && len >= patchRam_.size()) std::memcpy(patchRam_.data(), data, patchRam_.size());
    }
    void loadCartRam(const uint8_t* data, size_t len) noexcept {
        if (data && len >= cartRam_.size()) std::memcpy(cartRam_.data(), data, cartRam_.size());
    }
    void setWorkRamParam(int paramIndex, uint8_t val7) noexcept {
        if (paramIndex >= 0 && paramIndex < 48) workRam_[0x070B + paramIndex] = val7 & 0x7Fu;
    }
    void setToneNameChar(int idx0to9, uint8_t ascii7);
    int getBasicMidiChannel() const noexcept { return (workRam_[0x0773] >> 3) & 0x0F; }
    void pushTone59ToHardware(const std::array<uint8_t, 59>& tone);
    std::array<uint8_t, 59> captureEditTone59() const noexcept {
        std::array<uint8_t, 59> t{};
        std::memcpy(t.data(), workRam_.data() + 0x0700, 59);
        return t;
    }
    void restoreEditTone59(const std::array<uint8_t, 59>& t) noexcept {
        std::memcpy(workRam_.data() + 0x0700, t.data(), 59);
    }

    // ---- Local 61-key Keyboard ($8174 Keyscan Gate Array) ----
    void setLocalKey(int midiNote, int velocity); // velocity 1..127 = down, 0 = up
    void releaseAllLocalKeys();

    // ---- Front Panel Buttons, Switches, Sliders & Pedals ----
    void setButton(Button btn, bool pressed);
    void tapButton(Button btn, double holdMs = 35.0);

    // Hardware $4007 switches & pedals
    void setBendRangeIndex(int idx); // 0=2st, 1=3st, 2=4st, 3=7st
    int  getBendRangeIndex() const { return bendRangeIdx_; }
    void setPortamentoOn(bool on);
    bool getPortamentoOn() const { return portaOn_; }
    void setHoldPedal(bool down);
    bool getHoldPedal() const { return holdPedal_; }
    void setModTrigger(bool pushed); // Bender pushed forward for LFO vibrato
    bool getModTrigger() const { return modPush_; }

    // uPD7001 4-channel ADC inputs (0.0 .. 1.0, bender -1.0 .. +1.0)
    void  setPortamentoTime(float norm01);
    float getPortamentoTime() const { return float(adcValues_[0]) / 255.0f; }
    void  setEditSlider(float norm01);
    float getEditSlider() const { return float(adcValues_[1]) / 255.0f; }
    void  setPitchBend(float bipolarMinus1To1);
    float getPitchBend() const { return pitchBendNorm_; }
    void  setAftertouch(float norm01);
    float getAftertouch() const { return float(adcValues_[3]) / 255.0f; }

    // ---- Hardware PG-800 Programmer Interface (P1.7 / P2.0 / P2.1) ----
    // paramIndex: 0..47 (sent as 0x80 + paramIndex), value7bit: 0..127
    void sendPg800Param(uint8_t paramIndex, uint8_t value7bit);
    void sendPg800ManualMode();
    void sendPg800Exit();

    // ---- Memory Protect & Virtual M-16C Cartridge ----
    void setInternalProtect(bool protect) { internalProtected_ = protect; }
    bool getInternalProtect() const { return internalProtected_; }
    void setCartridgeInserted(bool inserted) { cartridgeInserted_ = inserted; }
    bool getCartridgeInserted() const { return cartridgeInserted_; }
    void setCartridgeProtect(bool protect) { cartridgeProtected_ = protect; }
    bool getCartridgeProtect() const { return cartridgeProtected_; }

    // ---- Direct Patch / Firmware State Readback for UI & Host ----
    std::string getVfdText() const { return vfd_.text(); }
    const FipVfd& getVfd() const { return vfd_; }
    PanelLeds getPanelLeds() const;
    uint8_t getActiveBank() const { return cpuA_.internalRam[0xBF - 0x80]; }   // 0=C, 1=I, 2=PA, 3=PB
    uint8_t getActiveToneNum() const { return cpuA_.internalRam[0xD1 - 0x80]; } // 0..31
    uint8_t getKeyAssignMode() const { return cpuA_.internalRam[0xAB - 0x80]; } // 0..6
    uint8_t getEditMode() const { return cpuA_.internalRam[0xD0 - 0x80]; }      // 0=Play, 4=Tune, 5=MIDI, 6=Name, 7=Edit
    uint8_t getEditParamIndex() const { return cpuA_.internalRam[0xD3 - 0x80]; }
    uint8_t getAftertouchMask() const { return workRam_[0x76C]; }
    uint8_t getCurrentParamValue(int paramIndex) const; // 0..47 -> 0..127 from CPU A edit buffer $870B
    std::string getCurrentToneName() const;
    std::string getBankSlotName(uint8_t bank0to3, int slot0to31) const;
    std::string getProgramName(int prog0to95) const; // 0..31=PA, 32..63=PB, 64..95=INT
    void selectProgram(int prog0to95);

    // ---- Serialization (DAW state & session recall) ----
    static constexpr size_t kSavedStateSize = 16 + 2048 + 2048 + 6 + 59 + 3;
    std::vector<uint8_t> saveState() const;
    void saveStateToBuffer(uint8_t* dst) const noexcept;
    bool loadState(const uint8_t* data, size_t size);

    // ---- Hardware Subsystems (for inspection & unit tests) ----
    const HD6303R&    cpuA() const { return cpuA_; }
    const Intel8031&  cpuB() const { return cpuB_; }
    const JX8PAnalog& analog() const { return analog_; }
    JX8PAnalog&       analogMut() { return analog_; }

private:
    HD6303R    cpuA_;
    Intel8031  cpuB_;
    FipVfd     vfd_;
    JX8PAnalog analog_;

    double sampleRate_ = 48000.0;
    double cpuCycleAccum_ = 0.0;
    int subBlockLeft_ = 0;
    int cpuADebt_ = 0;
    int cpuBDebt_ = 0;
    int    irq1CycleCounter_ = 0;

    // ROMs
    std::array<uint8_t, 16384> romA_{};
    std::array<uint8_t, 8192>  romB_{};
    bool romALoaded_ = false;
    bool romBLoaded_ = false;

    // CPU A RAMs
    std::array<uint8_t, 2048> workRam_{};  // $8000-$87FF (incl. keyscan $8000-$81FF)
    std::array<uint8_t, 2048> patchRam_{}; // $A000-$A7FF (battery-backed SRAM)
    std::array<uint8_t, 2048> cartRam_{};  // $2000-$27FF (virtual M-16C cartridge)
    bool sramInitialized_ = false;

    // CPU B External 8155 RAM (P2=0x00, 256 bytes)
    std::array<uint8_t, 256> xram8155_{};

    // Memory protect & cartridge flags
    bool internalProtected_  = false;
    bool cartridgeInserted_  = true;
    bool cartridgeProtected_ = false;

    // Switch matrix ($4000-$4007), active LOW (1 = released, 0 = pressed)
    std::array<uint8_t, 8> switchCols_{};
    uint8_t ledLatch_ = 0xFF; // $6000 active LOW

    int   bendRangeIdx_  = 0;     // 0=2, 1=3, 2=4, 3=7 semitones
    bool  portaOn_       = false;
    bool  holdPedal_     = false;
    bool  modPush_       = false;
    float pitchBendNorm_ = 0.0f;

    // NEC uPD7001 4-channel Serial ADC state (P1.0=DOUT, P1.1=CLK, P1.2=DIN, P1.3=CS/START)
    std::array<uint8_t, 4> adcValues_{ { 0, 128, 0, 0 } };
    bool    adcLastClk_ = true;
    bool    adcLastCs_  = false;
    uint8_t adcInShift_ = 0;
    int     adcInBits_  = 0;
    uint8_t adcChan_    = 0;
    uint8_t adcOutShift_= 0;
    bool    adcDoutBit_ = false;
    bool    adcReading_ = false;

    // PG-800 bit-banged serial queue (P1.7=CLK, P2.0=DATA, P2.1=/REQ)
    FixedByteRing<1024> pg800Queue_;
    bool    pg800Active_ = false;
    uint8_t pg800Shift_  = 0;
    int     pg800BitsLeft_ = 0;
    bool    pg800LastClk_ = true;
    bool    pg800DataBit_ = true;

    // Zero-allocation MIDI OUT ring buffer (from CPU B UART TX)
    static constexpr size_t kMidiOutCap = 16384;
    std::array<uint8_t, kMidiOutCap> midiOutRing_{};
    size_t midiOutHead_ = 0;
    size_t midiOutTail_ = 0;

    void wireHardware();
    void initFactoryInternalSram();
    void updateSwitchCol7();
    void stepBothCpus(int cycles);

    uint8_t cpuARead(uint16_t addr);
    void    cpuAWrite(uint16_t addr, uint8_t val);
    uint8_t cpuAPort1Read();
    void    cpuAPort1Write(uint8_t val, uint8_t ddr);
    uint8_t cpuAPort2Read();

    uint8_t cpuBXDataRead(uint16_t addr);
    void    cpuBXDataWrite(uint16_t addr, uint8_t val);
};

} // namespace jx8p
