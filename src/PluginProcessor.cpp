/* SPDX-License-Identifier: MPL-2.0 */
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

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
    if (auto* p = apvts.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(plainVal));
}

bool isValidCpuARom(const uint8_t* d, size_t n) {
    return d && n == 16384 && d[0x3FFE] == 0xC0 && d[0x3FFF] == 0x00;
}

bool isValidCpuBRom(const uint8_t* d, size_t n) {
    return d && n == 8192 && d[0x0000] == 0x21;
}

} // namespace

const std::array<OpenJX8PProcessor::Pg800ParamSpec, 35>& OpenJX8PProcessor::pg800Specs() noexcept {
    static constexpr std::array<Pg800ParamSpec, 35> kSpecs = {{
        {  0, "pg_00", "DCO-1 Range",      "DCO-1",        48 },
        {  1, "pg_01", "DCO-1 Waveform",   "DCO-1",       112 },
        {  2, "pg_02", "DCO-1 Tune",       "DCO-1",        64 },
        {  3, "pg_03", "DCO-1 LFO Depth",  "DCO-1",         0 },
        {  4, "pg_04", "DCO-1 Env Depth",  "DCO-1",        64 },
        {  5, "pg_05", "DCO-2 Range",      "DCO-2",        48 },
        {  6, "pg_06", "DCO-2 Waveform",   "DCO-2",       112 },
        {  7, "pg_07", "DCO-2 Cross Mod",  "DCO-2",        16 },
        {  8, "pg_08", "DCO-2 Tune",       "DCO-2",        64 },
        {  9, "pg_09", "DCO-2 Fine Tune",  "DCO-2",        64 },
        { 10, "pg_10", "DCO-2 LFO Depth",  "DCO-2",         0 },
        { 11, "pg_11", "DCO-2 Env Depth",  "DCO-2",        64 },
        { 17, "pg_17", "Mixer DCO-1",      "Mixer & HPF", 100 },
        { 18, "pg_18", "Mixer DCO-2",      "Mixer & HPF", 100 },
        { 19, "pg_19", "Mixer Env Depth",  "Mixer & HPF",  64 },
        { 22, "pg_22", "HPF Cutoff",       "Mixer & HPF",  16 },
        { 23, "pg_23", "VCF Cutoff",       "VCF (IR3R05)", 96 },
        { 24, "pg_24", "VCF Resonance",    "VCF (IR3R05)", 24 },
        { 25, "pg_25", "VCF LFO Depth",    "VCF (IR3R05)",  0 },
        { 26, "pg_26", "VCF Env Depth",    "VCF (IR3R05)", 80 },
        { 27, "pg_27", "VCF Key Follow",   "VCF (IR3R05)", 64 },
        { 30, "pg_30", "VCA Level",        "VCA & Chorus",110 },
        { 47, "pg_47", "VCA Mode",         "VCA & Chorus", 80 },
        { 32, "pg_32", "Chorus Mode",      "VCA & Chorus", 48 },
        { 33, "pg_33", "LFO Waveform",     "LFO",          80 },
        { 34, "pg_34", "LFO Delay",        "LFO",          16 },
        { 35, "pg_35", "LFO Rate",         "LFO",          48 },
        { 36, "pg_36", "Env-1 Attack",     "ENV-1",         8 },
        { 37, "pg_37", "Env-1 Decay",      "ENV-1",        48 },
        { 38, "pg_38", "Env-1 Sustain",    "ENV-1",        96 },
        { 39, "pg_39", "Env-1 Release",    "ENV-1",        32 },
        { 41, "pg_41", "Env-2 Attack",     "ENV-2",         4 },
        { 42, "pg_42", "Env-2 Decay",      "ENV-2",        48 },
        { 43, "pg_43", "Env-2 Sustain",    "ENV-2",       104 },
        { 44, "pg_44", "Env-2 Release",    "ENV-2",        36 }
    }};
    return kSpecs;
}

juce::String OpenJX8PProcessor::pg800ParamIdFor(uint8_t paramIndex) {
    for (const auto& sp : pg800Specs())
        if (sp.paramId == paramIndex) return sp.id;
    return {};
}

juce::AudioProcessorValueTreeState::ParameterLayout OpenJX8PProcessor::createParameterLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    auto pctFmt = [](float v, int) { return juce::String(juce::roundToInt(v * 100.0f)) + "%"; };

    auto perf = std::make_unique<juce::AudioProcessorParameterGroup>("perf", "Master & Performance", "|");
    perf->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "master_volume", 1 }, "Master Volume",
        juce::NormalisableRange<float>(0.0f, 1.5f, 0.01f), 1.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(pctFmt)));
    perf->addChild(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ "turbo_midi", 1 }, "Low-Latency Serial", true));
    perf->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "porta_time", 1 }, "Portamento Time",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.004f), 0.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(pctFmt)));
    perf->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "edit_slider", 1 }, "Edit Slider",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.004f), 0.5f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(pctFmt)));
    perf->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "aftertouch", 1 }, "Aftertouch",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.005f), 0.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(pctFmt)));
    layout.add(std::move(perf));

    // All 35 Roland PG-800 hardware programmer sliders bridged into grouped APVTS
    auto pgGroup = std::make_unique<juce::AudioProcessorParameterGroup>("pg800", "PG-800 Programmer", "|");
    for (const auto& sp : pg800Specs()) {
        pgGroup->addChild(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID{ sp.id, 1 }, sp.name, 0, 127, sp.defVal,
            juce::AudioParameterIntAttributes().withStringFromValueFunction([](int v, int) {
                return juce::String((std::clamp(v, 0, 127) * 100) >> 7);
            })));
    }
    layout.add(std::move(pgGroup));
    return layout;
}

OpenJX8PProcessor::OpenJX8PProcessor()
    : AudioProcessor(BusesProperties()
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMS", createParameterLayout()) {
    (void)suite::StandaloneAudioBridge::instance();
    const auto& specs = pg800Specs();
    for (size_t i = 0; i < specs.size(); ++i) lastPg800Val_[i] = specs[i].defVal;

    userBanksRoot_ = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                         .getChildFile("Alan Marcero")
                         .getChildFile("OpenAM-JX8P")
                         .getChildFile("UserBanks");
    if (wrapperType != wrapperType_Undefined) {
        extSettings_.loadDefaults("OpenAM-JX8P");
        patchManager_.loadDatabase();
    }
    rtSettings_.publish(extSettings_.rt);

    autoDiscoverAndLoadRoms();
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        syncBoardToApvtsLocked();
        refreshSnapshotLocked();
    }

    lastSavedBlock_ = capturePatchStateBlock();
    abSlots_.captureCurrentIntoActive(lastSavedBlock_);
    undo_.reset(lastSavedBlock_);
    rebuildPatchManagerBanks();
    lastSession_.initialize();
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        startTimerHz(5);
}

