/* SPDX-License-Identifier: MPL-2.0 */
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>
#include <cmath>
#include <cstring>

juce::AudioProcessorValueTreeState::ParameterLayout OpenJX8PProcessor::createParameterLayout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "master_volume", 1 }, "Master Volume",
        juce::NormalisableRange<float>(0.0f, 1.5f, 0.01f), 1.0f));
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{ "turbo_midi", 1 }, "Low-Latency Serial", true));
    return { params.begin(), params.end() };
}

OpenJX8PProcessor::OpenJX8PProcessor()
    : AudioProcessor(BusesProperties()
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMS", createParameterLayout())
{
    autoDiscoverAndLoadRoms();
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        refreshSnapshotLocked();
    }
}

OpenJX8PProcessor::~OpenJX8PProcessor() = default;

bool OpenJX8PProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void OpenJX8PProcessor::prepareToPlay(double sampleRate, int) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    board_.setSampleRate(sampleRate);
}

void OpenJX8PProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0) return;

    const float masterGain = apvts.getRawParameterValue("master_volume")->load();
    const bool  turbo      = apvts.getRawParameterValue("turbo_midi")->load() > 0.5f;

    float* outL = buffer.getWritePointer(0);
    float* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : outL;

    std::lock_guard<std::mutex> lock(boardMutex_);
    board_.setTurboSerial(turbo);

    int cursor = 0;
    for (const auto metadata : midiMessages) {
        int evPos = std::clamp(metadata.samplePosition, cursor, numSamples);
        if (evPos > cursor) {
            board_.processAudio(outL + cursor, outR + cursor, evPos - cursor, masterGain);
            cursor = evPos;
        }
        auto msg = metadata.getMessage();
        if (msg.getRawDataSize() > 0) {
            board_.sendMidiBytes(msg.getRawData(), size_t(msg.getRawDataSize()));
            if (msg.isNoteOn()) {
                int nn = msg.getNoteNumber();
                if (nn >= 0 && nn < 128) midiActiveNotes_[size_t(nn)] = (msg.getVelocity() > 0);
            } else if (msg.isNoteOff()) {
                int nn = msg.getNoteNumber();
                if (nn >= 0 && nn < 128) midiActiveNotes_[size_t(nn)] = false;
            } else if (msg.isAllNotesOff() || msg.isAllSoundOff()) {
                midiActiveNotes_.fill(false);
            }
        }
    }
    if (cursor < numSamples) {
        board_.processAudio(outL + cursor, outR + cursor, numSamples - cursor, masterGain);
    }

    // Forward MIDI OUT bytes emitted by CPU B back to the host (note/CC/SysEx)
    midiMessages.clear();
    auto midiOut = board_.drainMidiOut();
    if (!midiOut.empty() && midiOut.front() == 0xF0 && midiOut.back() == 0xF7) {
        midiMessages.addEvent(juce::MidiMessage(midiOut.data(), int(midiOut.size())), 0);
    }

    float pL = buffer.getMagnitude(0, 0, numSamples);
    float pR = buffer.getNumChannels() > 1 ? buffer.getMagnitude(1, 0, numSamples) : pL;
    peakL_.store(std::max(pL, peakL_.load(std::memory_order_relaxed) * 0.88f), std::memory_order_relaxed);
    peakR_.store(std::max(pR, peakR_.load(std::memory_order_relaxed) * 0.88f), std::memory_order_relaxed);

    if (toastFramesRemaining_ > 0) {
        toastFramesRemaining_ = std::max(0, toastFramesRemaining_ - numSamples);
        if (toastFramesRemaining_ == 0) statusToast_.clear();
    }

    refreshSnapshotLocked();
}

int OpenJX8PProcessor::getCurrentProgram() {
    std::lock_guard<std::mutex> lock(boardMutex_);
    uint8_t bank = board_.getActiveBank();
    uint8_t tone = board_.getActiveToneNum() & 0x1F;
    if (bank == 2) return int(tone);         // Preset A: 0..31
    if (bank == 3) return 32 + int(tone);    // Preset B: 32..63
    if (bank == 1) return 64 + int(tone);    // Internal: 64..95
    return int(tone);
}

void OpenJX8PProcessor::setCurrentProgram(int index) {
    int idx = std::clamp(index, 0, 95);
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        if (!board_.hasRoms()) return;
        board_.selectProgram(idx);
        refreshSnapshotLocked();
    }
    updateHostDisplay(ChangeDetails().withProgramChanged(true).withNonParameterStateChanged(true));
}

const juce::String OpenJX8PProcessor::getProgramName(int index) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    return juce::String(board_.getProgramName(index));
}

void OpenJX8PProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto xml = apvts.copyState().createXml();
    if (!xml) xml = std::make_unique<juce::XmlElement>("OpenJX8PState");

    std::vector<uint8_t> hwBlob;
    {
        std::lock_guard<std::mutex> lock(boardMutex_);
        hwBlob = board_.saveState();
    }
    if (!hwBlob.empty()) {
        juce::MemoryBlock mb(hwBlob.data(), hwBlob.size());
        xml->setAttribute("hwStateB64", mb.toBase64Encoding());
    }
    copyXmlToBinary(*xml, destData);
}

