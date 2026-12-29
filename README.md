# OpenAM-JX8P

Cross-platform JUCE 8 emulator of the **1985 JX-8P** dual-CPU programmable analog polyphonic synthesizer (expanded to **24-voice polyphony** in both Standalone Silicon and Hardware ROM modes) and **May 1985 PG-800** hardware programmer with an integrated multi-voice **Analog Unison** stage, packaged as **VST3**, **AU** (macOS Universal), **LV2** (Linux), **CLAP**, and **Standalone**.

- **Ready to play on cold boot (Zero ROMs required):** Ships with **664 verified JX-8P SysEx presets** (**`Alan M Bank A`** — 32 curated JP-08 patches by Alan Marcero — plus 632 open-web 1985 presets) driven directly through 4x 6-voice (**24-voice**) `JX8PAnalog` silicon banks (`8253` DCOs, `IR3R05` 4-pole OTA VCF/VCA, shared 4-step RC HPF, and `MN3009` + `MN3101` stereo BBD chorus) via the pure C++17 `JX8PStandaloneEngine`.
- **Optional BYOR Dual-CPU Hardware Emulation (24 Voices):** Load your own legally dumped JX-8P v2.1 EPROMs (`jx8p21a.rom` + `jx8-21b.rom`) to run up to 4 synchronized 6-voice dual-CPU boards (`Hitachi HD6303R` CPU A + `Intel 8031` CPU B at 1.0 MHz, sleeping expansion boards when idle for minimal CPU overhead).
- **Analog Unison Ensemble:** Zero-allocation 2–12 voice stereo Analog Unison module on the upper pewter deck (`Classic`, `Analog 60%`, and `Analog Full` modes, `0–50 ct` detune, `0–100%` concave equal-power stereo spread, ZDF fundamental low-end Body anchor, and per-card Vintage drift via right-click on the mode switch).

*Unofficial preservation project: unaffiliated with, endorsed by, or supported by any hardware manufacturer.*

![OpenAM-JX8P 1985 JX-8P front panel and integrated PG-800 hardware programmer](docs/screenshots/preview.png)

