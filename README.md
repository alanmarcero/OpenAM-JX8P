# OpenJX8P

A hardware-level dual-CPU emulator for the **Roland JX-8P** (1985) 6-voice programmable polyphonic analog synthesizer, built as a **VST3 / AU / LV2 / Standalone (`.exe`)** instrument plugin with JUCE 8.

OpenJX8P executes **both** original Roland JX-8P v2.1 firmware ROMs unmodified in lockstep — **CPU A (`jx8p21a.rom`, 16 KB)** on a cycle-accurate **Hitachi HD6303R** microcontroller and **CPU B (`jx8-21b.rom`, 8 KB)** on a cycle-accurate **Intel 8031 (MCS-51)** microcontroller — driving the real NEC **FIP16A5** Vacuum Fluorescent Display, front panel membrane matrix & LEDs, 4-channel **uPD7001** serial ADC, bit-banged **Roland PG-800** hardware programmer interface, **4× Intel 8253** DCO timers, **uPD8155H** octave/waveform/HPF/chorus latches & DCO2 PLL fine-tune timer, **12-bit DAC + 36 CD4051 Sample-and-Hold** control voltage channels, and a 6-voice **IR3R05** 24 dB/oct analog filter/VCA + **Roland BBD Stereo Chorus** engine.

![OpenJX8P Front Panel](docs/screenshots/preview.png)

## Built-in Roland PG-800 Hardware Programmer

Toggle **PG-800** in the header bar to dock the built-in 35-slider **Roland PG-800** programmer deck directly beneath the keybed. Every slider movement transmits authentic bit-banged PG-800 serial bytes into CPU A's real `P1.7 / P2.0 / P2.1` hardware pins, updating the JX-8P edit buffer, VFD, and CPU B voice parameters in real time.

![OpenJX8P with PG-800 Programmer](docs/screenshots/pg800-programmer.png)

## Hardware-Level Emulation

- **Dual-CPU Lockstep Execution (1.0 MHz):**
  - **CPU A (`HD6303R`, 4.0 MHz XTAL / 1.0 MHz E-clock):** Executes the unmodified 16 KB `jx8p21a.rom` (`$C000–$FFFF`), managing the 8×8 front panel switch matrix (`$4000–$4007`), active-low LED latch (`$6000`), 2 KB working/keyscan RAM (`$8000–$87FF`), 2 KB battery-backed internal patch SRAM (`$A000–$A7FF`), 2 KB virtual **M-16C Memory Cartridge** (`$2000–$27FF`), MIDI IN UART, and inter-CPU serial bus.
  - **CPU B (`Intel 8031`, 12.0 MHz XTAL / 1.0 MHz machine cycles):** Executes the unmodified 8 KB `jx8-21b.rom` (`$0000–$1FFF`), running the real power-on 12-DCO comparator calibration, all 12 software envelopes (`ENV1`/`ENV2` × 6 voices), LFO, portamento, pitch bend, aftertouch, velocity dynamics, 2× software DAC interpolation, and MIDI OUT forwarding.
- **NEC FIP16A5 16-Character VFD:** Bit-banged serial receiver on CPU A `P1.4/P1.5` decoding cursor commands, blink attributes (including modified-patch number blinking), scaled `00–99` parameter readouts, and Roland envelope icons.
- **4× Intel 8253 PITs + uPD8155H Octave Dividers & PLL Fine-Tune:** Master 4.0 MHz clock divided by the real 16-bit 8253 counters and uPD8155 Port A binary octave dividers (`16'/8'/4'/2'`, calibrated to `A = 440.07 Hz`), plus the real uPD8155 Timer sub-cent DCO2 PLL fine-tune circuit (`0x60..0x9E`).
- **12-Bit DAC + 36 Sample-and-Hold Capacitors (`P1` MUX / `P3.2` Strobe):** Captures per-voice DCO1/DCO2 saw charging CVs, DCO2 mix, VCF cutoff, and VCA envelope CVs plus global DCO1 mix, VCF resonance, VCA level, and master/aftertouch volume directly from CPU B's hardware bus.
- **6-Voice Analog Synth Board:** Anti-aliased PolyBLEP Sawtooth, 50% Square, 20% Roland Pulse, and LFSR White Noise; Hard Sync 1, Sync 2, and metallic Analog Cross-Modulation (`XMOD`); 4-step RC High-Pass Filter; 4-pole ZDF **IR3R05** OTA low-pass filter & VCA; and **Roland MN3009/MN3011 Stereo BBD Analog Chorus** (Off / Chorus I / Chorus II).
- **Playable 61-Key Velocity Keybed + 3D Roland Bender Paddle:** Mouse & QWERTY playing writes directly into CPU A's `$8174` Keyscan Gate Array RAM; external DAW MIDI streams directly into CPU A's SCI UART.
- **Full DAW State Persistence:** Saves and restores both 2 KB battery-backed Internal SRAM (32 user tones, chain, master tune, MIDI config), 2 KB virtual M-16C Cartridge RAM, and any unsaved live edit buffer inside your DAW project.

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the complete reverse-engineered dual-CPU memory map, inter-CPU serial protocol, switch matrix, and 36-channel DAC MUX table.

