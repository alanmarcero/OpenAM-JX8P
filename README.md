# OpenAM-JX8P

Hardware-level dual-CPU emulator of the 1985 Roland JX-8P 6-voice programmable polyphonic analog synthesizer with a built-in 35-slider Roland PG-800 hardware programmer, packaged as a VST3, AU, LV2, and Standalone instrument plugin with JUCE 8. It executes both original Roland JX-8P v2.1 firmware ROMs in lockstep at 1.0 MHz on emulated Hitachi HD6303R (CPU A) and Intel 8031 (CPU B) microcontrollers, driving the NEC FIP16A5 VFD, front-panel switch matrix, uPD7001 serial ADC, bit-banged PG-800 serial interface, 4x Intel 8253 DCO timers, uPD8155H dividers and DCO2 PLL fine-tune timer, 12-bit DAC + 36 CD4051 sample-and-hold channels, 6-voice IR3R05 analog filter/VCA board, and Roland MN3009/MN3011 stereo BBD chorus.

Unofficial preservation project: not made, endorsed, or supported by Roland Corporation.

![OpenAM-JX8P front panel](docs/screenshots/preview.png)

[Install plugins with OpenVST Manager](https://github.com/alanmarcero/alan-m-OpenVSTManager-releases/releases/latest) | [All plugins at alanmarcero.com/plugins](https://alanmarcero.com/plugins)

## Bring your own ROM

No proprietary Roland ROM files are included in this repository. Supply your own legally dumped Roland JX-8P v2.1 dual-CPU EPROM pair (either raw files or a `.zip` archive containing both):

| File | Description | Size |
|---|---|---|
| `jx8p21a.rom` | CPU A (`HD6303R`) system/panel firmware EPROM (`$C000-$FFFF`) | 16,384 bytes (16 KB) |
| `jx8-21b.rom` | CPU B (`Intel 8031`) voice/envelope/DAC firmware EPROM (`$0000-$1FFF`) | 8,192 bytes (8 KB) |
| `Roland_JX8P_v2.1.zip` (alternative) | ZIP archive containing both EPROM files above | Both ROMs |

On startup, OpenAM-JX8P automatically searches:

1. `<Documents>/OpenAM-JX8P/ROMs/` and `<Documents>/OpenAM-JX8P/`
2. Legacy `<Documents>/OpenJX8P/ROMs/` and `<Documents>/OpenJX8P/`
3. `<Downloads>/`
4. The plugin/executable directory, `<cwd>/`, and `<cwd>/roms/`

You can also click **LOAD ROM** in the top bar or drag and drop a `.zip`, `.rom`, `.bin`, or `.syx` file directly onto the plugin window.

## Built-in Roland PG-800 programmer

Toggle **PG-800** in the header bar to dock the 35-slider Roland PG-800 programmer directly beneath the keybed. Each slider sends bit-banged PG-800 serial bytes into CPU A's `P1.7 / P2.0 / P2.1` hardware pins, updating the JX-8P edit buffer, VFD readout, and CPU B voice parameters in real time.

![OpenAM-JX8P with built-in PG-800 hardware programmer](docs/screenshots/pg800-programmer.png)

## Emulated hardware architecture

| Subsystem | Emulated hardware | Implementation details |
|---|---|---|
| CPU A (Control/UI) | Hitachi `HD6303R` @ 4.0 MHz XTAL / 1.0 MHz E-clock (`src/hw/HD6303R.h/.cpp`) | Executes unmodified 16 KB `jx8p21a.rom` (`$C000-$FFFF`), scanning the 8x8 switch matrix (`$4000-$4007`), driving the active-low LED latch (`$6000`), 2 KB working/keyscan RAM (`$8000-$87FF`), 2 KB battery-backed internal patch SRAM (`$A000-$A7FF`), 2 KB virtual `M-16C` Memory Cartridge (`$2000-$27FF`), MIDI IN UART, and inter-CPU serial link. |
| CPU B (Voice/DAC) | Intel `8031` (MCS-51) @ 12.0 MHz XTAL / 1.0 MHz machine cycles (`src/hw/Intel8031.h/.cpp`) | Executes unmodified 8 KB `jx8-21b.rom` (`$0000-$1FFF`), running power-on 12-DCO comparator calibration, all 12 software envelopes (`ENV1`/`ENV2` x 6 voices), LFO, portamento, pitch bend, aftertouch, velocity dynamics, 2x software DAC interpolation, and MIDI OUT forwarding. |
| Display | NEC `FIP16A5` 16-character VFD (`src/hw/FipVfd.h/.cpp`) | Bit-banged serial receiver on CPU A `P1.4/P1.5` decoding cursor positioning, blink attributes (including edited-patch blinking), scaled `00-99` readouts, and Roland envelope icons. |
| DCO timers and PLL | 4x Intel `8253` PITs + `uPD8155H` dividers & fine-tune timer | 4.0 MHz master clock divided by 16-bit 8253 counters and uPD8155 Port A octave dividers (`16'/8'/4'/2'`, calibrated to `A = 440.07 Hz`), plus the uPD8155 Timer sub-cent DCO2 PLL fine-tune circuit (`0x60..0x9E`). |
| DAC and S&H bus | 12-bit DAC + 36 `CD4051` sample-and-hold channels (`P1` MUX / `P3.2` strobe) | Latches per-voice DCO1/DCO2 saw charging CVs, DCO2 mix, VCF cutoff, and VCA envelope CVs plus global DCO1 mix, VCF resonance, VCA level, and master/aftertouch volume straight from CPU B. |
| 6-voice analog board | `IR3R05` VCF/VCA + `MN3009`/`MN3011` BBD Chorus (`src/hw/JX8PAnalog.h/.cpp`) | Anti-aliased PolyBLEP Sawtooth, 50% Square, 20% Roland Pulse, and LFSR White Noise; Hard Sync 1, Sync 2, and analog Cross-Modulation (`XMOD`); 4-step RC HPF; 4-pole ZDF IR3R05 OTA low-pass filter and VCA; Roland stereo BBD chorus (`Off`, `Chorus I`, `Chorus II`). |
| DAW state persistence | Internal SRAM + `M-16C` Cartridge RAM + live edit buffer | Saves and restores 2 KB Internal SRAM (32 user tones, chain, master tune, MIDI config), 2 KB virtual M-16C Cartridge RAM, and any unsaved edit buffer inside DAW projects. |

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the reverse-engineered dual-CPU memory map, inter-CPU serial protocol, switch matrix, and 36-channel DAC MUX table.

## Front panel tips

- Click **PG-800** in the header to toggle the 35-slider Roland PG-800 programmer panel.
- Click **AUDITION** to hold a 5-note Cmaj9 chord through MIDI IN across presets such as Preset A `#17 SOUNDTRACK`, `#26 POLY BRASS`, and `#1 KLAVER1`.
- Drag the **Roland Bender Paddle** left/right for pitch bend and upward for LFO vibrato modulation.
- Click **v2.1** to reboot CPU A while holding Tone 1 and view Akira Matsui's ` 2.1   DEC 04/84` power-on banner.
- Click **M-16C** to insert or eject the virtual 2 KB memory cartridge, and **PROT** to toggle hardware internal SRAM write protection.
- Play via DAW MIDI, QWERTY (`Z-M` = C3-B3, `Q-I` = C4-C5), or by clicking/dragging the 61-key keybed (vertical position controls velocity).

## Building from source

Requires CMake 3.22+ and a C11/C++17 compiler. Formats default to VST3 and Standalone, plus AU on macOS and LV2 on Linux. Note that `OPENJX8P_BUILD_PLUGIN` defaults to `OFF` in `CMakeLists.txt`, so enable it explicitly when building the plugin. JUCE 8.0.9 is fetched from GitHub unless `-DOPENJX8P_JUCE_DIR=/path/to/JUCE` is set.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DOPENJX8P_BUILD_PLUGIN=ON
cmake --build build --config Release
```

On Windows with LLVM `clang-cl`, `lld-link`, Ninja, and `xwin`:

```powershell
.\build.ps1
# Or tests only:
.\build.ps1 -TestsOnly
```

Outputs are written under `build/OpenJX8P_artefacts/Release/` (`VST3/OpenAM-JX8P.vst3`, `AU/OpenAM-JX8P.component` on macOS, `LV2/OpenAM-JX8P.lv2` on Linux, and `Standalone/OpenAM-JX8P`).

### Running tests and snapshot tool

```bash
./build/jx8p_tests /path/to/jx8p21a.rom /path/to/jx8-21b.rom
./build/OpenJX8PShot_artefacts/Release/OpenJX8PShot docs/screenshots/preview.png 2.0 0
```

## License

Licensed under the [Mozilla Public License 2.0 (MPL-2.0)](LICENSE). Roland, JX-8P, PG-800, and M-16C are trademarks of Roland Corporation and are used solely for factual reference.
