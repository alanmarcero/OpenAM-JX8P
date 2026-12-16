/* SPDX-License-Identifier: MPL-2.0 */
#include "hw/JX8PSysex.h"
#include <algorithm>
#include <cstring>

namespace jx8p {

namespace {

uint64_t fnv1a64Update(uint64_t h, uint8_t b) noexcept {
    h ^= static_cast<uint64_t>(b);
    return h * 1099511628211ULL;
}

bool readVlq(const uint8_t* data, size_t len, size_t& pos, uint32_t& out) noexcept {
    out = 0;
    for (int i = 0; i < 4; ++i) {
        if (pos >= len) return false;
        const uint8_t b = data[pos++];
        out = (out << 7) | uint32_t(b & 0x7Fu);
        if ((b & 0x80u) == 0) return true;
    }
    return false;
}

uint32_t readBe32(const uint8_t* p) noexcept {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}

void applyLevel2Param(Level2Params& p, uint8_t idx, uint8_t val7) noexcept {
    const uint8_t v = val7 & 0x7Fu;
    switch (idx) {
        case 0: p.bendRange = v; return;
        case 1: p.portaTime = v; return;
        case 2: p.portaSw = v; return;
        case 3: p.assignMode = v; return;
        case 4: p.aftertouchSelect = v; return;
        case 5: p.bendLfoDepth = v; return;
        case 6: p.unisonDetune = v; return;
        case 7: p.toneNumber = v & 0x1Fu; return;
        case 8: p.bankNumber = v & 0x03u; return;
        default: return;
    }
}

void parseLevel2Frame(const uint8_t* fr, size_t len, ParsedSysex& res) noexcept {
    const uint8_t op = fr[2];
    if (op == 0x35 && len == JX8PSysex::kLevel2AprSize) {
        for (uint8_t i = 0; i < 9; ++i) {
            if (fr[7 + i] >= 0x80u) return;
        }
        for (uint8_t i = 0; i < 9; ++i) {
            applyLevel2Param(res.level2, i, fr[7 + i]);
        }
        res.hasLevel2 = true;
        return;
    }
    if (op == 0x36 && len >= 10 && ((len - 8) % 2) == 0) {
        for (size_t k = 7; k + 1 < len - 1; k += 2) {
            if (fr[k] >= 0x80u || fr[k + 1] >= 0x80u) return;
            applyLevel2Param(res.level2, fr[k], fr[k + 1]);
            res.hasLevel2 = true;
        }
    }
}

} // namespace

bool JX8PSysex::isUnusedToneByte(size_t idx) noexcept {
    return idx == 10 || idx == 23 || idx == 24 || idx == 25 || idx == 57;
}

bool JX8PSysex::sanitizeTone59(Tone59& tone, int* sanitizedUnused) noexcept {
    int unusedFixed = 0;
    for (size_t i = 0; i < kToneSize; ++i) {
        if (isUnusedToneByte(i)) {
            if (tone[i] >= 0x80u) ++unusedFixed;
            tone[i] = 0x00u;
            continue;
        }
        if (tone[i] >= 0x80u) return false;
    }
    for (size_t i = 0; i < 10; ++i) {
        if (tone[i] < 0x20u || tone[i] > 0x7Eu) tone[i] = 0x20u;
    }
    if (sanitizedUnused != nullptr) *sanitizedUnused += unusedFixed;
    return true;
}

bool JX8PSysex::decodeToneApr(const uint8_t* frame, size_t len, Tone59& out,
                              int* sanitizedUnused, bool acceptSuperJx) noexcept {
    if (frame == nullptr || len != kAprSize) return false;
    if (frame[0] != 0xF0u || frame[66] != 0xF7u) return false;
    if (frame[1] != 0x41u || frame[2] != 0x35u) return false;
    if (frame[3] >= 0x10u) return false;
    const bool validFmt = (frame[4] == 0x21u) || (acceptSuperJx && frame[4] == 0x24u);
    if (!validFmt || frame[5] != 0x20u || frame[6] != 0x01u) return false;

    Tone59 tmp{};
    std::memcpy(tmp.data(), frame + 7, kToneSize);
    if (!sanitizeTone59(tmp, sanitizedUnused)) return false;
    out = tmp;
    return true;
}

std::array<uint8_t, JX8PSysex::kAprSize> JX8PSysex::encodeToneApr(const Tone59& tone,
                                                                  uint8_t midiCh0to15) noexcept {
    std::array<uint8_t, kAprSize> out{};
    out[0] = 0xF0u;
    out[1] = 0x41u;
    out[2] = 0x35u;
    out[3] = midiCh0to15 & 0x0Fu;
    out[4] = 0x21u;
    out[5] = 0x20u;
    out[6] = 0x01u;
    for (size_t i = 0; i < kToneSize; ++i) {
        out[7 + i] = isUnusedToneByte(i) ? uint8_t(0x00u) : uint8_t(tone[i] & 0x7Fu);
    }
    out[66] = 0xF7u;
    return out;
}

std::array<uint8_t, JX8PSysex::kPgrSize> JX8PSysex::encodePgr(uint8_t slot0to31,
                                                              uint8_t midiCh0to15,
                                                              uint8_t ext,
                                                              uint8_t fn) noexcept {
    return {
        0xF0u, 0x41u, 0x34u, uint8_t(midiCh0to15 & 0x0Fu),
        0x21u, 0x20u, 0x01u, uint8_t(ext & 0x7Fu),
        uint8_t(slot0to31 & 0x1Fu), uint8_t(fn & 0x7Fu), 0xF7u
    };
}

std::array<uint8_t, 10> JX8PSysex::encodeLevel1Ipr(uint8_t paramIdx0to58, uint8_t val7,
                                                   uint8_t midiCh0to15) noexcept {
    return {
        0xF0u, 0x41u, 0x36u, uint8_t(midiCh0to15 & 0x0Fu),
        0x21u, 0x20u, 0x01u, uint8_t(std::min<uint8_t>(paramIdx0to58, 58)),
        uint8_t(val7 & 0x7Fu), 0xF7u
    };
}

std::array<uint8_t, JX8PSysex::kLevel2AprSize> JX8PSysex::encodeLevel2Apr(const Level2Params& p,
                                                                          uint8_t midiCh0to15) noexcept {
    return {
        0xF0u, 0x41u, 0x35u, uint8_t(midiCh0to15 & 0x0Fu),
        0x21u, 0x30u, 0x01u,
        uint8_t(p.bendRange & 0x7Fu),
        uint8_t(p.portaTime & 0x7Fu),
        uint8_t(p.portaSw & 0x7Fu),
        uint8_t(p.assignMode & 0x7Fu),
        uint8_t(p.aftertouchSelect & 0x7Fu),
        uint8_t(p.bendLfoDepth & 0x7Fu),
        uint8_t(p.unisonDetune & 0x7Fu),
        uint8_t(p.toneNumber & 0x1Fu),
        uint8_t(p.bankNumber & 0x03u),
        0xF7u
    };
}

std::array<uint8_t, 10> JX8PSysex::encodeLevel2Ipr(uint8_t paramIdx0to8, uint8_t val7,
                                                   uint8_t midiCh0to15) noexcept {
    return {
        0xF0u, 0x41u, 0x36u, uint8_t(midiCh0to15 & 0x0Fu),
        0x21u, 0x30u, 0x01u, uint8_t(std::min<uint8_t>(paramIdx0to8, 8)),
        uint8_t(val7 & 0x7Fu), 0xF7u
    };
}

std::vector<uint8_t> JX8PSysex::encodeBank32(const std::array<Tone59, 32>& bank,
                                             uint8_t midiCh0to15) {
    std::vector<uint8_t> out;
    out.reserve(kBank32Size);
    for (uint8_t i = 0; i < 32; ++i) {
        const auto apr = encodeToneApr(bank[i], midiCh0to15);
        const auto pgr = encodePgr(i, midiCh0to15);
        out.insert(out.end(), apr.begin(), apr.end());
        out.insert(out.end(), pgr.begin(), pgr.end());
    }
    return out;
}

ParsedSysex JX8PSysex::parseBuffer(const uint8_t* data, size_t len, bool acceptSuperJx) {
    ParsedSysex res;
    if (data == nullptr || len < 8) return res;

    size_t i = 0;
    while (i < len) {
        if (data[i] != 0xF0u) {
            ++i;
            continue;
        }
        size_t j = i + 1;
        while (j < len && data[j] != 0xF7u) ++j;
        if (j >= len) break;

        const uint8_t* fr = data + i;
        const size_t flen = (j - i) + 1;
        i = j + 1;

        if (flen < 8 || fr[1] != 0x41u) continue;
        const bool validFmt = (fr[4] == 0x21u) || (acceptSuperJx && fr[4] == 0x24u);
        if (!validFmt || fr[6] != 0x01u) continue;

        if (fr[5] == 0x30u) {
            parseLevel2Frame(fr, flen, res);
            continue;
        }
        if (fr[5] != 0x20u) continue;

        if (fr[2] == 0x35u) {
            Tone59 tone{};
            if (decodeToneApr(fr, flen, tone, &res.sanitizedUnusedCount, acceptSuperJx)) {
                res.tones.push_back(tone);
                res.toneSlots.push_back(-1);
                continue;
            }
            ++res.rejectedCount;
            continue;
        }
        if (fr[2] == 0x34u && flen == kPgrSize && !res.toneSlots.empty()) {
            if (fr[7] == 0x00u && fr[9] == 0x02u && fr[8] < 32u) {
                res.toneSlots.back() = int(fr[8]);
            }
            continue;
        }
        if (fr[2] == 0x36u && flen >= 10 && ((flen - 8) % 2) == 0 && !res.tones.empty()) {
            auto& active = res.tones.back();
            for (size_t k = 7; k + 1 < flen - 1; k += 2) {
                const uint8_t pIdx = fr[k];
                const uint8_t pVal = fr[k + 1];
                if (pIdx < kToneSize && pVal < 0x80u && !isUnusedToneByte(pIdx)) {
                    active[pIdx] = pVal;
                }
            }
        }
    }
    return res;
}

std::vector<uint8_t> JX8PSysex::extractSysexFromSmf(const uint8_t* data, size_t len) {
    std::vector<uint8_t> out;
    if (data == nullptr || len < 14) return out;
    if (std::memcmp(data, "MThd", 4) != 0) return out;

    const uint32_t hdrLen = readBe32(data + 4);
    size_t pos = 8 + size_t(hdrLen);
    while (pos + 8 <= len) {
        const bool isTrack = (std::memcmp(data + pos, "MTrk", 4) == 0);
        const uint32_t chunkLen = readBe32(data + pos + 4);
        pos += 8;
        if (pos + size_t(chunkLen) > len) break;
        const size_t trackEnd = pos + size_t(chunkLen);
        if (!isTrack) {
            pos = trackEnd;
            continue;
        }

        uint8_t running = 0;
        while (pos < trackEnd) {
            uint32_t delta = 0;
            if (!readVlq(data, trackEnd, pos, delta) || pos >= trackEnd) break;
            uint8_t status = data[pos];
            if ((status & 0x80u) != 0) {
                ++pos;
                if (status < 0xF0u) running = status;
            }
            if ((status & 0x80u) == 0) {
                status = running;
            }
            if (status == 0xF0u || status == 0xF7u) {
                uint32_t slen = 0;
                if (!readVlq(data, trackEnd, pos, slen) || pos + slen > trackEnd) break;
                if (status == 0xF0u) out.push_back(0xF0u);
                out.insert(out.end(), data + pos, data + pos + slen);
                pos += slen;
                continue;
            }
            if (status == 0xFFu) {
                if (pos >= trackEnd) break;
                ++pos; // meta type
                uint32_t mlen = 0;
                if (!readVlq(data, trackEnd, pos, mlen) || pos + mlen > trackEnd) break;
                pos += mlen;
                continue;
            }
            const uint8_t hi = status & 0xF0u;
            const size_t dataBytes = (hi == 0xC0u || hi == 0xD0u) ? 1u : 2u;
            if (pos + dataBytes > trackEnd) break;
            pos += dataBytes;
        }
        pos = trackEnd;
    }
    return out;
}

ParsedSysex JX8PSysex::parseSmfOrSysex(const uint8_t* data, size_t len, bool acceptSuperJx) {
    if (data != nullptr && len >= 14 && std::memcmp(data, "MThd", 4) == 0) {
        const auto syx = extractSysexFromSmf(data, len);
        return parseBuffer(syx.data(), syx.size(), acceptSuperJx);
    }
    return parseBuffer(data, len, acceptSuperJx);
}

uint64_t JX8PSysex::toneContentHash64(const Tone59& tone) noexcept {
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < kToneSize; ++i) {
        const uint8_t b = isUnusedToneByte(i) ? uint8_t(0x00u) : uint8_t(tone[i] & 0x7Fu);
        h = fnv1a64Update(h, b);
    }
    return h;
}

