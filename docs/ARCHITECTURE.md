# OpenJX8P Hardware Architecture Reference

All addresses, port pins, lookup tables, and protocols below were verified directly against the **Roland JX-8P v2.1** firmware ROM pair (`jx8p21a.rom`, 16 KB + `jx8-21b.rom`, 8 KB) via disassembly and live dual-CPU execution.

## Dual-CPU Architecture

```
                         MIDI IN (31,250 bps)
                                  |
                                  v
  +---------------------------------------------------------------+
  |  CPU A: Hitachi HD6303R (4.0 MHz XTAL -> 1.0 MHz E-clock)     |
  |  ROM: jx8p21a.rom (16 KB @ $C000-$FFFF)                       |
  |  - $2000-$27FF: M-16C 2 KB External Cartridge RAM             |
  |  - $4000-$4007: 8x8 Front Panel Switch Matrix (active low)    |
  |  - $6000:       Front Panel LED Latch (active low)            |
  |  - $8000-$87FF: 2 KB Working / Keyscan Shared RAM ($8174+)    |
  |  - $A000-$A7FF: 2 KB Battery-Backed Patch SRAM                |
  |  - P1.0-P1.3:   NEC uPD7001 4-ch 8-bit Serial ADC             |
  |  - P1.4-P1.5:   NEC FIP16A5 16-char VFD Serial Interface      |
  |  - P1.7/P2.0-1: Roland PG-800 Bit-Banged Serial Programmer    |
  +-------------------------------+-------------------------------+
                                  |
                  CPU A SCI TXD -> CPU B UART RXD
                  (31,250 bps; 0xF4=Synth, 0xF5=MIDI Out)
                                  |
                                  v
  +---------------------------------------------------------------+
  |  CPU B: Intel 8031 (12.0 MHz XTAL -> 1.0 MHz machine cycles)  |
  |  ROM: jx8-21b.rom (8 KB @ $0000-$1FFF)                        |
  |  - P2=0x00:     uPD8155H 256-byte External RAM                |
  |  - P2=0x01:     uPD8155H Ports A/B/C & DCO2 Fine-Tune Timer   |
  |  - P2=0x02-05:  4x Intel 8253 PITs (12 DCO Counters @ 4 MHz)  |
  |  - P2=0x06:     12-bit DAC (Data=MSB[11:4], AddrLo=LSB[3:0])  |
  |  - P1 + P3.2:   5x CD4051 Analog S&H MUX (36 hold caps)       |
  |  - P3.3:        DCO Sawtooth Calibration Comparator           |
  |  - UART TXD:    MIDI OUT                                      |
  +-------------------------------+-------------------------------+
                                  |
                                  v
  +---------------------------------------------------------------+
  |  6-Voice Analog Board                                         |
  |  6x (2x DCO + Sync/XMOD + Mixer + IR3R05 VCF/VCA) + 4-step HPF|
  |  -> Roland MN3009/MN3101 Stereo BBD Chorus (Off / I / II)     |
  +---------------------------------------------------------------+
```

## CPU A (`HD6303R`) Hardware Map

### Memory Map
| Range | Hardware | Notes |
|---|---|---|
| `$0000–$001F` | On-chip I/O | Ports 1/2, Timer FRC/OCR (`$08–$0E`), SCI UART (`$10–$13`) |
| `$0080–$00FF` | On-chip RAM | 128 bytes zero-page variables |
| `$2000–$27FF` | M-16C Cartridge | 32 tones × 59 bytes starting at `$20A0`; `$2000–$207E == 0xFF` means no cartridge |
| `$4000–$4007` | Switch Matrix | 8 columns × 8 active-low bits (`$4000–$4003`: Tones 1–32; `$4004`: Key Assign & Banks; `$4005`: Aftertouch & Chain; `$4006`: Write/Load/Save/Tune/MIDI/Name/Edit; `$4007`: Bend Range, Porta, Bend Dir, Mod Push, Hold) |
| `$6000` | LED Latch | Active-low: bit 2 = Poly, bit 1 = Unison, bit 0 = Solo, bit 5 = AT Vibrato, bit 4 = AT Brilliance, bit 3 = AT Volume |
| `$8000–$87FF` | Working / Keyscan RAM | `$8000–$813F` velocity lookup tables; `$8174 + (midiNote - 33)` local key states (`0x80 | vel` / `0x00`); `$8700–$873A` live tone edit buffer |
| `$A000–$A7FF` | Battery SRAM | `$A04B` Master Tune (`0x2C` = A=440 Hz); `$A04C` Unison Detune; `$A04D–$A05C` MIDI settings; `$A060` 32 Internal tones × 59 bytes |
| `$C000–$FFFF` | Firmware ROM | `jx8p21a.rom` (16 KB); Factory Preset A @ `$F121`, Factory Preset B @ `$F881` |

### Serial Peripherals on Port 1 & Port 2
- **uPD7001 4-Channel ADC (`P1.0` DOUT/EOC, `P1.1` CLK, `P1.2` DIN, `P1.3` CS/START):**
  - Ch 0: Portamento Time | Ch 1: Parameter Edit Slider | Ch 2: Pitch Bender Magnitude | Ch 3: Aftertouch Pressure