void OpenJX8PProcessor::setStateInformation(const void* data, int sizeInBytes) {
    auto xml = getXmlFromBinary(data, sizeInBytes);
    if (!xml) return;

    if (xml->hasTagName(apvts.state.getType())) {
        apvts.replaceState(juce::ValueTree::fromXml(*xml));
    }
    auto b64 = xml->getStringAttribute("hwStateB64");
    if (b64.isNotEmpty()) {
        juce::MemoryBlock mb;
        if (mb.fromBase64Encoding(b64) && mb.getSize() > 0) {
            std::lock_guard<std::mutex> lock(boardMutex_);
            board_.loadState(static_cast<const uint8_t*>(mb.getData()), mb.getSize());
            refreshSnapshotLocked();
        }
    }
}

// ---- ROM Auto-Discovery & Loading ----
static bool isValidCpuARom(const uint8_t* d, size_t n) {
    return d && n == 16384 && d[0x3FFE] == 0xC0 && d[0x3FFF] == 0x00;
}

static bool isValidCpuBRom(const uint8_t* d, size_t n) {
    return d && n == 8192 && d[0x0000] == 0x21;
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
        std::lock_guard<std::mutex> lock(boardMutex_);
        if (board_.loadRoms(romA.data(), romA.size(), romB.data(), romB.size())) {
            romSourceName_ = zipFile.getFileName();
            setToastLocked("Loaded JX-8P v2.1 ROMs from " + romSourceName_, 3.5);
            refreshSnapshotLocked();
            return true;
        }
    }
    return false;
}

bool OpenJX8PProcessor::tryLoadDirectory(const juce::File& dir) {
    if (!dir.isDirectory()) return false;

    // 1) Look for raw 16 KB + 8 KB ROM pair
    std::vector<uint8_t> romA, romB;
    juce::String pairName;
    for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*")) {
        auto sz = f.getSize();
        if (sz == 16384 && romA.empty()) {
            juce::MemoryBlock mb;
            if (f.loadFileAsData(mb) && isValidCpuARom(static_cast<const uint8_t*>(mb.getData()), mb.getSize())) {
                romA.assign(static_cast<const uint8_t*>(mb.getData()), static_cast<const uint8_t*>(mb.getData()) + 16384);
                pairName = f.getFileName();
            }
        } else if (sz == 8192 && romB.empty()) {
            juce::MemoryBlock mb;
            if (f.loadFileAsData(mb) && isValidCpuBRom(static_cast<const uint8_t*>(mb.getData()), mb.getSize())) {
                romB.assign(static_cast<const uint8_t*>(mb.getData()), static_cast<const uint8_t*>(mb.getData()) + 8192);
            }
        }
    }
    if (romA.size() == 16384 && romB.size() == 8192) {
        std::lock_guard<std::mutex> lock(boardMutex_);
        if (board_.loadRoms(romA.data(), romA.size(), romB.data(), romB.size())) {
            romSourceName_ = pairName;
            setToastLocked("Loaded JX-8P v2.1 ROM pair from " + dir.getFileName(), 3.5);
            refreshSnapshotLocked();
            return true;
        }
    }

    // 2) Look for .zip matching JX8P / JX-8P
    for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*.zip")) {
        auto lower = f.getFileName().toLowerCase();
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
    if (file.isDirectory()) return tryLoadDirectory(file);
    auto ext = file.getFileExtension().toLowerCase();
    if (ext == ".zip") return tryLoadZip(file);
    if (ext == ".syx") return loadSysexFromFile(file);
    return tryLoadDirectory(file.getParentDirectory());
}

bool OpenJX8PProcessor::loadSysexFromFile(const juce::File& file) {
    juce::MemoryBlock mb;
    if (!file.loadFileAsData(mb) || mb.getSize() < 8) return false;
    const auto* d = static_cast<const uint8_t*>(mb.getData());
    if (d[0] != 0xF0) return false;

    std::lock_guard<std::mutex> lock(boardMutex_);
    if (!board_.hasRoms()) return false;
    board_.sendMidiBytes(d, mb.getSize());
    board_.runMilliseconds(80.0);
    setToastLocked("Imported SysEx: " + file.getFileName(), 3.0);
    refreshSnapshotLocked();
    return true;
}

// ---- Thread-Safe UI Actions ----
void OpenJX8PProcessor::pressButton(jx8p::JX8PBoard::Button btn, bool down) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    board_.setButton(btn, down);
    refreshSnapshotLocked();
}

void OpenJX8PProcessor::tapButton(jx8p::JX8PBoard::Button btn) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    if (!board_.hasRoms()) return;
    board_.tapButton(btn, 35.0);
    refreshSnapshotLocked();
}

