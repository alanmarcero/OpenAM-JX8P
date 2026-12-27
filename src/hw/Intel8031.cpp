/* SPDX-License-Identifier: MPL-2.0 */
#include "hw/Intel8031.h"
#include <cstring>

namespace jx8p {

Intel8031::Intel8031() {
    std::memset(rom, 0xFF, sizeof(rom));
    reset();
}

void Intel8031::loadRom(const uint8_t* data, size_t size) {
    std::memset(rom, 0xFF, sizeof(rom));
    if (data && size > 0) {
        size_t n = size < sizeof(rom) ? size : sizeof(rom);
        std::memcpy(rom, data, n);
        romLoaded = true;
    }
}

void Intel8031::reset() {
    PC = 0;
    SP = 0x07;
    DPL = DPH = 0;
    ACC = B = PSW = 0;
    P0 = P1 = P2 = P3 = 0xFF;
    PCON = 0;
    TCON = TMOD = TL0 = TL1 = TH0 = TH1 = 0;
    SCON = 0;
    SBUF_rx = SBUF_tx = 0;
    IE = IP = 0;
    std::memset(iram, 0, sizeof(iram));

    totalCycles = 0;
    illegalCount = 0;
    irqDepth_ = 0;
    txBusyCycles_ = 0;
    rxPacingCycles_ = 0;
    rxQueue_.clear();
}

void Intel8031::queueUartRx(uint8_t byte) {
    if (rxQueue_.size() < 4096)
        rxQueue_.push_back(byte);
}

void Intel8031::updateParity() {
    uint8_t v = ACC;
    v ^= v >> 4;
    v ^= v >> 2;
    v ^= v >> 1;
    if (v & 1) PSW |= 0x01;
    else       PSW &= 0xFE;
}

uint8_t Intel8031::readDirect(uint8_t addr, bool rmw) {
    if (addr < 0x80) return iram[addr];
    switch (addr) {
        case 0x80: return P0;
        case 0x81: return SP;
        case 0x82: return DPL;
        case 0x83: return DPH;
        case 0x87: return PCON;
        case 0x88: return TCON;
        case 0x89: return TMOD;
        case 0x8A: return TL0;
        case 0x8B: return TL1;
        case 0x8C: return TH0;
        case 0x8D: return TH1;
        case 0x90: return P1;
        case 0x98: return SCON;
        case 0x99: return SBUF_rx;
        case 0xA0: return P2;
        case 0xA8: return IE;
        case 0xB0: {
            if (rmw || !p3Read_) return P3;
            return uint8_t(P3 & p3Read_());
        }
        case 0xB8: return IP;
        case 0xD0: return PSW;
        case 0xE0: return ACC;
        case 0xF0: return B;
        default:   return 0xFF;
    }
}

void Intel8031::writeDirect(uint8_t addr, uint8_t val) {
    if (addr < 0x80) {
        iram[addr] = val;
        return;
    }
    switch (addr) {
        case 0x80: P0 = val; return;
        case 0x81: SP = val; return;
        case 0x82: DPL = val; return;
        case 0x83: DPH = val; return;
        case 0x87: PCON = val; return;
        case 0x88: TCON = val; return;
        case 0x89: TMOD = val; return;
        case 0x8A: TL0 = val; return;
        case 0x8B: TL1 = val; return;
        case 0x8C: TH0 = val; return;
        case 0x8D: TH1 = val; return;
        case 0x90:
            P1 = val;
            if (p1Write_) p1Write_(P1);
            return;
        case 0x98: SCON = val; return;
        case 0x99:
            SBUF_tx = val;
            txBusyCycles_ = turboSerial_ ? 24 : 320;
            if (uartTxFn_) uartTxFn_(val);
            return;
        case 0xA0: P2 = val; return;
        case 0xA8: IE = val; return;
        case 0xB0:
            P3 = val;
            if (p3Write_) p3Write_(P3);
            return;
        case 0xB8: IP = val; return;
        case 0xD0: PSW = val; updateParity(); return;
        case 0xE0: ACC = val; updateParity(); return;
        case 0xF0: B = val; return;
        default:   return;
    }
}

bool Intel8031::readBit(uint8_t bitAddr, bool rmw) {
    if (bitAddr < 0x80) {
        uint8_t byteAddr = uint8_t(0x20 + (bitAddr >> 3));
        return ((iram[byteAddr] >> (bitAddr & 7)) & 1) != 0;
    }
    uint8_t sfr = uint8_t(bitAddr & 0xF8);
    uint8_t v = readDirect(sfr, rmw);
    return ((v >> (bitAddr & 7)) & 1) != 0;
}

void Intel8031::writeBit(uint8_t bitAddr, bool val) {
    uint8_t mask = uint8_t(1u << (bitAddr & 7));
    if (bitAddr < 0x80) {
        uint8_t byteAddr = uint8_t(0x20 + (bitAddr >> 3));
        if (val) iram[byteAddr] |= mask;
        else     iram[byteAddr] &= uint8_t(~mask);
        return;
    }
    uint8_t sfr = uint8_t(bitAddr & 0xF8);
    uint8_t v = readDirect(sfr, true);
    if (val) v |= mask;
    else     v &= uint8_t(~mask);
    writeDirect(sfr, v);
}

void Intel8031::opAdd(uint8_t val, bool withCarry) {
    uint8_t c = (withCarry && getCY()) ? 1 : 0;
    uint16_t res = uint16_t(ACC) + uint16_t(val) + uint16_t(c);
    setAC(((ACC & 0x0F) + (val & 0x0F) + c) > 0x0F);
    setCY(res > 0xFF);
    setOV(((~(ACC ^ val) & (ACC ^ uint8_t(res))) & 0x80) != 0);
    ACC = uint8_t(res);
    updateParity();
}

void Intel8031::opSubb(uint8_t val) {
    uint8_t c = getCY() ? 1 : 0;
    int res = int(ACC) - int(val) - int(c);
    setAC((int(ACC & 0x0F) - int(val & 0x0F) - int(c)) < 0);
    setCY(res < 0);
    setOV((((ACC ^ val) & (ACC ^ uint8_t(res))) & 0x80) != 0);
    ACC = uint8_t(res);
    updateParity();
}

void Intel8031::advancePeripherals(int cycles) {
    // Timer 0 (TR0 = TCON.4)
    if (TCON & 0x10) {
        uint8_t m0 = TMOD & 0x03;
        if (m0 == 1) { // 16-bit timer
            uint32_t t = (uint32_t(TH0) << 8) | TL0;
            t += uint32_t(cycles);
            if (t >= 0x10000u) {
                TCON |= 0x20; // TF0
                t &= 0xFFFFu;
            }
            TH0 = uint8_t(t >> 8);
            TL0 = uint8_t(t & 0xFF);
        } else if (m0 == 2) { // 8-bit auto-reload
            uint32_t t = uint32_t(TL0) + uint32_t(cycles);
            while (t >= 0x100u) {
                TCON |= 0x20;
                t = t - 0x100u + TH0;
            }
            TL0 = uint8_t(t);
        }
    }
    // Timer 1 (TR1 = TCON.6)
    if (TCON & 0x40) {
        uint8_t m1 = (TMOD >> 4) & 0x03;
        if (m1 == 2) {
            uint32_t reload = 256u - uint32_t(TH1);
            if (reload == 0) reload = 256u;
            uint32_t t = uint32_t(TL1) + uint32_t(cycles);
            if (t >= 0x100u) {
                TCON |= 0x80; // TF1
                TL1 = uint8_t(TH1 + ((t - 0x100u) % reload));
            } else {
                TL1 = uint8_t(t);
            }
        } else if (m1 == 1) {
            uint32_t t = (uint32_t(TH1) << 8) | TL1;
            t += uint32_t(cycles);
            if (t >= 0x10000u) {
                TCON |= 0x80;
                t &= 0xFFFFu;
            }
            TH1 = uint8_t(t >> 8);
            TL1 = uint8_t(t & 0xFF);
        }
    }

    // UART TX completion
    if (txBusyCycles_ > 0) {
        txBusyCycles_ -= cycles;
        if (txBusyCycles_ <= 0) {
            txBusyCycles_ = 0;
            SCON |= 0x02; // TI
        }
    }

    // UART RX delivery (from CPU A SCI TXD)
    if (rxPacingCycles_ > 0) {
        rxPacingCycles_ -= cycles;
        if (rxPacingCycles_ < 0) rxPacingCycles_ = 0;
    }
    if ((SCON & 0x10) && !rxQueue_.empty() && rxPacingCycles_ == 0 && !(SCON & 0x01)) {
        SBUF_rx = rxQueue_.front();
        rxQueue_.pop_front();
        SCON |= 0x01; // RI
        rxPacingCycles_ = turboSerial_ ? 16 : 320;
    }
}

bool Intel8031::checkInterrupts(int& cyclesOut) {
    if (!(IE & 0x80)) return false; // EA disabled
    int curPrio = (irqDepth_ > 0) ? irqPrioStack_[irqDepth_ - 1] : -1;

    struct IrqSrc { uint16_t vec; bool pending; int prio; bool clearTf0; bool clearTf1; };
    IrqSrc srcs[5] = {
        { 0x0003, (IE & 0x01) && (TCON & 0x02), (IP & 0x01) ? 1 : 0, false, false },
        { 0x000B, (IE & 0x02) && (TCON & 0x20), (IP & 0x02) ? 1 : 0, true,  false },
        { 0x0013, (IE & 0x04) && (TCON & 0x08), (IP & 0x04) ? 1 : 0, false, false },
        { 0x001B, (IE & 0x08) && (TCON & 0x80), (IP & 0x08) ? 1 : 0, false, true  },
        { 0x0023, (IE & 0x10) && ((SCON & 0x01) || (SCON & 0x02)), (IP & 0x10) ? 1 : 0, false, false }
    };

    int best = -1;
    for (int p = 1; p >= 0 && best < 0; --p) {
        if (p <= curPrio) break;
        for (int i = 0; i < 5; ++i) {
            if (srcs[i].pending && srcs[i].prio == p) { best = i; break; }
        }
    }
    if (best < 0) return false;

    if (srcs[best].clearTf0) TCON &= 0xDF;
    if (srcs[best].clearTf1) TCON &= 0x7F;
    if (irqDepth_ < 4) irqPrioStack_[irqDepth_++] = srcs[best].prio;

    push8(uint8_t(PC & 0xFF));
    push8(uint8_t(PC >> 8));
    PC = srcs[best].vec;
    cyclesOut = 2;
    return true;
}

int Intel8031::step() {
    int irqCyc = 0;
    if (checkInterrupts(irqCyc)) {
        totalCycles += uint64_t(irqCyc);
        advancePeripherals(irqCyc);
        return irqCyc;
    }

    const uint8_t op = fetch();
    int cyc = 1;

    switch (op) {
        case 0x00: break; // NOP

        // AJMP / ACALL (11-bit paged)
        case 0x01: case 0x21: case 0x41: case 0x61:
        case 0x81: case 0xA1: case 0xC1: case 0xE1: {
            uint8_t lo = fetch();
            PC = uint16_t((PC & 0xF800) | ((uint16_t(op & 0xE0)) << 3) | lo);
            cyc = 2; break;
        }
        case 0x11: case 0x31: case 0x51: case 0x71:
        case 0x91: case 0xB1: case 0xD1: case 0xF1: {
            uint8_t lo = fetch();
            push8(uint8_t(PC & 0xFF));
            push8(uint8_t(PC >> 8));
            PC = uint16_t((PC & 0xF800) | ((uint16_t(op & 0xE0)) << 3) | lo);
            cyc = 2; break;
        }

        case 0x02: { uint8_t hi = fetch(), lo = fetch(); PC = uint16_t((hi << 8) | lo); cyc = 2; break; } // LJMP
        case 0x12: { // LCALL
            uint8_t hi = fetch(), lo = fetch();
            push8(uint8_t(PC & 0xFF));
            push8(uint8_t(PC >> 8));
            PC = uint16_t((hi << 8) | lo);
            cyc = 2; break;
        }
        case 0x22: { uint8_t hi = pop8(), lo = pop8(); PC = uint16_t((hi << 8) | lo); cyc = 2; break; } // RET
        case 0x32: { // RETI
            uint8_t hi = pop8(), lo = pop8();
            PC = uint16_t((hi << 8) | lo);
            if (irqDepth_ > 0) --irqDepth_;
            cyc = 2; break;
        }

        // Rotates
        case 0x03: ACC = uint8_t((ACC >> 1) | (ACC << 7)); updateParity(); break; // RR A
        case 0x13: { bool c = (ACC & 1) != 0; ACC = uint8_t((ACC >> 1) | (getCY() ? 0x80 : 0)); setCY(c); updateParity(); break; } // RRC A
        case 0x23: ACC = uint8_t((ACC << 1) | (ACC >> 7)); updateParity(); break; // RL A
        case 0x33: { bool c = (ACC & 0x80) != 0; ACC = uint8_t((ACC << 1) | (getCY() ? 1 : 0)); setCY(c); updateParity(); break; } // RLC A

        // INC
        case 0x04: ACC = uint8_t(ACC + 1); updateParity(); break;
        case 0x05: { uint8_t a = fetch(); writeDirect(a, uint8_t(readDirect(a, true) + 1)); break; }
        case 0x06: case 0x07: { uint8_t a = getR(op & 1) & 0x7F; iram[a] = uint8_t(iram[a] + 1); break; }
        case 0x08: case 0x09: case 0x0A: case 0x0B:
        case 0x0C: case 0x0D: case 0x0E: case 0x0F:
            setR(op & 7, uint8_t(getR(op & 7) + 1)); break;
        case 0xA3: { uint16_t d = uint16_t(getDPTR() + 1); DPH = uint8_t(d >> 8); DPL = uint8_t(d & 0xFF); cyc = 2; break; } // INC DPTR

        // DEC
        case 0x14: ACC = uint8_t(ACC - 1); updateParity(); break;
        case 0x15: { uint8_t a = fetch(); writeDirect(a, uint8_t(readDirect(a, true) - 1)); break; }
        case 0x16: case 0x17: { uint8_t a = getR(op & 1) & 0x7F; iram[a] = uint8_t(iram[a] - 1); break; }
        case 0x18: case 0x19: case 0x1A: case 0x1B:
        case 0x1C: case 0x1D: case 0x1E: case 0x1F:
            setR(op & 7, uint8_t(getR(op & 7) - 1)); break;

        // Bit branches
        case 0x10: { uint8_t b = fetch(); int8_t r = int8_t(fetch()); if (readBit(b, true)) { writeBit(b, false); PC = uint16_t(PC + r); } cyc = 2; break; } // JBC
        case 0x20: { uint8_t b = fetch(); int8_t r = int8_t(fetch()); if (readBit(b)) PC = uint16_t(PC + r); cyc = 2; break; } // JB
        case 0x30: { uint8_t b = fetch(); int8_t r = int8_t(fetch()); if (!readBit(b)) PC = uint16_t(PC + r); cyc = 2; break; } // JNB

        // Conditional jumps
        case 0x40: { int8_t r = int8_t(fetch()); if (getCY()) PC = uint16_t(PC + r); cyc = 2; break; } // JC
        case 0x50: { int8_t r = int8_t(fetch()); if (!getCY()) PC = uint16_t(PC + r); cyc = 2; break; } // JNC
        case 0x60: { int8_t r = int8_t(fetch()); if (ACC == 0) PC = uint16_t(PC + r); cyc = 2; break; } // JZ
        case 0x70: { int8_t r = int8_t(fetch()); if (ACC != 0) PC = uint16_t(PC + r); cyc = 2; break; } // JNZ
        case 0x80: { int8_t r = int8_t(fetch()); PC = uint16_t(PC + r); cyc = 2; break; } // SJMP
        case 0x73: PC = uint16_t(getDPTR() + ACC); cyc = 2; break; // JMP @A+DPTR

        // ADD
        case 0x24: opAdd(fetch(), false); break;
        case 0x25: opAdd(readDirect(fetch()), false); break;
        case 0x26: case 0x27: opAdd(iram[getR(op & 1) & 0x7F], false); break;
        case 0x28: case 0x29: case 0x2A: case 0x2B:
        case 0x2C: case 0x2D: case 0x2E: case 0x2F: opAdd(getR(op & 7), false); break;

        // ADDC
        case 0x34: opAdd(fetch(), true); break;
        case 0x35: opAdd(readDirect(fetch()), true); break;
        case 0x36: case 0x37: opAdd(iram[getR(op & 1) & 0x7F], true); break;
        case 0x38: case 0x39: case 0x3A: case 0x3B:
        case 0x3C: case 0x3D: case 0x3E: case 0x3F: opAdd(getR(op & 7), true); break;

        // ORL
        case 0x42: { uint8_t a = fetch(); writeDirect(a, readDirect(a, true) | ACC); break; }
        case 0x43: { uint8_t a = fetch(), imm = fetch(); writeDirect(a, readDirect(a, true) | imm); cyc = 2; break; }
        case 0x44: ACC |= fetch(); updateParity(); break;
        case 0x45: ACC |= readDirect(fetch()); updateParity(); break;
        case 0x46: case 0x47: ACC |= iram[getR(op & 1) & 0x7F]; updateParity(); break;
        case 0x48: case 0x49: case 0x4A: case 0x4B:
        case 0x4C: case 0x4D: case 0x4E: case 0x4F: ACC |= getR(op & 7); updateParity(); break;
        case 0x72: { bool b = readBit(fetch()); setCY(getCY() || b); cyc = 2; break; } // ORL C, bit
        case 0xA0: { bool b = readBit(fetch()); setCY(getCY() || !b); cyc = 2; break; } // ORL C, /bit

        // ANL
        case 0x52: { uint8_t a = fetch(); writeDirect(a, readDirect(a, true) & ACC); break; }
        case 0x53: { uint8_t a = fetch(), imm = fetch(); writeDirect(a, readDirect(a, true) & imm); cyc = 2; break; }
        case 0x54: ACC &= fetch(); updateParity(); break;
        case 0x55: ACC &= readDirect(fetch()); updateParity(); break;
        case 0x56: case 0x57: ACC &= iram[getR(op & 1) & 0x7F]; updateParity(); break;
        case 0x58: case 0x59: case 0x5A: case 0x5B:
        case 0x5C: case 0x5D: case 0x5E: case 0x5F: ACC &= getR(op & 7); updateParity(); break;
        case 0x82: { bool b = readBit(fetch()); setCY(getCY() && b); cyc = 2; break; } // ANL C, bit
        case 0xB0: { bool b = readBit(fetch()); setCY(getCY() && !b); cyc = 2; break; } // ANL C, /bit

        // XRL
        case 0x62: { uint8_t a = fetch(); writeDirect(a, readDirect(a, true) ^ ACC); break; }
        case 0x63: { uint8_t a = fetch(), imm = fetch(); writeDirect(a, readDirect(a, true) ^ imm); cyc = 2; break; }
        case 0x64: ACC ^= fetch(); updateParity(); break;
        case 0x65: ACC ^= readDirect(fetch()); updateParity(); break;
        case 0x66: case 0x67: ACC ^= iram[getR(op & 1) & 0x7F]; updateParity(); break;
        case 0x68: case 0x69: case 0x6A: case 0x6B:
        case 0x6C: case 0x6D: case 0x6E: case 0x6F: ACC ^= getR(op & 7); updateParity(); break;

        // SUBB
        case 0x94: opSubb(fetch()); break;
        case 0x95: opSubb(readDirect(fetch())); break;
        case 0x96: case 0x97: opSubb(iram[getR(op & 1) & 0x7F]); break;
        case 0x98: case 0x99: case 0x9A: case 0x9B:
        case 0x9C: case 0x9D: case 0x9E: case 0x9F: opSubb(getR(op & 7)); break;

        // MOV immediate
        case 0x74: ACC = fetch(); updateParity(); break;
        case 0x75: { uint8_t a = fetch(), v = fetch(); writeDirect(a, v); cyc = 2; break; }
        case 0x76: case 0x77: iram[getR(op & 1) & 0x7F] = fetch(); break;
        case 0x78: case 0x79: case 0x7A: case 0x7B:
        case 0x7C: case 0x7D: case 0x7E: case 0x7F: setR(op & 7, fetch()); break;
        case 0x90: DPH = fetch(); DPL = fetch(); cyc = 2; break; // MOV DPTR, #imm16

        // MOV direct / indirect / reg
        case 0x85: { uint8_t src = fetch(), dst = fetch(); writeDirect(dst, readDirect(src)); cyc = 2; break; } // MOV dst, src!
        case 0x86: case 0x87: writeDirect(fetch(), iram[getR(op & 1) & 0x7F]); cyc = 2; break;
        case 0x88: case 0x89: case 0x8A: case 0x8B:
        case 0x8C: case 0x8D: case 0x8E: case 0x8F: writeDirect(fetch(), getR(op & 7)); cyc = 2; break;
        case 0xA6: case 0xA7: iram[getR(op & 1) & 0x7F] = readDirect(fetch()); cyc = 2; break;
        case 0xA8: case 0xA9: case 0xAA: case 0xAB:
        case 0xAC: case 0xAD: case 0xAE: case 0xAF: setR(op & 7, readDirect(fetch())); cyc = 2; break;
        case 0xE5: ACC = readDirect(fetch()); updateParity(); break;
        case 0xE6: case 0xE7: ACC = iram[getR(op & 1) & 0x7F]; updateParity(); break;
        case 0xE8: case 0xE9: case 0xEA: case 0xEB:
        case 0xEC: case 0xED: case 0xEE: case 0xEF: ACC = getR(op & 7); updateParity(); break;
        case 0xF5: writeDirect(fetch(), ACC); break;
        case 0xF6: case 0xF7: iram[getR(op & 1) & 0x7F] = ACC; break;
        case 0xF8: case 0xF9: case 0xFA: case 0xFB:
        case 0xFC: case 0xFD: case 0xFE: case 0xFF: setR(op & 7, ACC); break;

        // MOVC / MOVX
        case 0x83: ACC = codeByte(uint16_t(PC + ACC)); updateParity(); cyc = 2; break; // MOVC A, @A+PC
        case 0x93: ACC = codeByte(uint16_t(getDPTR() + ACC)); updateParity(); cyc = 2; break; // MOVC A, @A+DPTR
        case 0xE0: case 0xE2: case 0xE3: {
            const uint16_t dp = getDPTR();
            const uint16_t rp = uint16_t((uint16_t(P2) << 8) | getR(op & 1));
            const uint16_t ea = (op == 0xE0) ? dp : rp;
            uint8_t val = 0xFF;
            const bool isFast = (fastXData_ != nullptr && ea >= fastXDataBase_ && uint32_t(ea - fastXDataBase_) < fastXDataSize_);
            if (isFast)
                val = fastXData_[ea - fastXDataBase_];
            if (!isFast && xRead_)
                val = xRead_(ea);
            ACC = val;
            updateParity();
            cyc = 2;
            break;
        }
        case 0xF0: case 0xF2: case 0xF3: {
            const uint16_t dp = getDPTR();
            const uint16_t rp = uint16_t((uint16_t(P2) << 8) | getR(op & 1));
            const uint16_t ea = (op == 0xF0) ? dp : rp;
            const bool isFast = (fastXData_ != nullptr && ea >= fastXDataBase_ && uint32_t(ea - fastXDataBase_) < fastXDataSize_);
            if (isFast)
                fastXData_[ea - fastXDataBase_] = ACC;
            if (!isFast && xWrite_)
                xWrite_(ea, ACC);
            cyc = 2;
            break;
        }

        // MUL / DIV / DA / SWAP / CLR A / CPL A
        case 0xA4: { uint16_t p = uint16_t(ACC) * uint16_t(B); ACC = uint8_t(p & 0xFF); B = uint8_t(p >> 8); setCY(false); setOV(B != 0); updateParity(); cyc = 4; break; }
        case 0x84: {
            setCY(false);
            if (B == 0) { setOV(true); }
            else { uint8_t q = ACC / B, r = ACC % B; ACC = q; B = r; setOV(false); updateParity(); }
            cyc = 4; break;
        }
        case 0xC4: ACC = uint8_t((ACC << 4) | (ACC >> 4)); updateParity(); break; // SWAP A
        case 0xD4: { // DA A
            uint16_t a = ACC;
            if ((a & 0x0F) > 9 || getAC()) a += 6;
            if (a > 0xFF) setCY(true);
            if (((a >> 4) & 0x0F) > 9 || getCY()) { a += 0x60; setCY(true); }
            ACC = uint8_t(a);
            updateParity();
            break;
        }
        case 0xE4: ACC = 0; updateParity(); break; // CLR A
        case 0xF4: ACC = uint8_t(~ACC); updateParity(); break; // CPL A

        // Bit ops
        case 0x92: writeBit(fetch(), getCY()); cyc = 2; break; // MOV bit, C
        case 0xA2: setCY(readBit(fetch())); break; // MOV C, bit
        case 0xB2: { uint8_t b = fetch(); writeBit(b, !readBit(b, true)); break; } // CPL bit
        case 0xB3: setCY(!getCY()); break; // CPL C
        case 0xC2: writeBit(fetch(), false); break; // CLR bit
        case 0xC3: setCY(false); break; // CLR C
        case 0xD2: writeBit(fetch(), true); break; // SETB bit
        case 0xD3: setCY(true); break; // SETB C

        // PUSH / POP
        case 0xC0: push8(readDirect(fetch())); cyc = 2; break;
        case 0xD0: writeDirect(fetch(), pop8()); cyc = 2; break;

        // XCH / XCHD
        case 0xC5: { uint8_t a = fetch(); uint8_t t = readDirect(a); writeDirect(a, ACC); ACC = t; updateParity(); break; }
        case 0xC6: case 0xC7: { uint8_t a = getR(op & 1) & 0x7F; uint8_t t = iram[a]; iram[a] = ACC; ACC = t; updateParity(); break; }
        case 0xC8: case 0xC9: case 0xCA: case 0xCB:
        case 0xCC: case 0xCD: case 0xCE: case 0xCF: { uint8_t t = getR(op & 7); setR(op & 7, ACC); ACC = t; updateParity(); break; }
        case 0xD6: case 0xD7: {
            uint8_t a = getR(op & 1) & 0x7F;
            uint8_t t = iram[a];
            iram[a] = uint8_t((t & 0xF0) | (ACC & 0x0F));
            ACC     = uint8_t((ACC & 0xF0) | (t & 0x0F));
            updateParity(); break;
        }

        // CJNE
        case 0xB4: { uint8_t imm = fetch(); int8_t r = int8_t(fetch()); setCY(ACC < imm); if (ACC != imm) PC = uint16_t(PC + r); cyc = 2; break; }
        case 0xB5: { uint8_t v = readDirect(fetch()); int8_t r = int8_t(fetch()); setCY(ACC < v); if (ACC != v) PC = uint16_t(PC + r); cyc = 2; break; }
        case 0xB6: case 0xB7: { uint8_t v = iram[getR(op & 1) & 0x7F], imm = fetch(); int8_t r = int8_t(fetch()); setCY(v < imm); if (v != imm) PC = uint16_t(PC + r); cyc = 2; break; }
        case 0xB8: case 0xB9: case 0xBA: case 0xBB:
        case 0xBC: case 0xBD: case 0xBE: case 0xBF: { uint8_t v = getR(op & 7), imm = fetch(); int8_t r = int8_t(fetch()); setCY(v < imm); if (v != imm) PC = uint16_t(PC + r); cyc = 2; break; }

        // DJNZ
        case 0xD5: {
            uint8_t a = fetch(); int8_t r = int8_t(fetch());
            uint8_t v = uint8_t(readDirect(a, true) - 1);
            writeDirect(a, v);
            if (v != 0) PC = uint16_t(PC + r);
            cyc = 2; break;
        }
        case 0xD8: case 0xD9: case 0xDA: case 0xDB:
        case 0xDC: case 0xDD: case 0xDE: case 0xDF: {
            int8_t r = int8_t(fetch());
            uint8_t v = uint8_t(getR(op & 7) - 1);
            setR(op & 7, v);
            if (v != 0) PC = uint16_t(PC + r);
            cyc = 2; break;
        }

        default: // 0xA5 (only unimplemented opcode in MCS-51)
            ++illegalCount;
            break;
    }

    totalCycles += uint64_t(cyc);
    advancePeripherals(cyc);
    return cyc;
}

} // namespace jx8p
