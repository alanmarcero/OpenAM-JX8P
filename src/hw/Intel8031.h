/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include "hw/ByteRing.h"
#include <cstdint>
#include <functional>

namespace jx8p {

/**
 * Cycle-accurate Intel 8031 (MCS-51) 8-bit microcontroller emulator.
 * Emulates the JX-8P Synthesizer / Voice CPU (CPU B, 12.0 MHz XTAL ->
 * 1.0 MHz machine cycles) executing the real 8 KB jx8-21b.rom unmodified:
 *   - Complete 255-opcode MCS-51 instruction set
 *   - 128-byte internal RAM + bit-addressable space (0x20-0x2F) + SFRs
 *   - External program ROM (8 KB) and external XDATA bus (P2-paged MOVX)
 *   - Timer 0 & Timer 1 (Mode 1 16-bit & Mode 2 8-bit auto-reload)
 *   - Full-duplex UART (31,250 bps RX from CPU A SCI, TX to MIDI OUT)
 *   - Ports 1, 2, 3 callbacks for DAC S&H MUX, S&H inhibit, and DCO cal comparator
 */
class Intel8031 {
public:
    static constexpr double kMachineCycleHz = 1000000.0; // 12 MHz XTAL / 12

    using XDataReadFn  = std::function<uint8_t(uint16_t addr)>;
    using XDataWriteFn = std::function<void(uint16_t addr, uint8_t val)>;
    using PortWriteFn  = std::function<void(uint8_t val)>;
    using PortReadFn   = std::function<uint8_t()>;
    using UartTxFn     = std::function<void(uint8_t byte)>;

    Intel8031();

    void loadRom(const uint8_t* data, size_t size);
    void setXDataBus(XDataReadFn r, XDataWriteFn w) { xRead_ = std::move(r); xWrite_ = std::move(w); }
    void setFastXData(uint8_t* ptr, uint16_t base, uint32_t size) noexcept {
        fastXData_ = ptr;
        fastXDataBase_ = base;
        fastXDataSize_ = size;
    }
    void setPort1Write(PortWriteFn w) { p1Write_ = std::move(w); }
    void setPort3Callbacks(PortReadFn r, PortWriteFn w) { p3Read_ = std::move(r); p3Write_ = std::move(w); }
    void setUartTxCallback(UartTxFn fn) { uartTxFn_ = std::move(fn); }

    void reset();
    int  step();

    // Deliver a byte from CPU A's SCI TXD into 8031 RXD
    void queueUartRx(uint8_t byte);
    void setTurboSerial(bool turbo) { turboSerial_ = turbo; }
    size_t pendingRxCount() const { return rxQueue_.size(); }

    // Public state for inspection / debugging / tests
    uint16_t PC = 0;
    uint8_t  SP = 0x07;
    uint8_t  DPL = 0, DPH = 0;
    uint8_t  ACC = 0, B = 0, PSW = 0;
    uint8_t  P0 = 0xFF, P1 = 0xFF, P2 = 0xFF, P3 = 0xFF;
    uint8_t  PCON = 0;
    uint8_t  TCON = 0, TMOD = 0, TL0 = 0, TL1 = 0, TH0 = 0, TH1 = 0;
    uint8_t  SCON = 0, SBUF_rx = 0, SBUF_tx = 0;
    uint8_t  IE = 0, IP = 0;

    uint8_t  iram[128]{};
    uint8_t  rom[8192]{};
    bool     romLoaded = false;

    uint64_t totalCycles = 0;
    uint32_t illegalCount = 0;

    uint16_t getDPTR() const { return uint16_t((uint16_t(DPH) << 8) | DPL); }

private:
    XDataReadFn  xRead_;
    XDataWriteFn xWrite_;
    uint8_t*     fastXData_ = nullptr;
    uint16_t     fastXDataBase_ = 0;
    uint32_t     fastXDataSize_ = 0;
    PortWriteFn  p1Write_;
    PortReadFn   p3Read_;
    PortWriteFn  p3Write_;
    UartTxFn     uartTxFn_;

    int  irqDepth_ = 0;
    int  irqPrioStack_[4]{};
    int  txBusyCycles_ = 0;
    int  rxPacingCycles_ = 0;
    bool turboSerial_ = false;
    FixedByteRing<16384> rxQueue_;

    uint8_t codeByte(uint16_t addr) const { return rom[addr & 0x1FFF]; }
    uint8_t fetch() { return codeByte(PC++); }

    uint8_t regIdx(int r) const { return uint8_t(((PSW & 0x18) | (r & 7))); }
    uint8_t getR(int r) const { return iram[regIdx(r)]; }
    void    setR(int r, uint8_t v) { iram[regIdx(r)] = v; }

    void updateParity();
    bool getCY() const { return (PSW & 0x80) != 0; }
    void setCY(bool c) { PSW = c ? uint8_t(PSW | 0x80u) : uint8_t(PSW & 0x7Fu); }
    bool getAC() const { return (PSW & 0x40) != 0; }
    void setAC(bool c) { PSW = c ? uint8_t(PSW | 0x40u) : uint8_t(PSW & 0xBFu); }
    void setOV(bool c) { PSW = c ? uint8_t(PSW | 0x04u) : uint8_t(PSW & 0xFBu); }

    uint8_t readDirect(uint8_t addr, bool rmw = false);
    void    writeDirect(uint8_t addr, uint8_t val);
    bool    readBit(uint8_t bitAddr, bool rmw = false);
    void    writeBit(uint8_t bitAddr, bool val);

    void push8(uint8_t v) { SP = uint8_t(SP + 1); iram[SP & 0x7F] = v; }
    uint8_t pop8() { uint8_t v = iram[SP & 0x7F]; SP = uint8_t(SP - 1); return v; }

    void opAdd(uint8_t val, bool withCarry);
    void opSubb(uint8_t val);

    void advancePeripherals(int cycles);
    bool checkInterrupts(int& cyclesOut);
};

} // namespace jx8p