## ROM Setup (Not Included)

No proprietary Roland ROM files are included in this repository. Provide your own **Roland JX-8P v2.1** EPROM pair (`jx8p21a.rom` 16 KB + `jx8-21b.rom` 8 KB) as either a `.zip` archive (e.g. `Roland_JX8P_v2.1.zip`) or raw `.rom`/`.bin` pair:

1. **Auto-discovery:** On launch, OpenJX8P automatically scans `Documents/OpenJX8P/ROMs/`, your `Downloads` folder, and the plugin/executable directory for a valid JX-8P v2.1 `.zip` or ROM pair.
2. **Manual / Drag & Drop:** Click **LOAD ROM** in the top bar, or drag and drop a `.zip`, `.rom`, `.bin`, or `.syx` file directly onto the window.

## Front Panel Tips

- Click **PG-800** in the header to show/hide the full 35-slider Roland PG-800 hardware programmer.
- Click **AUDITION** to hold a lush 5-note Cmaj9 chord through MIDI IN and immediately hear presets like **Preset A #17 `SOUNDTRACK`**, **#26 `POLY BRASS`**, and **#1 `KLAVER1`**.
- Drag the **Roland Bender Paddle** left/right for pitch bend and **upward** to trigger push-forward LFO vibrato modulation.
- Click **v2.1** to reboot CPU A while holding Tone 1 to display Akira Matsui's authentic ` 2.1   DEC 04/84` power-on firmware banner.
- Click **M-16C** to insert/eject the virtual 2 KB memory cartridge, and **PROT** to toggle hardware internal SRAM write protection.
- Play directly with your computer keyboard (`Z–M` = C3–B3, `Q–I` = C4–C5) or click/drag across the 61-key keybed (vertical position controls velocity).

## Building

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DOPENJX8P_BUILD_PLUGIN=ON
cmake --build build --config Release
```

On Windows with LLVM (`clang-cl` + `lld-link` + Ninja + `xwin`), run `.\build.ps1` (or `.\build.ps1 -TestsOnly` for the pure C++17 hardware test suite).

JUCE 8.0.9 is fetched automatically via CMake `FetchContent` (or pass `-DOPENJX8P_JUCE_DIR=/path/to/JUCE` to use a local checkout).

- **Dual-CPU Hardware & Audio Unit Tests:** `./build/jx8p_tests /path/to/jx8p21a.rom /path/to/jx8-21b.rom`
- **Headless Host Verification & HiDPI Screenshot Tool:** `./build/OpenJX8PShot_artefacts/Release/OpenJX8PShot docs/screenshots/preview.png 2.0 0`

Built plugin outputs:
- Windows: `build/OpenJX8P_artefacts/Release/VST3/OpenJX8P.vst3` and `Standalone/OpenJX8P.exe`
- macOS: `OpenJX8P.vst3`, `OpenJX8P.component` (AU), and `OpenJX8P.app`
- Linux: `OpenJX8P.vst3`, `OpenJX8P.lv2`, and `OpenJX8P`

## License & Disclaimer

Licensed under the [Mozilla Public License 2.0 (MPL-2.0)](LICENSE).

*OpenJX8P is an independent open-source hardware emulation project and is not affiliated with, sponsored by, or endorsed by Roland Corporation. "Roland", "JX-8P", "PG-800", and "M-16C" are trademarks of Roland Corporation and are used solely for factual compatibility reference.*