void OpenJX8PProcessor::setBendRangeIndex(int idx) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    board_.setBendRangeIndex(idx);
    refreshSnapshotLocked();
}

void OpenJX8PProcessor::setPortamentoOn(bool on) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    board_.setPortamentoOn(on);
    refreshSnapshotLocked();
}

void OpenJX8PProcessor::setHoldPedal(bool down) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    board_.setHoldPedal(down);
    refreshSnapshotLocked();
}

void OpenJX8PProcessor::setModTrigger(bool pushed) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    board_.setModTrigger(pushed);
    refreshSnapshotLocked();
}

void OpenJX8PProcessor::setPortamentoTime(float norm01) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    board_.setPortamentoTime(norm01);
    refreshSnapshotLocked();
}

void OpenJX8PProcessor::setEditSlider(float norm01) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    board_.setEditSlider(norm01);
    refreshSnapshotLocked();
}

void OpenJX8PProcessor::setPitchBend(float bipolar) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    board_.setPitchBend(bipolar);
    refreshSnapshotLocked();
}

void OpenJX8PProcessor::setAftertouch(float norm01) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    board_.setAftertouch(norm01);
    refreshSnapshotLocked();
}

void OpenJX8PProcessor::setInternalProtect(bool protect) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    board_.setInternalProtect(protect);
    refreshSnapshotLocked();
}

void OpenJX8PProcessor::setCartridgeInserted(bool inserted) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    board_.setCartridgeInserted(inserted);
    setToastLocked(inserted ? "M-16C Memory Cartridge Inserted" : "M-16C Memory Cartridge Ejected", 2.0);
    refreshSnapshotLocked();
}

void OpenJX8PProcessor::setCartridgeProtect(bool protect) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    board_.setCartridgeProtect(protect);
    refreshSnapshotLocked();
}

void OpenJX8PProcessor::sendPg800Param(uint8_t paramIndex, uint8_t value7bit) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    if (!board_.hasRoms()) return;
    board_.sendPg800Param(paramIndex, value7bit);
    refreshSnapshotLocked();
}

void OpenJX8PProcessor::sendLocalKey(int midiNote, int velocity) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    if (!board_.hasRoms()) return;
    board_.setLocalKey(midiNote, velocity);
    if (midiNote >= 0 && midiNote < 128)
        midiActiveNotes_[size_t(midiNote)] = (velocity > 0);
    refreshSnapshotLocked();
}

void OpenJX8PProcessor::triggerAuditionChord(bool down) {
    std::lock_guard<std::mutex> lock(boardMutex_);
    if (!board_.hasRoms()) return;
    // Lush Roland Cmaj9 voicing (C3, G3, B3, D4, E4)
    static constexpr int kNotes[5] = { 48, 55, 59, 62, 64 };
    for (int n : kNotes) {
        if (down) board_.sendMidiNoteOn(0, n, 102);
        else      board_.sendMidiNoteOff(0, n);
        midiActiveNotes_[size_t(n)] = down;
    }
    refreshSnapshotLocked();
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
    std::lock_guard<std::mutex> lock(boardMutex_);
    if (!board_.hasRoms()) return;
    board_.releaseAllLocalKeys();
    midiActiveNotes_.fill(false);
    uint8_t cc123[3] = { 0xB0, 0x7B, 0x00 };
    board_.sendMidiBytes(cc123, 3);
    refreshSnapshotLocked();
}

void OpenJX8PProcessor::setToastLocked(const juce::String& msg, double seconds) {
    statusToast_ = msg;
    toastFramesRemaining_ = int(std::lround(seconds * board_.getSampleRate()));
}

void OpenJX8PProcessor::refreshSnapshotLocked() {
    JX8PUiSnapshot s;
    s.romLoaded = board_.hasRoms();
    s.romSource = romSourceName_;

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
        s.params[p] = board_.getCurrentParamValue(p);
    for (int slot = 0; slot < 32; ++slot)
        s.bankToneNames[size_t(slot)] = juce::String(board_.getBankSlotName(s.activeBank, slot)).trim();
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
        s.voices[v] = board_.analog().getVoiceTelemetry(v);

    board_.analog().copyScopeSamples(s.scope.data(), 1024);
    s.peakL = peakL_.load(std::memory_order_relaxed);
    s.peakR = peakR_.load(std::memory_order_relaxed);

    s.cpuACycles  = board_.cpuA().totalCycles;
    s.cpuBCycles  = board_.cpuB().totalCycles;
    s.statusToast = statusToast_;

    std::lock_guard<std::mutex> sl(snapMutex_);
    uiSnap_ = s;
}

JX8PUiSnapshot OpenJX8PProcessor::getUiSnapshot() const {
    std::lock_guard<std::mutex> sl(snapMutex_);
    return uiSnap_;
}

juce::AudioProcessorEditor* OpenJX8PProcessor::createEditor() {
    return new OpenJX8PEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new OpenJX8PProcessor();
}
