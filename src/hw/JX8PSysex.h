/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace jx8p {

using Tone59 = std::array<uint8_t, 59>;

struct Level2Params {
    uint8_t bendRange = 0;         // 0=2st, 32=3st, 64=4st, 96=7st
    uint8_t portaTime = 0;         // 0..127
    uint8_t portaSw = 0;           // 0=OFF, 64=ON
    uint8_t assignMode = 0;        // 0=Poly1,1=Uni1,2=Solo1,4=Poly2,5=Uni2,6=Solo2
    uint8_t aftertouchSelect = 0;  // 0=OFF, 1=Vib, 2=Brill, 4=Vol
    uint8_t bendLfoDepth = 40;     // 0..127
    uint8_t unisonDetune = 12;     // 0..127
    uint8_t toneNumber = 0;        // 0..31
    uint8_t bankNumber = 2;        // 0=Cart, 1=Int, 2=PresetA, 3=PresetB
};

struct ParsedSysex {
    std::vector<Tone59> tones;
    std::vector<int> toneSlots; // -1 if unspecified, 0..31 if followed by PGR write
    bool hasLevel2 = false;
    Level2Params level2{};
    int rejectedCount = 0;
    int sanitizedUnusedCount = 0;
};

class JX8PSysex {
public:
    static constexpr size_t kToneSize = 59;
    static constexpr size_t kAprSize = 67;
    static constexpr size_t kPgrSize = 11;
    static constexpr size_t kLevel2AprSize = 17;
    static constexpr size_t kBank32Size = 2496; // 32 * (67 + 11)
    static constexpr size_t kMaxArchiveBytes = 16u * 1024u * 1024u;

    static bool isUnusedToneByte(size_t idx) noexcept;
    static bool sanitizeTone59(Tone59& tone, int* sanitizedUnused = nullptr) noexcept;
    static bool decodeToneApr(const uint8_t* frame, size_t len, Tone59& out,
                              int* sanitizedUnused = nullptr, bool acceptSuperJx = true) noexcept;

    static std::array<uint8_t, kAprSize> encodeToneApr(const Tone59& tone, uint8_t midiCh0to15 = 0) noexcept;
    static std::array<uint8_t, kPgrSize> encodePgr(uint8_t slot0to31, uint8_t midiCh0to15 = 0,
                                                   uint8_t ext = 0, uint8_t fn = 2) noexcept;
    static std::array<uint8_t, 10> encodeLevel1Ipr(uint8_t paramIdx0to58, uint8_t val7,
                                                   uint8_t midiCh0to15 = 0) noexcept;
    static std::array<uint8_t, kLevel2AprSize> encodeLevel2Apr(const Level2Params& p,
                                                               uint8_t midiCh0to15 = 0) noexcept;
    static std::array<uint8_t, 10> encodeLevel2Ipr(uint8_t paramIdx0to8, uint8_t val7,
                                                   uint8_t midiCh0to15 = 0) noexcept;
    static std::vector<uint8_t> encodeBank32(const std::array<Tone59, 32>& bank,
                                             uint8_t midiCh0to15 = 0);

    // Scans all F0..F7 frames (handles L2 IPR before L1 APR, multi-tone banks, and PGR records).
    static ParsedSysex parseBuffer(const uint8_t* data, size_t len, bool acceptSuperJx = true);

    // Extracts raw F0..F7 SysEx byte stream from a Standard MIDI File (.mid).
    static std::vector<uint8_t> extractSysexFromSmf(const uint8_t* data, size_t len);
    static ParsedSysex parseSmfOrSysex(const uint8_t* data, size_t len, bool acceptSuperJx = true);

    static uint64_t toneContentHash64(const Tone59& tone) noexcept;
    static uint64_t toneSynthHash64(const Tone59& tone) noexcept;
    static std::string toneNameString(const Tone59& tone);
    static void setToneName(Tone59& tone, const std::string& name) noexcept;
    static Tone59 makeInitTone() noexcept;
};

} // namespace jx8p
