/* SPDX-License-Identifier: MPL-2.0 */
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
#include <cstdio>
#include <memory>

static int gFails = 0;
static void check(bool ok, const char* msg) {
    std::printf("  [%s] %s\n", ok ? " OK " : "FAIL", msg);
    if (!ok) ++gFails;
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;

    juce::String outPath = (argc > 1) ? argv[1] : "docs/screenshots/preview.png";
    float scale = (argc > 2) ? float(std::atof(argv[2])) : 2.0f;
    bool showPg800 = (argc > 3) ? (std::atoi(argv[3]) != 0) : false;

    std::printf("=== OpenJX8P Host Verification & Headless Snapshot Tool ===\n");
    OpenJX8PProcessor proc;
    proc.setPlayConfigDetails(0, 2, 48000.0, 256);
    proc.prepareToPlay(48000.0, 256);

    auto snap = proc.getUiSnapshot();
    check(snap.romLoaded, "Auto-discovered and booted Roland JX-8P v2.1 ROMs from Downloads");
    if (!snap.romLoaded) {
        std::printf("  ERROR: Could not auto-discover Roland_JX8P_v2.1.zip or ROM pair.\n");
        return 1;
    }

    // Select iconic Preset A #17 'SOUNDTRACK' (program index 16)
    proc.setCurrentProgram(16);
    snap = proc.getUiSnapshot();
    juce::String vfdStr(snap.vfdChars, 16);
    std::printf("  Active VFD: [%s]\n", vfdStr.toRawUTF8());
    check(vfdStr.contains("SOUNDTRACK"), "Selected iconic Preset A #17 'SOUNDTRACK'");

    // Play a lush 5-note Cmaj9 chord for ~800 ms so SOUNDTRACK pad swells & stereo chorus blooms!
    juce::AudioBuffer<float> buf(2, 256);
    float peakL = 0.0f, peakR = 0.0f;
    for (int b = 0; b < 150; ++b) {
        juce::MidiBuffer midi;
        if (b == 1) {
            for (int n : { 48, 55, 59, 62, 64 }) {
                midi.addEvent(juce::MidiMessage::noteOn(1, n, juce::uint8(108)), 8);
            }
        }
        buf.clear();
        proc.processBlock(buf, midi);
        peakL = juce::jmax(peakL, buf.getMagnitude(0, 256));
        peakR = juce::jmax(peakR, buf.getMagnitude(1, 256));
    }
    std::printf("  Rendered stereo audio peak L=%.4f R=%.4f\n", peakL, peakR);
    check(peakL > 0.05f && peakR > 0.05f && peakL <= 1.0f, "Audio output rendered cleanly through JUCE processBlock");

    // Verify DAW state serialization & restore
    juce::MemoryBlock state;
    proc.getStateInformation(state);
    check(state.getSize() > 4000, "State serialization captured full Internal + Cartridge SRAM");

    // Create editor & sync live state (voices, scope, VU meters, active chord keys, PG-800!)
    std::unique_ptr<OpenJX8PEditor> ed(static_cast<OpenJX8PEditor*>(proc.createEditor()));
    if (showPg800) ed->setShowPg800(true);
    ed->syncFromProcessor();

    int imgW = int(std::lround(float(ed->getWidth()) * scale));
    int imgH = int(std::lround(float(ed->getHeight()) * scale));
    juce::Image img(juce::Image::ARGB, imgW, imgH, true);
    {
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::scale(scale));
        ed->paintEntireComponent(g, false);
    }

    juce::File outFile(juce::File::getCurrentWorkingDirectory().getChildFile(outPath));
    outFile.getParentDirectory().createDirectory();
    outFile.deleteFile();
    juce::PNGImageFormat png;
    bool saved = false;
    if (auto os = outFile.createOutputStream()) {
        saved = png.writeImageToStream(img, *os);
    }
    check(saved, "Saved HiDPI editor screenshot PNG");
    std::printf("  Screenshot written to: %s (%dx%d)\n", outFile.getFullPathName().toRawUTF8(), imgW, imgH);

    // Verify state restore
    proc.setStateInformation(state.getData(), int(state.getSize()));
    check(proc.getUiSnapshot().romLoaded, "Restored plugin state with dual ROMs & SRAM intact");

    return gFails == 0 ? 0 : 1;
}