OpenJX8PProcessor::~OpenJX8PProcessor() {
    stopTimer();
    lastSession_.shutdown();
}

void OpenJX8PProcessor::timerCallback() {
    undo_.pushSnapshot(capturePatchStateBlock(), "panel");
}

bool OpenJX8PProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void OpenJX8PProcessor::prepareToPlay(double sampleRate, int) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    sampleRate_ = std::max(8000.0, sampleRate);
    board_.setSampleRate(sampleRate_);
    safetyLimiter_.prepare(sampleRate_);
    midiOutFramer_.reset();
    midiClockPhase_ = 0.0;
    hostWasPlaying_ = false;
    setLatencySamples(safetyLimiter_.latencySamples());
}

void OpenJX8PProcessor::enqueueCmd(const UiCmd& cmd) noexcept {
    (void)uiCmdFifo_.push(cmd);
}

void OpenJX8PProcessor::drainUiCommandsLocked() {
    UiCmd c;
    while (uiCmdFifo_.pop(c)) {
        switch (c.type) {
            case UiCmd::Type::PressBtn:
                board_.setButton(static_cast<jx8p::JX8PBoard::Button>(c.i1), c.i2 != 0);
                break;
            case UiCmd::Type::BendRange:
                board_.setBendRangeIndex(c.i1);
                break;
            case UiCmd::Type::PortaOn:
                board_.setPortamentoOn(c.i1 != 0);
                break;
            case UiCmd::Type::HoldPedal:
                board_.setHoldPedal(c.i1 != 0);
                break;
            case UiCmd::Type::ModTrig:
                board_.setModTrigger(c.i1 != 0);
                break;
            case UiCmd::Type::PortaTime:
                board_.setPortamentoTime(c.f1);
                break;
            case UiCmd::Type::EditSlider:
                board_.setEditSlider(c.f1);
                break;
            case UiCmd::Type::PitchBend:
                board_.setPitchBend(c.f1);
                break;
            case UiCmd::Type::Aftertouch:
                board_.setAftertouch(c.f1);
                break;
            case UiCmd::Type::IntProtect:
                board_.setInternalProtect(c.i1 != 0);
                break;
            case UiCmd::Type::CartIns:
                board_.setCartridgeInserted(c.i1 != 0);
                setToastLocked(c.i1 ? "M-16C Memory Cartridge Inserted" : "M-16C Memory Cartridge Ejected", 2.0);
                break;
            case UiCmd::Type::CartProt:
                board_.setCartridgeProtect(c.i1 != 0);
                break;
            case UiCmd::Type::Pg800: {
                const uint8_t pid = static_cast<uint8_t>(c.i1 & 0x3F);
                const uint8_t val7 = static_cast<uint8_t>(std::clamp(c.i2, 0, 127));
                board_.setWorkRamParam(pid, val7);
                if (board_.hasRoms()) board_.sendPg800Param(pid, val7);
                break;
            }
            case UiCmd::Type::LocalKey: {
                if (board_.hasRoms()) board_.setLocalKey(c.i1, c.i2);
                if (c.i1 >= 0 && c.i1 < 128) midiActiveNotes_[static_cast<size_t>(c.i1)] = (c.i2 > 0);
                break;
            }
            case UiCmd::Type::Audition: {
                if (!board_.hasRoms()) break;
                static constexpr int kNotes[5] = { 48, 55, 59, 62, 64 };
                for (int n : kNotes) {
                    if (c.i1 != 0) board_.sendMidiNoteOn(0, n, 102);
                    else           board_.sendMidiNoteOff(0, n);
                    midiActiveNotes_[static_cast<size_t>(n)] = (c.i1 != 0);
                }
                break;
            }
            case UiCmd::Type::Panic: {
                board_.releaseAllLocalKeys();
                midiActiveNotes_.fill(false);
                if (board_.hasRoms()) {
                    const uint8_t cc123[3] = { 0xB0, 0x7B, 0x00 };
                    const uint8_t cc120[3] = { 0xB0, 0x78, 0x00 };
                    board_.sendMidiBytes(cc123, 3);
                    board_.sendMidiBytes(cc120, 3);
                }
                safetyLimiter_.reset();
                setToastLocked("All Notes Off", 2.0);
                break;
            }
        }
    }
}

void OpenJX8PProcessor::syncApvtsToBoardLocked() {
    const auto& specs = pg800Specs();
    for (size_t i = 0; i < specs.size(); ++i) {
        const int v = std::clamp(static_cast<int>(std::lround(midiCc_.valueFor(specs[i].id))), 0, 127);
        if (v != lastPg800Val_[i]) {
            lastPg800Val_[i] = v;
            board_.setWorkRamParam(specs[i].paramId, static_cast<uint8_t>(v));
            if (board_.hasRoms())
                board_.sendPg800Param(specs[i].paramId, static_cast<uint8_t>(v));
            patchDirty_.store(true, std::memory_order_relaxed);
        }
    }
}

void OpenJX8PProcessor::syncBoardToApvtsLocked() {
    const auto& specs = pg800Specs();
    for (size_t i = 0; i < specs.size(); ++i) {
        const int v = board_.hasRoms()
            ? static_cast<int>(board_.getCurrentParamValue(specs[i].paramId))
            : specs[i].defVal;
        lastPg800Val_[i] = v;
        setParamSynced(apvts, specs[i].id, static_cast<float>(v));
    }
}

void OpenJX8PProcessor::emitMidiClockIfNeededLocked(int numSamples, double bpm, bool playing) {
    if (playing && !hostWasPlaying_) {
        const uint8_t start = 0xFA;
        board_.sendMidiBytes(&start, 1);
        midiClockPhase_ = 0.0;
    } else if (!playing && hostWasPlaying_) {
        const uint8_t stop = 0xFC;
        board_.sendMidiBytes(&stop, 1);
    }
    hostWasPlaying_ = playing;
    if (!playing) return;

    const double safeBpm = std::clamp(std::isfinite(bpm) ? bpm : 120.0, 20.0, 300.0);
    const double clocksPerSample = (safeBpm * 24.0) / (60.0 * sampleRate_);
    midiClockPhase_ += clocksPerSample * static_cast<double>(numSamples);
    while (midiClockPhase_ >= 1.0) {
        const uint8_t clk = 0xF8;
        board_.sendMidiBytes(&clk, 1);
        midiClockPhase_ -= 1.0;
    }
}

