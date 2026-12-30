/* SPDX-License-Identifier: MPL-2.0 */
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Jx8pPresetData.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#include <immintrin.h>
#endif

namespace {

constexpr const char* kAlanMBankId = "alan_m_bank_a";

const BundledPresetBank* findBundledBank(const std::vector<BundledPresetBank>& banks, const char* id) {
    for (const auto& b : banks) {
        if (b.id == id) return &b;
    }
    return nullptr;
}

template <size_t N>
void copyCString(char (&dst)[N], const char* src) noexcept {
    if (src == nullptr) {
        dst[0] = '\0';
        return;
    }
    const size_t n = std::min(std::strlen(src), N - 1);
    std::memcpy(dst, src, n);
    dst[n] = '\0';
}

void setParamSynced(juce::AudioProcessorValueTreeState& apvts, const juce::String& id, float plainVal) {
    auto* p = apvts.getParameter(id);
    if (p == nullptr) return;
    p->setValueNotifyingHost(p->convertTo0to1(plainVal));
}

bool isValidCpuARom(const uint8_t* d, size_t n) noexcept {
    return jx8p::JX8PBoard::isValidCpuARom(d, n);
}

bool isValidCpuBRom(const uint8_t* d, size_t n) noexcept {
    return jx8p::JX8PBoard::isValidCpuBRom(d, n);
}

juce::String inferNativeCategory(const juce::String& name) {
    const auto u = name.toUpperCase();
    if (u.contains("PIANO") || u.contains("CLAV") || u.contains("ORGAN") || u.contains("TINE") || u.contains("ELEC") || u.contains("HARPSI"))
        return "Keys";
    if (u.contains("BASS") || u.contains("UPRITE") || u.contains("SLAP"))
        return "Bass";
    if (u.contains("BRASS") || u.contains("HORN") || u.contains("TRUMP") || u.contains("FLUTE") || u.contains("WIND") || u.contains("SAX") || u.contains("OBOE"))
        return "Brass";
    if (u.contains("STRING") || u.contains("BOW") || u.contains("CELLO") || u.contains("VIOL") || u.contains("CHOIR") || u.contains("VOX") || u.contains("ORCH"))
        return "Strings";
    if (u.contains("LEAD") || u.contains("SOLO") || u.contains("SYNC"))
        return "Lead";
    if (u.contains("BELL") || u.contains("VIBE") || u.contains("MARIMB") || u.contains("GUIT") || u.contains("HARP") || u.contains("KOTO") || u.contains("PLUCK") || u.contains("KALIMB"))
        return "Pluck";
    if (u.contains("DRUM") || u.contains("PERC") || u.contains("TIMP") || u.contains("GONG") || u.contains("SNARE") || u.contains("KICK"))
        return "Percussion/Drum";
    if (u.contains("JET") || u.contains("FX") || u.contains("STORM") || u.contains("SPACE") || u.contains("LASER") || u.contains("NOISE") || u.contains("PSYCHO") || u.contains("SCI"))
        return "FX";
    if (u.contains("PAD") || u.contains("SOUND") || u.contains("SWEEP") || u.contains("WARM") || u.contains("POLY") || u.contains("ATMOS") || u.contains("OPEN"))
        return "Pad";
    return {};
}

bool isPerformanceOrSystemParam(const juce::String& id) {
    return id == "master_volume" || id == "turbo_midi" || id == "porta_time"
        || id == "edit_slider" || id == "aftertouch" || id == "master_tune"
        || id == "bend_range" || id == "porta_on" || id == "key_assign_mode"
        || id == "aftertouch_mode";
}

} // namespace

juce::String OpenJX8PProcessor::pg800ParamIdFor(uint8_t paramIndex) {
    const int idx = jx8p::findToneSpecIndexByParam(paramIndex);
    if (idx < 0) return {};
    return jx8p::toneParamSpecs()[size_t(idx)].apvtsId;
}

juce::AudioProcessorValueTreeState::ParameterLayout OpenJX8PProcessor::createParameterLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    auto pctFmt = [](float v, int) { return juce::String(juce::roundToInt(v * 100.0f)) + "%"; };
    auto pctParse100 = [](const juce::String& s) {
        return std::clamp(s.trim().trimCharactersAtEnd(" %").getFloatValue() * 0.01f, 0.0f, 1.0f);
    };
    auto pctParse150 = [](const juce::String& s) {
        return std::clamp(s.trim().trimCharactersAtEnd(" %").getFloatValue() * 0.01f, 0.0f, 1.5f);
    };

    auto perf = std::make_unique<juce::AudioProcessorParameterGroup>("perf", "Master & Performance", "|");
    perf->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "master_volume", 1 }, "Master Volume",
        juce::NormalisableRange<float>(0.0f, 1.5f, 0.01f), 1.0f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction(pctFmt)
            .withValueFromStringFunction(pctParse150)));
    perf->addChild(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ "turbo_midi", 1 }, "Low-Latency Serial", true));
    perf->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "porta_time", 1 }, "Portamento Time",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.004f), 0.0f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction(pctFmt)
            .withValueFromStringFunction(pctParse100)));
    perf->addChild(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ "porta_on", 1 }, "Portamento Switch", false));
    perf->addChild(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ "bend_range", 1 }, "Bend Range",
        juce::StringArray{ "2 ST", "3 ST", "4 ST", "7 ST" }, 0));
    perf->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "edit_slider", 1 }, "Edit Slider",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.004f), 0.5f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction(pctFmt)
            .withValueFromStringFunction(pctParse100)));
    perf->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "aftertouch", 1 }, "Aftertouch Depth",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.005f), 0.0f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction(pctFmt)
            .withValueFromStringFunction(pctParse100)));
    perf->addChild(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ "key_assign_mode", 1 }, "Key Assign Mode",
        juce::StringArray{ "POLY 1", "UNISON 1", "SOLO 1", "POLY 2", "UNISON 2", "SOLO 2" }, 0));
    perf->addChild(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ "aftertouch_mode", 1 }, "Aftertouch Mode",
        juce::StringArray{ "OFF", "VIBRATO", "BRILLIANCE", "VOLUME" }, 0));
    perf->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{ "bend_lfo_depth", 1 }, "Bend LFO Depth", 0, 127, 40));
    perf->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{ "unison_detune", 1 }, "Unison Detune", 0, 127, 12));
    juce::NormalisableRange<float> tuneRange(436.0f, 448.0f, 0.1f);
    tuneRange.setSkewForCentre(440.0f);
    perf->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "master_tune", 1 }, "Master Tune",
        tuneRange, 440.0f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) {
                return juce::String(v, 1) + " Hz";
            })
            .withValueFromStringFunction([](const juce::String& s) {
                return std::clamp(s.trim().trimCharactersAtEnd(" Hzhz").getFloatValue(), 436.0f, 448.0f);
            })));
    layout.add(std::move(perf));

    // All 44 active JX-8P / PG-800 Tone parameters with authentic Manual formatting and round-trip parsing.
    auto pgGroup = std::make_unique<juce::AudioProcessorParameterGroup>("pg800", "PG-800 Programmer", "|");
    for (const auto& sp : jx8p::toneParamSpecs()) {
        pgGroup->addChild(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID{ sp.apvtsId, 1 }, sp.fullName, 0, 127, sp.defaultVal7,
            juce::AudioParameterIntAttributes()
                .withStringFromValueFunction([sp](int v, int) {
                    return juce::String(jx8p::formatToneParamValue(sp, v));
                })
                .withValueFromStringFunction([sp](const juce::String& s) {
                    const auto t = s.trim();
                    if (sp.numSteps >= 2) {
                        for (int st = 0; st < sp.numSteps; ++st) {
                            if (t.equalsIgnoreCase(sp.stepLabels[size_t(st)]))
                                return int(jx8p::encodeDiscreteStep(sp, st));
                        }
                        return std::clamp(t.getIntValue(), 0, 127);
                    }
                    int firstMatch = -1;
                    int lastMatch = -1;
                    for (int v = 0; v <= 127; ++v) {
                        if (juce::String(jx8p::formatToneParamValue(sp, v)).equalsIgnoreCase(t)) {
                            if (firstMatch < 0) firstMatch = v;
                            lastMatch = v;
                        }
                    }
                    if (firstMatch >= 0) {
                        if (firstMatch == 0) return 0;
                        if (lastMatch == 127) return 127;
                        return (firstMatch + lastMatch + 1) / 2;
                    }
                    const int n = t.getIntValue();
                    if (sp.paramIndex == 2 || sp.paramIndex == 8) {
                        const int semi = std::clamp(n, -12, 12);
                        return std::clamp(int(std::lround(((double(semi) + 12.0) / 24.0) * 127.0)), 0, 127);
                    }
                    if (sp.paramIndex == 9) {
                        const int cents = std::clamp(n, -50, 50);
                        return std::clamp(int(std::lround(((double(cents) + 50.0) / 100.0) * 127.0)), 0, 127);
                    }
                    const int disp = std::clamp(n, 0, 99);
                    for (int v = 0; v <= 127; ++v) {
                        if (((v * 100) >> 7) == disp)
                            return v;
                    }
                    return 127;
                })));
    }
    layout.add(std::move(pgGroup));
    layout.add(suite::createAnalogUnisonParamGroup());
    return layout;
}

void OpenJX8PProcessor::loadBundledPresetBanks() {
    bundledBanks_.clear();
    auto loadOne = [&](const char* id, const char* name, suite::BankKind kind,
                       const char* raw, int rawLen) {
        BundledPresetBank bank;
        bank.id = id;
        bank.name = name;
        bank.kind = kind;
        if (raw != nullptr && rawLen > 0) {
            const auto parsed = jx8p::JX8PSysex::parseBuffer(
                reinterpret_cast<const uint8_t*>(raw), size_t(rawLen), true);
            bank.tones = parsed.tones;
        }
        bundledBanks_.push_back(std::move(bank));
    };

    loadOne("preset_a", "Factory Preset A", suite::BankKind::Factory,
            Jx8pPresetData::jx8p_factory_preset_a_syx, Jx8pPresetData::jx8p_factory_preset_a_syxSize);
    loadOne("preset_b", "Factory Preset B", suite::BankKind::Factory,
            Jx8pPresetData::jx8p_factory_preset_b_syx, Jx8pPresetData::jx8p_factory_preset_b_syxSize);
    loadOne("internal", "Factory Internal", suite::BankKind::HardwareRom,
            Jx8pPresetData::jx8p_factory_internal_syx, Jx8pPresetData::jx8p_factory_internal_syxSize);
    loadOne("mschreier", "Marc Schreier", suite::BankKind::Factory,
            Jx8pPresetData::jx8p_mschreier_collection_syx, Jx8pPresetData::jx8p_mschreier_collection_syxSize);
    loadOne("rcl9", "RCL9 Vintage", suite::BankKind::Factory,
            Jx8pPresetData::jx8p_rcl9_vintage_collection_syx, Jx8pPresetData::jx8p_rcl9_vintage_collection_syxSize);
    loadOne(kAlanMBankId, "Alan M Bank A", suite::BankKind::Factory,
            Jx8pPresetData::Alan_M_JX8P_Bank_A_syx, Jx8pPresetData::Alan_M_JX8P_Bank_A_syxSize);

    // Seed Internal SRAM (I 1..32) from Factory Internal and M-16C Cartridge (C 1..32) from Alan M Bank A.
    const auto initTone = jx8p::JX8PSysex::makeInitTone();
    internalSramTones_.fill(initTone);
    cartSramTones_.fill(initTone);

    if (bundledBanks_.size() >= 3) {
        const auto& intTones = bundledBanks_[2].tones;
        for (size_t i = 0; i < 32 && i < intTones.size(); ++i) internalSramTones_[i] = intTones[i];
    }
    if (const auto* alanBank = findBundledBank(bundledBanks_, kAlanMBankId)) {
        for (size_t i = 0; i < 32 && i < alanBank->tones.size(); ++i) cartSramTones_[i] = alanBank->tones[i];
    }
}

bool OpenJX8PProcessor::seedAlanMCartridgeLocked() {
    const auto* alanBank = findBundledBank(bundledBanks_, kAlanMBankId);
    if (!board_.hasRoms() || alanBank == nullptr || alanBank->tones.empty()) return false;
    // Preserve M-16C header bytes 0x000..0x09F while seeding the 32 tone slots.
    auto cart = board_.cartRam();
    for (size_t i = 0; i < 32 && i < alanBank->tones.size(); ++i)
        std::memcpy(cart.data() + 0x0A0 + i * 59, alanBank->tones[i].data(), 59);
    forEachBoardLocked([&](auto& b) { b.loadCartRam(cart.data(), cart.size()); });
    return true;
}

OpenJX8PProcessor::OpenJX8PProcessor()
    : AudioProcessor(BusesProperties()
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMS", createParameterLayout()),
      boards_{ std::make_unique<jx8p::JX8PBoard>(), std::make_unique<jx8p::JX8PBoard>(),
               std::make_unique<jx8p::JX8PBoard>(), std::make_unique<jx8p::JX8PBoard>() },
      board_(*boards_[0]) {
    (void)suite::StandaloneAudioBridge::instance();
    mappedNoteForInput_.fill(-1);
    clearHwVoiceRoutingLocked();
    for (int b = 1; b < kHwBoardCount; ++b) boards_[size_t(b)]->analogMut().seedBankVariance(b);
    const auto& specs = jx8p::toneParamSpecs();
    ccMasterVol_ = midiCc_.findEntry("master_volume");
    ccTurboMidi_ = midiCc_.findEntry("turbo_midi");
    ccPortaTime_ = midiCc_.findEntry("porta_time");
    ccEditSlider_ = midiCc_.findEntry("edit_slider");
    ccAftertouch_ = midiCc_.findEntry("aftertouch");
    ccBendRange_ = midiCc_.findEntry("bend_range");
    ccPortaOn_ = midiCc_.findEntry("porta_on");
    ccKeyAssign_ = midiCc_.findEntry("key_assign_mode");
    ccAtMode_ = midiCc_.findEntry("aftertouch_mode");
    ccBendLfo_ = midiCc_.findEntry("bend_lfo_depth");
    ccUniDetune_ = midiCc_.findEntry("unison_detune");
    ccMasterTune_ = midiCc_.findEntry("master_tune");
    ccUnisonOn_ = midiCc_.findEntry(suite::kParamUnisonOn);
    ccUnisonModel_ = midiCc_.findEntry(suite::kParamUnisonModel);
    ccUnisonVoices_ = midiCc_.findEntry(suite::kParamUnisonVoices);
    ccUnisonDetune_ = midiCc_.findEntry(suite::kParamUnisonDetune);
    ccUnisonSpread_ = midiCc_.findEntry(suite::kParamUnisonSpread);
    ccUnisonBody_ = midiCc_.findEntry(suite::kParamUnisonBody);
    ccUnisonVintage_ = midiCc_.findEntry(suite::kParamUnisonVintage);
    for (size_t i = 0; i < specs.size(); ++i) {
        lastToneVal_[i] = specs[i].defaultVal7;
        ccTone_[i] = midiCc_.findEntry(specs[i].apvtsId);
    }

    userBanksRoot_ = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                         .getChildFile("Alan Marcero")
                         .getChildFile("OpenAM-JX8P")
                         .getChildFile("UserBanks");
    if (wrapperType != wrapperType_Undefined) {
        extSettings_.loadDefaults("OpenAM-JX8P");
        patchManager_.loadDatabase();
    }
    rtSettings_.publish(extSettings_.rt);

    loadBundledPresetBanks();

    // Cold-boot standalone silicon with Alan M Bank A slot 0 ("  C01 BA JP08 02").
    const auto* alanBank = findBundledBank(bundledBanks_, kAlanMBankId);
    jx8p::Tone59 bootTone = jx8p::JX8PSysex::makeInitTone();
    if (alanBank != nullptr && !alanBank->tones.empty()) {
        bootTone = alanBank->tones[0];
    }
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        standalone_.loadTone59(bootTone, 0, 0);
        forEachBoardLocked([&](auto& b) { b.restoreEditTone59(bootTone); });
        activeBankId_ = kAlanMBankId;
        activeBankName_ = "Alan M Bank A";
        activeBankSlot_ = 0;
        activePatchUri_ = "alan_m_bank_a::01";
    }

    autoDiscoverAndLoadRoms();

    ApvtsSyncBundle bundle;
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        if (seedAlanMCartridgeLocked()) {
            forEachBoardLocked([](auto& b) { b.selectCartridgeSlot(0); });
            activeBankId_ = kAlanMBankId;
            activeBankName_ = "Alan M Bank A";
            activeBankSlot_ = 0;
            activePatchUri_ = "alan_m_bank_a::01";
        }
        bundle = captureEngineToApvtsLocked();
        refreshSnapshotLocked();
    }
    applyApvtsBundleUnlocked(bundle, false);

    lastSavedBlock_ = capturePatchStateBlock();
    abSlots_.captureCurrentIntoActive(lastSavedBlock_);
    undo_.reset(lastSavedBlock_);
    rebuildPatchManagerBanks();
    lastSession_.initialize();
}

OpenJX8PProcessor::~OpenJX8PProcessor() {
    lastSession_.shutdown();
}

void OpenJX8PProcessor::setTestStorageRoot(const juce::File& rootDir) {
    rootDir.createDirectory();
    userBanksRoot_ = rootDir.getChildFile("UserBanks");
    userBanksRoot_.createDirectory();
    patchManager_.setDatabaseFile(rootDir.getChildFile("patch-db.json"));
    rebuildPatchManagerBanks();
}

bool OpenJX8PProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void OpenJX8PProcessor::prepareToPlay(double sampleRate, int) {
    int latency = 0;
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        sampleRate_ = std::max(8000.0, sampleRate);
        forEachBoardLocked([&](auto& b) { b.setSampleRate(sampleRate_); });
        standalone_.setSampleRate(sampleRate_);
        unisonEnsemble_.prepare(sampleRate_);
        safetyLimiter_.prepare(sampleRate_);
        const auto mode = suite::SafetyLimiter::effectiveMode(extSettings_.rt.limiterMode, extSettings_.rt.zeroLatencyMode);
        safetyLimiter_.setMode(mode);
        safetyLimiter_.setMasterVolumeDb(0.0f);
        latency = suite::SafetyLimiter::latencyForMode(mode);
        midiOutFramer_.reset();
        midiClockPhase_ = 0.0;
        hostWasPlaying_ = false;
    }
    deferredMidi_.ensureSize(4096);
    setLatencySamples(latency);
}

void OpenJX8PProcessor::releaseResources() {
    std::lock_guard<std::mutex> lock(boardMutex_);
    unisonEnsemble_.reset();
}

void OpenJX8PProcessor::reset() {
    std::lock_guard<std::mutex> lock(boardMutex_);
    pendingEditTapHead_ = 0;
    pendingEditTapCount_ = 0;
    pendingEditTapWaitMs_ = 0.0;
    sendPanicLocked();
    unisonEnsemble_.reset();
    safetyLimiter_.reset();
    midiOutFramer_.reset();
}

