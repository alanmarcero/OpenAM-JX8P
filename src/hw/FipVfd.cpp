/* SPDX-License-Identifier: MPL-2.0 */
#include "hw/FipVfd.h"
#include <algorithm>
#include <cstring>

namespace jx8p {

FipVfd::FipVfd() {
    reset();
}

void FipVfd::reset() {
    std::memset(chars, ' ', sizeof(chars));
    std::memset(blink, 0, sizeof(blink));
    lastClk_ = true;
    shiftReg_ = 0;
    bitCount_ = 0;
    state_ = State::Normal;
    pos_ = 15;
    cmdStart_ = 15;
    cursorBlink_ = false;
    scaledActive_ = false;
    rxByteCount = 0;
}

void FipVfd::onPort1Write(uint8_t val) {
    bool clk  = (val & 0x10) != 0;
    bool data = (val & 0x20) != 0;

    // CPU A OCF ISR ($CF44-$CF53): lowers P1.4, sets P1.5 = MSB, raises P1.4.
    if (!lastClk_ && clk) {
        shiftReg_ = uint8_t((shiftReg_ << 1) | (data ? 1 : 0));
        if (++bitCount_ == 8) {
            bitCount_ = 0;
            receiveByte(shiftReg_);
        }
    }
    lastClk_ = clk;
}

void FipVfd::putChar(char c) {
    int col = 15 - std::clamp(pos_, 0, 15);
    chars[col] = c;
    if (pos_ > 0) --pos_;
}

void FipVfd::receiveByte(uint8_t b) {
    ++rxByteCount;

    if (state_ == State::WaitClearEnd) {
        state_ = State::Normal;
        int endPos = b & 0x0F;
        int startPos = cmdStart_;
        if (endPos > startPos) endPos = 0;
        for (int p = startPos; p >= endPos; --p) {
            chars[15 - p] = ' ';
        }
        pos_ = startPos;
        return;
    }

    if (state_ == State::WaitAttrEnd) {
        state_ = State::Normal;
        bool doBlink = (b & 0x30) != 0;
        int endPos = b & 0x0F;
        int startPos = cmdStart_;
        if (endPos > startPos) endPos = 0;
        for (int p = startPos; p >= endPos; --p) {
            blink[15 - p] = doBlink;
        }
        return;
    }

    if (state_ == State::WaitScaledVal) {
        state_ = State::Normal;
        // 0..127 -> 00..99 via (val * 100) >> 7 (exact JX-8P mapping: 0x40 -> 50, 0x7F -> 99)
        int v = (int(b & 0x7F) * 100) >> 7;
        v = std::clamp(v, 0, 99);
        putChar(char('0' + (v / 10)));
        putChar(char('0' + (v % 10)));
        return;
    }

    if (b >= 0x80) {
        if (b <= 0x8F) {
            pos_ = b & 0x0F;
        } else if (b <= 0x9F) {
            cmdStart_ = b & 0x0F;
            state_ = State::WaitClearEnd;
        } else if (b >= 0xB0 && b <= 0xBF) {
            cmdStart_ = b & 0x0F;
            state_ = State::WaitAttrEnd;
        } else if (b == 0xF2) {
            cursorBlink_ = true;
        } else if (b == 0xF3) {
            cursorBlink_ = false;
        } else if (b == 0xF4) {
            if (pos_ < 15) ++pos_;
        } else if (b == 0xF5) {
            if (pos_ > 0) --pos_;
        } else if (b == 0xF6) {
            state_ = State::WaitScaledVal;
            scaledActive_ = true;
        } else if (b == 0xF7) {
            scaledActive_ = false;
        }
        return;
    }

    // Printable / digit data byte (< 0x80)
    if (b <= 0x09) {
        putChar(char('0' + b));
    } else if (b >= 0x20 && b <= 0x7E) {
        putChar(char(b));
    } else {
        putChar(' ');
    }
}

} // namespace jx8p
