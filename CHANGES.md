# Changelog

## 2.0.1 — 2026-12-23

### Added & Fixed
- Added front-panel Analog Unison stage (`UNISON` on/off, mode button `CLASSIC` / `ANALOG 60` / `ANA FULL`, `VOICES`, `DETUNE`, `SPREAD`) and removed manufacturer brand names across UI, presets, and docs.
- Smoothed `IR3R05` VCA release toe and lowered standalone release floor to `-96.5 dB` for seamless fade-out to silence.

## 2.0.0 — 2026-12-16

### Visual Redesign & Hardware Authenticity
- Redesigned the front panel as a museum-grade 1985 **JX-8P** hardware panel: satin metallic warm taupe-bronze / gunmetal-pewter folded steel chassis (`#5A544F`-`#6E6862`), sloped vertical-seam side cheeks (eliminating hex-screw plates), top-left `OPENAM` + wide `JX-8P` + vermilion `POLYPHONIC SYNTHESIZER`, flush glossy smoked-black 16-character slanted 14-segment `NEC FIP16A5` emerald VFD (`  P17 SOUNDTRACK`), upper-right front-panel `UNISON` module, left-cheek `MEMORY CARTRIDGE (M-16C)` slot + `VOLUME`/`AFTER TOUCH`/`EDIT` sliders with right-of-center vermilion pips + vertical `BEND RANGE (7/4/3/2)` & `PORTAMENTO` + `ON/OFF`, single-band `#373A3F` membrane touch-pad panel with ONLY the 6 authentic hardware red slit LEDs, clickable 59-entry printed `EDIT MAP`, and 61-key velocity/aftertouch keybed over dark black dust felt.
- Added JX-8P-inspired lower-left ribbed **Pitch & Mod wheels** (vermilion spring-return `PITCH`, emerald latching continuous `CC 1` `MOD`) plus an Extended Settings toggle to switch to the classic circular sculpted pewter **`PITCH BENDER / LFO`** 2-axis lever.
- Implemented unified 11 o'clock studio shading (`LX = -0.354, LY = -0.612, LZ = 0.707`), physical-scale cached metallic pewter micro-grain, and **3-tier optical bloom FX** on the emerald VFD and 6 ruby-red slit LEDs.
- Built the collapsible authentic **May 1985 PG-800** Programmer Deck (`1440x1240` expanded) with all 46 exact controls across 9 white-bordered pewter modules (23 sliders, 18 detented click switches including 2-pos `VCA MODE` & 3-pos `CHORUS`/`LFO WAVE`, 3 fluted rotary knobs, `MANUAL`/`WRITE` pushbuttons) + moved Live Silicon Telemetry Bay.
- Collapsed the old triple chrome bar and forbidden `Lock Master` padlock into ONE sleek `34 px` studio top utility bar; embedded 6 SIL OFL static fonts via `Jx8pFontData`.

### Pre-Bundled Presets, Standalone Engine & Hardening
- Curated, SHA-256 verified, hygiene-filtered, and pre-bundled **632 open-web 1985 JX-8P SysEx presets** (`Factory Preset A`, `Factory Preset B`, `Factory Internal`, `Marc Schreier`, `RCL9 Vintage`) via `Jx8pPresetData` (strictly zero proprietary EPROM binaries).
- Added pure C++17 `JX8PSysex` multi-frame codec and `JX8PStandaloneEngine` driving real `JX8PAnalog` silicon on cold boot with zero ROMs, seamlessly upgrading to dual-CPU (`HD6303R` + `8031`) emulation whenever v2.1 EPROMs are loaded.
- Fixed all 19 verified codebase and silicon bugs: `importNvramBackup()` mutex deadlock, 60 Hz UI / 5 Hz timer mutex locks, `try_to_lock` MIDI echo leak, Debug `ExtendedSettingsDialog` child leak crash, 7 async `FileChooser` UAF lambdas, live-board mutation in `renderPreviewWav()`, RT `std::deque` allocations and per-sample `std::exp`, `kChorusBufSize` bump (`2048 -> 4096`) and `SYNC 2 = SYNC 1 + XMOD` + `MN3009`/`MN3101` Service Manual calibration, ROM-less Undo/Redo/A-B/state recall, lock-order APVTS updates, PG-800 duplicate flood and double master volume, MIDI Clock default OFF, Panic Basic Channel Note-Offs, scale-lock Note-Off tracking, Patch Browser Title-Case `stdCategory` and 59-byte content hashing, unified 3-item Right/Alt-click menu, 1:1 automation gesture pairing, and cross-platform GitHub Actions CI + macOS `.pkg` packaging.