void OpenJX8PProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    juce::ScopedNoDenormals noDenormals;
    const auto t0 = std::chrono::steady_clock::now();
    buffer.clear();

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0 || buffer.getNumChannels() <= 0) return;

    float* outL = buffer.getWritePointer(0);
    float* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : outL;

    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (!lock.owns_lock()) return;

    const auto rt = rtSettings_.read();
    const float masterGain = midiCc_.valueFor("master_volume");
    const bool  turbo      = (midiCc_.valueFor("turbo_midi") > 0.5f) && rt.turboMidi;
    board_.setTurboSerial(turbo);

    drainUiCommandsLocked();
    syncApvtsToBoardLocked();

    double hostBpm = 120.0;
    bool hostPlaying = false;
    if (auto* ph = getPlayHead()) {
        if (const auto pos = ph->getPosition()) {
            if (const auto bpm = pos->getBpm()) hostBpm = *bpm;
            hostPlaying = pos->getIsPlaying();
        }
    }
    emitMidiClockIfNeededLocked(numSamples, hostBpm, hostPlaying);

    auto handleMidi = [&](const juce::MidiMessage& msg) {
        const uint8_t* raw = msg.getRawData();
        const int sz = msg.getRawDataSize();
        if (sz <= 0) return;
        if (msg.isSysEx()) {
            board_.sendMidiBytes(raw, static_cast<size_t>(sz));
            return;
        }
        if (rt.midiChannelFilter > 0 && msg.getChannel() != rt.midiChannelFilter)
            return;
        if (msg.isController()) {
            const int cc = msg.getControllerNumber();
            const int val = msg.getControllerValue();
            if (cc == 120 || cc == 123) {
                midiActiveNotes_.fill(false);
                board_.sendMidiBytes(raw, static_cast<size_t>(sz));
                if (cc == 120) safetyLimiter_.reset();
                return;
            }
            if (cc == 121) {
                board_.setPitchBend(0.0f);
                board_.setModTrigger(false);
                board_.setHoldPedal(false);
                midiCc_.clearPerformance();
                board_.sendMidiBytes(raw, static_cast<size_t>(sz));
                return;
            }
            if (cc == 64 && rt.sustainInverted) {
                uint8_t inv[3] = { raw[0], 64u, static_cast<uint8_t>(127 - val) };
                board_.sendMidiBytes(inv, 3);
                return;
            }
            if (midiCc_.applyCc(cc, val)) return;
            board_.sendMidiBytes(raw, static_cast<size_t>(sz));
            return;
        }
        if (msg.isProgramChange()) {
            if (rt.ignoreProgramChange) return;
            midiCc_.clearPerformance();
            board_.sendMidiBytes(raw, static_cast<size_t>(sz));
            return;
        }
        if (msg.isNoteOn()) {
            const int note = suite::applyScaleLock(msg.getNoteNumber(), rt.scaleLockRoot,
                                                   static_cast<suite::ScaleLockType>(rt.scaleLockType));
            const uint8_t vel = static_cast<uint8_t>(suite::shapeVelocity127(msg.getVelocity(), rt.velocityCurve));
            uint8_t shaped[3] = { raw[0], static_cast<uint8_t>(note & 0x7F), vel };
            board_.sendMidiBytes(shaped, 3);
            if (note >= 0 && note < 128) midiActiveNotes_[static_cast<size_t>(note)] = (vel > 0);
            return;
        }
        if (msg.isNoteOff()) {
            const int note = suite::applyScaleLock(msg.getNoteNumber(), rt.scaleLockRoot,
                                                   static_cast<suite::ScaleLockType>(rt.scaleLockType));
            uint8_t shaped[3] = { raw[0], static_cast<uint8_t>(note & 0x7F), raw[2] };
            board_.sendMidiBytes(shaped, 3);
            if (note >= 0 && note < 128) midiActiveNotes_[static_cast<size_t>(note)] = false;
            return;
        }
        board_.sendMidiBytes(raw, static_cast<size_t>(sz));
    };

    int cursor = 0;
    for (const auto metadata : midiMessages) {
        const int evPos = std::clamp(metadata.samplePosition, cursor, numSamples);
        if (evPos > cursor) {
            board_.processAudio(outL + cursor, outR + cursor, evPos - cursor, masterGain);
            cursor = evPos;
        }
        handleMidi(metadata.getMessage());
    }
    if (cursor < numSamples)
        board_.processAudio(outL + cursor, outR + cursor, numSamples - cursor, masterGain);

    // Master Volume + Safety Limiter
    safetyLimiter_.setMasterVolumeDb(rt.masterVolumeDb);
    safetyLimiter_.setMode(static_cast<suite::SafetyLimiter::Mode>(rt.limiterMode));
    safetyLimiter_.setCeilingDb(rt.limiterCeilingDb);
    safetyLimiter_.process(outL, outR, numSamples);

    auto& bridge = suite::StandaloneAudioBridge::instance();
    bridge.mixMetronomeIfEnabled(outL, outR, numSamples, sampleRate_);
    const float* tapPtrs[2] = { outL, outR };
    bridge.tapAudioBlock(tapPtrs, 2, numSamples);

    // Zero-allocation streaming MIDI Out framing (SysEx + realtime + channel messages)
    midiMessages.clear();
    uint8_t txByte = 0;
    while (board_.popMidiOutByte(txByte))
        midiOutFramer_.pushByteToMidiBuffer(txByte, 0, midiMessages);

    const float pL = buffer.getMagnitude(0, 0, numSamples);
    const float pR = buffer.getNumChannels() > 1 ? buffer.getMagnitude(1, 0, numSamples) : pL;
    peakL_.store(std::max(pL, peakL_.load(std::memory_order_relaxed) * 0.88f), std::memory_order_relaxed);
    peakR_.store(std::max(pR, peakR_.load(std::memory_order_relaxed) * 0.88f), std::memory_order_relaxed);

    if (toastFramesRemaining_ > 0) {
        toastFramesRemaining_ = std::max(0, toastFramesRemaining_ - numSamples);
        if (toastFramesRemaining_ == 0) statusToastBuf_[0] = '\0';
    }

    const auto t1 = std::chrono::steady_clock::now();
    const double blockUs = (static_cast<double>(numSamples) / sampleRate_) * 1e6;
    const double spentUs = std::chrono::duration<double, std::micro>(t1 - t0).count();
    const float instantPct = (blockUs > 1.0) ? static_cast<float>(std::clamp(spentUs / blockUs * 100.0, 0.0, 100.0)) : 0.0f;
    lastCpuPct_ = 0.85f * lastCpuPct_ + 0.15f * instantPct;

    refreshSnapshotLocked();
}

int OpenJX8PProcessor::getCurrentProgram() {
    std::lock_guard<std::mutex> lock(boardMutex_);
    const uint8_t bank = board_.getActiveBank();
    const uint8_t tone = board_.getActiveToneNum() & 0x1F;
    if (bank == 2) return int(tone);
    if (bank == 3) return 32 + int(tone);
    if (bank == 1) return 64 + int(tone);
    return int(tone);
}

