/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <cstdint>
#include <string>

namespace jx8p {

/**
 * Emulates the NEC FIP16A5 16-character Vacuum Fluorescent Display and its
 * serial display sub-controller connected to CPU A Port 1 (P1.4=CLK, P1.5=DATA).
 */
class FipVfd {
public:
    FipVfd();

    void reset();

    // Called whenever CPU A writes Port 1 ($02)
    void onPort1Write(uint8_t val);

    // Direct byte entry (also used by serial shifter)
    void receiveByte(uint8_t byte);

    // Visual columns 0 (leftmost, hardware pos 15) .. 15 (rightmost, hardware pos 0)
    char chars[16]{};
    bool blink[16]{};

    int  cursorCol() const { return 15 - pos_; }
    bool cursorBlink() const { return cursorBlink_; }
    bool isModifiedBlink() const { return blink[3] && blink[4] && !blink[0]; }
    bool isFullBlink() const { return blink[0] && blink[15]; }

    std::string text() const { return std::string(chars, 16); }

    uint32_t rxByteCount = 0;

private:
    enum class State {
        Normal,
        WaitClearEnd,
        WaitAttrEnd,
        WaitScaledVal
    };

    bool    lastClk_ = true;
    uint8_t shiftReg_ = 0;
    int     bitCount_ = 0;

    State   state_ = State::Normal;
    int     pos_ = 15; // 15 = col 0 (leftmost), 0 = col 15 (rightmost)
    int     cmdStart_ = 15;
    bool    cursorBlink_ = false;
    bool    scaledActive_ = false;

    void putChar(char c);
};

} // namespace jx8p