- **NEC FIP16A5 VFD (`P1.4` CLK, `P1.5` DATA, paced every 5,000 E-cycles via Timer OCF):**
  - `0x80–0x8F`: Set cursor (`15` = col 0 leftmost .. `0` = col 15 rightmost)
  - `0x90–0x9F <end>`: Clear chars from `start` down to `end`
  - `0xB0–0xBF <attr>`: Blink attribute (`0x30` = blink; `0xBC 0x3B` blinks 2-digit patch number when edited)
  - `0xF2 / 0xF3`: Cursor blink ON / OFF; `0xF4 / 0xF5`: Cursor step Left / Right
  - `0xF6 <val> 0xF7`: Display 7-bit parameter as `00–99` via `(val * 100) >> 7`
- **Roland PG-800 Programmer (`P1.7` CLK, `P2.0` DATA, `P2.1` /REQ):**
  - `0x80..0xAF` + `0x00..0x7F`: Parameter ID (0..47) and 7-bit value; `0xE0`: Manual Mode; `0xE1`: Exit

## Inter-CPU Serial Protocol (31,250 bps)

CPU A streams two multiplexed channels to CPU B over SCI TXD -> 8031 RXD:
- `0xF4`: Switch CPU B to **Synth Control Mode**:
  - `$80–$BF` + `<val7>`: Update synth parameter `0..63` (mapped through ROM table `0x1803` & bitfield table `0x1846`)
  - `$C0–$C5` + `<note>` + `<vel>`: Voice `0..5` Note On (`note = midiNote - 12`)
  - `$D0–$D5`: Voice `0..5` Note Off
- `0xF5`: Switch CPU B to **MIDI OUT Forward Mode** (all following bytes buffered in 8155 XRAM `0x0080–0x00FF` and transmitted out CPU B TXD).

## CPU B (`Intel 8031`) Hardware Map

### P2-Paged External XDATA Bus
- **`P2 = 0x00`**: 256-byte uPD8155H RAM (voice state, 2× DAC interpolation history, MIDI TX FIFO)
- **`P2 = 0x01`**: uPD8155H I/O & Timer:
  - `0x0101` Port A: Hardware 3-stage binary octave dividers for DCO1 (`bits 3:0`) & DCO2 (`bits 7:4`): `0x0=16' (/8)`, `0x8=8' (/4)`, `0xC=4' (/2)`, `0xE=2' (/1)`
  - `0x0102` Port B: `bits 1:0` XMOD/Sync (`02=OFF, 03=SYNC1, 01=SYNC2, 00=XMOD`), `bits 5:4` HPF (`0–3`), `bits 7:6` Chorus (`40=OFF, 00=CHORUS I, 80=CHORUS II`)
  - `0x0103` Port C: DCO1 (`bits 2:0`) & DCO2 (`bits 5:3`) waveshaper select (`0=Noise, 6=Square, 5=Saw/Pulse`)
  - `0x0104–0x0105` Timer: DCO2 pulse swallow. IC32a drops 1 IC33 prescaler pulse per timer count, so the DCO2 clock is scaled by `1 - 1/div` (`102 = 0x66` gives -17 cents; the firmware sets the DCO2 divider sharp by the same amount)
- **`P2 = 0x02..0x05`**: 4× Intel 8253 PITs (Mode 3 square wave, 4.0 MHz master clock -> `1.0 MHz` at `8'`, `A4 = 440.14 Hz` at `M.TUNE = 440 Hz`)
  - `P2=2` ch 0..2: Voices 0–2 DCO1 | `P2=3` ch 0..2: Voices 3–5 DCO1
  - `P2=4` ch 0..2: Voices 0–2 DCO2 | `P2=5` ch 0..2: Voices 3–5 DCO2
- **`P2 = 0x06`**: 12-bit DAC (`dac12 = ((A << 8) | R0) >> 4`), sampled into 36 CD4051 S&H channels addressed by `P1` when `P3.2 = 1`:

| `P1` MUX Address | Analog Control Voltage |
|---|---|
| `0xC0 – 0xC5` | Voices 1–6 DCO1 Saw Charging Current (`0x800` = narrow Pulse; `<0x800` = freq-compensated Saw) |
| `0xC8 – 0xCD` | Voices 1–6 DCO2 Saw Charging Current |
| `0xD0 – 0xD5` | Voices 1–6 DCO2 Mix Level (2× interpolated, ENV/Dynamics modulated) |
| `0xD6` | Global DCO1 Mix Level |
| `0xD7` | Global IR3R05 VCF Resonance |
| `0xD8 – 0xDD` | Voices 1–6 IR3R05 VCF Cutoff (2× interpolated, ENV/LFO/Key/Aftertouch modulated) |
| `0xE0 – 0xE5` | Voices 1–6 IR3R05 VCA Envelope Level (2× interpolated) |
| `0xE6` | Global Master Volume × Aftertouch Volume |
| `0xE7` | Global Tone VCA Level (active-low / inverted via `CPL A`) |