void OpenJX8PProcessor::setCurrentProgram(int index) {
    const int idx = std::clamp(index, 0, 95);
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        if (!board_.hasRoms()) return;
        board_.selectProgram(idx);
        syncBoardToApvtsLocked();
        refreshSnapshotLocked();
    }
    patchDirty_.store(false, std::memory_order_relaxed);
    updateHostDisplay(ChangeDetails().withProgramChanged(true).withNonParameterStateChanged(true));
    lastSession_.markDirty();
}

const juce::String OpenJX8PProcessor::getProgramName(int index) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    return juce::String(board_.getProgramName(index));
}

void OpenJX8PProcessor::getStateInformation(juce::MemoryBlock& destData) {
    // Clean v2 parent <OpenJX8PState> separating hwStateB64/romPath/editTone from APVTS XML!
    juce::ValueTree root("OpenJX8PState");
    root.setProperty("version", 2, nullptr);
    root.addChild(apvts.copyState(), -1, nullptr);

    std::vector<uint8_t> hwBlob;
    std::array<uint8_t, 59> editTone{};
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        hwBlob = board_.saveState();
        editTone = board_.captureEditTone59();
        root.setProperty("romPath", loadedRomPath_, nullptr);
        root.setProperty("editorWidth", savedEditorW_.load(std::memory_order_relaxed), nullptr);
        root.setProperty("editorHeight", savedEditorH_.load(std::memory_order_relaxed), nullptr);
    }
    if (!hwBlob.empty())
        root.setProperty("hwStateB64", juce::Base64::toBase64(hwBlob.data(), hwBlob.size()), nullptr);
    root.setProperty("editTone59B64", juce::Base64::toBase64(editTone.data(), editTone.size()), nullptr);

    midiCc_.writeState(root);
    if (auto abXml = abSlots_.toXml())
        root.addChild(juce::ValueTree::fromXml(*abXml), -1, nullptr);
    if (auto extXml = extSettings_.toXml())
        root.addChild(juce::ValueTree::fromXml(*extXml), -1, nullptr);

    if (auto xml = root.createXml())
        copyXmlToBinary(*xml, destData);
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

        bool prevLock = false;
        float prevMasterDb = 0.0f;
        int prevLimiterMode = 0;
        float prevCeilingDb = -0.3f;
        {
            std::lock_guard<std::mutex> lock(boardMutex_);
            prevLock = extSettings_.rt.lockMasterSection;
            prevMasterDb = extSettings_.rt.masterVolumeDb;
            prevLimiterMode = extSettings_.rt.limiterMode;
            prevCeilingDb = extSettings_.rt.limiterCeilingDb;
        }
        auto* masterVolParam = apvts.getParameter("master_volume");
        const float prevMasterVolNorm = masterVolParam != nullptr ? masterVolParam->getValue() : 0.8f;

        if (isLegacyV1) {
            // Backward-compatible v1 blob: strip hwStateB64 before loading into APVTS
            juce::ValueTree cleanParams = root.createCopy();
            cleanParams.removeProperty("hwStateB64", nullptr);
            apvts.replaceState(cleanParams);
        } else {
            if (auto paramsTree = root.getChildWithName(apvts.state.getType()); paramsTree.isValid())
                apvts.replaceState(paramsTree.createCopy());
        }
        if (prevLock && masterVolParam != nullptr)
            masterVolParam->setValueNotifyingHost(prevMasterVolNorm);

        const juce::String savedRom = root.getProperty("romPath").toString();
        if (savedRom.isNotEmpty() && savedRom != loadedRomPath_) {
            const juce::File rf(savedRom);
            if (rf.exists()) loadRomFromFile(rf);
        }

        const juce::String b64 = isLegacyV1 ? xml->getStringAttribute("hwStateB64")
                                            : root.getProperty("hwStateB64").toString();
        const juce::String editB64 = root.getProperty("editTone59B64").toString();
        {
            std::lock_guard<std::mutex> lock(boardMutex_);
            if (b64.isNotEmpty()) {
                juce::MemoryBlock mb;
                if (mb.fromBase64Encoding(b64) && mb.getSize() > 0)
                    board_.loadState(static_cast<const uint8_t*>(mb.getData()), mb.getSize());
            }
            if (editB64.isNotEmpty()) {
                juce::MemoryOutputStream mos;
                if (juce::Base64::convertFromBase64(mos, editB64) && mos.getDataSize() == 59) {
                    std::array<uint8_t, 59> t{};
                    std::memcpy(t.data(), mos.getData(), 59);
                    board_.restoreEditTone59(t);
                }
            }
            if (isLegacyV1) {
                if (board_.hasRoms()) syncBoardToApvtsLocked();
            } else {
                const auto& specs = pg800Specs();
                for (size_t i = 0; i < specs.size(); ++i) {
                    const int v = std::clamp(
                        static_cast<int>(std::lround(apvts.getRawParameterValue(specs[i].id)->load())), 0, 127);
                    lastPg800Val_[i] = v;
                    board_.setWorkRamParam(specs[i].paramId, static_cast<uint8_t>(v));
                }
            }

            if (!isLegacyV1) {
                midiCc_.restoreState(root);
                if (auto abTree = root.getChildWithName("OpenAMAbCompare"); abTree.isValid()) {
                    if (auto abXml = abTree.createXml()) abSlots_.fromXml(abXml.get());
                }
                if (auto extTree = root.getChildWithName("OpenAMExtendedSettings"); extTree.isValid()) {
                    if (auto extXml = extTree.createXml()) {
                        suite::ExtendedSettings restored;
                        restored.fromXml(extXml.get());
                        if (prevLock) {
                            restored.rt.lockMasterSection = true;
                            restored.rt.masterVolumeDb = prevMasterDb;
                            restored.rt.limiterMode = prevLimiterMode;
                            restored.rt.limiterCeilingDb = prevCeilingDb;
                        }
                        extSettings_ = restored;
                        rtSettings_.publish(extSettings_.rt);
                    }
                }
                if (root.hasProperty("editorWidth"))
                    savedEditorW_.store(int(root.getProperty("editorWidth")), std::memory_order_relaxed);
                if (root.hasProperty("editorHeight"))
                    savedEditorH_.store(int(root.getProperty("editorHeight")), std::memory_order_relaxed);
            }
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

    std::vector<uint8_t> romA, romB;
    for (int i = 0; i < zf.getNumEntries(); ++i) {
        auto* entry = zf.getEntry(i);
        if (!entry) continue;
        if (entry->uncompressedSize != 16384 && entry->uncompressedSize != 8192) continue;
        std::unique_ptr<juce::InputStream> is(zf.createStreamForEntry(i));
        if (!is) continue;
        std::vector<uint8_t> buf(size_t(entry->uncompressedSize));
        if (is->read(buf.data(), int(buf.size())) != int(buf.size())) continue;
        if (isValidCpuARom(buf.data(), buf.size())) romA = std::move(buf);
        else if (isValidCpuBRom(buf.data(), buf.size())) romB = std::move(buf);
    }

    if (romA.size() == 16384 && romB.size() == 8192) {
        std::vector<uint8_t> combined;
        combined.insert(combined.end(), romA.begin(), romA.end());
        combined.insert(combined.end(), romB.begin(), romB.end());
        const std::string sha = suite::sha256Hex(combined.data(), combined.size());
        const uint32_t crc = suite::crc32(combined.data(), combined.size());

        std::lock_guard<std::mutex> lock(boardMutex_);
        if (board_.loadRoms(romA.data(), romA.size(), romB.data(), romB.size())) {
            loadedRomPath_ = zipFile.getFullPathName();
            romSourceName_ = zipFile.getFileName();
            loadedRomSha256_ = sha;
            loadedRomCrc32_ = crc;
            setToastLocked("Loaded JX-8P v2.1 ROMs from " + romSourceName_, 3.5);
            syncBoardToApvtsLocked();
            refreshSnapshotLocked();
            return true;
        }
    }
    return false;
}

