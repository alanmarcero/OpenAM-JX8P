# OpenAM-JX8P Pre-Bundled Open-Web Roland JX-8P Presets

This directory contains **632 strictly valid, deduplicated, MIDI-legal 1985 Roland JX-8P SysEx (`.syx`) tone presets** compiled from verified open-web archives for out-of-the-box standalone playback without requiring proprietary Roland firmware EPROMs.

> **License Notice:** Source code in this repository is licensed under the Mozilla Public License 2.0 (`LICENSE`). Third-party historical factory and community `.syx` patch data files in this `presets/` directory are **excluded from the MPL-2.0 source-code grant** and remain the property of their respective original authors and copyright holders. No Roland firmware EPROM binaries (`jx8p21a.rom`, `jx8-21b.rom`, or cartridge `.rom`/`.ram` images) are included or distributed here.

## Bundled SysEx Banks

| File | Bank | Tones | Size | SHA-256 | Upstream Attribution |
|---|---|---:|---:|---|---|
| `jx8p_factory_preset_a.syx` | Factory Preset Bank A (`P 1–32`) | 32 | 2,496 B | `0c042352b2c5891d313436cc4cd356ed014d77163eac99eb72c4eb32d6873a6b` | Roland Corporation 1985 Factory Preset A dump via LlamaMusic / `ericdahl-dev/fm1-8p` raw `.syx` (`afdea5a1...`) |
| `jx8p_factory_preset_b.syx` | Factory Preset Bank B (`..P 1–32`) | 32 | 2,496 B | `fd6ecb1982410ba5e6ed6210a8aec326040cbcf51cd671fbba0747b0d6423d95` | Roland Corporation 1985 Factory Preset B dump via LlamaMusic `JX10_MKS70_Collection-F.zip` (`540f43c0...`, re-framed `0x24` -> `0x21` in verified 1–32 order) |
| `jx8p_factory_internal.syx` | Factory Internal SRAM (`I 1–32`) | 32 | 2,496 B | `cd1ce9b557e11abcc9d67e21a7df45117cfabb293ab7e4faf6c9694ea0a7e912` | Roland Corporation 1985 Factory Internal RAM dump via Marc Schreier SynthZone `syx.zip` (`jx8pfac/`, `b5a7b264...`, slot order verified 32/32 against RCL9 `jx8p-7r.ram.syx`) |
| `jx8p_mschreier_collection.syx` | Marc Schreier SynthZone Collection | 195 | 13,065 B | `2b32c99473647a7d2b96b448c7620fd35d7a83c908700e5698d9c8a8dcf7c481` | Marc Schreier SynthZone JX-8P Resource Centre contributors (`syx.zip` via Internet Archive, `b5a7b264...`), deduplicated across all 44 active synthesis bytes |
| `jx8p_rcl9_vintage_collection.syx` | RCL9 Vintage 1985–1989 Collection | 341 | 22,847 B | `1672757754770e2756b30f1dfa4109f15801ed476e15490515ecc335c65a2a14` | `rcl9/Roland-JX8P-Synthesizer-Patch-Collection` (`SysEx Format/` `.syx` banks only; zero binary ROM images), hygiene-filtered & deduplicated |

## Hygiene & Sanitization Rules Applied

Every bundled tone conforms strictly to the 67-byte Roland JX-8P Level 1 All Parameters (`APR`) wire format (`F0 41 35 00 21 20 01 <59 B> F7`, zero checksum):
- All 44 active synthesis bytes and 10 ASCII tone-name bytes strictly verified `< 0x80` (MIDI data-byte legal).
- Unused padding bytes (`10, 23, 24, 25, 57`) normalized to `0x00` (sanitizing 25 RCL9 tones that carried stray `0x80` bits solely in unused bytes `23`/`25`).
- Corrupted upstream files strictly rejected: `UNKNOWN/MELLOWBR.SYX` (truncated 66 B), plus 5 active-byte `0x80` RCL9 tones (`BACKWARD`, `DOWN/UP`, `WEIRD`, `MIXED TONE`, `U/STORM`).
- Blank/empty slots excluded (`fracman/EMPTY.SYX`, `pdienst/AMBHOUSE.SYX`, and 71 empty RCL9 RAM slots).
- Multi-frame files containing Level 2 IPR ahead of Level 1 APR (such as `UNKNOWN/TOUCHSNC.SYX` and `Rane/rane.txt`) parsed across all `F0..F7` frames.
- Deduplicated across all 44 active synthesis parameters so every bundled preset is distinct.

See [docs/SYSEX.md](../docs/SYSEX.md) for the complete wire-format specification, upstream SHA-256 inventory, and Manual p. 30 errata.
