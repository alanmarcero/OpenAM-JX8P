/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include "hw/ByteRing.h"
#include <cstdint>
#include <functional>

namespace jx8p {

/**
 * Cycle-accurate Hitachi HD6303R 8-bit CMOS microcontroller emulator.
 * Emulates the JX-8P Assigner / Panel / MIDI CPU (CPU A, IC8)
 * running at 1.0 MHz E-clock (4.0 MHz crystal) with:
 *   - Complete HD6303/6801 instruction set (AIM/OIM/EIM/TIM, XGDX, MUL, ABX, SLP)
 *   - 128 bytes on-chip RAM ($0080-$00FF)
 *   - Ports 1 & 2 ($0000-$0003) for VFD, uPD7001 ADC, and PG-800 serial
 *   - Programmable Timer ($0008-$000E): FRC, OCR, ICR, OCF/TOF/ICF interrupts
 *   - SCI UART ($0010-$0013): MIDI IN (RX) & CPU B serial link (TX) at 31,250 bps
 *   - External IRQ1 ($FFF8) for hardware warmup/timer tick
 */
class HD6303R {
public:
    static constexpr double kEClockHz = 1000000.0; // 4.0 MHz XTAL / 4 = 1.0 MHz E-clock

    using ReadFn      = std::function<uint8_t(uint16_t addr)>;
    using WriteFn     = std::function<void(uint16_t addr, uint8_t val)>;
    using PortReadFn  = std::function<uint8_t()>;
    using PortWriteFn = std::function<void(uint8_t val, uint8_t ddr)>;
    using SciTxFn     = std::function<void(uint8_t byte)>;

    static constexpr uint8_t kFlagC     = 0x01;
    static constexpr uint8_t kFlagV     = 0x02;
    static constexpr uint8_t kFlagZ     = 0x04;
    static constexpr uint8_t kFlagN     = 0x08;
    static constexpr uint8_t kFlagI     = 0x10;
    static constexpr uint8_t kFlagH     = 0x20;
    static constexpr uint8_t kFlagFixed = 0xC0;

    HD6303R();

    void setBus(ReadFn r, WriteFn w) { extRead_ = std::move(r); extWrite_ = std::move(w); }
    void setFastMemory(const uint8_t* romPtr, uint16_t romBase, uint32_t romSize,
                       uint8_t* ramPtr, uint16_t ramBase, uint32_t ramSize) noexcept {
        fastRom_ = romPtr;
        fastRomBase_ = romBase;
        fastRomSize_ = romSize;
        fastRam_ = ramPtr;
        fastRamBase_ = ramBase;
        fastRamSize_ = ramSize;
    }
    void setPort1Callbacks(PortReadFn r, PortWriteFn w) { p1Read_ = std::move(r); p1Write_ = std::move(w); }
    void setPort2Callbacks(PortReadFn r, PortWriteFn w) { p2Read_ = std::move(r); p2Write_ = std::move(w); }
    void setSciTxCallback(SciTxFn fn) { sciTxFn_ = std::move(fn); }

    void reset();
    int  step();

    // Queue an incoming MIDI byte into SCI RXD ($12)
    void   queueSciRx(uint8_t byte);
    void   setTurboSerial(bool turbo) { turboSerial_ = turbo; }
    size_t pendingRxCount() const { return rxQueue_.size(); }

    // Pulse external IRQ1 ($FFF8)
    void triggerIrq1() { irq1Pending_ = true; }

    // CPU registers
    uint8_t  A   = 0;
    uint8_t  B   = 0;
    uint16_t X   = 0;
    uint16_t SP  = 0;
    uint16_t PC  = 0;
    uint8_t  CCR = 0xD0;

    uint64_t totalCycles = 0;
    uint32_t trapCount   = 0;
    uint16_t lastTrapPC  = 0;
    uint8_t  lastTrapOp  = 0;
    bool     sleeping    = false;

    uint8_t internalRam[128]{}; // $0080-$00FF