void OpenJX8PProcessor::enqueueCmd(const UiCmd& cmd) noexcept {
    if (uiCmdFifo_.push(cmd)) return;
    // Drain a full queue under the lock: a dropped key-up would leave the note stuck.
    std::lock_guard<std::mutex> lock(boardMutex_);
    drainUiCommandsLocked();
    (void)uiCmdFifo_.push(cmd);
}

void OpenJX8PProcessor::applyStandalonePanelButtonLocked(jx8p::JX8PBoard::Button btn, bool down) {
    if (!down) return;
    const int id = static_cast<int>(btn);
    if (id >= 0 && id < 32) {
        const uint8_t bank = standalone_.getActiveBank();
        jx8p::Tone59 chosen = standalone_.currentTone();
        if (bank == 0) {
            const auto* alanBank = (activeBankId_ == kAlanMBankId)
                ? findBundledBank(bundledBanks_, kAlanMBankId) : nullptr;
            chosen = cartSramTones_[size_t(id)];
            activeBankId_ = "cartridge";
            activeBankName_ = "M-16C Cartridge";
            if (alanBank != nullptr && size_t(id) < alanBank->tones.size()) {
                chosen = alanBank->tones[size_t(id)];
                activeBankId_ = kAlanMBankId;
                activeBankName_ = "Alan M Bank A";
            }
        }
        if (bank == 1) {
            chosen = internalSramTones_[size_t(id)];
            activeBankId_ = "internal";
            activeBankName_ = "Factory Internal";
        }
        if (bank == 2 && !bundledBanks_.empty() && size_t(id) < bundledBanks_[0].tones.size()) {
            chosen = bundledBanks_[0].tones[size_t(id)];
            activeBankId_ = "preset_a";
            activeBankName_ = "Factory Preset A";
        }
        if (bank == 3 && bundledBanks_.size() > 1 && size_t(id) < bundledBanks_[1].tones.size()) {
            chosen = bundledBanks_[1].tones[size_t(id)];
            activeBankId_ = "preset_b";
            activeBankName_ = "Factory Preset B";
        }
        activeBankSlot_ = id;
        activePatchUri_ = activeBankId_ + "::" + juce::String::formatted("%02d", id + 1);
        standalone_.loadTone59(chosen, bank, uint8_t(id));
        forEachBoardLocked([&](auto& b) { b.restoreEditTone59(chosen); });
        const auto& specs = jx8p::toneParamSpecs();
        for (size_t i = 0; i < specs.size(); ++i)
            lastToneVal_[i] = standalone_.getToneParam(specs[i].paramIndex);
        patchDirty_.store(false, std::memory_order_relaxed);
        return;
    }

    if (btn == jx8p::JX8PBoard::Button::Preset) {
        const uint8_t nextBank = (standalone_.getActiveBank() == 2) ? uint8_t(3) : uint8_t(2);
        const uint8_t slot = standalone_.getActiveToneNum() & 0x1Fu;
        const size_t bankVecIdx = (nextBank == 2) ? 0u : 1u;
        if (bankVecIdx < bundledBanks_.size() && slot < bundledBanks_[bankVecIdx].tones.size()) {
            const auto& tone = bundledBanks_[bankVecIdx].tones[slot];
            standalone_.loadTone59(tone, nextBank, slot);
            forEachBoardLocked([&](auto& b) { b.restoreEditTone59(tone); });
            activeBankId_ = bundledBanks_[bankVecIdx].id;
            activeBankName_ = bundledBanks_[bankVecIdx].name;
            activeBankSlot_ = int(slot);
            activePatchUri_ = activeBankId_ + "::" + juce::String::formatted("%02d", int(slot) + 1);
        }
        return;
    }
    if (btn == jx8p::JX8PBoard::Button::Internal) {
        const uint8_t slot = standalone_.getActiveToneNum() & 0x1Fu;
        standalone_.loadTone59(internalSramTones_[slot], 1, slot);
        forEachBoardLocked([&](auto& b) { b.restoreEditTone59(internalSramTones_[slot]); });
        activeBankId_ = "internal";
        activeBankName_ = "Factory Internal";
        activeBankSlot_ = int(slot);
        activePatchUri_ = "internal::" + juce::String::formatted("%02d", int(slot) + 1);
        return;
    }
    if (btn == jx8p::JX8PBoard::Button::Cartridge) {
        if (!board_.getCartridgeInserted()) {
            setToastLocked("No M-16C Cartridge Inserted", 2.0);
            return;
        }
        const uint8_t slot = standalone_.getActiveToneNum() & 0x1Fu;
        standalone_.loadTone59(cartSramTones_[slot], 0, slot);
        forEachBoardLocked([&](auto& b) { b.restoreEditTone59(cartSramTones_[slot]); });
        activeBankId_ = "cartridge";
        activeBankName_ = "M-16C Cartridge";
        activeBankSlot_ = int(slot);
        activePatchUri_ = "cartridge::" + juce::String::formatted("%02d", int(slot) + 1);
        return;
    }
    if (btn == jx8p::JX8PBoard::Button::Poly) {
        const int cur = standalone_.getKeyAssignMode();
        standalone_.setKeyAssignMode(cur == 0 ? 3 : 0);
        return;
    }
    if (btn == jx8p::JX8PBoard::Button::Unison) {
        const int cur = standalone_.getKeyAssignMode();
        standalone_.setKeyAssignMode(cur == 1 ? 4 : 1);
        return;
    }
    if (btn == jx8p::JX8PBoard::Button::Solo) {
        const int cur = standalone_.getKeyAssignMode();
        standalone_.setKeyAssignMode(cur == 2 ? 5 : 2);
        return;
    }
    if (btn == jx8p::JX8PBoard::Button::AtVibrato) {
        standalone_.setAftertouchMode(standalone_.getAftertouchMode() == 1 ? 0 : 1);
        return;
    }
    if (btn == jx8p::JX8PBoard::Button::AtBrilliance) {
        standalone_.setAftertouchMode(standalone_.getAftertouchMode() == 2 ? 0 : 2);
        return;
    }
    if (btn == jx8p::JX8PBoard::Button::AtVolume) {
        standalone_.setAftertouchMode(standalone_.getAftertouchMode() == 3 ? 0 : 3);
        return;
    }
    if (btn == jx8p::JX8PBoard::Button::Edit) {
        const uint8_t next = (standalone_.getEditMode() == 7) ? uint8_t(0) : uint8_t(7);
        standalone_.setEditMode(next, standalone_.getEditParamIndex());
        return;
    }
    if (btn == jx8p::JX8PBoard::Button::MasterTune) {
        standalone_.setEditMode(standalone_.getEditMode() == 4 ? uint8_t(0) : uint8_t(4), 0);
        return;
    }
    if (btn == jx8p::JX8PBoard::Button::Midi) {
        standalone_.setEditMode(standalone_.getEditMode() == 5 ? uint8_t(0) : uint8_t(5), 0);
        return;
    }
    if (btn == jx8p::JX8PBoard::Button::Name) {
        standalone_.setEditMode(standalone_.getEditMode() == 6 ? uint8_t(0) : uint8_t(6), 0);
        return;
    }
    if (btn == jx8p::JX8PBoard::Button::Write) {
        const uint8_t slot = standalone_.getActiveToneNum() & 0x1Fu;
        if (standalone_.getActiveBank() == 0 && board_.getCartridgeInserted() && !board_.getCartridgeProtect()) {
            cartSramTones_[slot] = standalone_.currentTone();
            setToastLocked("Saved Tone to M-16C C" + juce::String(int(slot) + 1), 2.5);
            return;
        }
        if (!board_.getInternalProtect()) {
            internalSramTones_[slot] = standalone_.currentTone();
            setToastLocked("Saved Tone to Internal I" + juce::String(int(slot) + 1), 2.5);
            return;
        }
        setToastLocked("Memory Protect is ON", 2.0);
        return;
    }
    if (btn == jx8p::JX8PBoard::Button::ChainDown || btn == jx8p::JX8PBoard::Button::ChainUp) {
        const int delta = (btn == jx8p::JX8PBoard::Button::ChainUp) ? 1 : -1;
        const int nextSlot = (int(standalone_.getActiveToneNum()) + delta + 32) % 32;
        applyStandalonePanelButtonLocked(static_cast<jx8p::JX8PBoard::Button>(nextSlot), true);
    }
}

void OpenJX8PProcessor::clearHwVoiceRoutingLocked() noexcept {
    hwNoteBoard_.fill(-1);
    hwNoteHeld_.fill(false);
    hwNoteSustained_.fill(false);
    hwBoardNoteCount_.fill(0);
    hwBoardSyncSamples_.fill(0);
    hwStealRobin_ = 0;
    hwHoldPedal_ = false;
}

void OpenJX8PProcessor::wakeExpansionBoardsLocked(double ms) noexcept {
    if (!board_.hasRoms()) return;
    const int samps = int(std::lround(ms * 0.001 * std::max(8000.0, sampleRate_)));
    for (int b = 1; b < kHwBoardCount; ++b) {
        hwBoardSyncSamples_[size_t(b)] = std::max(hwBoardSyncSamples_[size_t(b)], samps);
    }
}

bool OpenJX8PProcessor::shouldStepExpansionBoardLocked(int boardIdx) const noexcept {
    if (boardIdx <= 0 || boardIdx >= kHwBoardCount) return false;
    const size_t idx = size_t(boardIdx);
    return hwBoardNoteCount_[idx] > 0
        || hwBoardSyncSamples_[idx] > 0
        || boards_[idx]->hasPendingControlWork()
        || boards_[idx]->hasActiveVoiceAudio();
}

int OpenJX8PProcessor::chooseHwBoardForNoteOnLocked(bool isUnison, int maxBoards) noexcept {
    const int numBoards = std::clamp(maxBoards, 1, kHwBoardCount);
    const int cap = isUnison ? 3 : kHwVoicesPerBoard;
    const int voicesPerNote = isUnison ? 2 : 1;

    auto boardLoad = [&](int b) noexcept -> int {
        int activeAnalog = 0;
        const auto& an = boards_[size_t(b)]->analog();
        for (int v = 0; v < kHwVoicesPerBoard; ++v) {
            if (an.getShChannel(uint8_t(0xE0 + v)) > 0) ++activeAnalog;
        }
        const int analogNotes = (activeAnalog + voicesPerNote - 1) / voicesPerNote;
        return std::max(hwBoardNoteCount_[size_t(b)], analogNotes);
    };

    // Pack board 0 first so <=6 voices keep boards 1..3 asleep; spill across 1..3 up to 24 voices.
    for (int b = 0; b < numBoards; ++b) {
        if (boardLoad(b) < cap) return b;
    }

    int bestBoard = hwStealRobin_ % numBoards;
    int bestHeld = hwBoardNoteCount_[size_t(bestBoard)];
    for (int step = 1; step < numBoards; ++step) {
        const int b = (hwStealRobin_ + step) % numBoards;
        if (hwBoardNoteCount_[size_t(b)] < bestHeld) {
            bestHeld = hwBoardNoteCount_[size_t(b)];
            bestBoard = b;
        }
    }
    hwStealRobin_ = (bestBoard + 1) % numBoards;
    return bestBoard;
}

void OpenJX8PProcessor::routeHwNoteOnLocked(uint8_t statusByte, int note, uint8_t vel,
                                            bool isLocalKey, int polyLimit) {
    const int n = std::clamp(note, 0, 127);
    const int keyAssign = jx8p::keyAssignHwCodeToIndex(board_.getKeyAssignMode());
    const bool isSolo = (keyAssign == 2 || keyAssign == 5);
    const bool isUnison = (keyAssign == 1 || keyAssign == 4);

    int targetBoard = 0;
    if (!isSolo) {
        const int existing = int(hwNoteBoard_[size_t(n)]);
        if (existing >= 0 && existing < kHwBoardCount) {
            targetBoard = existing;
        }
        if (existing < 0 || existing >= kHwBoardCount) {
            const int effVoices = (polyLimit > 0) ? std::clamp(polyLimit, 1, kTotalVoices) : kTotalVoices;
            const int maxBoards = std::clamp((effVoices + kHwVoicesPerBoard - 1) / kHwVoicesPerBoard, 1, kHwBoardCount);
            targetBoard = chooseHwBoardForNoteOnLocked(isUnison, maxBoards);
            hwNoteBoard_[size_t(n)] = int8_t(targetBoard);
            ++hwBoardNoteCount_[size_t(targetBoard)];
        }
        hwNoteHeld_[size_t(n)] = true;
        hwNoteSustained_[size_t(n)] = false;
    }

    if (isLocalKey && targetBoard == 0) {
        boards_[0]->setLocalKey(n, int(vel));
        return;
    }
    const uint8_t msg[3] = { statusByte, uint8_t(n & 0x7F), vel };
    boards_[size_t(targetBoard)]->sendMidiBytes(msg, 3);
    if (targetBoard > 0) {
        const int wakeSamps = int(std::lround(0.080 * std::max(8000.0, sampleRate_)));
        hwBoardSyncSamples_[size_t(targetBoard)] = std::max(hwBoardSyncSamples_[size_t(targetBoard)], wakeSamps);
    }
}

void OpenJX8PProcessor::routeHwNoteOffLocked(uint8_t statusByte, int note, uint8_t vel, bool isLocalKey) {
    const int n = std::clamp(note, 0, 127);
    const int keyAssign = jx8p::keyAssignHwCodeToIndex(board_.getKeyAssignMode());
    const bool isSolo = (keyAssign == 2 || keyAssign == 5);
    const int assigned = int(hwNoteBoard_[size_t(n)]);
    const int targetBoard = (!isSolo && assigned >= 0 && assigned < kHwBoardCount) ? assigned : 0;

    auto sendOffTo = [&](int b) {
        if (isLocalKey && b == 0) {
            boards_[0]->setLocalKey(n, 0);
            return;
        }
        const uint8_t msg[3] = { statusByte, uint8_t(n & 0x7F), vel };
        boards_[size_t(b)]->sendMidiBytes(msg, 3);
        if (b > 0) {
            const int wakeSamps = int(std::lround(0.080 * std::max(8000.0, sampleRate_)));
            hwBoardSyncSamples_[size_t(b)] = std::max(hwBoardSyncSamples_[size_t(b)], wakeSamps);
        }
    };

    sendOffTo(targetBoard);
    if (isSolo && assigned > 0 && assigned < kHwBoardCount) sendOffTo(assigned);

    if (assigned >= 0 && assigned < kHwBoardCount) {
        hwNoteHeld_[size_t(n)] = false;
        if (hwHoldPedal_ && !isSolo) {
            hwNoteSustained_[size_t(n)] = true;
            return;
        }
        hwNoteSustained_[size_t(n)] = false;
        hwNoteBoard_[size_t(n)] = -1;
        hwBoardNoteCount_[size_t(assigned)] = std::max(0, hwBoardNoteCount_[size_t(assigned)] - 1);
    }
}

void OpenJX8PProcessor::releaseHwSustainedNotesLocked() {
    for (int n = 0; n < 128; ++n) {
        if (!hwNoteSustained_[size_t(n)]) continue;
        const int b = int(hwNoteBoard_[size_t(n)]);
        hwNoteSustained_[size_t(n)] = false;
        hwNoteBoard_[size_t(n)] = -1;
        if (b >= 0 && b < kHwBoardCount) {
            hwBoardNoteCount_[size_t(b)] = std::max(0, hwBoardNoteCount_[size_t(b)] - 1);
        }
    }
}

void OpenJX8PProcessor::releaseExpansionBoardNotesLocked() {
    if (!board_.hasRoms()) return;
    const int basicCh = board_.getBasicMidiChannel();
    const int wakeSamps = int(std::lround(0.080 * std::max(8000.0, sampleRate_)));
    for (int n = 0; n < 128; ++n) {
        const int b = int(hwNoteBoard_[size_t(n)]);
        if (b <= 0 || b >= kHwBoardCount) continue;
        boards_[size_t(b)]->sendMidiNoteOff(basicCh, n);
        hwBoardSyncSamples_[size_t(b)] = std::max(hwBoardSyncSamples_[size_t(b)], wakeSamps);
        hwNoteBoard_[size_t(n)] = -1;
        hwNoteHeld_[size_t(n)] = false;
        hwNoteSustained_[size_t(n)] = false;
        hwBoardNoteCount_[size_t(b)] = std::max(0, hwBoardNoteCount_[size_t(b)] - 1);
    }
}

void OpenJX8PProcessor::sendPanicLocked() {
    forEachBoardLocked([](auto& b) {
        b.releaseAllLocalKeys();
        b.setHoldPedal(false);
    });
    standalone_.allNotesOff();
    const int basicCh = board_.getBasicMidiChannel();
    if (board_.hasRoms()) {
        const uint8_t cc123[3] = { uint8_t(0xB0 | basicCh), 0x7B, 0x00 };
        const uint8_t cc120[3] = { uint8_t(0xB0 | basicCh), 0x78, 0x00 };
        for (int n = 0; n < 128; ++n) {
            if (!midiActiveNotes_[size_t(n)]) continue;
            const int b = int(hwNoteBoard_[size_t(n)]);
            if (b >= 0 && b < kHwBoardCount) {
                boards_[size_t(b)]->sendMidiNoteOff(basicCh, n);
                continue;
            }
            boards_[0]->sendMidiNoteOff(basicCh, n);
        }
        const int wakeSamps = int(std::lround(0.080 * std::max(8000.0, sampleRate_)));
        for (int b = 0; b < kHwBoardCount; ++b) {
            const bool needWake = (b > 0) && shouldStepExpansionBoardLocked(b);
            boards_[size_t(b)]->sendMidiBytes(cc123, 3);
            boards_[size_t(b)]->sendMidiBytes(cc120, 3);
            if (needWake) hwBoardSyncSamples_[size_t(b)] = std::max(hwBoardSyncSamples_[size_t(b)], wakeSamps);
        }
    }
    const auto savedSync = hwBoardSyncSamples_;
    clearHwVoiceRoutingLocked();
    hwBoardSyncSamples_ = savedSync;
    midiActiveNotes_.fill(false);
    auditionChordActive_ = false;
    mappedNoteForInput_.fill(-1);
    safetyLimiter_.reset();
    setToastLocked("All Notes Off", 2.0);
}

