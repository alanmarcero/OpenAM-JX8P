/* SPDX-License-Identifier: MPL-2.0 */
#include "hw/JX8PSysex.h"
#include <cstdio>
#include <fstream>
#include <set>
#include <string>
#include <vector>

using namespace jx8p;

namespace {

int gFails = 0;

void check(bool cond, const char* msg) {
    std::printf("  [%s] %s\n", cond ? " OK " : "FAIL", msg);
    if (!cond) ++gFails;
}

std::vector<uint8_t> readFileBytes(const std::string& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return {};
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(ifs), {});
}

} // namespace

int main() {
    std::printf("=== test_jx8p_sysex ===\n");
    const std::string dir(JX8P_PRESETS_DIR);

    struct BankExpect {
        const char* filename;
        size_t expectedCount;
    };
    const BankExpect kBanks[6] = {
        { "jx8p_factory_preset_a.syx", 32 },
        { "jx8p_factory_preset_b.syx", 32 },
        { "jx8p_factory_internal.syx", 32 },
        { "jx8p_mschreier_collection.syx", 195 },
        { "jx8p_rcl9_vintage_collection.syx", 341 },
        { "Alan_M_JX8P_Bank_A.syx", 32 }
    };

    size_t totalTones = 0;
    bool allRoundTripExact = true;
    Tone59 firstFactoryA{};
    Tone59 soundtrackTone{};

    for (const auto& b : kBanks) {
        const auto bytes = readFileBytes(dir + "/" + b.filename);
        check(!bytes.empty(), b.filename);
        const auto parsed = JX8PSysex::parseBuffer(bytes.data(), bytes.size(), true);
        check(parsed.tones.size() == b.expectedCount && parsed.rejectedCount == 0,
              "Bundled bank parses exact expected tone count with 0 rejections");
        if (std::string(b.filename) == "jx8p_factory_preset_a.syx" && parsed.tones.size() > 16) {
            firstFactoryA = parsed.tones[0];
            soundtrackTone = parsed.tones[16];
        }
        for (const auto& t : parsed.tones) {
            const auto enc = JX8PSysex::encodeToneApr(t, 0);
            Tone59 dec{};
            if (!JX8PSysex::decodeToneApr(enc.data(), enc.size(), dec, nullptr, true) || dec != t) {
                allRoundTripExact = false;
            }
        }
        totalTones += parsed.tones.size();
    }
    check(totalTones == 664, "Total bundled presets == 664");
    check(allRoundTripExact, "All 664 bundled presets round-trip 67-byte APR bit-identically");
    check(JX8PSysex::toneNameString(soundtrackTone).find("Sound") != std::string::npos
              || JX8PSysex::toneNameString(soundtrackTone).find("SOUND") != std::string::npos,
          "Factory Preset A slot 17 is Soundtrack");

    // 32-patch Bank export (2,496 B = 32 * (67 APR + 11 PGR)) & re-parse
    const auto factABytes = readFileBytes(dir + "/jx8p_factory_preset_a.syx");
    const auto factAParsed = JX8PSysex::parseBuffer(factABytes.data(), factABytes.size(), true);
    std::array<Tone59, 32> bank32{};
    for (size_t i = 0; i < 32 && i < factAParsed.tones.size(); ++i) bank32[i] = factAParsed.tones[i];
    const auto exportedBank = JX8PSysex::encodeBank32(bank32, 0);
    check(exportedBank.size() == JX8PSysex::kBank32Size, "encodeBank32 produces exact 2,496 bytes");
    const auto reparsedBank = JX8PSysex::parseBuffer(exportedBank.data(), exportedBank.size(), true);
    check(reparsedBank.tones.size() == 32 && reparsedBank.toneSlots.size() == 32 && reparsedBank.toneSlots[16] == 16,
          "Re-parsed 32-patch bank recovers all 32 tones and PGR slot numbers");

    // Alan M Bank A: exact 2,496 B, 0 sanitized unused bytes, sequential PGR slots 0..31, 32/32 unique synth tones
    const auto alanBytes = readFileBytes(dir + "/Alan_M_JX8P_Bank_A.syx");
    const auto alanParsed = JX8PSysex::parseBuffer(alanBytes.data(), alanBytes.size(), true);
    bool alanSlotsSequential = (alanParsed.tones.size() == 32 && alanParsed.toneSlots.size() == 32);
    std::set<uint64_t> alanSynthHashes;
    for (size_t idx = 0; idx < alanParsed.tones.size(); ++idx) {
        if (idx >= alanParsed.toneSlots.size() || alanParsed.toneSlots[idx] != int(idx)) alanSlotsSequential = false;
        alanSynthHashes.insert(JX8PSysex::toneSynthHash64(alanParsed.tones[idx]));
    }
    check(alanBytes.size() == JX8PSysex::kBank32Size && alanParsed.rejectedCount == 0
              && alanParsed.sanitizedUnusedCount == 0 && alanSlotsSequential,
          "Alan M Bank A is exact 2,496 B with 32 clean tones and sequential PGR slots 0..31");
    check(alanSynthHashes.size() == 32
              && JX8PSysex::toneNameString(alanParsed.tones.front()) == "BA JP08 02"
              && JX8PSysex::toneNameString(alanParsed.tones.back()) == "FX JP08 28",
          "Alan M Bank A contains 32/32 unique synth tones with expected boundary names");

    // Multi-frame L2 IPR before L1 APR (TOUCHSNC.SYX pattern)
    std::vector<uint8_t> multiFrame;
    const auto l2 = JX8PSysex::encodeLevel2Ipr(5, 88, 0);
    const auto l1 = JX8PSysex::encodeToneApr(soundtrackTone, 0);
    multiFrame.insert(multiFrame.end(), l2.begin(), l2.end());
    multiFrame.insert(multiFrame.end(), l1.begin(), l1.end());
    const auto parsedMulti = JX8PSysex::parseBuffer(multiFrame.data(), multiFrame.size(), true);
    check(parsedMulti.tones.size() == 1 && parsedMulti.hasLevel2 && parsedMulti.level2.bendLfoDepth == 88,
          "Multi-frame scan handles L2 IPR preceding L1 APR (TOUCHSNC pattern)");

    // Reject truncated 66-byte APR (MELLOWBR.SYX pattern)
    std::vector<uint8_t> truncApr(l1.begin(), l1.end() - 2);
    truncApr.push_back(0xF7);
    const auto parsedTrunc = JX8PSysex::parseBuffer(truncApr.data(), truncApr.size(), true);
    check(parsedTrunc.tones.empty() && parsedTrunc.rejectedCount == 1,
          "Rejects truncated 66-byte APR frame (MELLOWBR pattern)");

    // Reject active-byte 0x80 corruption (RCL9 5 bad tones: b14, b15, b22, b36, b47, b53)
    static constexpr size_t kBadActiveIdx[6] = { 14, 15, 22, 36, 47, 53 };
    bool allActiveRejected = true;
    for (size_t badOff : kBadActiveIdx) {
        auto corrupt = l1;
        corrupt[7 + badOff] = 0x80;
        Tone59 dummy{};
        if (JX8PSysex::decodeToneApr(corrupt.data(), corrupt.size(), dummy, nullptr, true)) {
            allActiveRejected = false;
        }
    }
    check(allActiveRejected, "Rejects active-byte 0x80 corruption (RCL9 active-byte filter)");

    // Sanitize unused bytes 10, 23, 24, 25, 57 to 0x00 (including 0x80 in unused bytes 23 & 25)
    auto padded = l1;
    padded[7 + 10] = 0x55;
    padded[7 + 23] = 0x80;
    padded[7 + 24] = 0x44;
    padded[7 + 25] = 0x80;
    padded[7 + 57] = 0x33;
    Tone59 cleaned{};
    int sanitizedCount = 0;
    const bool cleanedOk = JX8PSysex::decodeToneApr(padded.data(), padded.size(), cleaned, &sanitizedCount, true);
    check(cleanedOk && sanitizedCount >= 2 && cleaned[10] == 0 && cleaned[23] == 0
              && cleaned[24] == 0 && cleaned[25] == 0 && cleaned[57] == 0,
          "Sanitizes unused padding bytes 10, 23..25, 57 cleanly to 0x00");

    // SMF (.mid) SysEx extraction
    std::vector<uint8_t> smf = {
        'M','T','h','d', 0,0,0,6, 0,0, 0,1, 0,96,
        'M','T','r','k', 0,0,0, uint8_t(l1.size() + 6),
        0x00, 0xF0, uint8_t(l1.size() - 1)
    };
    smf.insert(smf.end(), l1.begin() + 1, l1.end());
    smf.push_back(0x00); smf.push_back(0xFF); smf.push_back(0x2F); smf.push_back(0x00);
    const auto parsedSmf = JX8PSysex::parseSmfOrSysex(smf.data(), smf.size(), true);
    check(parsedSmf.tones.size() == 1 && parsedSmf.tones[0] == soundtrackTone,
          "Extracts JX-8P APR tone cleanly from Standard MIDI File (.mid)");

    // Content hash compares 59-byte tone payload
    check(JX8PSysex::toneContentHash64(firstFactoryA) != JX8PSysex::toneContentHash64(soundtrackTone),
          "59-byte content hash distinguishes distinct tones");

    std::printf("=== test_jx8p_sysex: %s (%d failures) ===\n", gFails == 0 ? "PASS" : "FAIL", gFails);
    return gFails == 0 ? 0 : 1;
}
