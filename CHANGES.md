# Changelog

## 2.1.3
- Fixed PG-800 `PEEK` mode so parameter values are only peeked on hover when `PEEK` is enabled (instead of always showing on hover with a `[PEEK]` prefix), and kept all sliders, switches, rotary knobs, and Tone Name cells interactive while `PEEK` is on.

## 2.1.2
- Added interactive MIDI Learn across all 63 parameters with top-level `MIDI Learn` and `MIDI Unlearn (CC N)` context-menu actions, a floating editor learn/learned banner with Esc/click cancellation, live PG-800 learn readout, DAW transport-stop CC 120-127 learn guarding, priority CC 0-119 routing (including CC 1, CC 7, and CC 64) with immediate DSP and UI sync, and live CC value reflection in the Analog Unison strip and control tooltips.

## 2.1.1
- Fixed the PG-800 `PEEK` red slit LED failing to repaint when toggled off by invalidating the full `PROGRAMMER` module bay (covering the console display, slit LED, and 3-tier red bloom) and syncing `peekBtn_` toggle state.
- Synced the `TelemetryPanel` `AUDITION CHORD` toggle button with processor state so `PANIC`, `Esc`, and Patch Browser auto-audition clear it back to OFF.
- Fixed the top-bar stereo output meter decay stall by tracking the last painted peak levels with a zero-crossing guard, and restored the active `MONITOR` button highlight color when reopening the editor expanded.

## 2.1.0
- Mounted the full-width May 1985 **PG-800** Hardware Synthesizer Programmer permanently in the main UI directly above the 61-key keybed (`1440 x 1158` default window), exposing all 44 Tone parameters across 11 white-bordered pewter modules (`DCO-1`, `DCO-2`, `DCO MOD`, `MIXER`, `VCF`, `VCA`, `CHORUS`, `LFO`, `ENVELOPE-1`, `ENVELOPE-2`, `ASSIGN / TUNE`) alongside all 6 Level-2 and System parameters (`74 BEND LFO DEPTH`, 6-mode `KEY ASSIGN`, 4-mode `AFTERTOUCH`, `UNISON DETUNE`, `MASTER A4 TUNE`, and `LOW-LATENCY SERIAL`), interactive 10-character `TONE NAME` cells, non-destructive `PEEK` inspection mode, and `MANUAL` / `WRITE` / `PEEK` / `INIT` / `RAND` tactile hardware pushbuttons.
- Added lock-free 10-character Tone Name editing (`setToneNameChar`) synced directly to both Standalone Silicon and stacked dual-CPU v2.1 hardware RAM and VFD.
- Separated the collapsible bottom **Live Silicon Telemetry & Analog Monitor** deck (`1440 x 1430` expanded via `MONITOR` in the top bar) with a dedicated stereo emerald phosphor oscilloscope, live `IR3R05` 4-pole VCF / `IC50` HPF and dual `ENV-1` / `ENV-2` ADSR contour plots, 24-voice VCF/VCA activity matrix, and `uPD8155H` silicon routing & hardware I/O controls.
- Expanded headless UI verification (`jx8p_ui_suite_checks`) to validate all 63/63 APVTS parameters end-to-end via above-keybed UI controls, `PEEK` non-mutation invariants, and 10-character Tone Name editing.

## 2.0.7
- Switched Windows builds to `ClangCL` (`/O2 /clang:-O3`), added direct ROM/RAM fast-memory pointers on both `HD6303R` and `8031` cores across stacked boards, and made `getCurrentProgram` and `getProgramName` lock-free.

## 2.0.6
- Added a 20 px bottom version footer bar (`v2.0.6`) across both collapsed and expanded PG-800 views, positioned cleanly clear of the keybed, PG-800 controls, and bottom-right resize grip.