bool OpenJX8PProcessor::tryLoadDirectory(const juce::File& dir) {
    if (!dir.isDirectory()) return false;

    std::vector<uint8_t> romA, romB;
    juce::String pairName;
    for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*")) {
        const auto sz = f.getSize();
        if (sz == 16384 && romA.empty()) {
            juce::MemoryBlock mb;
            if (f.loadFileAsData(mb) && isValidCpuARom(static_cast<const uint8_t*>(mb.getData()), mb.getSize())) {
                romA.assign(static_cast<const uint8_t*>(mb.getData()), static_cast<const uint8_t*>(mb.getData()) + 16384);
                pairName = f.getFileName();
            }
        } else if (sz == 8192 && romB.empty()) {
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

        std::lock_guard<std::mutex> lock(boardMutex_);
        if (board_.loadRoms(romA.data(), romA.size(), romB.data(), romB.size())) {
            loadedRomPath_ = dir.getFullPathName();
            romSourceName_ = pairName;
            loadedRomSha256_ = sha;
            loadedRomCrc32_ = crc;
            setToastLocked("Loaded JX-8P v2.1 ROM pair from " + dir.getFileName(), 3.5);
            syncBoardToApvtsLocked();
            refreshSnapshotLocked();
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
    searchDirs.add(juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("OpenAM-JX8P/ROMs"));
    searchDirs.add(juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("OpenAM-JX8P"));
    searchDirs.add(juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("OpenJX8P/ROMs"));
    searchDirs.add(juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("OpenJX8P"));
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
    else if (file.hasFileExtension(".zip")) ok = tryLoadZip(file);
    else if (file.hasFileExtension(".syx")) ok = loadSysexFromFile(file);
    else ok = tryLoadDirectory(file.getParentDirectory());
    if (ok) rebuildPatchManagerBanks();
    return ok;
}

bool OpenJX8PProcessor::loadSysexFromFile(const juce::File& file) {
    juce::MemoryBlock mb;
    if (!file.loadFileAsData(mb) || mb.getSize() < 8) return false;
    const auto* d = static_cast<const uint8_t*>(mb.getData());
    if (d[0] != 0xF0) return false;

    std::lock_guard<std::mutex> lock(boardMutex_);
    if (board_.hasRoms()) {
        board_.sendMidiBytes(d, mb.getSize());
        board_.runMilliseconds(80.0);
        syncBoardToApvtsLocked();
    } else if (mb.getSize() >= 67 && d[1] == 0x41 && d[2] == 0x35) {
        std::array<uint8_t, 59> t{};
        std::memcpy(t.data(), d + 7, 59);
        board_.restoreEditTone59(t);
    }
    setToastLocked("Imported SysEx: " + file.getFileName(), 3.0);
    refreshSnapshotLocked();
    lastSession_.markDirty();
    return true;
}

bool OpenJX8PProcessor::exportCurrentToneSysex(const juce::File& file) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    const auto tone = board_.captureEditTone59();
    // Standard Roland JX-8P APR (All Parameters) Tone Dump: F0 41 35 00 21 20 01 <59 bytes> F7
    std::array<uint8_t, 67> syx{};
    syx[0] = 0xF0; syx[1] = 0x41; syx[2] = 0x35; syx[3] = 0x00;
    syx[4] = 0x21; syx[5] = 0x20; syx[6] = 0x01;
    for (size_t i = 0; i < 59; ++i) syx[7 + i] = tone[i] & 0x7Fu;
    syx[66] = 0xF7;
    const bool ok = file.replaceWithData(syx.data(), syx.size());
    setToastLocked(ok ? ("Exported JX-8P APR SysEx: " + file.getFileName()) : "SysEx export failed", 3.0);
    refreshSnapshotLocked();
    return ok;
}

bool OpenJX8PProcessor::exportNvramBackup(const juce::File& file) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    std::array<uint8_t, 4096> dump{};
    std::memcpy(dump.data(), board_.patchRam().data(), 2048);
    std::memcpy(dump.data() + 2048, board_.cartRam().data(), 2048);
    return file.replaceWithData(dump.data(), dump.size());
}

bool OpenJX8PProcessor::importNvramBackup(const juce::File& file) {
    juce::MemoryBlock mb;
    if (!file.loadFileAsData(mb) || mb.getSize() < 2048) return false;
    std::lock_guard<std::mutex> lock(boardMutex_);
    const auto* d = static_cast<const uint8_t*>(mb.getData());
    board_.loadPatchRam(d, 2048);
    if (mb.getSize() >= 4096) board_.loadCartRam(d + 2048, 2048);
    refreshSnapshotLocked();
    rebuildPatchManagerBanks();
    lastSession_.markDirty();
    return true;
}

suite::HardwareRomInfo OpenJX8PProcessor::buildHardwareRomInfo() const {
    std::lock_guard<std::mutex> lock(boardMutex_);
    suite::HardwareRomInfo info;
    info.isHardwareEmulator = true;
    info.expectedFiles = "Roland JX-8P v2.1 Dual ROMs: 16KB CPU A (jx8p21a.rom) + 8KB CPU B (jx8-21b.rom) or .zip";
    info.loadedPath = loadedRomPath_;
    info.sha256 = juce::String(loadedRomSha256_);
    info.crc32Hex = board_.hasRoms() ? juce::String::formatted("0x%08X", loadedRomCrc32_) : "";
    info.firmwareRevision = board_.hasRoms() ? "Roland JX-8P v2.1 (HD6303R + 8031)" : "No ROM Loaded";
    info.dspTelemetry = juce::String::formatted(
        "HD6303R @ 1 MHz + 8031 @ 12 MHz + 6x IR3R05 + BBD | Load %.1f%%", lastCpuPct_);
    return info;
}