void OpenJX8PProcessor::drainUiCommandsLocked() {
    UiCmd c;
    while (uiCmdFifo_.pop(c)) {
        switch (c.type) {
            case UiCmd::Type::PressBtn: {
                const auto btn = static_cast<jx8p::JX8PBoard::Button>(c.i1);
                forEachBoardLocked([&](auto& b) { b.setButton(btn, c.i2 != 0); });
                if (board_.hasRoms()) wakeExpansionBoardsLocked(250.0);
                if (!board_.hasRoms()) applyStandalonePanelButtonLocked(btn, c.i2 != 0);
                break;
            }
            case UiCmd::Type::BendRange:
                forEachBoardLocked([&](auto& b) { b.setBendRangeIndex(c.i1); });
                wakeExpansionBoardsLocked(50.0);
                standalone_.setBendRangeIndex(c.i1);
                lastBendRangeApvts_ = std::clamp(c.i1, 0, 3);
                break;
            case UiCmd::Type::PortaOn:
                forEachBoardLocked([&](auto& b) { b.setPortamentoOn(c.i1 != 0); });
                wakeExpansionBoardsLocked(50.0);
                standalone_.setPortamentoOn(c.i1 != 0);
                lastPortaOnApvts_ = (c.i1 != 0);
                break;
            case UiCmd::Type::HoldPedal:
                hwHoldPedal_ = (c.i1 != 0);
                forEachBoardLocked([&](auto& b) { b.setHoldPedal(hwHoldPedal_); });
                if (!hwHoldPedal_) releaseHwSustainedNotesLocked();
                wakeExpansionBoardsLocked(60.0);
                standalone_.setHoldPedal(hwHoldPedal_);
                break;
            case UiCmd::Type::ModTrig:
                forEachBoardLocked([&](auto& b) { b.setModTrigger(c.i1 != 0); });
                wakeExpansionBoardsLocked(50.0);
                standalone_.setModPush(c.i1 != 0);
                break;
            case UiCmd::Type::ModWheel: {
                modWheelNorm_ = std::clamp(c.f1, 0.0f, 1.0f);
                standalone_.setModWheel(modWheelNorm_);
                if (board_.hasRoms()) {
                    const uint8_t ch = uint8_t(board_.getBasicMidiChannel() & 0x0F);
                    const uint8_t val7 = uint8_t(std::lround(modWheelNorm_ * 127.0f));
                    const uint8_t cc1[3] = { uint8_t(0xB0 | ch), 0x01, val7 };
                    forEachBoardLocked([&](auto& b) { b.sendMidiBytes(cc1, 3); });
                    wakeExpansionBoardsLocked(50.0);
                }
                break;
            }
            case UiCmd::Type::PortaTime:
                forEachBoardLocked([&](auto& b) { b.setPortamentoTime(c.f1); });
                wakeExpansionBoardsLocked(50.0);
                standalone_.setPortamentoTime(c.f1);
                lastPortaTimeApvts_ = c.f1;
                break;
            case UiCmd::Type::EditSlider:
                forEachBoardLocked([&](auto& b) { b.setEditSlider(c.f1); });
                wakeExpansionBoardsLocked(50.0);
                standalone_.setEditSlider(c.f1);
                lastEditSliderApvts_ = c.f1;
                if (!board_.hasRoms() && standalone_.getEditMode() == 7) {
                    const uint8_t pid = standalone_.getEditParamIndex();
                    const uint8_t val7 = uint8_t(std::lround(std::clamp(c.f1, 0.0f, 1.0f) * 127.0f));
                    standalone_.setToneParam(pid, val7);
                    forEachBoardLocked([&](auto& b) { b.setWorkRamParam(pid, val7); });
                    const int sidx = jx8p::findToneSpecIndexByParam(pid);
                    if (sidx >= 0) lastToneVal_[size_t(sidx)] = int(val7);
                }
                break;
            case UiCmd::Type::PitchBend:
                forEachBoardLocked([&](auto& b) { b.setPitchBend(c.f1); });
                wakeExpansionBoardsLocked(50.0);
                standalone_.setPitchBend(c.f1);
                break;
            case UiCmd::Type::Aftertouch:
                forEachBoardLocked([&](auto& b) { b.setAftertouch(c.f1); });
                wakeExpansionBoardsLocked(50.0);
                standalone_.setAftertouchSlider(c.f1);
                lastAftertouchApvts_ = c.f1;
                break;
            case UiCmd::Type::KeyPressure:
                // Keybed pressure is not MIDI input, so it skips the channel filter and curve.
                // Only the audio thread reads rtSettings_.
                sendMidiToActiveEngineLocked(juce::MidiMessage::channelPressureChange(board_.getBasicMidiChannel() + 1,
                                                                                     juce::roundToInt(c.f1 * 127.0f)),
                                             suite::RtSettings{});
                break;
            case UiCmd::Type::KeyAssign:
                standalone_.setKeyAssignMode(c.i1);
                lastKeyAssignApvts_ = std::clamp(c.i1, 0, 5);
                if (board_.hasRoms()) {
                    if (lastKeyAssignApvts_ == 2 || lastKeyAssignApvts_ == 5) releaseExpansionBoardNotesLocked();
                    const auto ipr = jx8p::JX8PSysex::encodeLevel2Ipr(
                        3, jx8p::keyAssignIndexToHwCode(c.i1), uint8_t(board_.getBasicMidiChannel()));
                    forEachBoardLocked([&](auto& b) { b.sendMidiBytes(ipr.data(), ipr.size()); });
                    wakeExpansionBoardsLocked(80.0);
                }
                break;
            case UiCmd::Type::AtMode:
                standalone_.setAftertouchMode(c.i1);
                lastAtModeApvts_ = std::clamp(c.i1, 0, 3);
                if (board_.hasRoms()) {
                    static constexpr uint8_t kAtCodes[4] = { 0, 1, 2, 4 };
                    const auto ipr = jx8p::JX8PSysex::encodeLevel2Ipr(
                        4, kAtCodes[std::clamp(c.i1, 0, 3)], uint8_t(board_.getBasicMidiChannel()));
                    forEachBoardLocked([&](auto& b) { b.sendMidiBytes(ipr.data(), ipr.size()); });
                    wakeExpansionBoardsLocked(60.0);
                }
                break;
            case UiCmd::Type::BendLfo:
                standalone_.setBendLfoDepth(uint8_t(c.i1 & 0x7F));
                lastBendLfoApvts_ = std::clamp(c.i1, 0, 127);
                if (board_.hasRoms()) {
                    const auto ipr = jx8p::JX8PSysex::encodeLevel2Ipr(
                        5, uint8_t(c.i1 & 0x7F), uint8_t(board_.getBasicMidiChannel()));
                    forEachBoardLocked([&](auto& b) { b.sendMidiBytes(ipr.data(), ipr.size()); });
                    wakeExpansionBoardsLocked(60.0);
                }
                break;
            case UiCmd::Type::UniDetune:
                standalone_.setUnisonDetune(uint8_t(c.i1 & 0x7F));
                lastUniDetuneApvts_ = std::clamp(c.i1, 0, 127);
                if (board_.hasRoms()) {
                    const auto ipr = jx8p::JX8PSysex::encodeLevel2Ipr(
                        6, uint8_t(c.i1 & 0x7F), uint8_t(board_.getBasicMidiChannel()));
                    forEachBoardLocked([&](auto& b) { b.sendMidiBytes(ipr.data(), ipr.size()); });
                    wakeExpansionBoardsLocked(60.0);
                }
                break;
            case UiCmd::Type::ToneNameChar: {
                const int idx = std::clamp(c.i1, 0, 9);
                const uint8_t ch = static_cast<uint8_t>(std::clamp(c.i2, 0x20, 0x7E));
                standalone_.setToneNameChar(idx, static_cast<char>(ch));
                forEachBoardLocked([&](auto& b) { b.setToneNameChar(idx, ch); });
                wakeExpansionBoardsLocked(40.0);
                break;
            }
            case UiCmd::Type::IntProtect:
                forEachBoardLocked([&](auto& b) { b.setInternalProtect(c.i1 != 0); });
                break;
            case UiCmd::Type::CartIns:
                forEachBoardLocked([&](auto& b) { b.setCartridgeInserted(c.i1 != 0); });
                setToastLocked(c.i1 ? "M-16C Memory Cartridge Inserted" : "M-16C Memory Cartridge Ejected", 2.0);
                break;
            case UiCmd::Type::CartProt:
                forEachBoardLocked([&](auto& b) { b.setCartridgeProtect(c.i1 != 0); });
                break;
            case UiCmd::Type::Pg800: {
                const uint8_t pid = static_cast<uint8_t>(c.i1 & 0x3F);
                const uint8_t val7 = static_cast<uint8_t>(std::clamp(c.i2, 0, 127));
                // Sync lastToneVal_ first so syncApvtsToEngineLocked never floods a duplicate PG-800 packet.
                const int sidx = jx8p::findToneSpecIndexByParam(pid);
                if (sidx >= 0) lastToneVal_[size_t(sidx)] = int(val7);
                forEachBoardLocked([&](auto& b) {
                    b.setWorkRamParam(pid, val7);
                    if (b.hasRoms()) b.sendPg800Param(pid, val7);
                });
                wakeExpansionBoardsLocked(80.0);
                standalone_.setToneParam(pid, val7);
                break;
            }
            case UiCmd::Type::PgManual:
                if (board_.hasRoms()) {
                    forEachBoardLocked([](auto& b) { b.sendPg800ManualMode(); });
                    wakeExpansionBoardsLocked(80.0);
                }
                setToastLocked("PG-800 Manual Mode: Active Panel Values", 2.0);
                break;
            case UiCmd::Type::SelectEditParam: {
                const uint8_t pid = uint8_t(std::clamp(c.i1, 0, 47));
                standalone_.setEditMode(7, pid);
                pendingEditTapHead_ = 0;
                pendingEditTapCount_ = 0;
                pendingEditTapWaitMs_ = 0.0;
                const int sidx = jx8p::findToneSpecIndexByParam(pid);
                if (board_.hasRoms() && sidx >= 0) {
                    const uint8_t code = jx8p::toneParamSpecs()[size_t(sidx)].editCode;
                    const int d1 = code / 10;
                    const int d2 = code % 10;
                    if (board_.getEditMode() != 7) {
                        pendingEditTaps_[size_t(pendingEditTapCount_++)] = jx8p::JX8PBoard::Button::Edit;
                    }
                    if (d1 >= 1 && d1 <= 9 && d2 >= 1 && d2 <= 9) {
                        pendingEditTaps_[size_t(pendingEditTapCount_++)] = static_cast<jx8p::JX8PBoard::Button>(d1 - 1);
                        pendingEditTaps_[size_t(pendingEditTapCount_++)] = static_cast<jx8p::JX8PBoard::Button>(d2 - 1);
                    }
                    if (pendingEditTapCount_ > 0) {
                        forEachBoardLocked([&](auto& b) { b.tapButton(pendingEditTaps_[0], 35.0); });
                        wakeExpansionBoardsLocked(120.0);
                        pendingEditTapHead_ = 1;
                        pendingEditTapWaitMs_ = 45.0;
                    }
                }
                const uint8_t curVal = board_.hasRoms() ? board_.getCurrentParamValue(pid)
                                                        : standalone_.getToneParam(pid);
                const float norm = float(curVal) / 127.0f;
                standalone_.setEditSlider(norm);
                forEachBoardLocked([&](auto& b) { b.setEditSlider(norm); });
                if (sidx >= 0) {
                    const auto& sp = jx8p::toneParamSpecs()[size_t(sidx)];
                    setToastLocked(juce::String(sp.editCode) + " " + sp.fullName + ": "
                                   + juce::String(jx8p::formatToneParamValue(sp, curVal)), 2.5);
                }
                break;
            }
            case UiCmd::Type::LocalKey: {
                if (board_.hasRoms()) {
                    const uint8_t ch = uint8_t(board_.getBasicMidiChannel() & 0x0F);
                    if (c.i2 > 0) routeHwNoteOnLocked(uint8_t(0x90 | ch), c.i1, uint8_t(std::clamp(c.i2, 1, 127)), true, 0);
                    if (c.i2 <= 0) routeHwNoteOffLocked(uint8_t(0x80 | ch), c.i1, 0, true);
                }
                if (!board_.hasRoms()) {
                    if (c.i2 > 0) standalone_.noteOn(c.i1, c.i2);
                    if (c.i2 <= 0) standalone_.noteOff(c.i1);
                }
                if (c.i1 >= 0 && c.i1 < 128) midiActiveNotes_[size_t(c.i1)] = (c.i2 > 0);
                break;
            }
            case UiCmd::Type::Audition: {
                static constexpr int kNotes[5] = { 48, 55, 59, 62, 64 };
                auditionChordActive_ = (c.i1 != 0);
                const uint8_t ch = uint8_t(board_.getBasicMidiChannel() & 0x0F);
                for (int n : kNotes) {
                    if (board_.hasRoms()) {
                        if (c.i1 != 0) routeHwNoteOnLocked(uint8_t(0x90 | ch), n, 102, false, 0);
                        if (c.i1 == 0) routeHwNoteOffLocked(uint8_t(0x80 | ch), n, 0, false);
                    }
                    if (!board_.hasRoms()) {
                        if (c.i1 != 0) standalone_.noteOn(n, 102);
                        if (c.i1 == 0) standalone_.noteOff(n);
                    }
                    midiActiveNotes_[size_t(n)] = (c.i1 != 0);
                }
                break;
            }
            case UiCmd::Type::Panic:
                sendPanicLocked();
                break;
        }
    }
}

void OpenJX8PProcessor::tickPendingEditTapsLocked(double elapsedMs) {
    if (pendingEditTapHead_ >= pendingEditTapCount_) return;
    pendingEditTapWaitMs_ -= elapsedMs;
    if (pendingEditTapWaitMs_ > 0.0) return;
    if (!board_.hasRoms()) {
        pendingEditTapHead_ = 0;
        pendingEditTapCount_ = 0;
        pendingEditTapWaitMs_ = 0.0;
        return;
    }
    const auto btn = pendingEditTaps_[size_t(pendingEditTapHead_++)];
    forEachBoardLocked([&](auto& b) { b.tapButton(btn, 35.0); });
    wakeExpansionBoardsLocked(120.0);
    pendingEditTapWaitMs_ = 45.0;
}

void OpenJX8PProcessor::syncApvtsToEngineLocked() {
    const auto& specs = jx8p::toneParamSpecs();
    for (size_t i = 0; i < specs.size(); ++i) {
        const int v = std::clamp(int(std::lround(MidiCcMapping::valueForEntry(ccTone_[i]))), 0, 127);
        if (v != lastToneVal_[i]) {
            lastToneVal_[i] = v;
            forEachBoardLocked([&](auto& b) {
                b.setWorkRamParam(specs[i].paramIndex, uint8_t(v));
                if (b.hasRoms()) b.sendPg800Param(specs[i].paramIndex, uint8_t(v));
            });
            wakeExpansionBoardsLocked(80.0);
            standalone_.setToneParam(specs[i].paramIndex, uint8_t(v));
            patchDirty_.store(true, std::memory_order_relaxed);
        }
    }

    const float pt = std::clamp(MidiCcMapping::valueForEntry(ccPortaTime_), 0.0f, 1.0f);
    if (std::abs(pt - lastPortaTimeApvts_) > 0.002f) {
        lastPortaTimeApvts_ = pt;
        forEachBoardLocked([&](auto& b) { b.setPortamentoTime(pt); });
        wakeExpansionBoardsLocked(50.0);
        standalone_.setPortamentoTime(pt);
    }
    const float es = std::clamp(MidiCcMapping::valueForEntry(ccEditSlider_), 0.0f, 1.0f);
    if (std::abs(es - lastEditSliderApvts_) > 0.002f) {
        lastEditSliderApvts_ = es;
        forEachBoardLocked([&](auto& b) { b.setEditSlider(es); });
        wakeExpansionBoardsLocked(50.0);
        standalone_.setEditSlider(es);
    }
    const float at = std::clamp(MidiCcMapping::valueForEntry(ccAftertouch_), 0.0f, 1.0f);
    if (std::abs(at - lastAftertouchApvts_) > 0.002f) {
        lastAftertouchApvts_ = at;
        forEachBoardLocked([&](auto& b) { b.setAftertouch(at); });
        wakeExpansionBoardsLocked(50.0);
        standalone_.setAftertouchSlider(at);
    }
    const int br = std::clamp(int(std::lround(MidiCcMapping::valueForEntry(ccBendRange_))), 0, 3);
    if (br != lastBendRangeApvts_) {
        lastBendRangeApvts_ = br;
        forEachBoardLocked([&](auto& b) { b.setBendRangeIndex(br); });
        wakeExpansionBoardsLocked(50.0);
        standalone_.setBendRangeIndex(br);
    }
    const bool po = MidiCcMapping::valueForEntry(ccPortaOn_) > 0.5f;
    if (po != lastPortaOnApvts_) {
        lastPortaOnApvts_ = po;
        forEachBoardLocked([&](auto& b) { b.setPortamentoOn(po); });
        wakeExpansionBoardsLocked(50.0);
        standalone_.setPortamentoOn(po);
    }
    // Send SysEx only when the MIDI input queue is empty, so automation cannot overflow it and drop the last value.
    const bool midiInIdle = !board_.hasRoms() || board_.cpuA().pendingRxCount() == 0;
    const int ka = std::clamp(int(std::lround(MidiCcMapping::valueForEntry(ccKeyAssign_))), 0, 5);
    if (ka != lastKeyAssignApvts_ && midiInIdle) {
        lastKeyAssignApvts_ = ka;
        standalone_.setKeyAssignMode(ka);
        if (board_.hasRoms()) {
            if (ka == 2 || ka == 5) releaseExpansionBoardNotesLocked();
            const auto ipr = jx8p::JX8PSysex::encodeLevel2Ipr(
                3, jx8p::keyAssignIndexToHwCode(ka), uint8_t(board_.getBasicMidiChannel()));
            forEachBoardLocked([&](auto& b) { b.sendMidiBytes(ipr.data(), ipr.size()); });
            wakeExpansionBoardsLocked(80.0);
        }
    }
    const int am = std::clamp(int(std::lround(MidiCcMapping::valueForEntry(ccAtMode_))), 0, 3);
    if (am != lastAtModeApvts_ && midiInIdle) {
        lastAtModeApvts_ = am;
        standalone_.setAftertouchMode(am);
        if (board_.hasRoms()) {
            static constexpr uint8_t kAtCodes[4] = { 0, 1, 2, 4 };
            const auto ipr = jx8p::JX8PSysex::encodeLevel2Ipr(
                4, kAtCodes[am], uint8_t(board_.getBasicMidiChannel()));
            forEachBoardLocked([&](auto& b) { b.sendMidiBytes(ipr.data(), ipr.size()); });
            wakeExpansionBoardsLocked(60.0);
        }
    }
    const int bl = std::clamp(int(std::lround(MidiCcMapping::valueForEntry(ccBendLfo_))), 0, 127);
    if (bl != lastBendLfoApvts_ && midiInIdle) {
        lastBendLfoApvts_ = bl;
        standalone_.setBendLfoDepth(uint8_t(bl));
        if (board_.hasRoms()) {
            const auto ipr = jx8p::JX8PSysex::encodeLevel2Ipr(
                5, uint8_t(bl), uint8_t(board_.getBasicMidiChannel()));
            forEachBoardLocked([&](auto& b) { b.sendMidiBytes(ipr.data(), ipr.size()); });
            wakeExpansionBoardsLocked(60.0);
        }
    }
    const int ud = std::clamp(int(std::lround(MidiCcMapping::valueForEntry(ccUniDetune_))), 0, 127);
    if (ud != lastUniDetuneApvts_ && midiInIdle) {
        lastUniDetuneApvts_ = ud;
        standalone_.setUnisonDetune(uint8_t(ud));
        if (board_.hasRoms()) {
            const auto ipr = jx8p::JX8PSysex::encodeLevel2Ipr(
                6, uint8_t(ud), uint8_t(board_.getBasicMidiChannel()));
            forEachBoardLocked([&](auto& b) { b.sendMidiBytes(ipr.data(), ipr.size()); });
            wakeExpansionBoardsLocked(60.0);
        }
    }
    const float mt = std::clamp(MidiCcMapping::valueForEntry(ccMasterTune_), 436.0f, 448.0f);
    if (std::abs(mt - lastMasterTuneApvts_) > 0.05f) {
        lastMasterTuneApvts_ = mt;
        standalone_.setMasterTuneHz(double(mt));
        forEachBoardLocked([&](auto& b) { b.analogMut().setMasterTuneHz(double(mt)); });
    }
    const bool turbo = (MidiCcMapping::valueForEntry(ccTurboMidi_) > 0.5f) && rtSettings_.read().turboMidi;
    forEachBoardLocked([&](auto& b) { b.setTurboSerial(turbo); });
}

