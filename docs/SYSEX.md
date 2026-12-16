# Roland JX-8P SysEx Wire Specification & Preset Verification Inventory

Verified directly against the 1985 *Roland JX-8P Owner's Manual* (pp. 28–31), the May 1985 *JX-8P/PG-800 Service Notes* (pp. 35–36), and live `jx8p21a.rom` v2.1 firmware behavior.

## 1. Wire Frame Formats (Zero Checksum)

All Roland JX-8P SysEx messages use Manufacturer ID `0x41` (Roland), Format Type `0x21` (JX-8P; `0x24` Super JX-10/MKS-70 Tone APR carries an identical 59-byte tone body and is accepted on import), Group `0x01`, and **no checksum byte**:

| Message | Length | Hex Layout | Notes |
|---|---:|---|---|
| Level 1 `APR` (All Tone Params) | 67 B | `F0 41 35 <ch> 21 20 01 <59 B tone> F7` | Full 59-byte tone dump (`0..9` ASCII name, `11..58` params) |
| Level 1 `IPR` (Individual Tone Param) | `9 + 2k` B | `F0 41 35/36 <ch> 21 20 01 (<idx> <val>)... F7` | Op code `0x36`; one or more `(paramIdx 0..58, val 0..127)` pairs |
| Level 2 `APR` (All Patch Params) | 17 B | `F0 41 35 <ch> 21 30 01 <9 B patch> F7` | Bend Range, Porta Time/SW, Key Assign, Aftertouch, Bend LFO, Unison Detune, Tone #, Bank # |
| Level 2 `IPR` (Individual Patch Param) | `9 + 2k` B | `F0 41 36 <ch> 21 30 01 (<idx 0..8> <val>)... F7` | Appears before Level 1 APR in files such as `UNKNOWN/TOUCHSNC.SYX` |
| Level 1 `PGR` (Program Number / Write) | 11 B | `F0 41 34 <ch> 21 20 01 <ext> <prog 0..31> <fn> F7` | `ext=0, fn=2`: write to slot `0..31`; `ext=127, fn=0`: manual mode |
| 32-Patch Bank File | 2,496 B | `32 × (67 B APR + 11 B PGR)` (`32 × 78 B`) | Standard 32-tone Roland JX-8P bank archive |

## 2. Verified 59-Byte Tone Payload Map & Owner's Manual p. 30 Errata

Unused padding bytes (`10, 23, 24, 25, 57`) are always zeroed to `0x00` on decode/encode.

Two verified errata exist in the printed 1985 *Owner's Manual* p. 30 MIDI Implementation table (confirmed against `jx8p21a.rom`, PG-800 `VR2/VR4`, and Manual p. 14):
1. **Bytes `12` (`DCO-1 WAVEFORM`) and `17` (`DCO-2 WAVEFORM`):** Real hardware mapping is `0–31 = Noise`, `32–63 = Square`, `64–95 = Pulse`, `96–127 = Saw` (Manual p. 30 swapped Saw and Square).
2. **Byte `22`:** Real hardware parameter is **`27 DCO-2 ENV MOD DEPTH`** (Manual p. 30 misprinted it as `DCO-1 ENV MOD DEPTH`).

## 3. Upstream Open-Web Source Archives & SHA-256 Hashes

| Source Archive | Direct URL | Upstream SHA-256 | Parsed / Kept | Hygiene Notes |
|---|---|---|---|---|
| Roland 1985 Factory Bank A | `https://raw.githubusercontent.com/ericdahl-dev/fm1-8p/main/data/jx8p-factory-1-32.syx` (mirror of LlamaMusic `JX-8P_Factory_Patches_1_through_32.zip`) | `afdea5a1ada435dc2e705fe56eb9b2c110772889dc018bd1628d3e70bc37722b` | 32 / 32 | Data only; zero third-party source code copied |
| LlamaMusic `JX10_MKS70_Collection-F.zip` | `https://web.archive.org/web/20160824205836id_/http://llamamusic.com/super-jx/JX10_MKS70_Collection-F.zip` | `540f43c01c9d763731bdd085d105a6826921e492c3518836846ca1f52335b3c0` | 64 total (32 match Factory A bit-for-bit; 32 Factory Preset Bank B kept) | Ordered 1–32 via SynthMania + archive dump sequence (`Piano 4`..`JX-Jet`) |
| Marc Schreier SynthZone `syx.zip` | `https://web.archive.org/web/20251007112407id_/http://www.synthzone.com/mschreier/html/files/syx.zip` | `b5a7b2640b96f5c0027de230400fd6afe099d59e360ffa62c1123073e192bf58` | 32 Factory Internal (`jx8pfac/`) + 195 unique community tones | Rejected `UNKNOWN/MELLOWBR.SYX` (66 B); excluded blank `EMPTY.SYX` & `AMBHOUSE.SYX`; multi-frame scanned `TOUCHSNC.SYX` & `Rane/rane.txt` |
| RCL9 Vintage 1985–1989 Collection (`15 × .syx` only) | `https://github.com/rcl9/Roland-JX8P-Synthesizer-Patch-Collection` (`SysEx Format/` ONLY) | Per-bank `.syx` verified; bundled SHA-256 `1672757754770e2756b30f1dfa4109f15801ed476e15490515ecc335c65a2a14` | 404 non-empty -> 341 unique beyond Factory + Schreier | Rejected 5 active-byte `0x80` tones (`BACKWARD`, `DOWN/UP`, `WEIRD`, `MIXED TONE`, `U/STORM`); sanitized 25 unused-byte `0x80` padding bytes; excluded 71 empty RAM slots; `Binary images/` never touched |