## 2.0.5
- Raised polyphony to 24 voices in both Standalone Silicon mode (4x 6-voice `JX8PAnalog` banks feeding the shared HPF and `MN3009`/`MN3101` stereo BBD chorus) and Hardware ROM mode (4 synchronized 6-voice `JX8PBoard` instances with idle board sleep, exact Note On/Off ownership tracking, 12-note Unison pairs, and unchanged single-voice loudness).
- Updated the PG-800 Live Silicon Telemetry bay and tooltips to show all 24 IR3R05 voices.
- Fixed Windows CI packaging and `pluginval` to explicitly validate and zip `build\OpenJX8P_artefacts\Release\VST3\OpenAM-JX8P.vst3` (asserting a non-empty `x86_64-win` VST3 binary and checking `$LASTEXITCODE`).

## 2.0.4
- Connected the `Show Tooltips` setting dynamically to the editor tooltip window and improved `75%` zoom parameter-table legibility.
- Direct value entry pre-fills and parses formatted parameter text, popup menus anchor to their target controls, and resetting to default clears active MIDI CC overrides.
- Guarded buttons against right-click and Alt-click activation, blocked QWERTY capture during text entry and overlays, and released off-keybed drags cleanly.

## 2.0.3 - 2026-12-25

- HPF step 0 models the IC50/IC58 Y0 bass-boost shelf with post-HPF treble unity trim instead of a flat bypass.
- The VCF cutoff control law uses 320 DAC codes per octave anchored at FREQ 54 (DAC 2240 = 440 Hz) in both ROM mode and Standalone Silicon mode, and Standalone Silicon VCF key follow matches the v2.1 CPU B law anchored at C2.

## 2.0.2 - 2026-12-24

- In Standalone Silicon mode (no ROMs), the ENV-1 and ENV-2 times follow the v2.1 firmware, with a time constant from 10.6 ms at 0 to 23.2 s at 127. They ran 6 to 9 times fast: release 127 fell 20 dB in 6.4 s against 57 s on the firmware, and attack 96 reached 90% in 0.62 s against 4.64 s.
- In ROM mode, fast host automation keeps its last value. A burst of changes filled the PG-800 queue and the MIDI input and lost the final value: VCF Cutoff stayed at 36 with the parameter at 45, and Key Assign stayed at UNISON 1 with the parameter at POLY 1.
- A vertical drag on a held keybed key sends key pressure and ends it on release. It moved the AFTER TOUCH slider and left it there, so the effect stayed on after the key came up.
- The plugin reports a 140 s tail that covers the longest release, so offline bounces keep the whole tail. It reported 4 s.
- A note-off that the host sends in an empty (zero-sample) process call ends the note. The note kept sounding.
- Switch parameters restore as fully on or off after a session load, A/B, undo, redo, revert, paste or .jx8ppatch import. A host value such as 0.6 stayed in place.
- The SoftClip safety limiter passes audio below 0.70 x the ceiling unchanged. It changed a -6 dBFS sine by up to 0.04.
- A right-click on the ANALOG unison item offers Lock Param, CC Assignment and Value for Unison Model, Unison Body Anchor and Unison Vintage Drift. It opened only the quick menu.
- A right-click or Alt-click that moves slightly no longer fires a top-bar button or a PG-800 button such as MANUAL or WRITE.
- The top-bar buttons and the bank selector show their tooltips. No tooltip appeared.
- With the PG-800 open, hovering a left-cheek control (VOLUME, AFTER TOUCH, EDIT, BEND RANGE, PORTAMENTO or ON/OFF) shows its name and value in the PG-800 readout.
- EDIT MAP cell 21 reads 21 MODE, as on the printed map. It read 21 OMNI.
- Extended Settings no longer shows a Show Tooltips toggle that had no effect.
- Standalone crash recovery reads the settings file the app writes, so the autosave survives a crash.
- pluginval, auval and the VST3 test host no longer write the last-session file.
- Three bundled tones that carried a manufacturer name are renamed MINI BASS (two tones) and JX-8P FAT.
- The 2.0.1 changelog entry lists the Analog Unison controls that the panel shows. It listed a POLY control that does not exist.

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