void OpenJX8PProcessor::pressButton(jx8p::JX8PBoard::Button btn, bool down) {
    UiCmd c; c.type = UiCmd::Type::PressBtn; c.i1 = int(btn); c.i2 = down ? 1 : 0; enqueueCmd(c);
}

void OpenJX8PProcessor::tapButton(jx8p::JX8PBoard::Button btn) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    if (!board_.hasRoms()) return;
    board_.tapButton(btn, 35.0);
    refreshSnapshotLocked();
}

void OpenJX8PProcessor::setBendRangeIndex(int idx) {
    UiCmd c; c.type = UiCmd::Type::BendRange; c.i1 = idx; enqueueCmd(c);
}

void OpenJX8PProcessor::setPortamentoOn(bool on) {
    UiCmd c; c.type = UiCmd::Type::PortaOn; c.i1 = on ? 1 : 0; enqueueCmd(c);
}

void OpenJX8PProcessor::setHoldPedal(bool down) {
    UiCmd c; c.type = UiCmd::Type::HoldPedal; c.i1 = down ? 1 : 0; enqueueCmd(c);
}

void OpenJX8PProcessor::setModTrigger(bool pushed) {
    UiCmd c; c.type = UiCmd::Type::ModTrig; c.i1 = pushed ? 1 : 0; enqueueCmd(c);
}

void OpenJX8PProcessor::setPortamentoTime(float norm01) {
    const float v = std::clamp(norm01, 0.0f, 1.0f);
    setParamSynced(apvts, "porta_time", v);
    UiCmd c; c.type = UiCmd::Type::PortaTime; c.f1 = v; enqueueCmd(c);
}

void OpenJX8PProcessor::setEditSlider(float norm01) {
    const float v = std::clamp(norm01, 0.0f, 1.0f);
    setParamSynced(apvts, "edit_slider", v);
    UiCmd c; c.type = UiCmd::Type::EditSlider; c.f1 = v; enqueueCmd(c);
}

void OpenJX8PProcessor::setPitchBend(float bipolar) {
    UiCmd c; c.type = UiCmd::Type::PitchBend; c.f1 = std::clamp(bipolar, -1.0f, 1.0f); enqueueCmd(c);
}

void OpenJX8PProcessor::setAftertouch(float norm01) {
    const float v = std::clamp(norm01, 0.0f, 1.0f);
    setParamSynced(apvts, "aftertouch", v);
    UiCmd c; c.type = UiCmd::Type::Aftertouch; c.f1 = v; enqueueCmd(c);
}

void OpenJX8PProcessor::setInternalProtect(bool protect) {
    UiCmd c; c.type = UiCmd::Type::IntProtect; c.i1 = protect ? 1 : 0; enqueueCmd(c);
}

void OpenJX8PProcessor::setCartridgeInserted(bool inserted) {
    UiCmd c; c.type = UiCmd::Type::CartIns; c.i1 = inserted ? 1 : 0; enqueueCmd(c);
}

void OpenJX8PProcessor::setCartridgeProtect(bool protect) {
    UiCmd c; c.type = UiCmd::Type::CartProt; c.i1 = protect ? 1 : 0; enqueueCmd(c);
}

void OpenJX8PProcessor::sendPg800Param(uint8_t paramIndex, uint8_t value7bit) {
    const auto pid = pg800ParamIdFor(paramIndex);
    if (pid.isNotEmpty())
        setParamSynced(apvts, pid, static_cast<float>(std::clamp<int>(value7bit, 0, 127)));
    UiCmd c; c.type = UiCmd::Type::Pg800; c.i1 = paramIndex; c.i2 = value7bit; enqueueCmd(c);
    patchDirty_.store(true, std::memory_order_relaxed);
    lastSession_.markDirty();
}

void OpenJX8PProcessor::sendLocalKey(int midiNote, int velocity) {
    UiCmd c; c.type = UiCmd::Type::LocalKey; c.i1 = midiNote; c.i2 = velocity; enqueueCmd(c);
}

void OpenJX8PProcessor::triggerAuditionChord(bool down) {
    UiCmd c; c.type = UiCmd::Type::Audition; c.i1 = down ? 1 : 0; enqueueCmd(c);
}

void OpenJX8PProcessor::triggerVersionBanner() {
    std::lock_guard<std::mutex> lock(boardMutex_);
    if (!board_.hasRoms()) return;
    board_.reset(false, 0x01);
    board_.runMilliseconds(180.0);
    setToastLocked("Roland JX-8P v2.1 Firmware Power-On Self-Test", 3.0);
    refreshSnapshotLocked();
}

void OpenJX8PProcessor::allNotesOff() {
    midiCc_.clearPerformance();
    UiCmd c; c.type = UiCmd::Type::Panic; enqueueCmd(c);
}

void OpenJX8PProcessor::uiBeginParamGesture(const juce::String& id) {
    if (auto* p = apvts.getParameter(id)) p->beginChangeGesture();
}

void OpenJX8PProcessor::uiEndParamGesture(const juce::String& id) {
    if (auto* p = apvts.getParameter(id)) p->endChangeGesture();
}

void OpenJX8PProcessor::setToastLocked(const juce::String& msg, double seconds) {
    copyCString(statusToastBuf_, msg.toRawUTF8());
    toastFramesRemaining_ = int(std::lround(seconds * board_.getSampleRate()));
}