uint64_t JX8PSysex::toneSynthHash64(const Tone59& tone) noexcept {
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 11; i < kToneSize; ++i) {
        if (isUnusedToneByte(i)) continue;
        h = fnv1a64Update(h, uint8_t(tone[i] & 0x7Fu));
    }
    return h;
}

std::string JX8PSysex::toneNameString(const Tone59& tone) {
    char buf[11]{};
    for (size_t i = 0; i < 10; ++i) {
        const uint8_t c = tone[i] & 0x7Fu;
        buf[i] = (c >= 0x20u && c <= 0x7Eu) ? char(c) : ' ';
    }
    size_t end = 10;
    while (end > 0 && buf[end - 1] == ' ') --end;
    size_t start = 0;
    while (start < end && buf[start] == ' ') ++start;
    return std::string(buf + start, end - start);
}

void JX8PSysex::setToneName(Tone59& tone, const std::string& name) noexcept {
    for (size_t i = 0; i < 10; ++i) {
        if (i < name.size()) {
            const uint8_t c = static_cast<uint8_t>(name[i]) & 0x7Fu;
            tone[i] = (c >= 0x20u && c <= 0x7Eu) ? c : uint8_t(' ');
            continue;
        }
        tone[i] = uint8_t(' ');
    }
}

Tone59 JX8PSysex::makeInitTone() noexcept {
    Tone59 t{};
    setToneName(t, "INIT TONE ");
    t[11] = 48;  // DCO1 8'
    t[12] = 112; // DCO1 Saw
    t[13] = 64;  // DCO1 Tune 0
    t[14] = 0;   // DCO1 LFO
    t[15] = 0;   // DCO1 ENV
    t[16] = 48;  // DCO2 8'
    t[17] = 112; // DCO2 Saw
    t[18] = 16;  // XMOD OFF
    t[19] = 64;  // DCO2 Tune 0
    t[20] = 68;  // DCO2 Fine slight detune
    t[21] = 0;   // DCO2 LFO
    t[22] = 0;   // DCO2 ENV
    t[26] = 16;  // DCO Dynamics OFF
    t[27] = 112; // DCO Env Mode ENV-1 Normal
    t[28] = 100; // Mix DCO1
    t[29] = 100; // Mix DCO2
    t[30] = 0;   // Mix ENV
    t[31] = 16;  // Mix Dynamics OFF
    t[32] = 112; // Mix Env Mode ENV-1 Normal
    t[33] = 16;  // HPF 0
    t[34] = 96;  // VCF Cutoff
    t[35] = 16;  // VCF Resonance
    t[36] = 0;   // VCF LFO
    t[37] = 64;  // VCF ENV
    t[38] = 64;  // VCF Key Follow
    t[39] = 48;  // VCF Dynamics 1
    t[40] = 112; // VCF Env Mode ENV-1 Normal
    t[41] = 110; // VCA Level
    t[42] = 48;  // VCA Dynamics 1
    t[43] = 48;  // Chorus I
    t[44] = 96;  // LFO Sine
    t[45] = 16;  // LFO Delay
    t[46] = 52;  // LFO Rate
    t[47] = 8;   // ENV1 A
    t[48] = 48;  // ENV1 D
    t[49] = 96;  // ENV1 S
    t[50] = 32;  // ENV1 R
    t[51] = 16;  // ENV1 Key Follow OFF
    t[52] = 4;   // ENV2 A
    t[53] = 48;  // ENV2 D
    t[54] = 104; // ENV2 S
    t[55] = 36;  // ENV2 R
    t[56] = 16;  // ENV2 Key Follow OFF
    t[58] = 96;  // VCA Mode ENV-2
    return t;
}

} // namespace jx8p