OpenJX8PProcessor::ApvtsSyncBundle OpenJX8PProcessor::captureEngineToApvtsLocked() {
    ApvtsSyncBundle b;
    const auto& specs = jx8p::toneParamSpecs();
    const bool useRom = board_.hasRoms();
    for (size_t i = 0; i < specs.size(); ++i) {
        const int v = useRom ? int(board_.getCurrentParamValue(specs[i].paramIndex))
                             : int(standalone_.getToneParam(specs[i].paramIndex));
        b.toneVals[i] = v;
        lastToneVal_[i] = v;
    }
    b.bendRange = useRom ? board_.getBendRangeIndex() : standalone_.getBendRangeIndex();
    b.portaOn = useRom ? board_.getPortamentoOn() : standalone_.getPortamentoOn();
    b.portaTime = useRom ? board_.getPortamentoTime() : standalone_.getPortamentoTime();
    b.editSlider = useRom ? board_.getEditSlider() : standalone_.getEditSlider();
    b.aftertouch = useRom ? board_.getAftertouch() : standalone_.getAftertouchSlider();
    b.keyAssign = useRom ? jx8p::keyAssignHwCodeToIndex(board_.getKeyAssignMode()) : standalone_.getKeyAssignMode();
    if (useRom) {
        const uint8_t mask = board_.getAftertouchMask();
        b.atMode = (mask & 4u) ? 3 : ((mask & 2u) ? 2 : ((mask & 1u) ? 1 : 0));
    } else {
        b.atMode = standalone_.getAftertouchMode();
    }
    b.bendLfo = int(standalone_.getBendLfoDepth());
    b.uniDetune = int(standalone_.getUnisonDetune());
    b.masterTuneHz = float(useRom ? board_.analog().getMasterTuneHz() : standalone_.getMasterTuneHz());

    lastBendRangeApvts_ = b.bendRange;
    lastPortaOnApvts_ = b.portaOn;
    lastPortaTimeApvts_ = b.portaTime;
    lastEditSliderApvts_ = b.editSlider;
    lastAftertouchApvts_ = b.aftertouch;
    lastKeyAssignApvts_ = b.keyAssign;
    lastAtModeApvts_ = b.atMode;
    lastBendLfoApvts_ = b.bendLfo;
    lastUniDetuneApvts_ = b.uniDetune;
    lastMasterTuneApvts_ = b.masterTuneHz;
    return b;
}

void OpenJX8PProcessor::applyApvtsBundleUnlocked(const ApvtsSyncBundle& b, bool preserveLocked) {
    const auto& specs = jx8p::toneParamSpecs();
    for (size_t i = 0; i < specs.size(); ++i) {
        if (preserveLocked && midiCc_.isLocked(specs[i].apvtsId)) continue;
        setParamSynced(apvts, specs[i].apvtsId, float(b.toneVals[i]));
    }
    if (!preserveLocked || !midiCc_.isLocked("bend_range")) setParamSynced(apvts, "bend_range", float(b.bendRange));
    if (!preserveLocked || !midiCc_.isLocked("porta_on")) setParamSynced(apvts, "porta_on", b.portaOn ? 1.0f : 0.0f);
    if (!preserveLocked || !midiCc_.isLocked("porta_time")) setParamSynced(apvts, "porta_time", b.portaTime);
    if (!preserveLocked || !midiCc_.isLocked("edit_slider")) setParamSynced(apvts, "edit_slider", b.editSlider);
    if (!preserveLocked || !midiCc_.isLocked("aftertouch")) setParamSynced(apvts, "aftertouch", b.aftertouch);
    if (!preserveLocked || !midiCc_.isLocked("key_assign_mode")) setParamSynced(apvts, "key_assign_mode", float(b.keyAssign));
    if (!preserveLocked || !midiCc_.isLocked("aftertouch_mode")) setParamSynced(apvts, "aftertouch_mode", float(b.atMode));
    if (!preserveLocked || !midiCc_.isLocked("bend_lfo_depth")) setParamSynced(apvts, "bend_lfo_depth", float(b.bendLfo));
    if (!preserveLocked || !midiCc_.isLocked("unison_detune")) setParamSynced(apvts, "unison_detune", float(b.uniDetune));
    if (!preserveLocked || !midiCc_.isLocked("master_tune")) setParamSynced(apvts, "master_tune", b.masterTuneHz);
}

void OpenJX8PProcessor::emitMidiClockIfNeededLocked(int numSamples, double bpm, bool playing, bool forwardClock) {
    if (!forwardClock || !board_.hasRoms()) {
        hostWasPlaying_ = playing;
        return;
    }
    if (playing && !hostWasPlaying_) {
        const uint8_t start = 0xFA;
        board_.sendMidiBytes(&start, 1);
        midiClockPhase_ = 0.0;
    }
    if (!playing && hostWasPlaying_) {
        const uint8_t stop = 0xFC;
        board_.sendMidiBytes(&stop, 1);
    }
    hostWasPlaying_ = playing;
    if (!playing) return;

    const double safeBpm = std::clamp(std::isfinite(bpm) ? bpm : 120.0, 20.0, 300.0);
    const double clocksPerSample = (safeBpm * 24.0) / (60.0 * sampleRate_);
    midiClockPhase_ += clocksPerSample * double(numSamples);
    while (midiClockPhase_ >= 1.0) {
        const uint8_t clk = 0xF8;
        board_.sendMidiBytes(&clk, 1);
        midiClockPhase_ -= 1.0;
    }
}

void OpenJX8PProcessor::sendMidiToActiveEngineLocked(const juce::MidiMessage& msg, const suite::RtSettings& rt) {
    const uint8_t* raw = msg.getRawData();
    const int sz = msg.getRawDataSize();
    if (sz <= 0) return;

    if (msg.isSysEx()) {
        if (board_.hasRoms()) {
            forEachBoardLocked([&](auto& b) { b.sendMidiBytes(raw, size_t(sz)); });
            wakeExpansionBoardsLocked(150.0);
            return;
        }
        const auto parsed = jx8p::JX8PSysex::parseBuffer(raw, size_t(sz), true);
        if (!parsed.tones.empty()) {
            standalone_.loadTone59(parsed.tones.back(), standalone_.getActiveBank(), standalone_.getActiveToneNum());
            forEachBoardLocked([&](auto& b) { b.restoreEditTone59(parsed.tones.back()); });
        }
        return;
    }

    if (rt.midiChannelFilter > 0 && msg.getChannel() != rt.midiChannelFilter) return;

    if (msg.isPitchWheel()) {
        const float bp = std::clamp((float(msg.getPitchWheelValue()) - 8192.0f) / 8192.0f, -1.0f, 1.0f);
        forEachBoardLocked([&](auto& b) {
            b.setPitchBend(bp);
            if (b.hasRoms()) b.sendMidiBytes(raw, size_t(sz));
        });
        wakeExpansionBoardsLocked(50.0);
        standalone_.setPitchBend(bp);
        return;
    }

    if (msg.isChannelPressure()) {
        const float rawAt = float(msg.getChannelPressureValue()) / 127.0f;
        const float shaped = suite::shapeCurve01(rawAt, rt.aftertouchCurve);
        standalone_.setChannelPressure(shaped);
        if (board_.hasRoms()) {
            const uint8_t cp[2] = { raw[0], uint8_t(std::lround(shaped * 127.0f)) };
            forEachBoardLocked([&](auto& b) { b.sendMidiBytes(cp, 2); });
            wakeExpansionBoardsLocked(50.0);
        }
        return;
    }

    if (msg.isController()) {
        const int cc = msg.getControllerNumber();
        const int val = msg.getControllerValue();
        if (cc == 120 || cc == 123) {
            sendPanicLocked();
            if (board_.hasRoms()) {
                forEachBoardLocked([&](auto& b) { b.sendMidiBytes(raw, size_t(sz)); });
            }
            return;
        }
        if (cc == 121) {
            modWheelNorm_ = 0.0f;
            hwHoldPedal_ = false;
            releaseHwSustainedNotesLocked();
            forEachBoardLocked([&](auto& b) {
                b.setPitchBend(0.0f);
                b.setModTrigger(false);
                b.setHoldPedal(false);
                if (b.hasRoms()) b.sendMidiBytes(raw, size_t(sz));
            });
            wakeExpansionBoardsLocked(60.0);
            standalone_.resetAllControllers();
            midiCc_.clearPerformance();
            syncApvtsToEngineLocked();
            return;
        }
        if (cc < 120 && midiCc_.applyCc(cc, val)) {
            syncApvtsToEngineLocked();
            return;
        }
        if (cc == 1) {
            modWheelNorm_ = std::clamp(float(val) / 127.0f, 0.0f, 1.0f);
            standalone_.setModWheel(modWheelNorm_);
            if (board_.hasRoms()) {
                forEachBoardLocked([&](auto& b) { b.sendMidiBytes(raw, size_t(sz)); });
                wakeExpansionBoardsLocked(50.0);
            }
            return;
        }
        if (cc == 7) {
            standalone_.setMidiVolume(float(val) / 127.0f);
            if (board_.hasRoms()) {
                forEachBoardLocked([&](auto& b) { b.sendMidiBytes(raw, size_t(sz)); });
                wakeExpansionBoardsLocked(50.0);
            }
            return;
        }
        if (cc == 64) {
            const int effVal = rt.sustainInverted ? (127 - val) : val;
            const bool down = effVal >= 64;
            hwHoldPedal_ = down;
            const uint8_t sus[3] = { raw[0], 64u, uint8_t(effVal & 0x7F) };
            forEachBoardLocked([&](auto& b) {
                b.setHoldPedal(down);
                if (b.hasRoms()) b.sendMidiBytes(sus, 3);
            });
            if (!down) releaseHwSustainedNotesLocked();
            wakeExpansionBoardsLocked(60.0);
            standalone_.setHoldPedal(down);
            return;
        }
        if (board_.hasRoms()) {
            forEachBoardLocked([&](auto& b) { b.sendMidiBytes(raw, size_t(sz)); });
            wakeExpansionBoardsLocked(50.0);
        }
        return;
    }

    if (msg.isProgramChange()) {
        if (rt.ignoreProgramChange) return;
        midiCc_.clearPerformance();
        if (board_.hasRoms()) {
            forEachBoardLocked([&](auto& b) { b.sendMidiBytes(raw, size_t(sz)); });
            wakeExpansionBoardsLocked(160.0);
            return;
        }
        const int pc = msg.getProgramChangeNumber();
        const int slot = pc & 0x1F;
        if (pc < 32) {
            standalone_.loadTone59(internalSramTones_[size_t(slot)], 1, uint8_t(slot));
            return;
        }
        if (pc < 64) {
            standalone_.loadTone59(cartSramTones_[size_t(slot)], 0, uint8_t(slot));
            return;
        }
        if (pc < 96 && !bundledBanks_.empty() && size_t(slot) < bundledBanks_[0].tones.size()) {
            standalone_.loadTone59(bundledBanks_[0].tones[size_t(slot)], 2, uint8_t(slot));
            return;
        }
        if (pc >= 96 && bundledBanks_.size() > 1 && size_t(slot) < bundledBanks_[1].tones.size()) {
            standalone_.loadTone59(bundledBanks_[1].tones[size_t(slot)], 3, uint8_t(slot));
        }
        return;
    }

    if (msg.isNoteOn()) {
        const int rawNote = std::clamp(msg.getNoteNumber(), 0, 127);
        const int note = suite::applyScaleLock(rawNote, rt.scaleLockRoot,
                                               static_cast<suite::ScaleLockType>(rt.scaleLockType));
        const uint8_t vel = uint8_t(suite::shapeVelocity127(msg.getVelocity(), rt.velocityCurve));
        mappedNoteForInput_[size_t(rawNote)] = int8_t(note);
        if (board_.hasRoms()) routeHwNoteOnLocked(raw[0], note, vel, false, rt.polyphonyLimit);
        if (!board_.hasRoms()) standalone_.noteOn(note, int(vel));
        midiActiveNotes_[size_t(note)] = (vel > 0);
        return;
    }

    if (msg.isNoteOff()) {
        const int rawNote = std::clamp(msg.getNoteNumber(), 0, 127);
        int note = int(mappedNoteForInput_[size_t(rawNote)]);
        if (note < 0) {
            note = suite::applyScaleLock(rawNote, rt.scaleLockRoot,
                                         static_cast<suite::ScaleLockType>(rt.scaleLockType));
        }
        mappedNoteForInput_[size_t(rawNote)] = -1;
        if (board_.hasRoms()) routeHwNoteOffLocked(raw[0], note, raw[2], false);
        if (!board_.hasRoms()) standalone_.noteOff(note);
        if (note >= 0 && note < 128) midiActiveNotes_[size_t(note)] = false;
        return;
    }

    if (board_.hasRoms()) {
        forEachBoardLocked([&](auto& b) { b.sendMidiBytes(raw, size_t(sz)); });
        wakeExpansionBoardsLocked(40.0);
    }
}

void OpenJX8PProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    // The host drops MIDI while bypassed, so a note-off sent then would be lost.
    if (!bypassReleased_) {
        std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
        if (lock.owns_lock()) {
            deferredMidi_.clear();
            sendPanicLocked();
            bypassReleased_ = true;
        }
    }
    buffer.clear();
}

void OpenJX8PProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    juce::ScopedNoDenormals noDenormals;
    bypassReleased_ = false;
    const auto t0 = std::chrono::steady_clock::now();
    buffer.clear();

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0 || buffer.getNumChannels() <= 0) {
        // A VST3 host can send MIDI in a zero-sample call.
        for (const auto metadata : midiMessages) deferredMidi_.addEvent(metadata.data, metadata.numBytes, 0);
        midiMessages.clear();
        return;
    }

    float* outL = buffer.getWritePointer(0);
    float* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : outL;

    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    int retry = 0;
    while (!lock.owns_lock() && retry < 8) {
        int spin = 0;
        while (spin < 64) {
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
            _mm_pause();
#elif defined(__aarch64__) || defined(_M_ARM64)
            __asm__ __volatile__("yield" ::: "memory");
#endif
            ++spin;
        }
        if (lock.try_lock())
            break;
        ++retry;
    }
    if (!lock.owns_lock()) {
        // Bug #3: never leak unconsumed input MIDI back to host output on try_to_lock miss.
        // Keep it for the next block instead, since a dropped note-off leaves the note stuck.
        for (const auto metadata : midiMessages) deferredMidi_.addEvent(metadata.data, metadata.numBytes, 0);
        midiMessages.clear();
        return;
    }

    const auto rt = rtSettings_.read();
    standalone_.setPolyphonyLimit(rt.polyphonyLimit);

    drainUiCommandsLocked();
    syncApvtsToEngineLocked();

    double hostBpm = 120.0;
    bool hostPlaying = false;
    if (auto* ph = getPlayHead()) {
        if (const auto pos = ph->getPosition()) {
            if (const auto bpm = pos->getBpm()) hostBpm = *bpm;
            hostPlaying = pos->getIsPlaying();
        }
    }
    emitMidiClockIfNeededLocked(numSamples, hostBpm, hostPlaying, rt.midiClockForward);

    auto renderSlice = [&](int start, int count) {
        if (count <= 0) return;
        if (board_.hasRoms()) {
            constexpr int kChunk = 16;
            float extraSum[kChunk];
            int offset = 0;
            while (offset < count) {
                const int n = std::min(kChunk, count - offset);
                bool anyExtra = false;
                for (int b = 1; b < kHwBoardCount; ++b) {
                    if (!shouldStepExpansionBoardLocked(b)) continue;
                    boards_[size_t(b)]->processVoiceSum(extraSum, n, anyExtra);
                    hwBoardSyncSamples_[size_t(b)] = std::max(0, hwBoardSyncSamples_[size_t(b)] - n);
                    anyExtra = true;
                }
                boards_[0]->processAudioWithExtraSum(outL + start + offset, outR + start + offset,
                                                     n, anyExtra ? extraSum : nullptr, 1.0f);
                offset += n;
            }
            return;
        }
        standalone_.processAudio(outL + start, outR + start, count, 1.0f);
    };

    for (const auto metadata : deferredMidi_) sendMidiToActiveEngineLocked(metadata.getMessage(), rt);
    deferredMidi_.clear();

    int cursor = 0;
    for (const auto metadata : midiMessages) {
        const int evPos = std::clamp(metadata.samplePosition, cursor, numSamples);
        if (evPos > cursor) {
            renderSlice(cursor, evPos - cursor);
            cursor = evPos;
        }
        sendMidiToActiveEngineLocked(metadata.getMessage(), rt);
    }
    if (cursor < numSamples) renderSlice(cursor, numSamples - cursor);
    tickPendingEditTapsLocked(double(numSamples) * 1000.0 / std::max(1.0, sampleRate_));

    {
        suite::AnalogUnisonEnsemble::Params up;
        up.enabled = MidiCcMapping::valueForEntry(ccUnisonOn_) >= 0.5f;
        up.model = std::clamp(juce::roundToInt(MidiCcMapping::valueForEntry(ccUnisonModel_)), 0, 2);
        up.voices = std::clamp(juce::roundToInt(MidiCcMapping::valueForEntry(ccUnisonVoices_)), 2, 12);
        up.detuneCents = std::clamp(MidiCcMapping::valueForEntry(ccUnisonDetune_), 0.0f, 50.0f);
        up.spread = std::clamp(MidiCcMapping::valueForEntry(ccUnisonSpread_) * 0.01f, 0.0f, 1.0f);
        up.body = std::clamp(MidiCcMapping::valueForEntry(ccUnisonBody_) * 0.01f, 0.0f, 1.0f);
        up.vintage = std::clamp(MidiCcMapping::valueForEntry(ccUnisonVintage_) * 0.01f, 0.0f, 1.0f);
        unisonEnsemble_.process(outL, outR, numSamples, up);
    }

    // Apply unified master_volume strictly ONCE before SafetyLimiter.
    // It glides for 10 ms, so a change does not step at the block edge.
    const float masterGain = std::clamp(MidiCcMapping::valueForEntry(ccMasterVol_), 0.0f, 1.5f);
    const float gainK = masterGainSm_ < 0.0f ? 1.0f : 1.0f - std::exp(-1.0f / (0.01f * float(sampleRate_)));
    for (int i = 0; i < numSamples; ++i) {
        masterGainSm_ += (masterGain - masterGainSm_) * gainK;
        outL[i] *= masterGainSm_;
        if (outR != outL) outR[i] *= masterGainSm_;
    }

    safetyLimiter_.setMasterVolumeDb(0.0f);
    safetyLimiter_.setMode(suite::SafetyLimiter::effectiveMode(rt.limiterMode, rt.zeroLatencyMode));
    safetyLimiter_.setCeilingDb(rt.limiterCeilingDb);
    safetyLimiter_.process(outL, outR, numSamples);

    auto& bridge = suite::StandaloneAudioBridge::instance();
    bridge.mixMetronomeIfEnabled(outL, outR, numSamples, sampleRate_);
    const float* tapPtrs[2] = { outL, outR };
    bridge.tapAudioBlock(tapPtrs, 2, numSamples);

    midiMessages.clear();
    uint8_t txByte = 0;
    while (board_.popMidiOutByte(txByte)) midiOutFramer_.pushByteToMidiBuffer(txByte, 0, midiMessages);

    const float pL = buffer.getMagnitude(0, 0, numSamples);
    const float pR = buffer.getNumChannels() > 1 ? buffer.getMagnitude(1, 0, numSamples) : pL;
    peakL_.store(std::max(pL, peakL_.load(std::memory_order_relaxed) * 0.88f), std::memory_order_relaxed);
    peakR_.store(std::max(pR, peakR_.load(std::memory_order_relaxed) * 0.88f), std::memory_order_relaxed);

    if (toastFramesRemaining_ > 0) {
        toastFramesRemaining_ = std::max(0, toastFramesRemaining_ - numSamples);
        if (toastFramesRemaining_ == 0) statusToastBuf_[0] = '\0';
    }

    const auto t1 = std::chrono::steady_clock::now();
    const double blockUs = (double(numSamples) / sampleRate_) * 1e6;
    const double spentUs = std::chrono::duration<double, std::micro>(t1 - t0).count();
    const float instantPct = (blockUs > 1.0) ? float(std::clamp(spentUs / blockUs * 100.0, 0.0, 100.0)) : 0.0f;
    lastCpuPct_ = 0.85f * lastCpuPct_ + 0.15f * instantPct;

    refreshSnapshotLocked();
}