void OpenJX8PProcessor::refreshSnapshotLocked() {
    JX8PUiSnapshotPod s;
    s.romLoaded = board_.hasRoms();
    copyCString(s.romSource, romSourceName_.toRawUTF8());

    const auto& vfd = board_.getVfd();
    std::memcpy(s.vfdChars, vfd.chars, 16);
    std::memcpy(s.vfdBlink, vfd.blink, 16);
    s.vfdCursorCol   = vfd.cursorCol();
    s.vfdCursorBlink = vfd.cursorBlink();

    s.leds           = board_.getPanelLeds();
    s.activeBank     = board_.getActiveBank();
    s.activeToneNum  = board_.getActiveToneNum();
    s.keyAssignMode  = board_.getKeyAssignMode();
    s.editMode       = board_.getEditMode();
    s.editParamIndex = board_.getEditParamIndex();
    s.aftertouchMask = board_.getAftertouchMask();

    for (int p = 0; p < 48; ++p)
        s.params[static_cast<size_t>(p)] = board_.getCurrentParamValue(p);
    for (int slot = 0; slot < 32; ++slot) {
        const auto nm = board_.getBankSlotName(s.activeBank, slot);
        copyCString(s.bankToneNames[static_cast<size_t>(slot)], nm.c_str());
    }
    s.activeNotes = midiActiveNotes_;

    s.bendRangeIdx = board_.getBendRangeIndex();
    s.portaOn      = board_.getPortamentoOn();
    s.holdPedal    = board_.getHoldPedal();
    s.modPush      = board_.getModTrigger();
    s.portaTime    = board_.getPortamentoTime();
    s.editSlider   = board_.getEditSlider();
    s.pitchBend    = board_.getPitchBend();
    s.aftertouch   = board_.getAftertouch();

    s.internalProtect   = board_.getInternalProtect();
    s.cartridgeInserted = board_.getCartridgeInserted();
    s.cartridgeProtect  = board_.getCartridgeProtect();

    s.chorusMode = board_.analog().getChorusMode();
    s.dco1Wave   = board_.analog().getDcoWave(0);
    s.dco2Wave   = board_.analog().getDcoWave(1);
    s.xmodMode   = board_.analog().getXModMode();
    s.hpfStep    = board_.analog().getHpfStep();

    for (int v = 0; v < 6; ++v)
        s.voices[static_cast<size_t>(v)] = board_.analog().getVoiceTelemetry(v);

    board_.analog().copyScopeSamples(s.scope.data(), 1024);
    s.peakL = std::max(peakL_.load(std::memory_order_relaxed), safetyLimiter_.peakL());
    s.peakR = std::max(peakR_.load(std::memory_order_relaxed), safetyLimiter_.peakR());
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
    s.params = pod.params;
    for (int i = 0; i < 32; ++i)
        s.bankToneNames[static_cast<size_t>(i)] = juce::String(pod.bankToneNames[i]).trim();
    s.activeNotes = pod.activeNotes;
    s.bendRangeIdx = pod.bendRangeIdx;
    s.portaOn = pod.portaOn;
    s.holdPedal = pod.holdPedal;
    s.modPush = pod.modPush;
    s.portaTime = pod.portaTime;
    s.editSlider = pod.editSlider;
    s.pitchBend = pod.pitchBend;
    s.aftertouch = pod.aftertouch;
    s.internalProtect = pod.internalProtect;
    s.cartridgeInserted = pod.cartridgeInserted;
    s.cartridgeProtect = pod.cartridgeProtect;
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
    safetyLimiter_.setMode(static_cast<suite::SafetyLimiter::Mode>(extSettings_.rt.limiterMode));
    safetyLimiter_.setCeilingDb(extSettings_.rt.limiterCeilingDb);
    safetyLimiter_.setMasterVolumeDb(extSettings_.rt.masterVolumeDb);
    setLatencySamples(safetyLimiter_.latencySamples());
    lastSession_.markDirty();
}

void OpenJX8PProcessor::rebuildPatchManagerBanks() {
    std::vector<suite::BankRecord> banks;
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        auto addHwBank = [&](const juce::String& id, const juce::String& name,
                             suite::BankKind kind, uint8_t bankCode, int bankIdx, bool ro) {
            suite::BankRecord br;
            br.id = id;
            br.name = name;
            br.kind = kind;
            br.readOnly = ro;
            br.originalIndex = bankIdx;
            for (int slot = 0; slot < 32; ++slot) {
                suite::PatchRecord rec;
                rec.uri = id + "::" + juce::String::formatted("%02d", slot + 1);
                rec.bankId = id;
                rec.bankIndex = bankIdx;
                rec.slotIndex = slot;
                const auto nm = juce::String(board_.getBankSlotName(bankCode, slot)).trim();
                rec.name = juce::String::formatted("%02d ", slot + 1) + (nm.isEmpty() ? "INIT TONE" : nm);
                rec.stdCategory = "Pad";
                rec.readOnly = ro;
                rec.contentHash = suite::fnv1a64(rec.uri.toRawUTF8(), rec.uri.getNumBytesAsUTF8());
                br.patches.push_back(std::move(rec));
            }
            banks.push_back(std::move(br));
        };

        addHwBank("preset_a",  "Preset A (ROM)",            suite::BankKind::Factory,   2, 0, true);
        addHwBank("preset_b",  "Preset B (ROM)",            suite::BankKind::Factory,   3, 1, true);
        addHwBank("internal",  "Internal SRAM (32 Tones)",  suite::BankKind::HardwareRom, 1, 2, false);
        addHwBank("cartridge", "Virtual M-16C Cartridge",   suite::BankKind::Cartridge, 0, 3, false);
    }

    auto scanFolder = [&](const juce::String& bankId, const juce::String& bankName, const juce::File& folder, int idx) {
        suite::BankRecord b;
        b.id = bankId;
        b.name = bankName;
        b.kind = suite::BankKind::User;
        b.readOnly = false;
        b.originalIndex = idx;
        b.folderPath = folder;
        if (folder.isDirectory()) {
            auto files = folder.findChildFiles(juce::File::findFiles, false, "*.jx8ppatch;*.syx;*.xml");
            files.sort();
            int slot = 0;
            for (const auto& f : files) {
                suite::PatchRecord rec;
                rec.uri = bankId + "::" + f.getFileNameWithoutExtension();
                rec.bankId = bankId;
                rec.bankIndex = idx;
                rec.slotIndex = slot++;
                rec.name = f.getFileNameWithoutExtension();
                rec.stdCategory = "Pad";
                rec.readOnly = false;
                rec.sourceFile = f;
                juce::MemoryBlock bytes;
                if (f.loadFileAsData(bytes) && bytes.getSize() > 0)
                    rec.contentHash = suite::fnv1a64(bytes.getData(), bytes.getSize());
                b.patches.push_back(std::move(rec));
            }
        }
        banks.push_back(std::move(b));
    };

    scanFolder("user_default", "User Patches", userBanksRoot_.getChildFile("User"), 4);
    if (userBanksRoot_.isDirectory()) {
        int idx = 5;
        for (const auto& sub : userBanksRoot_.findChildFiles(juce::File::findDirectories, false)) {
            if (sub.getFileName() == "User") continue;
            scanFolder("user_" + sub.getFileName(), sub.getFileName(), sub, idx++);
        }
    }
    patchManager_.setBanks(std::move(banks));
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
        std::lock_guard<std::mutex> lock(boardMutex_);
        board_.selectCartridgeSlot(rec.slotIndex);
        syncBoardToApvtsLocked();
        refreshSnapshotLocked();
        patchManager_.recordRecent(rec.uri);
        return true;
    }
    if (!rec.sourceFile.existsAsFile()) return false;
    const bool ok = importPatchFile(rec.sourceFile);
    if (ok) patchManager_.recordRecent(rec.uri);
    return ok;
}