[Install plugins with OpenVST Manager](https://github.com/alanmarcero/alan-m-OpenVSTManager/releases/latest) | [All plugins at alanmarcero.com/plugins](https://alanmarcero.com/plugins)

## Integrated May 1985 PG-800 Hardware Programmer & Collapsible Silicon Monitor

The full-width **May 1985 PG-800** hardware synthesizer programmer is mounted permanently in the main UI directly above the 61-key keybed (`1440 x 1158` default window), exposing all **44 Tone parameters** (23 long-throw sliders, 18 detented 2/3/4-position click switches, and 3 fluted rotary tune knobs across white-bordered pewter modules) alongside all **6 Level-2 and System parameters** (`74 BEND LFO DEPTH`, 6-mode `KEY ASSIGN`, 4-mode `AFTERTOUCH`, `UNISON DETUNE`, `MASTER A4 TUNE`, and `LOW-LATENCY SERIAL`), interactive 10-character `TONE NAME` cells, non-destructive `PEEK` value inspection, and `MANUAL` / `WRITE` / `PEEK` / `INIT` / `RAND` pushbuttons. Click **MONITOR** in the top studio bar (`1440 x 1430` expanded) to open the **Live Silicon Telemetry & Analog Monitor** deck beneath the keybed (stereo emerald oscilloscope, live `IR3R05` 4-pole VCF / `IC50` HPF and `ENV-1` / `ENV-2` ADSR contour plots, 24-voice VCF/VCA activity matrix, and `uPD8155H` silicon routing & hardware I/O controls).

![OpenAM-JX8P with expanded Live Silicon Telemetry & Analog Monitor deck](docs/screenshots/pg800-programmer.png)

## Pre-Bundled JX-8P Presets (664 Tones, Zero EPROMs)

All bundled `.syx` banks live under [`presets/`](presets/) with SHA-256 verification, strict `< 0x80` MIDI legality checks, unused padding byte sanitization, and deduplication documented in [`docs/SYSEX.md`](docs/SYSEX.md) and [`presets/README.md`](presets/README.md).

| Bank | Tones | Highlights |
|---|---|---|
| **Alan M Bank A** | 32 | Featured bank authored by Alan Marcero — 32 curated JP-08 patches (`BA`, `PL`, `LD`, `SY`, `PD`, `FX`) |
| **Factory Preset A** (`P 1-32`) | 32 | Authentic 1985 ROM Bank A (`P01 Piano 1`, `P17 Soundtrack`, `P26 Poly Brass`...) |
| **Factory Preset B** (`..P 1-32`) | 32 | Authentic 1985 ROM Bank B (`Piano 4`, `Strings 1`, `Choir`, `Vibes`, `JX-Jet`...) |
| **Factory Internal** (`I 1-32`) | 32 | Authentic 1985 Factory Internal RAM (`POLYBRASS2`..`OPEN WIDE`) |
| **Marc Schreier Collection** | 195 | Classic SynthZone JX-8P community tones (hygiene-filtered, multi-frame verified) |
| **RCL9 Vintage Collection** | 341 | 1985-1989 vintage JX-8P ROM/RAM SysEx archives (empty & corrupted frames stripped) |
| **Virtual M-16C Cartridge** (`C 1-32`) | 32 | Writable 32-slot virtual cartridge seeded from Alan M Bank A |

## Optional Bring Your Own ROM (Dual-CPU v2.1 Mode)

No proprietary firmware ROM binaries are included in this repository. To switch from Standalone Silicon mode into full dual-CPU hardware emulation, drop your own legally dumped JX-8P v2.1 EPROM pair (or `.zip` containing both) onto the window, click **LOAD ROM**, or place them in one of the auto-discovered folders:

| File | Description | Size |
|---|---|---|
| `jx8p21a.rom` | CPU A (`HD6303R`) system/panel firmware EPROM (`$C000-$FFFF`) | 16,384 bytes |
| `jx8-21b.rom` | CPU B (`Intel 8031`) voice/envelope/DAC firmware EPROM (`$0000-$1FFF`) | 8,192 bytes |

Auto-discovered search paths:
1. `<Documents>/Alan Marcero/OpenAM-JX8P/ROMs/`
2. `<Documents>/OpenAM-JX8P/ROMs/` and `<Documents>/OpenAM-JX8P/`
3. Legacy `<Documents>/OpenJX8P/ROMs/` and `<Documents>/OpenJX8P/`
4. `<Downloads>/`, plugin/executable folder, `<cwd>/`, and `<cwd>/roms/`

## Performance & Controls

- **Dual Pitch & Mod Wheels (Default) + Classic Bender Toggle:** Twin vertical ribbed wheels beside `C2` (`PITCH` spring-return vermilion bar, `MOD` latching continuous `CC 1` emerald bar) — switchable in **SETTINGS -> Interface & ROM** to the classic circular sculpted pewter **`PITCH BENDER / LFO`** 2-axis torus lever.
- **Interactive 59-Entry `EDIT MAP`:** Click any parameter code (`11`..`95`) on the right side of the membrane panel to jump directly to that parameter in `PARAMETER` edit mode and sweep it with the left-cheek `EDIT` slider.
- **Unified Right-Click / Alt-Click Menu:** Every parametric control opens the clean 3-item menu (`Lock Param`, `CC Assignment`, `Value`).
- **61-Key Velocity & Aftertouch Keybed (`C2-C7`):** Click height sets velocity (`44..127`); vertical drag modulates aftertouch; horizontal drag glides across keys with clean off-keybed release. Optional QWERTY capture (`Z-M`, `Q-I`) defaults OFF in DAW plugins so host shortcuts are never stolen.

## Hardware & Silicon Architecture

| Subsystem | Implementation |
|---|---|
| Dual-CPU Core (`BYOR`) | 4x synchronized 6-voice boards (24 voices total; expansion boards sleep when idle): `HD6303R` @ 1.0 MHz (`src/hw/HD6303R.{h,cpp}`) + `Intel 8031` @ 12.0 MHz (`src/hw/Intel8031.{h,cpp}`), lock-free fixed ring buffers, `uPD7001` ADC, `FIP16A5` VFD, bit-banged PG-800 serial |
| Standalone Voice Engine | `JX8PStandaloneEngine` (`src/hw/JX8PStandaloneEngine.{h,cpp}`): 24-voice polyphony (12-note Unison pairs), all 6 Key Assign modes, dual ADSR with Manual p. 14 Key Follow (`1/2/3`), Velocity Dynamics (`OFF/1/2/3`), mutually-exclusive Aftertouch, driving 4x 6-voice `JX8PAnalog` banks |
| Analog Silicon Banks | `JX8PAnalog` (`src/hw/JX8PAnalog.{h,cpp}`): 6 voices per bank (4 banks = 24 voices / 48 PolyBLEP DCOs + LFSR noise), `SYNC 1`, `SYNC 2` (`SYNC 1 + XMOD`), `XMOD`, shared 4-step IC50/IC58 HPF (`Y0` bass-boost shelf + `72.1 / 225.8 / 720.5 Hz`), 4-pole ZDF `IR3R05` OTA VCF/VCA, shared stereo `MN3009` + `MN3101` BBD Chorus (`OFF / I / II`) |
| SysEx Codec | `JX8PSysex` (`src/hw/JX8PSysex.{h,cpp}`): multi-frame Level 1 APR (`67 B`), PGR (`11 B`), 32-patch Bank (`2,496 B`), Level 2 APR/IPR, and `.mid` SMF extraction |

See [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) and [`docs/SYSEX.md`](docs/SYSEX.md) for hardware maps and SysEx details.

## Building from Source

Requires CMake 3.22+ and a C11/C++17 compiler. `OPENJX8P_BUILD_PLUGIN` defaults to **`ON`** in `CMakeLists.txt` (formats: `VST3`, `CLAP`, `Standalone`, plus `AU` on macOS Universal `arm64;x86_64` and `LV2` on Linux). Pass `-DOPENJX8P_JUCE_DIR=/path/to/JUCE` to use a local JUCE 8 checkout.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j 4
ctest --test-dir build --output-on-failure
```

On Windows:

```powershell
.\build.ps1
# Or pure C++17 core tests only:
.\build.ps1 -TestsOnly
```

### Running Pure C++17 & Headless UI Verification

```bash
./build/test_jx8p_sysex
./build/test_jx8p_params
./build/test_jx8p_standalone
./build/OpenJX8PShot_artefacts/Release/OpenJX8PShot --demo --norom --test-ui
./build/OpenJX8PShot_artefacts/Release/OpenJX8PShot --demo --norom --out docs/screenshots/preview.png
./build/OpenJX8PShot_artefacts/Release/OpenJX8PShot --demo --norom --expanded --out docs/screenshots/pg800-programmer.png
```

## License

Distributed under the **GNU Affero General Public License v3.0 (AGPL-3.0)** — see [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md). Bundled UI fonts under `fonts/` are licensed under the SIL Open Font License 1.1 (`fonts/OFL-*.txt`).

- Historical/community third-party `.syx` banks under `presets/` are excluded from the AGPL-3.0 source grant; see [`presets/README.md`](presets/README.md).