int OpenJX8PProcessor::getCurrentProgram() {
    return currentProgramAtomic_.load(std::memory_order_relaxed);
}

void OpenJX8PProcessor::setCurrentProgram(int index) {
    const int idx = std::clamp(index, 0, 95);
    ApvtsSyncBundle bundle;
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        if (board_.hasRoms()) {
            forEachBoardLocked([&](auto& b) { b.selectProgram(idx); });
            const int bankIdx = idx / 32;
            activeBankSlot_ = idx % 32;
            activeBankId_ = (bankIdx == 0) ? "preset_a" : (bankIdx == 1 ? "preset_b" : "internal");
            activeBankName_ = (bankIdx == 0) ? "Factory Preset A" : (bankIdx == 1 ? "Factory Preset B" : "Factory Internal");
            activePatchUri_ = activeBankId_ + "::" + juce::String::formatted("%02d", activeBankSlot_ + 1);
        }
        if (!board_.hasRoms()) {
            const int bankIdx = idx / 32;
            const int slot = idx % 32;
            if (bankIdx == 0 && !bundledBanks_.empty() && size_t(slot) < bundledBanks_[0].tones.size()) {
                standalone_.loadTone59(bundledBanks_[0].tones[size_t(slot)], 2, uint8_t(slot));
                forEachBoardLocked([&](auto& b) { b.restoreEditTone59(bundledBanks_[0].tones[size_t(slot)]); });
                activeBankId_ = "preset_a";
                activeBankName_ = "Factory Preset A";
            }
            if (bankIdx == 1 && bundledBanks_.size() > 1 && size_t(slot) < bundledBanks_[1].tones.size()) {
                standalone_.loadTone59(bundledBanks_[1].tones[size_t(slot)], 3, uint8_t(slot));
                forEachBoardLocked([&](auto& b) { b.restoreEditTone59(bundledBanks_[1].tones[size_t(slot)]); });
                activeBankId_ = "preset_b";
                activeBankName_ = "Factory Preset B";
            }
            if (bankIdx == 2) {
                standalone_.loadTone59(internalSramTones_[size_t(slot)], 1, uint8_t(slot));
                forEachBoardLocked([&](auto& b) { b.restoreEditTone59(internalSramTones_[size_t(slot)]); });
                activeBankId_ = "internal";
                activeBankName_ = "Factory Internal";
            }
            activeBankSlot_ = slot;
            activePatchUri_ = activeBankId_ + "::" + juce::String::formatted("%02d", slot + 1);
        }
        bundle = captureEngineToApvtsLocked();
        refreshSnapshotLocked();
    }
    applyApvtsBundleUnlocked(bundle, true);
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        syncApvtsToEngineLocked();
        refreshSnapshotLocked();
    }
    patchDirty_.store(false, std::memory_order_relaxed);
    pushUndoCheckpoint("program");
    updateHostDisplay(ChangeDetails().withProgramChanged(true).withNonParameterStateChanged(true));
    lastSession_.markDirty();
}

const juce::String OpenJX8PProcessor::getProgramName(int index) {
    const int idx = std::clamp(index, 0, 95);
    const int bankIdx = idx / 32;
    const int slot = idx % 32;
    if (bankIdx == 0 && !bundledBanks_.empty() && size_t(slot) < bundledBanks_[0].tones.size()) {
        return juce::String::formatted("PA-%02d ", slot + 1)
             + juce::String(jx8p::JX8PSysex::toneNameString(bundledBanks_[0].tones[size_t(slot)]));
    }
    if (bankIdx == 1 && bundledBanks_.size() > 1 && size_t(slot) < bundledBanks_[1].tones.size()) {
        return juce::String::formatted("PB-%02d ", slot + 1)
             + juce::String(jx8p::JX8PSysex::toneNameString(bundledBanks_[1].tones[size_t(slot)]));
    }
    std::array<char, 16> cached{};
    {
        std::lock_guard<std::mutex> lock(internalProgNamesReadMutex_);
        cached = internalProgNamesBuf_.read().formatted[size_t(slot)];
    }
    cached[15] = '\0';
    return juce::String(cached.data());
}

void OpenJX8PProcessor::getStateInformation(juce::MemoryBlock& destData) {
    juce::ValueTree root("OpenJX8PState");
    root.setProperty("version", 3, nullptr);
    root.addChild(apvts.copyState(), -1, nullptr);

    std::vector<uint8_t> hwBlob(jx8p::JX8PBoard::kSavedStateSize);
    jx8p::Tone59 editTone{};
    juce::String romPathSnap;
    juce::String bankIdSnap;
    juce::String bankNameSnap;
    juce::String patchUriSnap;
    int bankSlotSnap = 0;
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        board_.saveStateToBuffer(hwBlob.data());
        editTone = board_.hasRoms() ? board_.captureEditTone59() : standalone_.currentTone();
        romPathSnap = loadedRomPath_;
        bankIdSnap = activeBankId_;
        bankNameSnap = activeBankName_;
        bankSlotSnap = activeBankSlot_;
        patchUriSnap = activePatchUri_;
    }
    root.setProperty("romPath", romPathSnap, nullptr);
    root.setProperty("activeBankId", bankIdSnap, nullptr);
    root.setProperty("activeBankName", bankNameSnap, nullptr);
    root.setProperty("activeBankSlot", bankSlotSnap, nullptr);
    root.setProperty("activePatchUri", patchUriSnap, nullptr);
    root.setProperty("editorWidth", savedEditorW_.load(std::memory_order_relaxed), nullptr);
    root.setProperty("editorHeight", savedEditorH_.load(std::memory_order_relaxed), nullptr);
    root.setProperty("pg800Expanded", pg800Expanded_.load(std::memory_order_relaxed), nullptr);
    root.setProperty("hwStateB64", juce::Base64::toBase64(hwBlob.data(), hwBlob.size()), nullptr);
    root.setProperty("editTone59B64", juce::Base64::toBase64(editTone.data(), editTone.size()), nullptr);

    midiCc_.writeState(root);
    if (auto abXml = abSlots_.toXml()) root.addChild(juce::ValueTree::fromXml(*abXml), -1, nullptr);
    if (auto extXml = extSettings_.toXml()) root.addChild(juce::ValueTree::fromXml(*extXml), -1, nullptr);

    if (auto xml = root.createXml()) copyXmlToBinary(*xml, destData);
}

void OpenJX8PProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (lastSession_.shouldIgnoreIncomingState()) return;
    auto xml = getXmlFromBinary(data, sizeInBytes);
    if (!xml) return;

    {
        auto suppress = lastSession_.suppressMarkingDirty();
        const bool isLegacyV1 = xml->hasTagName(apvts.state.getType());
        juce::ValueTree root = juce::ValueTree::fromXml(*xml);
        if (!root.isValid()) return;

        // Preserve any per-param locked values before replacing APVTS state.
        std::vector<std::pair<juce::RangedAudioParameter*, float>> preserved;
        for (auto* p : getParameters()) {
            auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p);
            if (ranged != nullptr && midiCc_.isLocked(ranged->getParameterID()))
                preserved.emplace_back(ranged, ranged->getValue());
        }

        if (isLegacyV1) {
            juce::ValueTree cleanParams = root.createCopy();
            cleanParams.removeProperty("hwStateB64", nullptr);
            apvts.replaceState(cleanParams);
            suite::resetMissingUnisonParams(apvts, xml.get());
        }
        if (!isLegacyV1) {
            if (auto paramsTree = root.getChildWithName(apvts.state.getType()); paramsTree.isValid())
                apvts.replaceState(paramsTree.createCopy());
            suite::resetMissingUnisonParams(apvts, xml->getChildByName(apvts.state.getType()));
        }

        // replaceState keeps a raw host value, such as 0.6, in a bool parameter.
        for (auto* p : getParameters())
            if (auto* b = dynamic_cast<juce::AudioParameterBool*>(p)) p->setValue(b->get() ? 1.0f : 0.0f);

        const juce::String savedRom = root.getProperty("romPath").toString();
        if (savedRom.isNotEmpty() && savedRom != loadedRomPath_) {
            const juce::File rf(savedRom);
            if (rf.exists()) loadRomFromFile(rf);
        }

        const juce::String b64 = isLegacyV1 ? xml->getStringAttribute("hwStateB64")
                                            : root.getProperty("hwStateB64").toString();
        const juce::String editB64 = root.getProperty("editTone59B64").toString();

        ApvtsSyncBundle legacyBundle;
        bool needLegacySync = false;
        bool extRestored = false;
        auto restoredLimMode = suite::SafetyLimiter::Mode::SoftClip;
        float restoredLimCeil = -0.3f;
        {
            std::lock_guard<std::mutex> lock(boardMutex_);
            if (b64.isNotEmpty()) {
                juce::MemoryOutputStream mos;
                if (juce::Base64::convertFromBase64(mos, b64) && mos.getDataSize() > 0) {
                    for (int b = 0; b < kHwBoardCount; ++b) {
                        boards_[size_t(b)]->loadState(static_cast<const uint8_t*>(mos.getData()), mos.getDataSize());
                        boards_[size_t(b)]->analogMut().seedBankVariance(b);
                    }
                    clearHwVoiceRoutingLocked();
                }
            }
            if (root.hasProperty("activeBankId")) activeBankId_ = root.getProperty("activeBankId").toString();
            if (root.hasProperty("activeBankName")) activeBankName_ = root.getProperty("activeBankName").toString();
            if (root.hasProperty("activeBankSlot")) activeBankSlot_ = int(root.getProperty("activeBankSlot"));
            if (root.hasProperty("activePatchUri")) activePatchUri_ = root.getProperty("activePatchUri").toString();

            const uint8_t bank0to3 = (activeBankId_ == "cartridge" || activeBankId_ == kAlanMBankId) ? uint8_t(0)
                                   : (activeBankId_ == "internal") ? uint8_t(1)
                                   : (activeBankId_ == "preset_b") ? uint8_t(3) : uint8_t(2);
            if (editB64.isNotEmpty()) {
                juce::MemoryOutputStream mos;
                if (juce::Base64::convertFromBase64(mos, editB64) && mos.getDataSize() == 59) {
                    jx8p::Tone59 t{};
                    std::memcpy(t.data(), mos.getData(), 59);
                    jx8p::JX8PSysex::sanitizeTone59(t);
                    standalone_.loadTone59(t, bank0to3, uint8_t(activeBankSlot_ & 0x1F));
                    forEachBoardLocked([&](auto& b) { b.pushTone59ToHardware(t); });
                }
            }

            if (isLegacyV1 && board_.hasRoms()) {
                legacyBundle = captureEngineToApvtsLocked();
                needLegacySync = true;
            }
            if (!isLegacyV1) {
                const auto& specs = jx8p::toneParamSpecs();
                for (size_t i = 0; i < specs.size(); ++i) {
                    const int v = std::clamp(int(std::lround(apvts.getRawParameterValue(specs[i].apvtsId)->load())), 0, 127);
                    lastToneVal_[i] = v;
                    forEachBoardLocked([&](auto& b) { b.setWorkRamParam(specs[i].paramIndex, uint8_t(v)); });
                    standalone_.setToneParam(specs[i].paramIndex, uint8_t(v));
                }
                // Clear the edit-display hold set by setToneParam so the restored VFD bank prefix shows immediately.
                const auto restoredTone = standalone_.currentTone();
                standalone_.loadTone59(restoredTone, bank0to3, uint8_t(activeBankSlot_ & 0x1F));
                midiCc_.restoreState(root);
                if (auto abTree = root.getChildWithName("OpenAMAbCompare"); abTree.isValid()) {
                    if (auto abXml = abTree.createXml()) abSlots_.fromXml(abXml.get());
                }
                if (auto extTree = root.getChildWithName("OpenAMExtendedSettings"); extTree.isValid()) {
                    if (auto extXml = extTree.createXml()) {
                        suite::ExtendedSettings restored;
                        restored.fromXml(extXml.get());
                        extSettings_ = restored;
                        rtSettings_.publish(extSettings_.rt);
                        restoredLimMode = suite::SafetyLimiter::effectiveMode(extSettings_.rt.limiterMode, extSettings_.rt.zeroLatencyMode);
                        restoredLimCeil = extSettings_.rt.limiterCeilingDb;
                        extRestored = true;
                    }
                }
                if (root.hasProperty("editorWidth"))
                    savedEditorW_.store(int(root.getProperty("editorWidth")), std::memory_order_relaxed);
                if (root.hasProperty("editorHeight"))
                    savedEditorH_.store(int(root.getProperty("editorHeight")), std::memory_order_relaxed);
                if (root.hasProperty("pg800Expanded"))
                    pg800Expanded_.store(bool(root.getProperty("pg800Expanded")), std::memory_order_relaxed);
            }
            refreshSnapshotLocked();
        }

        if (extRestored) {
            safetyLimiter_.setMode(restoredLimMode);
            safetyLimiter_.setCeilingDb(restoredLimCeil);
            safetyLimiter_.setMasterVolumeDb(0.0f);
            setLatencySamples(suite::SafetyLimiter::latencyForMode(restoredLimMode));
        }

        if (needLegacySync) applyApvtsBundleUnlocked(legacyBundle, true);
        if (!preserved.empty()) {
            for (const auto& [ranged, val] : preserved) ranged->setValueNotifyingHost(val);
            std::lock_guard<std::mutex> lock(boardMutex_);
            syncApvtsToEngineLocked();
            refreshSnapshotLocked();
        }
    }

    lastSavedBlock_ = capturePatchStateBlock();
    lastSession_.onExternalStateRestored();
}

bool OpenJX8PProcessor::tryLoadZip(const juce::File& zipFile) {
    if (!zipFile.existsAsFile()) return false;
    juce::ZipFile zf(zipFile);
    if (zf.getNumEntries() <= 0) return false;

    std::vector<uint8_t> romA;
    std::vector<uint8_t> romB;
    for (int i = 0; i < zf.getNumEntries(); ++i) {
        auto* entry = zf.getEntry(i);
        if (!entry) continue;
        if (entry->uncompressedSize != 16384 && entry->uncompressedSize != 8192) continue;
        std::unique_ptr<juce::InputStream> is(zf.createStreamForEntry(i));
        if (!is) continue;
        std::vector<uint8_t> buf(size_t(entry->uncompressedSize));
        if (is->read(buf.data(), int(buf.size())) != int(buf.size())) continue;
        if (isValidCpuARom(buf.data(), buf.size())) {
            romA = std::move(buf);
            continue;
        }
        if (isValidCpuBRom(buf.data(), buf.size())) romB = std::move(buf);
    }

    if (romA.size() != 16384 || romB.size() != 8192) return false;
    std::vector<uint8_t> combined;
    combined.insert(combined.end(), romA.begin(), romA.end());
    combined.insert(combined.end(), romB.begin(), romB.end());
    const std::string sha = suite::sha256Hex(combined.data(), combined.size());
    const uint32_t crc = suite::crc32(combined.data(), combined.size());

    ApvtsSyncBundle bundle;
    bool loaded = false;
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        loaded = board_.loadRoms(romA.data(), romA.size(), romB.data(), romB.size());
        if (loaded) {
            for (int b = 1; b < kHwBoardCount; ++b) {
                boards_[size_t(b)]->setSampleRate(sampleRate_);
                boards_[size_t(b)]->loadRoms(romA.data(), romA.size(), romB.data(), romB.size());
                boards_[size_t(b)]->analogMut().seedBankVariance(b);
            }
            clearHwVoiceRoutingLocked();
            seedAlanMCartridgeLocked();
            loadedRomPath_ = zipFile.getFullPathName();
            romSourceName_ = zipFile.getFileName();
            loadedRomSha256_ = sha;
            loadedRomCrc32_ = crc;
            setToastLocked("Loaded JX-8P v2.1 ROMs from " + romSourceName_, 3.5);
            bundle = captureEngineToApvtsLocked();
            refreshSnapshotLocked();
        }
    }
    if (loaded) applyApvtsBundleUnlocked(bundle, false);
    return loaded;
}