bool OpenJX8PProcessor::saveCurrentPatchToUserBank(const juce::String& name, const juce::String& bankId) {
    const auto clean = name.trim().retainCharacters("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 _-");
    if (clean.isEmpty()) return false;
    juce::File folder = userBanksRoot_.getChildFile("User");
    for (const auto& b : patchManager_.banks()) {
        if (!b.readOnly && b.id == bankId && b.folderPath != juce::File()) {
            folder = b.folderPath;
            break;
        }
    }
    if (!folder.createDirectory()) return false;
    const auto mb = capturePatchStateBlock();
    if (!folder.getChildFile(clean + ".jx8ppatch").replaceWithData(mb.getData(), mb.getSize())) return false;
    lastSavedBlock_ = mb;
    patchDirty_.store(false, std::memory_order_relaxed);
    rebuildPatchManagerBanks();
    return true;
}

void OpenJX8PProcessor::revertToSavedPatch() {
    if (lastSavedBlock_.getSize() > 0) {
        applyPatchStateBlock(lastSavedBlock_);
        patchDirty_.store(false, std::memory_order_relaxed);
    }
}

void OpenJX8PProcessor::initPatch() {
    for (const auto& sp : pg800Specs())
        sendPg800Param(sp.paramId, static_cast<uint8_t>(sp.defVal));
    patchDirty_.store(false, std::memory_order_relaxed);
}

void OpenJX8PProcessor::mutateCurrentPatch(float amount) {
    suite::PatchBankManager::mutateApvtsParameters(
        apvts, std::clamp(amount, 0.05f, 1.0f),
        [this](const juce::String& id) { return midiCc_.isLocked(id); },
        [](const juce::String& id) { return id == "master_volume" || id == "turbo_midi"; },
        static_cast<uint32_t>(juce::Time::getMillisecondCounter()));
    patchDirty_.store(true, std::memory_order_relaxed);
    lastSession_.markDirty();
}

void OpenJX8PProcessor::copyPatchToClipboard() { clipboardBlock_ = capturePatchStateBlock(); }

bool OpenJX8PProcessor::pastePatchFromClipboard() {
    if (clipboardBlock_.getSize() == 0) return false;
    applyPatchStateBlock(clipboardBlock_, true);
    patchDirty_.store(true, std::memory_order_relaxed);
    lastSession_.markDirty();
    return true;
}

bool OpenJX8PProcessor::importPatchFile(const juce::File& file) {
    if (!file.existsAsFile()) return false;
    const auto ext = file.getFileExtension().toLowerCase();
    if (ext == ".syx") return loadSysexFromFile(file);
    if (ext == ".jx8ppatch") {
        juce::MemoryBlock mb;
        if (!file.loadFileAsData(mb)) return false;
        applyPatchStateBlock(mb, true);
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
        if (exportCurrentToneSysex(tmp)) {
            files.push_back(tmp);
            const bool ok = suite::PatchBankManager::exportFilesToZip(destZip, files);
            tmp.deleteFile();
            return ok;
        }
        return false;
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
    if (clean.isEmpty() || bankId == "preset_a" || bankId == "preset_b"
        || bankId == "internal" || bankId == "cartridge" || bankId == "user_default")
        return false;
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
    if (bankId == "preset_a" || bankId == "preset_b" || bankId == "internal" || bankId == "cartridge") return false;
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
    if (bankId == "preset_a" || bankId == "preset_b" || bankId == "internal"
        || bankId == "cartridge" || bankId == "user_default")
        return false;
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
        const auto tone = board_.captureEditTone59();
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
        const bool lockMaster = extSettings_.rt.lockMasterSection;
        for (auto* p : getParameters()) {
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p)) {
                const auto id = ranged->getParameterID();
                if (midiCc_.isLocked(id) || (lockMaster && id == "master_volume"))
                    preserved.emplace_back(ranged, ranged->getValue());
            }
        }
    }
    if (auto paramsTree = t.getChildWithName(apvts.state.getType()); paramsTree.isValid())
        apvts.replaceState(paramsTree.createCopy());
    if (const auto* tb = t.getProperty("tone59").getBinaryData(); tb != nullptr && tb->getSize() == 59) {
        std::array<uint8_t, 59> tone{};
        std::memcpy(tone.data(), tb->getData(), 59);
        std::lock_guard<std::mutex> lock(boardMutex_);
        board_.restoreEditTone59(tone);
        syncBoardToApvtsLocked();
        refreshSnapshotLocked();
    }
    if (!preserved.empty()) {
        for (const auto& [ranged, val] : preserved)
            ranged->setValueNotifyingHost(val);
        std::lock_guard<std::mutex> lock(boardMutex_);
        syncApvtsToBoardLocked();
        refreshSnapshotLocked();
    }
}

bool OpenJX8PProcessor::performUndo() {
    juce::MemoryBlock state;
    if (!undo_.undo(state)) return false;
    applyPatchStateBlock(state);
    lastSession_.markDirty();
    return true;
}

bool OpenJX8PProcessor::performRedo() {
    juce::MemoryBlock state;
    if (!undo_.redo(state)) return false;
    applyPatchStateBlock(state);
    lastSession_.markDirty();
    return true;
}

bool OpenJX8PProcessor::canUndo() const { return undo_.canUndo(); }
bool OpenJX8PProcessor::canRedo() const { return undo_.canRedo(); }

void OpenJX8PProcessor::selectAbSlot(int slot) {
    abSlots_.selectSlot(
        slot,
        [this]() { return capturePatchStateBlock(); },
        [this](const juce::MemoryBlock& mb) { applyPatchStateBlock(mb); });
    lastSession_.markDirty();
}

void OpenJX8PProcessor::copyActiveAbSlot() {
    abSlots_.copyActiveToOther([this]() { return capturePatchStateBlock(); });
    lastSession_.markDirty();
}

juce::File OpenJX8PProcessor::renderPreviewWav() {
    constexpr int kRate = 48000;
    constexpr int kFrames = kRate * 2;
    juce::AudioBuffer<float> buf(2, kFrames);
    buf.clear();
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        if (board_.hasRoms()) {
            board_.sendMidiNoteOn(0, 60, 100);
            board_.processAudio(buf.getWritePointer(0), buf.getWritePointer(1), kRate, 1.0f);
            board_.sendMidiNoteOff(0, 60);
            board_.processAudio(buf.getWritePointer(0) + kRate, buf.getWritePointer(1) + kRate, kRate, 1.0f);
        }
    }
    auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("OpenAM-JX8P");
    dir.createDirectory();
    auto file = dir.getNonexistentChildFile("OpenAM-JX8P-preview", ".wav", false);
    if (file.existsAsFile())
        file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os(file.createOutputStream());
    if (!os) return {};
    if (auto writer = wav.createWriterFor(
            os, juce::AudioFormatWriterOptions().withSampleRate(kRate).withNumChannels(2).withBitsPerSample(24))) {
        writer->writeFromAudioSampleBuffer(buf, 0, kFrames);
        return file;
    }
    return {};
}

juce::AudioProcessorEditor* OpenJX8PProcessor::createEditor() {
    return new OpenJX8PEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new OpenJX8PProcessor();
}
