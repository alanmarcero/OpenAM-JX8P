/* SPDX-License-Identifier: MPL-2.0 */
#include "hw/HD6303R.h"
#include <cstring>

namespace jx8p {

HD6303R::HD6303R() {
    reset();
}

void HD6303R::reset() {
    A = 0; B = 0; X = 0; SP = 0x00FF;
    CCR = kFlagFixed | kFlagI;
    totalCycles = 0;
    trapCount = 0;
    lastTrapPC = 0;
    lastTrapOp = 0;
    sleeping = false;

    std::memset(internalRam, 0, sizeof(internalRam));

    p1ddr_ = 0; p2ddr_ = 0;
    p1out_ = 0xFF; p2out_ = 0xFF;

    tcsr_ = 0;
    frc_ = 0;
    ocr_ = 0xFFFF;
    icr_ = 0;
    tcsrReadOcf_ = tcsrReadTof_ = tcsrReadIcf_ = false;
    frcHighLatch_ = ocrHighLatch_ = 0;
    ocrInhibit_ = false;

    rmcr_ = 0;
    trcsr_ = 0x20; // TDRE=1
    rdr_ = 0;
    trcsrReadRdrf_ = trcsrReadTdre_ = false;
    txBusyCycles_ = 0;
    rxPacingCycles_ = 0;
    rxQueue_.clear();

    ramcr_ = 0xC0;
    irq1Pending_ = false;

    PC = 0xC000;
    if (extRead_ || fastRom_ != nullptr)
        PC = readWord(0xFFFE);
}

void HD6303R::queueSciRx(uint8_t byte) {
    if (rxQueue_.size() < 4096)
        rxQueue_.push_back(byte);
}

uint8_t HD6303R::readByte(uint16_t addr) {
    if (addr < 0x0020) {
        switch (addr) {
            case 0x00: return p1ddr_;
            case 0x01: return p2ddr_;
            case 0x02: {
                uint8_t ext = p1Read_ ? p1Read_() : 0xFF;
                return uint8_t((p1out_ & p1ddr_) | (ext & ~p1ddr_));
            }
            case 0x03: {
                uint8_t ext = p2Read_ ? p2Read_() : 0xFF;
                // HD6303 Port 2 is 5 bits (bits 4..0); upper bits read 1
                uint8_t v = uint8_t((p2out_ & p2ddr_) | (ext & ~p2ddr_));
                return uint8_t(v | 0xE0);
            }
            case 0x08: {
                if (tcsr_ & 0x40) tcsrReadOcf_ = true;
                if (tcsr_ & 0x20) tcsrReadTof_ = true;
                if (tcsr_ & 0x80) tcsrReadIcf_ = true;
                return tcsr_;
            }
            case 0x09: {
                if (tcsrReadTof_) { tcsr_ &= uint8_t(~0x20); tcsrReadTof_ = false; }
                frcHighLatch_ = uint8_t(frc_ & 0xFF);
                return uint8_t(frc_ >> 8);
            }
            case 0x0A: return frcHighLatch_;
            case 0x0B: return uint8_t(ocr_ >> 8);
            case 0x0C: return uint8_t(ocr_ & 0xFF);
            case 0x0D: {
                if (tcsrReadIcf_) { tcsr_ &= uint8_t(~0x80); tcsrReadIcf_ = false; }
                return uint8_t(icr_ >> 8);
            }
            case 0x0E: return uint8_t(icr_ & 0xFF);
            case 0x10: return rmcr_;
            case 0x11: {
                if (trcsr_ & 0x80) trcsrReadRdrf_ = true;
                if (trcsr_ & 0x20) trcsrReadTdre_ = true;
                return trcsr_;
            }
            case 0x12: {
                if (trcsrReadRdrf_) {
                    trcsr_ &= uint8_t(~0xC0); // clear RDRF & ORFE
                    trcsrReadRdrf_ = false;
                }
                return rdr_;
            }
            case 0x13: return 0xFF;
            case 0x14: return ramcr_;
            default:   return 0xFF;
        }
    }
    if (addr >= 0x0080 && addr <= 0x00FF) {
        return internalRam[addr - 0x0080];
    }
    if (fastRom_ != nullptr && addr >= fastRomBase_ && uint32_t(addr - fastRomBase_) < fastRomSize_)
        return fastRom_[addr - fastRomBase_];
    if (fastRam_ != nullptr && addr >= fastRamBase_ && uint32_t(addr - fastRamBase_) < fastRamSize_)
        return fastRam_[addr - fastRamBase_];
    if (!extRead_)
        return 0xFF;
    return extRead_(addr);
}

void HD6303R::writeByte(uint16_t addr, uint8_t val) {
    if (addr < 0x0020) {
        switch (addr) {
            case 0x00:
                p1ddr_ = val;
                if (p1Write_) p1Write_(p1out_, p1ddr_);
                return;
            case 0x01:
                p2ddr_ = uint8_t(val & 0x1F);
                if (p2Write_) p2Write_(p2out_, p2ddr_);
                return;
            case 0x02:
                p1out_ = val;
                if (p1Write_) p1Write_(p1out_, p1ddr_);
                return;
            case 0x03:
                p2out_ = uint8_t(val & 0x1F);
                if (p2Write_) p2Write_(p2out_, p2ddr_);
                return;
            case 0x08:
                // Only bits 4..0 writable (EICI, EOCI, ETOI, IEDG, OLVL)
                tcsr_ = uint8_t((tcsr_ & 0xE0) | (val & 0x1F));
                return;
            case 0x09:
                frc_ = 0xFFF8;
                return;
            case 0x0A:
                return;
            case 0x0B:
                ocrHighLatch_ = val;
                ocrInhibit_ = true;
                if (tcsrReadOcf_) { tcsr_ &= uint8_t(~0x40); tcsrReadOcf_ = false; }
                return;
            case 0x0C:
                ocr_ = uint16_t((uint16_t(ocrHighLatch_) << 8) | val);
                ocrInhibit_ = false;
                if (tcsrReadOcf_) { tcsr_ &= uint8_t(~0x40); tcsrReadOcf_ = false; }
                return;
            case 0x10:
                rmcr_ = val;
                return;
            case 0x11:
                // Bits 4..0 writable (RIE, RE, TIE, TE, WU)
                trcsr_ = uint8_t((trcsr_ & 0xE0) | (val & 0x1F));
                return;
            case 0x13:
                if (trcsrReadTdre_) {
                    trcsr_ &= uint8_t(~0x20); // clear TDRE while shifting out
                    trcsrReadTdre_ = false;
                }
                if (trcsr_ & 0x02) { // TE enabled
                    // 31,250 bps = 320 us = 320 E-cycles @ 1 MHz (or 24 cycles in turbo)
                    txBusyCycles_ = turboSerial_ ? 24 : 320;
                    if (sciTxFn_) sciTxFn_(val);
                } else {
                    trcsr_ |= 0x20;
                }
                return;
            case 0x14:
                ramcr_ = uint8_t((val & 0x40) | 0x80);
                return;
            default:
                return;
        }
    }
    if (addr >= 0x0080 && addr <= 0x00FF) {
        internalRam[addr - 0x0080] = val;
        return;
    }
    if (fastRam_ != nullptr && addr >= fastRamBase_ && uint32_t(addr - fastRamBase_) < fastRamSize_) {
        fastRam_[addr - fastRamBase_] = val;
        return;
    }
    if (fastRom_ != nullptr && addr >= fastRomBase_ && uint32_t(addr - fastRomBase_) < fastRomSize_)
        return;
    if (extWrite_) extWrite_(addr, val);
}

uint16_t HD6303R::readWord(uint16_t addr) {
    uint8_t hi = readByte(addr);
    uint8_t lo = readByte(uint16_t(addr + 1));
    return uint16_t((uint16_t(hi) << 8) | lo);
}

void HD6303R::writeWord(uint16_t addr, uint16_t val) {
    writeByte(addr, uint8_t(val >> 8));
    writeByte(uint16_t(addr + 1), uint8_t(val & 0xFF));
}

uint8_t HD6303R::opAdd8(uint8_t a, uint8_t b, uint8_t c) {
    uint16_t sum = uint16_t(a) + uint16_t(b) + uint16_t(c);
    uint8_t res = uint8_t(sum & 0xFF);
    setFlag(kFlagH, (((a & 0x0F) + (b & 0x0F) + c) & 0x10) != 0);
    setFlag(kFlagN, (res & 0x80) != 0);
    setFlag(kFlagZ, res == 0);
    setFlag(kFlagV, ((~(a ^ b) & (a ^ res)) & 0x80) != 0);
    setFlag(kFlagC, (sum & 0x100) != 0);
    return res;
}

uint8_t HD6303R::opSub8(uint8_t a, uint8_t b, uint8_t c) {
    uint16_t diff = uint16_t(a) - uint16_t(b) - uint16_t(c);
    uint8_t res = uint8_t(diff & 0xFF);
    setFlag(kFlagN, (res & 0x80) != 0);
    setFlag(kFlagZ, res == 0);
    setFlag(kFlagV, (((a ^ b) & (a ^ res)) & 0x80) != 0);
    setFlag(kFlagC, (diff & 0x100) != 0);
    return res;
}

uint16_t HD6303R::opAdd16(uint16_t a, uint16_t b) {
    uint32_t sum = uint32_t(a) + uint32_t(b);
    uint16_t res = uint16_t(sum & 0xFFFF);
    updateNZ16(res);
    setFlag(kFlagV, ((~(a ^ b) & (a ^ res)) & 0x8000) != 0);
    setFlag(kFlagC, (sum & 0x10000) != 0);
    return res;
}

uint16_t HD6303R::opSub16(uint16_t a, uint16_t b) {
    uint32_t diff = uint32_t(a) - uint32_t(b);
    uint16_t res = uint16_t(diff & 0xFFFF);
    updateNZ16(res);
    setFlag(kFlagV, (((a ^ b) & (a ^ res)) & 0x8000) != 0);
    setFlag(kFlagC, (diff & 0x10000) != 0);
    return res;
}

uint8_t HD6303R::opNeg8(uint8_t v) {
    uint8_t res = uint8_t(0u - v);
    updateNZ8(res);
    setFlag(kFlagV, res == 0x80);
    setFlag(kFlagC, res != 0);
    return res;
}

uint8_t HD6303R::opInc8(uint8_t v) {
    uint8_t res = uint8_t(v + 1u);
    updateNZ8(res);
    setFlag(kFlagV, res == 0x80);
    return res;
}

uint8_t HD6303R::opDec8(uint8_t v) {
    uint8_t res = uint8_t(v - 1u);
    updateNZ8(res);
    setFlag(kFlagV, v == 0x80);
    return res;
}

uint8_t HD6303R::opCom8(uint8_t v) {
    uint8_t res = uint8_t(~v);
    updateNZ8(res);
    setFlag(kFlagV, false);
    setFlag(kFlagC, true);
    return res;
}

uint8_t HD6303R::opLsr8(uint8_t v) {
    bool c = (v & 0x01) != 0;
    uint8_t res = uint8_t(v >> 1);
    setFlag(kFlagN, false);
    setFlag(kFlagZ, res == 0);
    setFlag(kFlagC, c);
    setFlag(kFlagV, c); // N^C = 0^C
    return res;
}

uint8_t HD6303R::opAsr8(uint8_t v) {
    bool c = (v & 0x01) != 0;
    uint8_t res = uint8_t((v >> 1) | (v & 0x80));
    bool n = (res & 0x80) != 0;
    setFlag(kFlagN, n);
    setFlag(kFlagZ, res == 0);
    setFlag(kFlagC, c);
    setFlag(kFlagV, n != c);
    return res;
}

uint8_t HD6303R::opAsl8(uint8_t v) {
    bool c = (v & 0x80) != 0;
    uint8_t res = uint8_t(v << 1);
    bool n = (res & 0x80) != 0;
    setFlag(kFlagN, n);
    setFlag(kFlagZ, res == 0);
    setFlag(kFlagC, c);
    setFlag(kFlagV, n != c);
    return res;
}

uint8_t HD6303R::opRol8(uint8_t v) {
    bool oldC = flag(kFlagC);
    bool newC = (v & 0x80) != 0;
    uint8_t res = uint8_t((v << 1) | (oldC ? 1 : 0));
    bool n = (res & 0x80) != 0;
    setFlag(kFlagN, n);
    setFlag(kFlagZ, res == 0);
    setFlag(kFlagC, newC);
    setFlag(kFlagV, n != newC);
    return res;
}

uint8_t HD6303R::opRor8(uint8_t v) {
    bool oldC = flag(kFlagC);
    bool newC = (v & 0x01) != 0;
    uint8_t res = uint8_t((v >> 1) | (oldC ? 0x80 : 0));
    bool n = (res & 0x80) != 0;
    setFlag(kFlagN, n);
    setFlag(kFlagZ, res == 0);
    setFlag(kFlagC, newC);
    setFlag(kFlagV, n != newC);
    return res;
}

void HD6303R::opDaa() {
    uint8_t corr = 0;
    uint8_t lo = A & 0x0F;
    uint8_t hi = (A >> 4) & 0x0F;
    bool c = flag(kFlagC);
    if (flag(kFlagH) || lo > 9) corr |= 0x06;
    if (c || hi > 9 || (hi >= 9 && lo > 9)) {
        corr |= 0x60;
        c = true;
    }
    uint16_t sum = uint16_t(A) + corr;
    A = uint8_t(sum & 0xFF);
    updateNZ8(A);
    setFlag(kFlagC, c || (sum & 0x100) != 0);
}

void HD6303R::advancePeripherals(int cycles) {
    // Free-Running Counter ($09-$0A) & Output Compare ($0B-$0C)
    uint32_t oldFrc = frc_;
    uint32_t newFrc = oldFrc + uint32_t(cycles);

    if (!ocrInhibit_) {
        // Check if FRC crossed OCR in (oldFrc, newFrc]
        uint32_t dist = (uint32_t(ocr_) - oldFrc) & 0xFFFFu;
        if (dist > 0 && dist <= uint32_t(cycles)) {
            tcsr_ |= 0x40; // OCF
        }
    }
    if (newFrc >= 0x10000u) {
        tcsr_ |= 0x20; // TOF
    }
    frc_ = uint16_t(newFrc & 0xFFFFu);

    // SCI TX timing
    if (txBusyCycles_ > 0) {
        txBusyCycles_ -= cycles;
        if (txBusyCycles_ <= 0) {
            txBusyCycles_ = 0;
            trcsr_ |= 0x20; // TDRE ready
        }
    }

    // SCI RX pacing (MIDI IN -> $12)
    if (rxPacingCycles_ > 0) {
        rxPacingCycles_ -= cycles;
        if (rxPacingCycles_ < 0) rxPacingCycles_ = 0;
    }
    if ((trcsr_ & 0x08) && !rxQueue_.empty() && rxPacingCycles_ == 0 && !(trcsr_ & 0x80)) {
        rdr_ = rxQueue_.front();
        rxQueue_.pop_front();
        trcsr_ |= 0x80; // RDRF
        rxPacingCycles_ = turboSerial_ ? 24 : 320;
    }
}

void HD6303R::takeInterrupt(uint16_t vectorAddr) {
    sleeping = false;
    push16(PC);
    push16(X);
    push8(A);
    push8(B);
    push8(CCR);
    CCR |= kFlagI;
    PC = readWord(vectorAddr);
}

bool HD6303R::checkInterrupts(int& cyclesOut) {
    if (flag(kFlagI)) return false;

    // Priority order on HD6303: IRQ1 -> ICF -> OCF -> TOF -> SCI
    if (irq1Pending_) {
        irq1Pending_ = false;
        takeInterrupt(0xFFF8);
        cyclesOut = 12;
        return true;
    }
    if ((tcsr_ & 0x80) && (tcsr_ & 0x10)) {
        takeInterrupt(0xFFF6);
        cyclesOut = 12;
        return true;
    }
    if ((tcsr_ & 0x40) && (tcsr_ & 0x08)) {
        takeInterrupt(0xFFF4);
        cyclesOut = 12;
        return true;
    }
    if ((tcsr_ & 0x20) && (tcsr_ & 0x04)) {
        takeInterrupt(0xFFF2);
        cyclesOut = 12;
        return true;
    }
    bool sciRxIrq = ((trcsr_ & 0x80) || (trcsr_ & 0x40)) && (trcsr_ & 0x10);
    bool sciTxIrq = (trcsr_ & 0x20) && (trcsr_ & 0x04);
    if (sciRxIrq || sciTxIrq) {
        takeInterrupt(0xFFF0);
        cyclesOut = 12;
        return true;
    }
    return false;
}

int HD6303R::step() {
    int irqCycles = 0;
    if (checkInterrupts(irqCycles)) {
        totalCycles += uint64_t(irqCycles);
        advancePeripherals(irqCycles);
        return irqCycles;
    }
    if (sleeping) {
        totalCycles += 4;
        advancePeripherals(4);
        return 4;
    }

    const uint16_t opPC = PC;
    const uint8_t  op   = readByte(PC++);
    int cyc = 2;

    auto fetch8  = [&]() -> uint8_t  { return readByte(PC++); };
    auto fetch16 = [&]() -> uint16_t { uint8_t hi = readByte(PC++); uint8_t lo = readByte(PC++); return uint16_t((hi << 8) | lo); };
    auto eaDir   = [&]() -> uint16_t { return uint16_t(fetch8()); };
    auto eaIdx   = [&]() -> uint16_t { return uint16_t(X + fetch8()); };
    auto eaExt   = [&]() -> uint16_t { return fetch16(); };
    auto doBranch = [&](bool cond) {
        int8_t off = int8_t(fetch8());
        if (cond) PC = uint16_t(PC + off);
        cyc = 3;
    };

    switch (op) {
        case 0x01: cyc = 1; break; // NOP
        case 0x04: { // LSRD
            uint16_t d = getD();
            bool c = (d & 1) != 0;
            d >>= 1;
            setD(d);
            setFlag(kFlagN, false);
            setFlag(kFlagZ, d == 0);
            setFlag(kFlagC, c);
            setFlag(kFlagV, c);
            cyc = 1; break;
        }
        case 0x05: { // ASLD
            uint16_t d = getD();
            bool c = (d & 0x8000) != 0;
            d <<= 1;
            setD(d);
            bool n = (d & 0x8000) != 0;
            setFlag(kFlagN, n);
            setFlag(kFlagZ, d == 0);
            setFlag(kFlagC, c);
            setFlag(kFlagV, n != c);
            cyc = 1; break;
        }
        case 0x06: CCR = uint8_t(A | kFlagFixed); cyc = 1; break; // TAP
        case 0x07: A = uint8_t(CCR | kFlagFixed); cyc = 1; break; // TPA
        case 0x08: X = uint16_t(X + 1); setFlag(kFlagZ, X == 0); cyc = 1; break; // INX
        case 0x09: X = uint16_t(X - 1); setFlag(kFlagZ, X == 0); cyc = 1; break; // DEX
        case 0x0A: setFlag(kFlagV, false); cyc = 1; break; // CLV
        case 0x0B: setFlag(kFlagV, true);  cyc = 1; break; // SEV
        case 0x0C: setFlag(kFlagC, false); cyc = 1; break; // CLC
        case 0x0D: setFlag(kFlagC, true);  cyc = 1; break; // SEC
        case 0x0E: setFlag(kFlagI, false); cyc = 1; break; // CLI
        case 0x0F: setFlag(kFlagI, true);  cyc = 1; break; // SEI
        case 0x10: A = opSub8(A, B, 0); cyc = 1; break; // SBA
        case 0x11: (void)opSub8(A, B, 0); cyc = 1; break; // CBA
        case 0x16: B = A; updateNZ8(B); setFlag(kFlagV, false); cyc = 1; break; // TAB
        case 0x17: A = B; updateNZ8(A); setFlag(kFlagV, false); cyc = 1; break; // TBA
        case 0x18: { uint16_t d = getD(); setD(X); X = d; cyc = 2; break; } // XGDX
        case 0x19: opDaa(); cyc = 2; break; // DAA
        case 0x1A: sleeping = true; cyc = 4; break; // SLP
        case 0x1B: A = opAdd8(A, B, 0); cyc = 1; break; // ABA

        // Branches
        case 0x20: doBranch(true); break; // BRA
        case 0x21: doBranch(false); break; // BRN
        case 0x22: doBranch(!flag(kFlagC) && !flag(kFlagZ)); break; // BHI
        case 0x23: doBranch(flag(kFlagC) || flag(kFlagZ)); break; // BLS
        case 0x24: doBranch(!flag(kFlagC)); break; // BCC
        case 0x25: doBranch(flag(kFlagC)); break; // BCS
        case 0x26: doBranch(!flag(kFlagZ)); break; // BNE
        case 0x27: doBranch(flag(kFlagZ)); break; // BEQ
        case 0x28: doBranch(!flag(kFlagV)); break; // BVC
        case 0x29: doBranch(flag(kFlagV)); break; // BVS
        case 0x2A: doBranch(!flag(kFlagN)); break; // BPL
        case 0x2B: doBranch(flag(kFlagN)); break; // BMI
        case 0x2C: doBranch(flag(kFlagN) == flag(kFlagV)); break; // BGE
        case 0x2D: doBranch(flag(kFlagN) != flag(kFlagV)); break; // BLT
        case 0x2E: doBranch(!flag(kFlagZ) && (flag(kFlagN) == flag(kFlagV))); break; // BGT
        case 0x2F: doBranch(flag(kFlagZ) || (flag(kFlagN) != flag(kFlagV))); break; // BLE

        // Stack & Control
        case 0x30: X = uint16_t(SP + 1); cyc = 1; break; // TSX
        case 0x31: SP = uint16_t(SP + 1); cyc = 1; break; // INS
        case 0x32: A = pop8(); cyc = 3; break; // PULA
        case 0x33: B = pop8(); cyc = 3; break; // PULB
        case 0x34: SP = uint16_t(SP - 1); cyc = 1; break; // DES
        case 0x35: SP = uint16_t(X - 1); cyc = 1; break; // TXS
        case 0x36: push8(A); cyc = 4; break; // PSHA
        case 0x37: push8(B); cyc = 4; break; // PSHB
        case 0x38: X = pop16(); cyc = 4; break; // PULX
        case 0x39: PC = pop16(); cyc = 5; break; // RTS
        case 0x3A: X = uint16_t(X + B); cyc = 1; break; // ABX
        case 0x3B: { // RTI
            CCR = uint8_t(pop8() | kFlagFixed);
            B = pop8();
            A = pop8();
            X = pop16();
            PC = pop16();
            cyc = 10; break;
        }
        case 0x3C: push16(X); cyc = 5; break; // PSHX
        case 0x3D: { // MUL
            uint16_t prod = uint16_t(A) * uint16_t(B);
            setD(prod);
            setFlag(kFlagC, (B & 0x80) != 0);
            cyc = 7; break;
        }
        case 0x3E: sleeping = true; cyc = 9; break; // WAI
        case 0x3F: takeInterrupt(0xFFFA); cyc = 12; break; // SWI

        // Accumulator A unary
        case 0x40: A = opNeg8(A); cyc = 1; break;
        case 0x43: A = opCom8(A); cyc = 1; break;
        case 0x44: A = opLsr8(A); cyc = 1; break;
        case 0x46: A = opRor8(A); cyc = 1; break;
        case 0x47: A = opAsr8(A); cyc = 1; break;
        case 0x48: A = opAsl8(A); cyc = 1; break;
        case 0x49: A = opRol8(A); cyc = 1; break;
        case 0x4A: A = opDec8(A); cyc = 1; break;
        case 0x4C: A = opInc8(A); cyc = 1; break;
        case 0x4D: updateNZ8(A); setFlag(kFlagV, false); setFlag(kFlagC, false); cyc = 1; break;
        case 0x4F: A = 0; setFlag(kFlagN, false); setFlag(kFlagZ, true); setFlag(kFlagV, false); setFlag(kFlagC, false); cyc = 1; break;

        // Accumulator B unary
        case 0x50: B = opNeg8(B); cyc = 1; break;
        case 0x53: B = opCom8(B); cyc = 1; break;
        case 0x54: B = opLsr8(B); cyc = 1; break;
        case 0x56: B = opRor8(B); cyc = 1; break;
        case 0x57: B = opAsr8(B); cyc = 1; break;
        case 0x58: B = opAsl8(B); cyc = 1; break;
        case 0x59: B = opRol8(B); cyc = 1; break;
        case 0x5A: B = opDec8(B); cyc = 1; break;
        case 0x5C: B = opInc8(B); cyc = 1; break;
        case 0x5D: updateNZ8(B); setFlag(kFlagV, false); setFlag(kFlagC, false); cyc = 1; break;
        case 0x5F: B = 0; setFlag(kFlagN, false); setFlag(kFlagZ, true); setFlag(kFlagV, false); setFlag(kFlagC, false); cyc = 1; break;

        // Indexed unary + HD6303 bit ops (AIM/OIM/EIM/TIM)
        case 0x60: { uint16_t ea = eaIdx(); writeByte(ea, opNeg8(readByte(ea))); cyc = 6; break; }
        case 0x61: { uint8_t imm = fetch8(); uint16_t ea = eaIdx(); uint8_t v = readByte(ea) & imm; writeByte(ea, v); updateNZ8(v); setFlag(kFlagV, false); cyc = 7; break; } // AIM idx
        case 0x62: { uint8_t imm = fetch8(); uint16_t ea = eaIdx(); uint8_t v = readByte(ea) | imm; writeByte(ea, v); updateNZ8(v); setFlag(kFlagV, false); cyc = 7; break; } // OIM idx
        case 0x63: { uint16_t ea = eaIdx(); writeByte(ea, opCom8(readByte(ea))); cyc = 6; break; }
        case 0x64: { uint16_t ea = eaIdx(); writeByte(ea, opLsr8(readByte(ea))); cyc = 6; break; }
        case 0x65: { uint8_t imm = fetch8(); uint16_t ea = eaIdx(); uint8_t v = readByte(ea) ^ imm; writeByte(ea, v); updateNZ8(v); setFlag(kFlagV, false); cyc = 7; break; } // EIM idx
        case 0x66: { uint16_t ea = eaIdx(); writeByte(ea, opRor8(readByte(ea))); cyc = 6; break; }
        case 0x67: { uint16_t ea = eaIdx(); writeByte(ea, opAsr8(readByte(ea))); cyc = 6; break; }
        case 0x68: { uint16_t ea = eaIdx(); writeByte(ea, opAsl8(readByte(ea))); cyc = 6; break; }
        case 0x69: { uint16_t ea = eaIdx(); writeByte(ea, opRol8(readByte(ea))); cyc = 6; break; }
        case 0x6A: { uint16_t ea = eaIdx(); writeByte(ea, opDec8(readByte(ea))); cyc = 6; break; }
        case 0x6B: { uint8_t imm = fetch8(); uint16_t ea = eaIdx(); uint8_t v = readByte(ea) & imm; updateNZ8(v); setFlag(kFlagV, false); cyc = 5; break; } // TIM idx
        case 0x6C: { uint16_t ea = eaIdx(); writeByte(ea, opInc8(readByte(ea))); cyc = 6; break; }
        case 0x6D: { uint16_t ea = eaIdx(); updateNZ8(readByte(ea)); setFlag(kFlagV, false); setFlag(kFlagC, false); cyc = 4; break; }
        case 0x6E: PC = eaIdx(); cyc = 3; break; // JMP idx
        case 0x6F: { uint16_t ea = eaIdx(); writeByte(ea, 0); setFlag(kFlagN, false); setFlag(kFlagZ, true); setFlag(kFlagV, false); setFlag(kFlagC, false); cyc = 5; break; }

        // Extended unary + HD6303 direct bit ops
        case 0x70: { uint16_t ea = eaExt(); writeByte(ea, opNeg8(readByte(ea))); cyc = 6; break; }
        case 0x71: { uint8_t imm = fetch8(); uint16_t ea = eaDir(); uint8_t v = readByte(ea) & imm; writeByte(ea, v); updateNZ8(v); setFlag(kFlagV, false); cyc = 6; break; } // AIM dir
        case 0x72: { uint8_t imm = fetch8(); uint16_t ea = eaDir(); uint8_t v = readByte(ea) | imm; writeByte(ea, v); updateNZ8(v); setFlag(kFlagV, false); cyc = 6; break; } // OIM dir
        case 0x73: { uint16_t ea = eaExt(); writeByte(ea, opCom8(readByte(ea))); cyc = 6; break; }
        case 0x74: { uint16_t ea = eaExt(); writeByte(ea, opLsr8(readByte(ea))); cyc = 6; break; }
        case 0x75: { uint8_t imm = fetch8(); uint16_t ea = eaDir(); uint8_t v = readByte(ea) ^ imm; writeByte(ea, v); updateNZ8(v); setFlag(kFlagV, false); cyc = 6; break; } // EIM dir
        case 0x76: { uint16_t ea = eaExt(); writeByte(ea, opRor8(readByte(ea))); cyc = 6; break; }
        case 0x77: { uint16_t ea = eaExt(); writeByte(ea, opAsr8(readByte(ea))); cyc = 6; break; }
        case 0x78: { uint16_t ea = eaExt(); writeByte(ea, opAsl8(readByte(ea))); cyc = 6; break; }
        case 0x79: { uint16_t ea = eaExt(); writeByte(ea, opRol8(readByte(ea))); cyc = 6; break; }
        case 0x7A: { uint16_t ea = eaExt(); writeByte(ea, opDec8(readByte(ea))); cyc = 6; break; }
        case 0x7B: { uint8_t imm = fetch8(); uint16_t ea = eaDir(); uint8_t v = readByte(ea) & imm; updateNZ8(v); setFlag(kFlagV, false); cyc = 4; break; } // TIM dir
        case 0x7C: { uint16_t ea = eaExt(); writeByte(ea, opInc8(readByte(ea))); cyc = 6; break; }
        case 0x7D: { uint16_t ea = eaExt(); updateNZ8(readByte(ea)); setFlag(kFlagV, false); setFlag(kFlagC, false); cyc = 4; break; }
        case 0x7E: PC = eaExt(); cyc = 3; break; // JMP ext
        case 0x7F: { uint16_t ea = eaExt(); writeByte(ea, 0); setFlag(kFlagN, false); setFlag(kFlagZ, true); setFlag(kFlagV, false); setFlag(kFlagC, false); cyc = 5; break; }

        // A / D / X / SP Immediate (0x80-0x8F)
        case 0x80: A = opSub8(A, fetch8(), 0); cyc = 2; break;
        case 0x81: (void)opSub8(A, fetch8(), 0); cyc = 2; break;
        case 0x82: A = opSub8(A, fetch8(), flag(kFlagC) ? 1 : 0); cyc = 2; break;
        case 0x83: setD(opSub16(getD(), fetch16())); cyc = 3; break;
        case 0x84: A &= fetch8(); updateNZ8(A); setFlag(kFlagV, false); cyc = 2; break;
        case 0x85: { uint8_t r = A & fetch8(); updateNZ8(r); setFlag(kFlagV, false); cyc = 2; break; }
        case 0x86: A = fetch8(); updateNZ8(A); setFlag(kFlagV, false); cyc = 2; break;
        case 0x88: A ^= fetch8(); updateNZ8(A); setFlag(kFlagV, false); cyc = 2; break;
        case 0x89: A = opAdd8(A, fetch8(), flag(kFlagC) ? 1 : 0); cyc = 2; break;
        case 0x8A: A |= fetch8(); updateNZ8(A); setFlag(kFlagV, false); cyc = 2; break;
        case 0x8B: A = opAdd8(A, fetch8(), 0); cyc = 2; break;
        case 0x8C: (void)opSub16(X, fetch16()); cyc = 3; break;
        case 0x8D: { int8_t off = int8_t(fetch8()); push16(PC); PC = uint16_t(PC + off); cyc = 5; break; } // BSR
        case 0x8E: SP = fetch16(); updateNZ16(SP); setFlag(kFlagV, false); cyc = 3; break;

        // A / D / X / SP Direct (0x90-0x9F)
        case 0x90: A = opSub8(A, readByte(eaDir()), 0); cyc = 3; break;
        case 0x91: (void)opSub8(A, readByte(eaDir()), 0); cyc = 3; break;
        case 0x92: A = opSub8(A, readByte(eaDir()), flag(kFlagC) ? 1 : 0); cyc = 3; break;
        case 0x93: setD(opSub16(getD(), readWord(eaDir()))); cyc = 4; break;
        case 0x94: A &= readByte(eaDir()); updateNZ8(A); setFlag(kFlagV, false); cyc = 3; break;
        case 0x95: { uint8_t r = A & readByte(eaDir()); updateNZ8(r); setFlag(kFlagV, false); cyc = 3; break; }
        case 0x96: A = readByte(eaDir()); updateNZ8(A); setFlag(kFlagV, false); cyc = 3; break;
        case 0x97: writeByte(eaDir(), A); updateNZ8(A); setFlag(kFlagV, false); cyc = 3; break;
        case 0x98: A ^= readByte(eaDir()); updateNZ8(A); setFlag(kFlagV, false); cyc = 3; break;
        case 0x99: A = opAdd8(A, readByte(eaDir()), flag(kFlagC) ? 1 : 0); cyc = 3; break;
        case 0x9A: A |= readByte(eaDir()); updateNZ8(A); setFlag(kFlagV, false); cyc = 3; break;
        case 0x9B: A = opAdd8(A, readByte(eaDir()), 0); cyc = 3; break;
        case 0x9C: (void)opSub16(X, readWord(eaDir())); cyc = 4; break;
        case 0x9D: { uint16_t ea = eaDir(); push16(PC); PC = ea; cyc = 5; break; }
        case 0x9E: SP = readWord(eaDir()); updateNZ16(SP); setFlag(kFlagV, false); cyc = 4; break;
        case 0x9F: writeWord(eaDir(), SP); updateNZ16(SP); setFlag(kFlagV, false); cyc = 4; break;

        // A / D / X / SP Indexed (0xA0-0xAF)
        case 0xA0: A = opSub8(A, readByte(eaIdx()), 0); cyc = 4; break;
        case 0xA1: (void)opSub8(A, readByte(eaIdx()), 0); cyc = 4; break;
        case 0xA2: A = opSub8(A, readByte(eaIdx()), flag(kFlagC) ? 1 : 0); cyc = 4; break;
        case 0xA3: setD(opSub16(getD(), readWord(eaIdx()))); cyc = 5; break;
        case 0xA4: A &= readByte(eaIdx()); updateNZ8(A); setFlag(kFlagV, false); cyc = 4; break;
        case 0xA5: { uint8_t r = A & readByte(eaIdx()); updateNZ8(r); setFlag(kFlagV, false); cyc = 4; break; }
        case 0xA6: A = readByte(eaIdx()); updateNZ8(A); setFlag(kFlagV, false); cyc = 4; break;
        case 0xA7: writeByte(eaIdx(), A); updateNZ8(A); setFlag(kFlagV, false); cyc = 4; break;
        case 0xA8: A ^= readByte(eaIdx()); updateNZ8(A); setFlag(kFlagV, false); cyc = 4; break;
        case 0xA9: A = opAdd8(A, readByte(eaIdx()), flag(kFlagC) ? 1 : 0); cyc = 4; break;
        case 0xAA: A |= readByte(eaIdx()); updateNZ8(A); setFlag(kFlagV, false); cyc = 4; break;
        case 0xAB: A = opAdd8(A, readByte(eaIdx()), 0); cyc = 4; break;
        case 0xAC: (void)opSub16(X, readWord(eaIdx())); cyc = 5; break;
        case 0xAD: { uint16_t ea = eaIdx(); push16(PC); PC = ea; cyc = 5; break; }
        case 0xAE: SP = readWord(eaIdx()); updateNZ16(SP); setFlag(kFlagV, false); cyc = 5; break;
        case 0xAF: writeWord(eaIdx(), SP); updateNZ16(SP); setFlag(kFlagV, false); cyc = 5; break;

        // A / D / X / SP Extended (0xB0-0xBF)
        case 0xB0: A = opSub8(A, readByte(eaExt()), 0); cyc = 4; break;
        case 0xB1: (void)opSub8(A, readByte(eaExt()), 0); cyc = 4; break;
        case 0xB2: A = opSub8(A, readByte(eaExt()), flag(kFlagC) ? 1 : 0); cyc = 4; break;
        case 0xB3: setD(opSub16(getD(), readWord(eaExt()))); cyc = 5; break;
        case 0xB4: A &= readByte(eaExt()); updateNZ8(A); setFlag(kFlagV, false); cyc = 4; break;
        case 0xB5: { uint8_t r = A & readByte(eaExt()); updateNZ8(r); setFlag(kFlagV, false); cyc = 4; break; }
        case 0xB6: A = readByte(eaExt()); updateNZ8(A); setFlag(kFlagV, false); cyc = 4; break;
        case 0xB7: writeByte(eaExt(), A); updateNZ8(A); setFlag(kFlagV, false); cyc = 4; break;
        case 0xB8: A ^= readByte(eaExt()); updateNZ8(A); setFlag(kFlagV, false); cyc = 4; break;
        case 0xB9: A = opAdd8(A, readByte(eaExt()), flag(kFlagC) ? 1 : 0); cyc = 4; break;
        case 0xBA: A |= readByte(eaExt()); updateNZ8(A); setFlag(kFlagV, false); cyc = 4; break;
        case 0xBB: A = opAdd8(A, readByte(eaExt()), 0); cyc = 4; break;
        case 0xBC: (void)opSub16(X, readWord(eaExt())); cyc = 5; break;
        case 0xBD: { uint16_t ea = eaExt(); push16(PC); PC = ea; cyc = 6; break; }
        case 0xBE: SP = readWord(eaExt()); updateNZ16(SP); setFlag(kFlagV, false); cyc = 5; break;
        case 0xBF: writeWord(eaExt(), SP); updateNZ16(SP); setFlag(kFlagV, false); cyc = 5; break;

        // B / D / X Immediate (0xC0-0xCF)
        case 0xC0: B = opSub8(B, fetch8(), 0); cyc = 2; break;
        case 0xC1: (void)opSub8(B, fetch8(), 0); cyc = 2; break;
        case 0xC2: B = opSub8(B, fetch8(), flag(kFlagC) ? 1 : 0); cyc = 2; break;
        case 0xC3: setD(opAdd16(getD(), fetch16())); cyc = 3; break;
        case 0xC4: B &= fetch8(); updateNZ8(B); setFlag(kFlagV, false); cyc = 2; break;
        case 0xC5: { uint8_t r = B & fetch8(); updateNZ8(r); setFlag(kFlagV, false); cyc = 2; break; }
        case 0xC6: B = fetch8(); updateNZ8(B); setFlag(kFlagV, false); cyc = 2; break;
        case 0xC8: B ^= fetch8(); updateNZ8(B); setFlag(kFlagV, false); cyc = 2; break;
        case 0xC9: B = opAdd8(B, fetch8(), flag(kFlagC) ? 1 : 0); cyc = 2; break;
        case 0xCA: B |= fetch8(); updateNZ8(B); setFlag(kFlagV, false); cyc = 2; break;
        case 0xCB: B = opAdd8(B, fetch8(), 0); cyc = 2; break;
        case 0xCC: { uint16_t d = fetch16(); setD(d); updateNZ16(d); setFlag(kFlagV, false); cyc = 3; break; }
        case 0xCE: X = fetch16(); updateNZ16(X); setFlag(kFlagV, false); cyc = 3; break;

        // B / D / X Direct (0xD0-0xDF)
        case 0xD0: B = opSub8(B, readByte(eaDir()), 0); cyc = 3; break;
        case 0xD1: (void)opSub8(B, readByte(eaDir()), 0); cyc = 3; break;
        case 0xD2: B = opSub8(B, readByte(eaDir()), flag(kFlagC) ? 1 : 0); cyc = 3; break;
        case 0xD3: setD(opAdd16(getD(), readWord(eaDir()))); cyc = 4; break;
        case 0xD4: B &= readByte(eaDir()); updateNZ8(B); setFlag(kFlagV, false); cyc = 3; break;
        case 0xD5: { uint8_t r = B & readByte(eaDir()); updateNZ8(r); setFlag(kFlagV, false); cyc = 3; break; }
        case 0xD6: B = readByte(eaDir()); updateNZ8(B); setFlag(kFlagV, false); cyc = 3; break;
        case 0xD7: writeByte(eaDir(), B); updateNZ8(B); setFlag(kFlagV, false); cyc = 3; break;
        case 0xD8: B ^= readByte(eaDir()); updateNZ8(B); setFlag(kFlagV, false); cyc = 3; break;
        case 0xD9: B = opAdd8(B, readByte(eaDir()), flag(kFlagC) ? 1 : 0); cyc = 3; break;
        case 0xDA: B |= readByte(eaDir()); updateNZ8(B); setFlag(kFlagV, false); cyc = 3; break;
        case 0xDB: B = opAdd8(B, readByte(eaDir()), 0); cyc = 3; break;
        case 0xDC: { uint16_t d = readWord(eaDir()); setD(d); updateNZ16(d); setFlag(kFlagV, false); cyc = 4; break; }
        case 0xDD: { uint16_t d = getD(); writeWord(eaDir(), d); updateNZ16(d); setFlag(kFlagV, false); cyc = 4; break; }
        case 0xDE: X = readWord(eaDir()); updateNZ16(X); setFlag(kFlagV, false); cyc = 4; break;
        case 0xDF: writeWord(eaDir(), X); updateNZ16(X); setFlag(kFlagV, false); cyc = 4; break;

        // B / D / X Indexed (0xE0-0xEF)
        case 0xE0: B = opSub8(B, readByte(eaIdx()), 0); cyc = 4; break;
        case 0xE1: (void)opSub8(B, readByte(eaIdx()), 0); cyc = 4; break;
        case 0xE2: B = opSub8(B, readByte(eaIdx()), flag(kFlagC) ? 1 : 0); cyc = 4; break;
        case 0xE3: setD(opAdd16(getD(), readWord(eaIdx()))); cyc = 5; break;
        case 0xE4: B &= readByte(eaIdx()); updateNZ8(B); setFlag(kFlagV, false); cyc = 4; break;
        case 0xE5: { uint8_t r = B & readByte(eaIdx()); updateNZ8(r); setFlag(kFlagV, false); cyc = 4; break; }
        case 0xE6: B = readByte(eaIdx()); updateNZ8(B); setFlag(kFlagV, false); cyc = 4; break;
        case 0xE7: writeByte(eaIdx(), B); updateNZ8(B); setFlag(kFlagV, false); cyc = 4; break;
        case 0xE8: B ^= readByte(eaIdx()); updateNZ8(B); setFlag(kFlagV, false); cyc = 4; break;
        case 0xE9: B = opAdd8(B, readByte(eaIdx()), flag(kFlagC) ? 1 : 0); cyc = 4; break;
        case 0xEA: B |= readByte(eaIdx()); updateNZ8(B); setFlag(kFlagV, false); cyc = 4; break;
        case 0xEB: B = opAdd8(B, readByte(eaIdx()), 0); cyc = 4; break;
        case 0xEC: { uint16_t d = readWord(eaIdx()); setD(d); updateNZ16(d); setFlag(kFlagV, false); cyc = 5; break; }
        case 0xED: { uint16_t d = getD(); writeWord(eaIdx(), d); updateNZ16(d); setFlag(kFlagV, false); cyc = 5; break; }
        case 0xEE: X = readWord(eaIdx()); updateNZ16(X); setFlag(kFlagV, false); cyc = 5; break;
        case 0xEF: writeWord(eaIdx(), X); updateNZ16(X); setFlag(kFlagV, false); cyc = 5; break;

        // B / D / X Extended (0xF0-0xFF)
        case 0xF0: B = opSub8(B, readByte(eaExt()), 0); cyc = 4; break;
        case 0xF1: (void)opSub8(B, readByte(eaExt()), 0); cyc = 4; break;
        case 0xF2: B = opSub8(B, readByte(eaExt()), flag(kFlagC) ? 1 : 0); cyc = 4; break;
        case 0xF3: setD(opAdd16(getD(), readWord(eaExt()))); cyc = 5; break;
        case 0xF4: B &= readByte(eaExt()); updateNZ8(B); setFlag(kFlagV, false); cyc = 4; break;
        case 0xF5: { uint8_t r = B & readByte(eaExt()); updateNZ8(r); setFlag(kFlagV, false); cyc = 4; break; }
        case 0xF6: B = readByte(eaExt()); updateNZ8(B); setFlag(kFlagV, false); cyc = 4; break;
        case 0xF7: writeByte(eaExt(), B); updateNZ8(B); setFlag(kFlagV, false); cyc = 4; break;
        case 0xF8: B ^= readByte(eaExt()); updateNZ8(B); setFlag(kFlagV, false); cyc = 4; break;
        case 0xF9: B = opAdd8(B, readByte(eaExt()), flag(kFlagC) ? 1 : 0); cyc = 4; break;
        case 0xFA: B |= readByte(eaExt()); updateNZ8(B); setFlag(kFlagV, false); cyc = 4; break;
        case 0xFB: B = opAdd8(B, readByte(eaExt()), 0); cyc = 4; break;
        case 0xFC: { uint16_t d = readWord(eaExt()); setD(d); updateNZ16(d); setFlag(kFlagV, false); cyc = 5; break; }
        case 0xFD: { uint16_t d = getD(); writeWord(eaExt(), d); updateNZ16(d); setFlag(kFlagV, false); cyc = 5; break; }
        case 0xFE: X = readWord(eaExt()); updateNZ16(X); setFlag(kFlagV, false); cyc = 5; break;
        case 0xFF: writeWord(eaExt(), X); updateNZ16(X); setFlag(kFlagV, false); cyc = 5; break;

        default:
            ++trapCount;
            lastTrapPC = opPC;
            lastTrapOp = op;
            takeInterrupt(0xFFEE);
            cyc = 12;
            break;
    }

    totalCycles += uint64_t(cyc);
    advancePeripherals(cyc);
    return cyc;
}

} // namespace jx8p