bool OpenJX8PProcessor::tryLoadDirectory(const juce::File& dir) {
    if (!dir.isDirectory()) return false;

    std::vector<uint8_t> romA;
    std::vector<uint8_t> romB;
    juce::String pairName;
    for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*")) {
        const auto sz = f.getSize();
        if (sz == 16384 && romA.empty()) {
            juce::MemoryBlock mb;
            if (f.loadFileAsData(mb) && isValidCpuARom(static_cast<const uint8_t*>(mb.getData()), mb.getSize())) {
                romA.assign(static_cast<const uint8_t*>(mb.getData()), static_cast<const uint8_t*>(mb.getData()) + 16384);
                pairName = f.getFileName();
            }
            continue;
        }
        if (sz == 8192 && romB.empty()) {
            juce::MemoryBlock mb;
            if (f.loadFileAsData(mb) && isValidCpuBRom(static_cast<const uint8_t*>(mb.getData()), mb.getSize()))
                romB.assign(static_cast<const uint8_t*>(mb.getData()), static_cast<const uint8_t*>(mb.getData()) + 8192);
        }
    }
    if (romA.size() == 16384 && romB.size() == 8192) {
        std::vector<uint8_t> combined;
        combined.insert(combined.end(), romA.begin(), romA.end());
        combined.insert(combined.end(), romB.begin(), romB.end());
        const std::string sha = suite::sha256Hex(combined.data(), combined.size());
        const uint32_t crc = suite::crc32(combined.data(), combined.size());

        ApvtsSyncBundle bundle;
        bool loaded = false;
        {
            std::lock_guard<std::mutex> lock(boardMutex_);
            loaded = board_.loadRoms(romA.data(), romA.size(), romB.data(), romB.size());
            if (loaded) {
                for (int b = 1; b < kHwBoardCount; ++b) {
                    boards_[size_t(b)]->setSampleRate(sampleRate_);
                    boards_[size_t(b)]->loadRoms(romA.data(), romA.size(), romB.data(), romB.size());
                    boards_[size_t(b)]->analogMut().seedBankVariance(b);
                }
                clearHwVoiceRoutingLocked();
                seedAlanMCartridgeLocked();
                loadedRomPath_ = dir.getFullPathName();
                romSourceName_ = pairName;
                loadedRomSha256_ = sha;
                loadedRomCrc32_ = crc;
                setToastLocked("Loaded JX-8P v2.1 ROM pair from " + dir.getFileName(), 3.5);
                bundle = captureEngineToApvtsLocked();
                refreshSnapshotLocked();
            }
        }
        if (loaded) {
            applyApvtsBundleUnlocked(bundle, false);
            return true;
        }
    }

    for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*.zip")) {
        const auto lower = f.getFileName().toLowerCase();
        if (lower.contains("jx8p") || lower.contains("jx-8p") || lower.contains("jx_8p")) {
            if (tryLoadZip(f)) return true;
        }
    }
    return false;
}

bool OpenJX8PProcessor::autoDiscoverAndLoadRoms() {
    juce::Array<juce::File> searchDirs;
    const auto docs = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    searchDirs.add(docs.getChildFile("Alan Marcero/OpenAM-JX8P/ROMs"));
    searchDirs.add(docs.getChildFile("OpenAM-JX8P/ROMs"));
    searchDirs.add(docs.getChildFile("OpenAM-JX8P"));
    searchDirs.add(docs.getChildFile("OpenJX8P/ROMs"));
    searchDirs.add(docs.getChildFile("OpenJX8P"));
    searchDirs.add(juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Downloads"));
    searchDirs.add(juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory());
    searchDirs.add(juce::File::getCurrentWorkingDirectory());
    searchDirs.add(juce::File::getCurrentWorkingDirectory().getChildFile("roms"));

    for (const auto& d : searchDirs) {
        if (tryLoadDirectory(d)) return true;
    }
    return false;
}

bool OpenJX8PProcessor::loadRomFromFile(const juce::File& file) {
    if (!file.exists()) return false;
    bool ok = false;
    if (file.isDirectory()) ok = tryLoadDirectory(file);
    if (!ok && file.hasFileExtension(".zip")) ok = tryLoadZip(file);
    if (!ok && (file.hasFileExtension(".syx") || file.hasFileExtension(".mid"))) ok = loadSysexFromFile(file);
    if (!ok && !file.isDirectory()) ok = tryLoadDirectory(file.getParentDirectory());
    if (ok) rebuildPatchManagerBanks();
    return ok;
}

bool OpenJX8PProcessor::loadSysexFromFile(const juce::File& file) {
    juce::MemoryBlock mb;
    if (!file.loadFileAsData(mb) || mb.getSize() < 8) return false;
    if (mb.getSize() > jx8p::JX8PSysex::kMaxArchiveBytes) return false;

    const auto parsed = jx8p::JX8PSysex::parseSmfOrSysex(
        static_cast<const uint8_t*>(mb.getData()), mb.getSize(), true);
    if (parsed.tones.empty()) return false;

    ApvtsSyncBundle bundle;
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        if (parsed.tones.size() >= 32) {
            for (size_t i = 0; i < 32; ++i) cartSramTones_[i] = parsed.tones[i];
        }
        const auto& tone = parsed.tones.front();
        standalone_.loadTone59(tone, standalone_.getActiveBank(), standalone_.getActiveToneNum());
        if (parsed.hasLevel2) {
            standalone_.setBendRangeIndex(parsed.level2.bendRange >> 5);
            standalone_.setPortamentoTime(float(parsed.level2.portaTime) / 127.0f);
            standalone_.setPortamentoOn(parsed.level2.portaSw >= 64);
            standalone_.setKeyAssignMode(jx8p::keyAssignHwCodeToIndex(parsed.level2.assignMode));
            standalone_.setBendLfoDepth(parsed.level2.bendLfoDepth);
            standalone_.setUnisonDetune(parsed.level2.unisonDetune);
        }
        forEachBoardLocked([&](auto& b) { b.pushTone59ToHardware(tone); });
        setToastLocked("Imported " + juce::String(int(parsed.tones.size()))
                       + " JX-8P tone(s) from " + file.getFileName(), 3.0);
        bundle = captureEngineToApvtsLocked();
        refreshSnapshotLocked();
    }
    applyApvtsBundleUnlocked(bundle, true);
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        syncApvtsToEngineLocked();
        refreshSnapshotLocked();
    }
    pushUndoCheckpoint("sysex");
    lastSession_.markDirty();
    return true;
}

bool OpenJX8PProcessor::exportCurrentToneSysex(const juce::File& file) {
    jx8p::Tone59 tone{};
    uint8_t ch = 0;
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        tone = board_.hasRoms() ? board_.captureEditTone59() : standalone_.currentTone();
        ch = uint8_t(board_.getBasicMidiChannel() & 0x0F);
    }
    const auto syx = jx8p::JX8PSysex::encodeToneApr(tone, ch);
    const bool ok = file.replaceWithData(syx.data(), syx.size());
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        setToastLocked(ok ? ("Exported JX-8P APR SysEx: " + file.getFileName()) : "SysEx export failed", 3.0);
        refreshSnapshotLocked();
    }
    return ok;
}

bool OpenJX8PProcessor::exportCurrentBankSysex(const juce::File& file) {
    std::array<jx8p::Tone59, 32> bank{};
    uint8_t ch = 0;
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        ch = uint8_t(board_.getBasicMidiChannel() & 0x0F);
        bank = internalSramTones_;
        if (activeBankId_ == "preset_a" && !bundledBanks_.empty()) {
            for (size_t i = 0; i < 32 && i < bundledBanks_[0].tones.size(); ++i) bank[i] = bundledBanks_[0].tones[i];
        }
        if (activeBankId_ == "preset_b" && bundledBanks_.size() > 1) {
            for (size_t i = 0; i < 32 && i < bundledBanks_[1].tones.size(); ++i) bank[i] = bundledBanks_[1].tones[i];
        }
        if (activeBankId_ == "cartridge") bank = cartSramTones_;
    }
    const auto bytes = jx8p::JX8PSysex::encodeBank32(bank, ch);
    const bool ok = file.replaceWithData(bytes.data(), bytes.size());
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        setToastLocked(ok ? ("Exported 32-Patch Bank: " + file.getFileName()) : "Bank export failed", 3.0);
        refreshSnapshotLocked();
    }
    return ok;
}

bool OpenJX8PProcessor::exportNvramBackup(const juce::File& file) {
    std::array<uint8_t, 4096> dump{};
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        std::memcpy(dump.data(), board_.patchRam().data(), 2048);
        std::memcpy(dump.data() + 2048, board_.cartRam().data(), 2048);
    }
    return file.replaceWithData(dump.data(), dump.size());
}

bool OpenJX8PProcessor::importNvramBackup(const juce::File& file) {
    juce::MemoryBlock mb;
    if (!file.loadFileAsData(mb) || mb.getSize() < 2048) return false;
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        const auto* d = static_cast<const uint8_t*>(mb.getData());
        forEachBoardLocked([&](auto& b) {
            b.loadPatchRam(d, 2048);
            if (mb.getSize() >= 4096) b.loadCartRam(d + 2048, 2048);
        });
        refreshSnapshotLocked();
    }
    // Bug #1: boardMutex_ is unlocked BEFORE calling rebuildPatchManagerBanks() (no deadlock!).
    rebuildPatchManagerBanks();
    lastSession_.markDirty();
    return true;
}

suite::HardwareRomInfo OpenJX8PProcessor::buildHardwareRomInfo() const {
    std::lock_guard<std::mutex> lock(boardMutex_);
    suite::HardwareRomInfo info;
    info.isHardwareEmulator = true;
    info.expectedFiles = "Optional BYOR v2.1 EPROMs: 16KB jx8p21a.rom + 8KB jx8-21b.rom (or .zip)";
    info.loadedPath = loadedRomPath_;
    info.sha256 = juce::String(loadedRomSha256_);
    info.crc32Hex = board_.hasRoms() ? juce::String::formatted("0x%08X", loadedRomCrc32_) : "Standalone";
    info.firmwareRevision = board_.hasRoms()
        ? "JX-8P v2.1 Dual-CPU (4x HD6303R + 8031, 24 Voices)"
        : "Standalone Silicon Mode (24x DCO + IR3R05 + MN3009/MN3101)";
    info.dspTelemetry = juce::String::formatted(
        "24x IR3R05 VCF + MN3009/MN3101 BBD Chorus | Load %.1f%%", lastCpuPct_);
    return info;
}

void OpenJX8PProcessor::pressButton(jx8p::JX8PBoard::Button btn, bool down) {
    UiCmd c;
    c.type = UiCmd::Type::PressBtn;
    c.i1 = int(btn);
    c.i2 = down ? 1 : 0;
    enqueueCmd(c);

    ApvtsSyncBundle bundle;
    bool syncApvts = false;
    {
        std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
        if (lock.owns_lock()) {
            drainUiCommandsLocked();
            if (down && !board_.hasRoms()) {
                bundle = captureEngineToApvtsLocked();
                syncApvts = true;
            }
            refreshSnapshotLocked();
        }
    }
    if (syncApvts) applyApvtsBundleUnlocked(bundle, true);
}

void OpenJX8PProcessor::tapButton(jx8p::JX8PBoard::Button btn) {
    ApvtsSyncBundle bundle;
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        if (board_.hasRoms()) forEachBoardLocked([&](auto& b) { b.tapButton(btn, 35.0); });
        if (!board_.hasRoms()) applyStandalonePanelButtonLocked(btn, true);
        bundle = captureEngineToApvtsLocked();
        refreshSnapshotLocked();
    }
    applyApvtsBundleUnlocked(bundle, true);
}