    uint8_t readByte(uint16_t addr);
    void    writeByte(uint16_t addr, uint8_t val);

private:
    ReadFn      extRead_;
    WriteFn     extWrite_;
    const uint8_t* fastRom_ = nullptr;
    uint16_t    fastRomBase_ = 0;
    uint32_t    fastRomSize_ = 0;
    uint8_t*    fastRam_ = nullptr;
    uint16_t    fastRamBase_ = 0;
    uint32_t    fastRamSize_ = 0;
    PortReadFn  p1Read_;
    PortWriteFn p1Write_;
    PortReadFn  p2Read_;
    PortWriteFn p2Write_;
    SciTxFn     sciTxFn_;

    // Ports 1 & 2
    uint8_t p1ddr_ = 0, p2ddr_ = 0;
    uint8_t p1out_ = 0xFF, p2out_ = 0xFF;

    // Timer ($08-$0E)
    uint8_t  tcsr_  = 0;
    uint16_t frc_   = 0;
    uint16_t ocr_   = 0xFFFF;
    uint16_t icr_   = 0;
    bool     tcsrReadOcf_ = false;
    bool     tcsrReadTof_ = false;
    bool     tcsrReadIcf_ = false;
    uint8_t  frcHighLatch_ = 0;
    uint8_t  ocrHighLatch_ = 0;
    bool     ocrInhibit_   = false;

    // SCI ($10-$13)
    uint8_t rmcr_  = 0;
    uint8_t trcsr_ = 0x20; // TDRE=1 on reset
    uint8_t rdr_   = 0;
    bool    trcsrReadRdrf_ = false;
    bool    trcsrReadTdre_ = false;
    int     txBusyCycles_  = 0;
    int     rxPacingCycles_ = 0;
    bool    turboSerial_   = false;
    FixedByteRing<16384> rxQueue_;

    // RAMCR ($14)
    uint8_t ramcr_ = 0xC0;

    // External IRQ1 latch
    bool irq1Pending_ = false;

    uint16_t readWord(uint16_t addr);
    void     writeWord(uint16_t addr, uint16_t val);
    uint16_t getD() const { return uint16_t((uint16_t(A) << 8) | B); }
    void     setD(uint16_t d) { A = uint8_t(d >> 8); B = uint8_t(d & 0xFF); }

    void push8(uint8_t v)  { writeByte(SP--, v); }
    uint8_t pop8()         { return readByte(++SP); }
    void push16(uint16_t v){ push8(uint8_t(v & 0xFF)); push8(uint8_t(v >> 8)); }
    uint16_t pop16()       { uint8_t hi = pop8(); uint8_t lo = pop8(); return uint16_t((hi << 8) | lo); }

    void setFlag(uint8_t f, bool on) { CCR = on ? uint8_t(CCR | f) : uint8_t(CCR & uint8_t(~f)); }
    bool flag(uint8_t f) const { return (CCR & f) != 0; }
    void updateNZ8(uint8_t v)  { setFlag(kFlagN, (v & 0x80) != 0); setFlag(kFlagZ, v == 0); }
    void updateNZ16(uint16_t v){ setFlag(kFlagN, (v & 0x8000) != 0); setFlag(kFlagZ, v == 0); }

    uint8_t  opAdd8(uint8_t a, uint8_t b, uint8_t c);
    uint8_t  opSub8(uint8_t a, uint8_t b, uint8_t c);
    uint16_t opAdd16(uint16_t a, uint16_t b);
    uint16_t opSub16(uint16_t a, uint16_t b);
    uint8_t  opNeg8(uint8_t v);
    uint8_t  opInc8(uint8_t v);
    uint8_t  opDec8(uint8_t v);
    uint8_t  opCom8(uint8_t v);
    uint8_t  opLsr8(uint8_t v);
    uint8_t  opAsr8(uint8_t v);
    uint8_t  opAsl8(uint8_t v);
    uint8_t  opRol8(uint8_t v);
    uint8_t  opRor8(uint8_t v);
    void     opDaa();

    void advancePeripherals(int cycles);
    bool checkInterrupts(int& cyclesOut);
    void takeInterrupt(uint16_t vectorAddr);
};

} // namespace jx8p