void OpenJX8PProcessor::selectEditMapParam(uint8_t paramIndex) {
    UiCmd c;
    c.type = UiCmd::Type::SelectEditParam;
    c.i1 = int(paramIndex);
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::setBendRangeIndex(int idx) {
    const int clamped = std::clamp(idx, 0, 3);
    setParamSynced(apvts, "bend_range", float(clamped));
    UiCmd c;
    c.type = UiCmd::Type::BendRange;
    c.i1 = clamped;
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::setPortamentoOn(bool on) {
    setParamSynced(apvts, "porta_on", on ? 1.0f : 0.0f);
    UiCmd c;
    c.type = UiCmd::Type::PortaOn;
    c.i1 = on ? 1 : 0;
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::setHoldPedal(bool down) {
    UiCmd c;
    c.type = UiCmd::Type::HoldPedal;
    c.i1 = down ? 1 : 0;
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::setModTrigger(bool pushed) {
    UiCmd c;
    c.type = UiCmd::Type::ModTrig;
    c.i1 = pushed ? 1 : 0;
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::setModWheel(float norm01) {
    UiCmd c;
    c.type = UiCmd::Type::ModWheel;
    c.f1 = std::clamp(norm01, 0.0f, 1.0f);
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::setPortamentoTime(float norm01) {
    const float v = std::clamp(norm01, 0.0f, 1.0f);
    setParamSynced(apvts, "porta_time", v);
    UiCmd c;
    c.type = UiCmd::Type::PortaTime;
    c.f1 = v;
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::setEditSlider(float norm01) {
    const float v = std::clamp(norm01, 0.0f, 1.0f);
    setParamSynced(apvts, "edit_slider", v);
    UiCmd c;
    c.type = UiCmd::Type::EditSlider;
    c.f1 = v;
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::setPitchBend(float bipolar) {
    UiCmd c;
    c.type = UiCmd::Type::PitchBend;
    c.f1 = std::clamp(bipolar, -1.0f, 1.0f);
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::setAftertouch(float norm01) {
    const float v = std::clamp(norm01, 0.0f, 1.0f);
    setParamSynced(apvts, "aftertouch", v);
    UiCmd c;
    c.type = UiCmd::Type::Aftertouch;
    c.f1 = v;
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::setKeyPressure(float norm01) {
    UiCmd c;
    c.type = UiCmd::Type::KeyPressure;
    c.f1 = std::clamp(norm01, 0.0f, 1.0f);
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::setKeyAssignMode(int mode0to5) {
    const int m = std::clamp(mode0to5, 0, 5);
    setParamSynced(apvts, "key_assign_mode", float(m));
    UiCmd c;
    c.type = UiCmd::Type::KeyAssign;
    c.i1 = m;
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::setAftertouchMode(int mode0to3) {
    const int m = std::clamp(mode0to3, 0, 3);
    setParamSynced(apvts, "aftertouch_mode", float(m));
    UiCmd c;
    c.type = UiCmd::Type::AtMode;
    c.i1 = m;
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::setBendLfoDepth(uint8_t val7) {
    const int v = std::clamp(int(val7), 0, 127);
    setParamSynced(apvts, "bend_lfo_depth", float(v));
    UiCmd c;
    c.type = UiCmd::Type::BendLfo;
    c.i1 = v;
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::setUnisonDetune(uint8_t val7) {
    const int v = std::clamp(int(val7), 0, 127);
    setParamSynced(apvts, "unison_detune", float(v));
    UiCmd c;
    c.type = UiCmd::Type::UniDetune;
    c.i1 = v;
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::setTurboMidi(bool enabled) {
    setParamSynced(apvts, "turbo_midi", enabled ? 1.0f : 0.0f);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        const bool turbo = enabled && rtSettings_.read().turboMidi;
        forEachBoardLocked([&](auto& b) { b.setTurboSerial(turbo); });
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::setToneNameChar(int idx0to9, char asciiChar) {
    const int idx = std::clamp(idx0to9, 0, 9);
    const uint8_t raw = static_cast<uint8_t>(asciiChar) & 0x7Fu;
    const int ch = (raw >= 0x20u && raw <= 0x7Eu) ? int(raw) : int(' ');
    UiCmd c;
    c.type = UiCmd::Type::ToneNameChar;
    c.i1 = idx;
    c.i2 = ch;
    enqueueCmd(c);
    patchDirty_.store(true, std::memory_order_relaxed);
    lastSession_.markDirty();
    {
        std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
        if (lock.owns_lock()) {
            drainUiCommandsLocked();
            refreshSnapshotLocked();
        }
    }
    pushUndoCheckpoint("name");
}

void OpenJX8PProcessor::setInternalProtect(bool protect) {
    UiCmd c;
    c.type = UiCmd::Type::IntProtect;
    c.i1 = protect ? 1 : 0;
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::setCartridgeInserted(bool inserted) {
    UiCmd c;
    c.type = UiCmd::Type::CartIns;
    c.i1 = inserted ? 1 : 0;
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::setCartridgeProtect(bool protect) {
    UiCmd c;
    c.type = UiCmd::Type::CartProt;
    c.i1 = protect ? 1 : 0;
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::sendPg800Param(uint8_t paramIndex, uint8_t value7bit) {
    const auto pid = pg800ParamIdFor(paramIndex);
    const int val7 = std::clamp(int(value7bit), 0, 127);
    if (pid.isNotEmpty()) setParamSynced(apvts, pid, float(val7));
    UiCmd c;
    c.type = UiCmd::Type::Pg800;
    c.i1 = int(paramIndex);
    c.i2 = val7;
    enqueueCmd(c);
    patchDirty_.store(true, std::memory_order_relaxed);
    lastSession_.markDirty();

    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::sendPg800ManualMode() {
    UiCmd c;
    c.type = UiCmd::Type::PgManual;
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::sendLocalKey(int midiNote, int velocity) {
    UiCmd c;
    c.type = UiCmd::Type::LocalKey;
    c.i1 = midiNote;
    c.i2 = velocity;
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::triggerAuditionChord(bool down) {
    UiCmd c;
    c.type = UiCmd::Type::Audition;
    c.i1 = down ? 1 : 0;
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::triggerVersionBanner() {
    std::lock_guard<std::mutex> lock(boardMutex_);
    if (!board_.hasRoms()) {
        setToastLocked("OpenAM-JX8P v2.0.0 Standalone Silicon (664 Presets Ready)", 3.0);
        refreshSnapshotLocked();
        return;
    }
    board_.reset(false, 0x01);
    board_.runMilliseconds(180.0);
    setToastLocked("JX-8P v2.1 Firmware Power-On Self-Test", 3.0);
    refreshSnapshotLocked();
}

void OpenJX8PProcessor::allNotesOff() {
    midiCc_.clearPerformance();
    UiCmd c;
    c.type = UiCmd::Type::Panic;
    enqueueCmd(c);
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (lock.owns_lock()) {
        drainUiCommandsLocked();
        refreshSnapshotLocked();
    }
}

void OpenJX8PProcessor::uiBeginParamGesture(const juce::String& id) {
    if (auto* p = apvts.getParameter(id)) p->beginChangeGesture();
}

void OpenJX8PProcessor::uiEndParamGesture(const juce::String& id) {
    if (auto* p = apvts.getParameter(id)) p->endChangeGesture();
    pushUndoCheckpoint("param");
}

void OpenJX8PProcessor::pushUndoCheckpoint(const char* label) {
    undo_.pushSnapshot(capturePatchStateBlock(), label != nullptr ? label : "edit");
}

void OpenJX8PProcessor::setToastLocked(const juce::String& msg, double seconds) {
    copyCString(statusToastBuf_, msg.toRawUTF8());
    toastFramesRemaining_ = int(std::lround(seconds * sampleRate_));
}

void OpenJX8PProcessor::setDemoSnapshotState(bool frozen) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    demoFrozen_ = frozen;
    if (frozen) {
        standalone_.setKeyAssignMode(0);
        standalone_.setAftertouchMode(1);
        standalone_.setEditMode(0, 23);
        standalone_.setPitchBend(0.0f);
        standalone_.setModWheel(0.32f);
        modWheelNorm_ = 0.32f;
        statusToastBuf_[0] = '\0';
        toastFramesRemaining_ = 0;
    }
    refreshSnapshotLocked();
}

void OpenJX8PProcessor::refreshSnapshotLocked() {
    JX8PUiSnapshotPod s;
    const bool useRom = board_.hasRoms();
    s.romLoaded = useRom;
    copyCString(s.romSource, romSourceName_.toRawUTF8());

    if (useRom) {
        const auto& vfd = board_.getVfd();
        std::memcpy(s.vfdChars, vfd.chars, 16);
        std::memcpy(s.vfdBlink, vfd.blink, 16);
        s.vfdCursorCol = vfd.cursorCol();
        s.vfdCursorBlink = vfd.cursorBlink();
        s.leds = board_.getPanelLeds();
        s.activeBank = board_.getActiveBank();
        s.activeToneNum = board_.getActiveToneNum();
        s.keyAssignMode = board_.getKeyAssignMode();
        s.editMode = board_.getEditMode();
        s.editParamIndex = board_.getEditParamIndex();
        s.aftertouchMask = board_.getAftertouchMask();
        for (int p = 0; p < 48; ++p) s.params[size_t(p)] = board_.getCurrentParamValue(p);
        for (int slot = 0; slot < 32; ++slot) {
            const auto nm = board_.getBankSlotName(s.activeBank, slot);
            copyCString(s.bankToneNames[size_t(slot)], nm.c_str());
        }
        s.bendRangeIdx = board_.getBendRangeIndex();
        s.portaOn = board_.getPortamentoOn();
        s.holdPedal = board_.getHoldPedal();
        s.modPush = board_.getModTrigger();
        s.portaTime = board_.getPortamentoTime();
        s.editSlider = board_.getEditSlider();
        s.pitchBend = board_.getPitchBend();
        s.aftertouch = board_.getAftertouch();
        s.chorusMode = board_.analog().getChorusMode();
        s.dco1Wave = board_.analog().getDcoWave(0);
        s.dco2Wave = board_.analog().getDcoWave(1);
        s.xmodMode = board_.analog().getXModMode();
        s.hpfStep = board_.analog().getHpfStep();
        for (int b = 0; b < kHwBoardCount; ++b) {
            for (int v = 0; v < kHwVoicesPerBoard; ++v) {
                s.voices[size_t(b * kHwVoicesPerBoard + v)] = boards_[size_t(b)]->analog().getVoiceTelemetry(v);
            }
        }
        board_.analog().copyScopeSamples(s.scope.data(), 1024);
        const auto curNm = board_.getCurrentToneName();
        copyCString(s.activeProgramName, curNm.c_str());
        const auto rawTone = board_.captureEditTone59();
        for (size_t i = 0; i < 10; ++i) {
            const uint8_t ch = rawTone[i] & 0x7Fu;
            s.toneNameChars[i] = (ch >= 0x20u && ch <= 0x7Eu) ? static_cast<char>(ch) : ' ';
        }
    }

    if (!useRom) {
        const std::string vfdTxt = standalone_.getVfdText();
        for (int i = 0; i < 16; ++i) {
            s.vfdChars[i] = (size_t(i) < vfdTxt.size()) ? vfdTxt[size_t(i)] : ' ';
            s.vfdBlink[i] = false;
        }
        s.leds = standalone_.getPanelLeds();
        s.activeBank = standalone_.getActiveBank();
        s.activeToneNum = standalone_.getActiveToneNum();
        s.keyAssignMode = jx8p::keyAssignIndexToHwCode(standalone_.getKeyAssignMode());
        s.editMode = standalone_.getEditMode();
        s.editParamIndex = standalone_.getEditParamIndex();
        s.aftertouchMask = standalone_.getAftertouchMask();
        for (int p = 0; p < 48; ++p) s.params[size_t(p)] = standalone_.getToneParam(uint8_t(p));
        for (int slot = 0; slot < 32; ++slot) {
            std::string nm = "INIT TONE ";
            if (s.activeBank == 0) nm = jx8p::JX8PSysex::toneNameString(cartSramTones_[size_t(slot)]);
            if (s.activeBank == 1) nm = jx8p::JX8PSysex::toneNameString(internalSramTones_[size_t(slot)]);
            if (s.activeBank == 2 && !bundledBanks_.empty() && size_t(slot) < bundledBanks_[0].tones.size())
                nm = jx8p::JX8PSysex::toneNameString(bundledBanks_[0].tones[size_t(slot)]);
            if (s.activeBank == 3 && bundledBanks_.size() > 1 && size_t(slot) < bundledBanks_[1].tones.size())
                nm = jx8p::JX8PSysex::toneNameString(bundledBanks_[1].tones[size_t(slot)]);
            copyCString(s.bankToneNames[size_t(slot)], nm.c_str());
        }
        s.bendRangeIdx = standalone_.getBendRangeIndex();
        s.portaOn = standalone_.getPortamentoOn();
        s.holdPedal = standalone_.getHoldPedal();
        s.modPush = standalone_.getModPush();
        s.portaTime = standalone_.getPortamentoTime();
        s.editSlider = standalone_.getEditSlider();
        s.pitchBend = standalone_.getPitchBend();
        s.aftertouch = standalone_.getAftertouchSlider();
        s.chorusMode = standalone_.analog().getChorusMode();
        s.dco1Wave = standalone_.analog().getDcoWave(0);
        s.dco2Wave = standalone_.analog().getDcoWave(1);
        s.xmodMode = standalone_.analog().getXModMode();
        s.hpfStep = standalone_.analog().getHpfStep();
        for (int v = 0; v < kTotalVoices; ++v) s.voices[size_t(v)] = standalone_.getVoiceTelemetry(v);
        standalone_.analog().copyScopeSamples(s.scope.data(), 1024);
        const auto curNm = standalone_.getCurrentToneName();
        copyCString(s.activeProgramName, curNm.c_str());
        const auto& rawTone = standalone_.currentTone();
        for (size_t i = 0; i < 10; ++i) {
            const uint8_t ch = rawTone[i] & 0x7Fu;
            s.toneNameChars[i] = (ch >= 0x20u && ch <= 0x7Eu) ? static_cast<char>(ch) : ' ';
        }
    }

    if (demoFrozen_) {
        // Deterministic frozen telemetry for bit-identical headless screenshots.
        for (size_t i = 0; i < s.scope.size(); ++i) {
            const float ph = float(i) * 0.045f;
            s.scope[i] = 0.52f * std::sin(ph) + 0.24f * std::sin(ph * 2.0f + 0.6f) + 0.12f * std::sin(ph * 3.0f);
        }
        static constexpr float kDemoVcf[6] = { 0.74f, 0.62f, 0.81f, 0.55f, 0.42f, 0.68f };
        static constexpr float kDemoVca[6] = { 0.82f, 0.68f, 0.75f, 0.48f, 0.20f, 0.61f };
        for (int v = 0; v < 6; ++v) {
            s.voices[size_t(v)].vcfCv = kDemoVcf[v];
            s.voices[size_t(v)].vcaCv = kDemoVca[v];
            s.voices[size_t(v)].active = (v != 4);
        }
    }

    s.modWheel = modWheelNorm_;
    s.bendLfoDepth = standalone_.getBendLfoDepth();
    s.unisonDetune = standalone_.getUnisonDetune();
    s.masterTuneHz = board_.hasRoms() ? board_.analog().getMasterTuneHz() : standalone_.getMasterTuneHz();
    s.turboMidi = MidiCcMapping::valueForEntry(ccTurboMidi_) > 0.5f;

    int curProg = int(s.activeToneNum & 0x1F);
    if (s.activeBank == 3) curProg = 32 + int(s.activeToneNum & 0x1F);
    if (s.activeBank == 1) curProg = 64 + int(s.activeToneNum & 0x1F);
    s.currentProgram = curProg;
    currentProgramAtomic_.store(curProg, std::memory_order_relaxed);
    auto& ipn = internalProgNamesBuf_.writeSlot();
    size_t slotIdx = 0;
    while (slotIdx < 32u) {
        char raw10[11]{};
        size_t ch = 0;
        while (ch < 10u) {
            const uint8_t romByte = board_.patchRam()[0x060u + slotIdx * 0x3Bu + ch];
            const uint8_t sramByte = internalSramTones_[slotIdx][ch];
            const uint8_t c = (useRom ? romByte : sramByte) & 0x7Fu;
            const char printable = static_cast<char>(c);
            raw10[ch] = (c >= 0x20u && c <= 0x7Eu) ? printable : ' ';
            ++ch;
        }
        raw10[10] = '\0';
        size_t start = 0;
        size_t end = 10;
        if (!useRom) {
            while (end > 0 && raw10[end - 1] == ' ') --end;
            while (start < end && raw10[start] == ' ') ++start;
        }
        raw10[end] = '\0';
        std::snprintf(ipn.formatted[slotIdx].data(), ipn.formatted[slotIdx].size(),
                      "I-%02d %s", static_cast<int>(slotIdx) + 1, raw10 + start);
        ++slotIdx;
    }
    internalProgNamesBuf_.publish();
    copyCString(s.activeBankId, activeBankId_.toRawUTF8());
    copyCString(s.activeBankName, activeBankName_.toRawUTF8());
    copyCString(s.activePatchUri, activePatchUri_.toRawUTF8());
    s.patchDirty = patchDirty_.load(std::memory_order_relaxed);

    s.activeNotes = midiActiveNotes_;
    s.internalProtect = board_.getInternalProtect();
    s.cartridgeInserted = board_.getCartridgeInserted();
    s.cartridgeProtect = board_.getCartridgeProtect();
    s.auditionChordActive = auditionChordActive_;
    s.peakL = demoFrozen_ ? 0.58f : std::max(peakL_.load(std::memory_order_relaxed), safetyLimiter_.peakL());
    s.peakR = demoFrozen_ ? 0.54f : std::max(peakR_.load(std::memory_order_relaxed), safetyLimiter_.peakR());
    s.limiterGrDb = safetyLimiter_.gainReductionDb();
    s.clipped = safetyLimiter_.clipped();
    s.cpuLoadPct = lastCpuPct_;
    s.cpuACycles = board_.cpuA().totalCycles;
    s.cpuBCycles = board_.cpuB().totalCycles;
    copyCString(s.statusToast, statusToastBuf_);

    snapPodBuf_.publish(s);
}

JX8PUiSnapshot OpenJX8PProcessor::getUiSnapshot() const {
    const auto pod = snapPodBuf_.read();
    JX8PUiSnapshot s;
    s.romLoaded = pod.romLoaded;
    s.romSource = juce::String(pod.romSource);
    std::memcpy(s.vfdChars, pod.vfdChars, 16);
    std::memcpy(s.vfdBlink, pod.vfdBlink, 16);
    s.vfdCursorCol = pod.vfdCursorCol;
    s.vfdCursorBlink = pod.vfdCursorBlink;
    s.leds = pod.leds;
    s.activeBank = pod.activeBank;
    s.activeToneNum = pod.activeToneNum;
    s.keyAssignMode = pod.keyAssignMode;
    s.editMode = pod.editMode;
    s.editParamIndex = pod.editParamIndex;
    s.aftertouchMask = pod.aftertouchMask;
    s.currentProgram = pod.currentProgram;
    s.activeBankId = juce::String(pod.activeBankId);
    s.activeBankName = juce::String(pod.activeBankName);
    s.activeProgramName = juce::String(pod.activeProgramName).trim();
    s.toneNameChars = pod.toneNameChars;
    s.activePatchUri = juce::String(pod.activePatchUri);
    s.patchDirty = pod.patchDirty;
    s.params = pod.params;
    for (int i = 0; i < 32; ++i)
        s.bankToneNames[size_t(i)] = juce::String(pod.bankToneNames[i]).trim();
    s.activeNotes = pod.activeNotes;
    s.bendRangeIdx = pod.bendRangeIdx;
    s.portaOn = pod.portaOn;
    s.holdPedal = pod.holdPedal;
    s.modPush = pod.modPush;
    s.portaTime = pod.portaTime;
    s.editSlider = pod.editSlider;
    s.pitchBend = pod.pitchBend;
    s.modWheel = pod.modWheel;
    s.aftertouch = pod.aftertouch;
    s.bendLfoDepth = pod.bendLfoDepth;
    s.unisonDetune = pod.unisonDetune;
    s.masterTuneHz = pod.masterTuneHz;
    s.turboMidi = pod.turboMidi;
    s.internalProtect = pod.internalProtect;
    s.cartridgeInserted = pod.cartridgeInserted;
    s.cartridgeProtect = pod.cartridgeProtect;
    s.auditionChordActive = pod.auditionChordActive;
    s.chorusMode = pod.chorusMode;
    s.dco1Wave = pod.dco1Wave;
    s.dco2Wave = pod.dco2Wave;
    s.xmodMode = pod.xmodMode;
    s.hpfStep = pod.hpfStep;
    s.voices = pod.voices;
    s.scope = pod.scope;
    s.peakL = pod.peakL;
    s.peakR = pod.peakR;
    s.limiterGrDb = pod.limiterGrDb;
    s.clipped = pod.clipped;
    s.cpuLoadPct = pod.cpuLoadPct;
    s.cpuACycles = pod.cpuACycles;
    s.cpuBCycles = pod.cpuBCycles;
    s.statusToast = juce::String(pod.statusToast);
    return s;
}

void OpenJX8PProcessor::applyExtendedSettings(const suite::ExtendedSettings& next) {
    extSettings_ = next;
    rtSettings_.publish(extSettings_.rt);
    const auto mode = suite::SafetyLimiter::effectiveMode(extSettings_.rt.limiterMode, extSettings_.rt.zeroLatencyMode);
    safetyLimiter_.setMode(mode);
    safetyLimiter_.setCeilingDb(extSettings_.rt.limiterCeilingDb);
    safetyLimiter_.setMasterVolumeDb(0.0f);
    setLatencySamples(suite::SafetyLimiter::latencyForMode(mode));
    setParamSynced(apvts, "master_tune", float(std::clamp(extSettings_.rt.masterTuneA4Hz, 436.0, 448.0)));
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        standalone_.setMasterTuneHz(extSettings_.rt.masterTuneA4Hz);
        standalone_.setPolyphonyLimit(extSettings_.rt.polyphonyLimit);
        forEachBoardLocked([&](auto& b) { b.analogMut().setMasterTuneHz(extSettings_.rt.masterTuneA4Hz); });
        refreshSnapshotLocked();
    }
    lastSession_.markDirty();
}

void OpenJX8PProcessor::rebuildPatchManagerBanks() {
    std::vector<suite::BankRecord> banks;
    int bankOrderIdx = 0;

    auto addToneListBank = [&](const juce::String& id, const juce::String& name,
                               suite::BankKind kind, bool ro,
                               const std::vector<jx8p::Tone59>& tones) {
        suite::BankRecord br;
        br.id = id;
        br.name = name;
        br.kind = kind;
        br.readOnly = ro;
        br.originalIndex = bankOrderIdx;
        for (size_t i = 0; i < tones.size(); ++i) {
            suite::PatchRecord rec;
            rec.uri = id + "::" + juce::String::formatted("%03d", int(i) + 1);
            if (tones.size() <= 32)
                rec.uri = id + "::" + juce::String::formatted("%02d", int(i) + 1);
            rec.bankId = id;
            rec.bankIndex = bankOrderIdx;
            rec.slotIndex = int(i);
            const auto rawNm = juce::String(jx8p::JX8PSysex::toneNameString(tones[i])).trim();
            const auto cleanNm = rawNm.isEmpty() ? juce::String("INIT TONE") : rawNm;
            rec.name = juce::String::formatted("%02d ", int(i) + 1) + cleanNm;
            rec.nativeCategory = inferNativeCategory(cleanNm);
            rec.stdCategory = suite::mapNativeCategoryToStandard(rec.nativeCategory, cleanNm);
            rec.readOnly = ro;
            rec.contentHash = jx8p::JX8PSysex::toneContentHash64(tones[i]);
            br.patches.push_back(std::move(rec));
        }
        ++bankOrderIdx;
        banks.push_back(std::move(br));
    };

    auto addBundled = [&](const BundledPresetBank& bb) {
        addToneListBank(bb.id, bb.name, bb.kind, bb.id != "internal", bb.tones);
    };
    // Feature Alan M Bank A first while keeping bundledBanks_[0..3] indices fixed for hardware/boot lookups.
    for (const auto& bb : bundledBanks_) {
        if (bb.id == kAlanMBankId) addBundled(bb);
    }
    for (const auto& bb : bundledBanks_) {
        if (bb.id != kAlanMBankId) addBundled(bb);
    }

    // Virtual M-16C Cartridge bank (32 slots)
    {
        std::vector<jx8p::Tone59> cartVec(cartSramTones_.begin(), cartSramTones_.end());
        addToneListBank("cartridge", "M-16C Cartridge", suite::BankKind::Cartridge, false, cartVec);
    }

    auto sortFilesNatural = [](juce::Array<juce::File>& arr) {
        std::sort(arr.begin(), arr.end(), [](const juce::File& a, const juce::File& b) {
            return a.getFileName().compareNatural(b.getFileName()) < 0;
        });
    };

    const auto zipCache = patchManager_.zipCacheDirectory();
    auto addFilesBank = [&](const juce::String& bankId, const juce::String& bankName, const juce::File& folder,
                            const std::vector<juce::File>& files, bool readOnly) {
        suite::BankRecord b;
        b.id = bankId;
        b.name = bankName;
        b.kind = suite::BankKind::User;
        b.readOnly = readOnly;
        b.originalIndex = bankOrderIdx;
        b.folderPath = folder;
        int slot = 0;
        for (const auto& f : files) {
            suite::PatchRecord rec;
            rec.uri = bankId + "::" + f.getFileNameWithoutExtension();
            rec.bankId = bankId;
            rec.bankIndex = bankOrderIdx;
            rec.slotIndex = slot++;
            rec.name = f.getFileNameWithoutExtension();
            rec.nativeCategory = inferNativeCategory(rec.name);
            rec.stdCategory = suite::mapNativeCategoryToStandard(rec.nativeCategory, rec.name);
            rec.readOnly = readOnly;
            rec.sourceFile = f;
            juce::MemoryBlock bytes;
            if (f.loadFileAsData(bytes) && bytes.getSize() > 0)
                rec.contentHash = suite::fnv1a64(bytes.getData(), bytes.getSize());
            b.patches.push_back(std::move(rec));
        }
        ++bankOrderIdx;
        banks.push_back(std::move(b));
    };
    auto scanFolder = [&](const juce::String& bankId, const juce::String& bankName, const juce::File& folder,
                          bool readOnly = false, bool recursive = true) {
        const auto files = suite::PatchBankManager::collectPatchFiles(
            folder, ".jx8ppatch;.syx;.mid;.xml", zipCache, recursive);
        addFilesBank(bankId, bankName, folder, files, readOnly);
    };

    scanFolder("user_default", "User", userBanksRoot_.getChildFile("User"));
    if (userBanksRoot_.isDirectory()) {
        const auto rootFiles = suite::PatchBankManager::collectPatchFiles(
            userBanksRoot_, ".jx8ppatch;.syx;.mid;.xml", zipCache, false);
        if (!rootFiles.empty())
            addFilesBank("user_root", "UserBanks Root", userBanksRoot_, rootFiles, false);
        auto subs = userBanksRoot_.findChildFiles(juce::File::findDirectories, false);
        sortFilesNatural(subs);
        for (const auto& sub : subs) {
            if (sub.getFileName() == "User") continue;
            scanFolder("user_" + sub.getFileName(), sub.getFileName(), sub);
        }
    }
    for (const auto& src : patchManager_.externalSources()) {
        if (!src.enabled) continue;
        const juce::File target(src.path);
        if (!target.exists()) continue;
        scanFolder("ext_" + src.id, target.getFileNameWithoutExtension(), target, true, true);
    }
    patchManager_.setBanks(std::move(banks));
}

bool OpenJX8PProcessor::selectBankAndSlot(const juce::String& bankId, int slotIdx) {
    for (const auto& bank : patchManager_.banks()) {
        if (bank.id != bankId) continue;
        if (bank.patches.empty()) return false;
        const int clamped = std::clamp(slotIdx, 0, int(bank.patches.size()) - 1);
        return loadPatchRecord(bank.patches[size_t(clamped)]);
    }
    return false;
}

void OpenJX8PProcessor::stepPatch(int delta) {
    juce::String bankId;
    int curSlot = 0;
    bool romLoaded = false;
    int hwBank = -1;
    int hwTone = 0;
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        bankId = activeBankId_;
        curSlot = activeBankSlot_;
        romLoaded = board_.hasRoms();
        if (romLoaded) {
            hwBank = int(board_.getActiveBank());
            hwTone = int(board_.getActiveToneNum() & 0x1Fu);
        }
    }
    const auto& banks = patchManager_.banks();
    for (const auto& b : banks) {
        if (b.id != bankId || b.patches.empty()) continue;
        const int n = int(b.patches.size());
        if (romLoaded && n == 32) {
            const int expectedHw = (bankId == "cartridge" || bankId == kAlanMBankId) ? 0
                                 : (bankId == "internal") ? 1
                                 : (bankId == "preset_a") ? 2
                                 : (bankId == "preset_b") ? 3 : -1;
            if (expectedHw >= 0 && hwBank == expectedHw) curSlot = hwTone;
        }
        const int next = ((curSlot + delta) % n + n) % n;
        loadPatchRecord(b.patches[size_t(next)]);
        return;
    }
    if (!banks.empty() && !banks.front().patches.empty()) {
        loadPatchRecord(banks.front().patches.front());
    }
}

bool OpenJX8PProcessor::loadPatchRecord(const suite::PatchRecord& rec) {
    if (rec.bankId == "preset_a") {
        setCurrentProgram(rec.slotIndex);
        patchManager_.recordRecent(rec.uri);
        return true;
    }
    if (rec.bankId == "preset_b") {
        setCurrentProgram(32 + rec.slotIndex);
        patchManager_.recordRecent(rec.uri);
        return true;
    }
    if (rec.bankId == "internal") {
        setCurrentProgram(64 + rec.slotIndex);
        patchManager_.recordRecent(rec.uri);
        return true;
    }
    if (rec.bankId == "cartridge") {
        ApvtsSyncBundle bundle;
        {
            std::lock_guard<std::mutex> lock(boardMutex_);
            if (!board_.getCartridgeInserted()) return false;
            const int slot = std::clamp(rec.slotIndex, 0, 31);
            if (board_.hasRoms()) forEachBoardLocked([&](auto& b) { b.selectCartridgeSlot(slot); });
            if (!board_.hasRoms()) {
                standalone_.loadTone59(cartSramTones_[size_t(slot)], 0, uint8_t(slot));
                forEachBoardLocked([&](auto& b) { b.restoreEditTone59(cartSramTones_[size_t(slot)]); });
            }
            activeBankId_ = "cartridge";
            activeBankName_ = "M-16C Cartridge";
            activeBankSlot_ = slot;
            activePatchUri_ = rec.uri;
            bundle = captureEngineToApvtsLocked();
            refreshSnapshotLocked();
        }
        applyApvtsBundleUnlocked(bundle, true);
        {
            std::lock_guard<std::mutex> lock(boardMutex_);
            syncApvtsToEngineLocked();
            refreshSnapshotLocked();
        }
        patchDirty_.store(false, std::memory_order_relaxed);
        patchManager_.recordRecent(rec.uri);
        pushUndoCheckpoint("cartridge");
        return true;
    }

    for (const auto& bb : bundledBanks_) {
        if (bb.id != rec.bankId) continue;
        if (rec.slotIndex < 0 || size_t(rec.slotIndex) >= bb.tones.size()) return false;
        const auto& tone = bb.tones[size_t(rec.slotIndex)];
        ApvtsSyncBundle bundle;
        {
            std::lock_guard<std::mutex> lock(boardMutex_);
            const bool isAlanM = (bb.id == kAlanMBankId);
            const uint8_t dispSlot = uint8_t(rec.slotIndex % 32);
            standalone_.loadTone59(tone, isAlanM ? uint8_t(0) : uint8_t(2), dispSlot);
            const bool useCartSlot = isAlanM && board_.hasRoms() && rec.slotIndex < 32
                && std::memcmp(board_.cartRam().data() + 0x0A0 + size_t(rec.slotIndex) * 59,
                               tone.data(), 59) == 0;
            if (useCartSlot) forEachBoardLocked([&](auto& b) { b.selectCartridgeSlot(rec.slotIndex); });
            if (!useCartSlot) forEachBoardLocked([&](auto& b) { b.pushTone59ToHardware(tone); });
            activeBankId_ = bb.id;
            activeBankName_ = bb.name;
            activeBankSlot_ = rec.slotIndex;
            activePatchUri_ = rec.uri;
            bundle = captureEngineToApvtsLocked();
            refreshSnapshotLocked();
        }
        applyApvtsBundleUnlocked(bundle, true);
        {
            std::lock_guard<std::mutex> lock(boardMutex_);
            syncApvtsToEngineLocked();
            refreshSnapshotLocked();
        }
        patchDirty_.store(false, std::memory_order_relaxed);
        patchManager_.recordRecent(rec.uri);
        pushUndoCheckpoint("bank");
        return true;
    }

    if (!rec.sourceFile.existsAsFile()) return false;
    const bool ok = importPatchFile(rec.sourceFile);
    if (ok) {
        {
            std::lock_guard<std::mutex> lock(boardMutex_);
            activeBankId_ = rec.bankId;
            activeBankName_ = "User";
            activeBankSlot_ = rec.slotIndex;
            activePatchUri_ = rec.uri;
            refreshSnapshotLocked();
        }
        patchManager_.recordRecent(rec.uri);
    }
    return ok;
}

bool OpenJX8PProcessor::saveCurrentPatchToUserBank(const juce::String& name,
                                                   const juce::String& category,
                                                   const juce::String& bankId) {
    const auto clean = name.trim().retainCharacters("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 _-");
    if (clean.isEmpty()) return false;
    juce::File folder = userBanksRoot_.getChildFile("User");
    juce::String effectiveBankId = "user_default";
    for (const auto& b : patchManager_.banks()) {
        if (!b.readOnly && b.id == bankId && b.folderPath != juce::File()) {
            folder = b.folderPath;
            effectiveBankId = b.id;
            break;
        }
    }
    if (!folder.createDirectory()) return false;
    const auto mb = capturePatchStateBlock();
    if (!folder.getChildFile(clean + ".jx8ppatch").replaceWithData(mb.getData(), mb.getSize())) return false;
    lastSavedBlock_ = mb;
    patchDirty_.store(false, std::memory_order_relaxed);

    if (category.isNotEmpty() && category != "All") {
        const juce::String uri = effectiveBankId + "::" + clean;
        auto meta = patchManager_.metadataFor(uri);
        meta.customCategory = category;
        patchManager_.setMetadata(uri, meta);
    }
    rebuildPatchManagerBanks();
    return true;
}

void OpenJX8PProcessor::revertToSavedPatch() {
    if (lastSavedBlock_.getSize() == 0) return;
    applyPatchStateBlock(lastSavedBlock_, false);
    patchDirty_.store(false, std::memory_order_relaxed);
}

void OpenJX8PProcessor::initPatch() {
    const auto initTone = jx8p::JX8PSysex::makeInitTone();
    ApvtsSyncBundle bundle;
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        standalone_.loadTone59(initTone, standalone_.getActiveBank(), standalone_.getActiveToneNum());
        forEachBoardLocked([&](auto& b) { b.pushTone59ToHardware(initTone); });
        bundle = captureEngineToApvtsLocked();
        refreshSnapshotLocked();
    }
    applyApvtsBundleUnlocked(bundle, true);
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        syncApvtsToEngineLocked();
        refreshSnapshotLocked();
    }
    patchDirty_.store(false, std::memory_order_relaxed);
    pushUndoCheckpoint("init");
}

void OpenJX8PProcessor::mutateCurrentPatch(float amount) {
    suite::PatchBankManager::mutateApvtsParameters(
        apvts, std::clamp(amount, 0.05f, 1.0f),
        [this](const juce::String& id) { return midiCc_.isLocked(id); },
        [](const juce::String& id) { return isPerformanceOrSystemParam(id); },
        uint32_t(juce::Time::getMillisecondCounter()));
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        syncApvtsToEngineLocked();
        refreshSnapshotLocked();
    }
    patchDirty_.store(true, std::memory_order_relaxed);
    pushUndoCheckpoint("mutate");
    lastSession_.markDirty();
}

void OpenJX8PProcessor::copyPatchToClipboard() {
    clipboardBlock_ = capturePatchStateBlock();
}

bool OpenJX8PProcessor::pastePatchFromClipboard() {
    if (clipboardBlock_.getSize() == 0) return false;
    applyPatchStateBlock(clipboardBlock_, true);
    patchDirty_.store(true, std::memory_order_relaxed);
    pushUndoCheckpoint("paste");
    lastSession_.markDirty();
    return true;
}

bool OpenJX8PProcessor::importPatchFile(const juce::File& file) {
    if (!file.existsAsFile()) return false;
    const auto ext = file.getFileExtension().toLowerCase();
    if (ext == ".syx" || ext == ".mid") return loadSysexFromFile(file);
    if (ext == ".jx8ppatch") {
        juce::MemoryBlock mb;
        if (!file.loadFileAsData(mb)) return false;
        applyPatchStateBlock(mb, true);
        pushUndoCheckpoint("import");
        return true;
    }
    if (ext == ".zip") {
        if (loadRomFromFile(file)) return true;
        const auto dest = userBanksRoot_.getChildFile(file.getFileNameWithoutExtension());
        std::vector<juce::File> extracted;
        if (suite::PatchBankManager::extractZipToFolder(file, dest, extracted)) {
            rebuildPatchManagerBanks();
            return true;
        }
        return false;
    }
    return loadRomFromFile(file);
}

bool OpenJX8PProcessor::exportPatchPackZip(const juce::File& destZip) {
    std::vector<juce::File> files;
    if (userBanksRoot_.isDirectory()) {
        juce::Array<juce::File> found;
        userBanksRoot_.findChildFiles(found, juce::File::findFiles, true, "*.jx8ppatch;*.syx");
        for (const auto& f : found) files.push_back(f);
    }
    if (files.empty()) {
        const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory)
                             .getChildFile("OpenAM-JX8P-" + juce::String(juce::Time::currentTimeMillis()) + ".syx");
        if (!exportCurrentToneSysex(tmp)) return false;
        files.push_back(tmp);
        const bool ok = suite::PatchBankManager::exportFilesToZip(destZip, files);
        tmp.deleteFile();
        return ok;
    }
    return suite::PatchBankManager::exportFilesToZip(destZip, files);
}

bool OpenJX8PProcessor::createUserPatchBank(const juce::String& name) {
    const auto clean = name.trim().retainCharacters("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 _-");
    if (clean.isEmpty() || !userBanksRoot_.createDirectory()) return false;
    if (!userBanksRoot_.getChildFile(clean).createDirectory()) return false;
    rebuildPatchManagerBanks();
    return true;
}

bool OpenJX8PProcessor::renameUserPatchBank(const juce::String& bankId, const juce::String& newName) {
    const auto clean = newName.trim().retainCharacters("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 _-");
    if (clean.isEmpty() || bankId == "user_default") return false;
    for (const auto& b : patchManager_.banks()) {
        if (b.id != bankId || b.readOnly || !b.folderPath.isDirectory()) continue;
        const auto target = b.folderPath.getSiblingFile(clean);
        if (target.exists() || !b.folderPath.moveFileTo(target)) return false;
        rebuildPatchManagerBanks();
        return true;
    }
    return false;
}

bool OpenJX8PProcessor::duplicateUserPatchBank(const juce::String& bankId) {
    for (const auto& b : patchManager_.banks()) {
        if (b.id != bankId || !b.folderPath.isDirectory()) continue;
        if (!userBanksRoot_.createDirectory()) return false;
        const auto target = userBanksRoot_.getNonexistentChildFile(b.name + " Copy", "");
        if (!b.folderPath.copyDirectoryTo(target)) return false;
        rebuildPatchManagerBanks();
        return true;
    }
    return false;
}

bool OpenJX8PProcessor::deleteUserPatchBank(const juce::String& bankId) {
    if (bankId == "user_default") return false;
    for (const auto& b : patchManager_.banks()) {
        if (b.id != bankId || b.readOnly || !b.folderPath.isDirectory()) continue;
        if (!b.folderPath.deleteRecursively()) return false;
        rebuildPatchManagerBanks();
        return true;
    }
    return false;
}

juce::MemoryBlock OpenJX8PProcessor::capturePatchStateBlock() {
    juce::ValueTree t("JX8PPatch");
    t.addChild(apvts.copyState(), -1, nullptr);
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        const auto tone = board_.hasRoms() ? board_.captureEditTone59() : standalone_.currentTone();
        t.setProperty("tone59", juce::MemoryBlock(tone.data(), tone.size()), nullptr);
    }
    juce::MemoryBlock mb;
    juce::MemoryOutputStream mos(mb, false);
    t.writeToStream(mos);
    return mb;
}

void OpenJX8PProcessor::applyPatchStateBlock(const juce::MemoryBlock& mb, bool preserveLocked) {
    if (mb.getSize() == 0) return;
    auto t = juce::ValueTree::readFromData(mb.getData(), mb.getSize());
    if (!t.isValid()) return;

    std::vector<std::pair<juce::RangedAudioParameter*, float>> preserved;
    if (preserveLocked) {
        for (auto* p : getParameters()) {
            auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p);
            if (ranged != nullptr && midiCc_.isLocked(ranged->getParameterID()))
                preserved.emplace_back(ranged, ranged->getValue());
        }
    }

    if (auto paramsTree = t.getChildWithName(apvts.state.getType()); paramsTree.isValid())
        apvts.replaceState(paramsTree.createCopy());
    // replaceState keeps a raw 0.6 in a bool. The host does not reread values here, so notify it.
    for (auto* p : getParameters())
        if (auto* b = dynamic_cast<juce::AudioParameterBool*>(p)) p->setValueNotifyingHost(b->get() ? 1.0f : 0.0f);

    ApvtsSyncBundle bundle;
    bool haveTone = false;
    if (const auto* tb = t.getProperty("tone59").getBinaryData(); tb != nullptr && tb->getSize() == 59) {
        jx8p::Tone59 tone{};
        std::memcpy(tone.data(), tb->getData(), 59);
        jx8p::JX8PSysex::sanitizeTone59(tone);
        std::lock_guard<std::mutex> lock(boardMutex_);
        standalone_.loadTone59(tone, standalone_.getActiveBank(), standalone_.getActiveToneNum());
        forEachBoardLocked([&](auto& b) { b.pushTone59ToHardware(tone); });
        bundle = captureEngineToApvtsLocked();
        refreshSnapshotLocked();
        haveTone = true;
    }

    if (haveTone) applyApvtsBundleUnlocked(bundle, preserveLocked);
    if (!preserved.empty()) {
        for (const auto& [ranged, val] : preserved) ranged->setValueNotifyingHost(val);
    }
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        syncApvtsToEngineLocked();
        refreshSnapshotLocked();
    }
}

bool OpenJX8PProcessor::performUndo() {
    juce::MemoryBlock state;
    if (!undo_.undo(state)) return false;
    applyPatchStateBlock(state, false);
    lastSession_.markDirty();
    return true;
}

bool OpenJX8PProcessor::performRedo() {
    juce::MemoryBlock state;
    if (!undo_.redo(state)) return false;
    applyPatchStateBlock(state, false);
    lastSession_.markDirty();
    return true;
}

bool OpenJX8PProcessor::canUndo() const { return undo_.canUndo(); }
bool OpenJX8PProcessor::canRedo() const { return undo_.canRedo(); }

void OpenJX8PProcessor::selectAbSlot(int slot) {
    abSlots_.selectSlot(
        slot,
        [this]() { return capturePatchStateBlock(); },
        [this](const juce::MemoryBlock& mb) { applyPatchStateBlock(mb, false); });
    lastSession_.markDirty();
}

void OpenJX8PProcessor::copyActiveAbSlot() {
    abSlots_.copyActiveToOther([this]() { return capturePatchStateBlock(); });
    lastSession_.markDirty();
}

juce::File OpenJX8PProcessor::renderPreviewWav() {
    // Bug #6: copy tone under microsecond lock, release lock, render offline on isolated voice instance!
    jx8p::Tone59 tone{};
    double sr = 48000.0;
    int keyAssign = 0;
    int bendRange = 0;
    uint8_t uniDetune = 12;
    double tuneHz = 440.0;
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        tone = board_.hasRoms() ? board_.captureEditTone59() : standalone_.currentTone();
        sr = std::max(8000.0, sampleRate_);
        keyAssign = standalone_.getKeyAssignMode();
        bendRange = standalone_.getBendRangeIndex();
        uniDetune = standalone_.getUnisonDetune();
        tuneHz = standalone_.getMasterTuneHz();
    }

    const int rate = int(std::lround(sr));
    const int frames = rate * 2;
    juce::AudioBuffer<float> buf(2, frames);
    buf.clear();

    auto offline = std::make_unique<jx8p::JX8PStandaloneEngine>();
    offline->setSampleRate(sr);
    offline->loadTone59(tone, 2, 0);
    offline->setKeyAssignMode(keyAssign);
    offline->setBendRangeIndex(bendRange);
    offline->setUnisonDetune(uniDetune);
    offline->setMasterTuneHz(tuneHz);

    offline->noteOn(60, 104);
    offline->processAudio(buf.getWritePointer(0), buf.getWritePointer(1), rate, 0.9f);
    offline->noteOff(60);
    offline->processAudio(buf.getWritePointer(0) + rate, buf.getWritePointer(1) + rate, rate, 0.9f);

    auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("OpenAM-JX8P");
    dir.createDirectory();
    auto file = dir.getNonexistentChildFile("OpenAM-JX8P-preview", ".wav", false);
    if (file.existsAsFile()) file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os(file.createOutputStream());
    if (!os) return {};
    auto writer = wav.createWriterFor(
        os, juce::AudioFormatWriterOptions().withSampleRate(sr).withNumChannels(2).withBitsPerSample(24));
    if (!writer) return {};
    writer->writeFromAudioSampleBuffer(buf, 0, frames);
    return file;
}

juce::AudioProcessorEditor* OpenJX8PProcessor::createEditor() {
    return new OpenJX8PEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new OpenJX8PProcessor();
}
