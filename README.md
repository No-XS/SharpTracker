# SharpTracker 64

A Commodore 64 SID music tracker with a **1:1 GoatTracker 2 layout and keymap**, powered by a **custom high-speed player engine**, **always-on genuine `reSID` (MOS 6581 / 8580)** emulation, and **Serum-2 style virtual SID filter curve editing**.

## Highlights

- **Always-on `reSID`** cycle-accurate MOS 6581 & MOS 8580 emulation (`Alt+S` to toggle live).
- **1:1 GoatTracker 2 layout & shortcuts** (100×37 bitmap console using `chargen.bin` & `palette.bin`).
- **True Multispeed (`1x / 2x / 4x / 8x`)** with `F11` (PAL 50Hz / NTSC 60Hz, live `RL/312` rasterline estimator).
- **Per-Instrument Hard-Restart Modes** (`Shift+F10`):
  - `OFF` — legato / no reset
  - `TEST` — `$08` test-bit zero-phase reset
  - `41HR` — classic `$40/$41` pulse hard restart (guaranteed `0 → 1` gate edge)
  - `TAKI` — Natural Beat / Taki double-snap HR
- **Gate-Off Control**:
  - `HR/Gate Timer` (GT2-style pre-gate-off before the next note)
  - `Gate Off Length (00..0F)` right inside the Instrument Editor (TDT-style exact tick length)
- **Smart Modulators** (`Shift+F10`):
  - Smart Filter (key-tracking, `LIN`/`EXP`/`SNAP` envelope, per-voice routing)
  - Smart Arp (chord presets, scale-lock, swing, step-HR)
  - Smart Pulse (PWM LFO: `TRI`/`SINE`/`SAW`/`SQR`/`S&H`, key-tracking, phase reset)
- **Virtual SID Filter Visualizer Window** (click `FILT.TBL`, press `Enter` on `FILT.TBL`, or `Ctrl+F`):
  - Live frequency response graph with **`LOG X`** / **`LOG Y`** toggles
  - Tall **Serum-2 style breakpoint curve editor** (left-click add/drag, right-click node to delete)
  - **Per-segment filter mode switching** (right-click between two nodes: `OFF`, `LP`, `BP`, `LP+BP`, `HP`, `NOTCH`, `BP+HP`, `ALL`)
  - Stable, editor-owned `CH1`/`CH2`/`CH3` routing buttons and `RES` slider
- **Native Windows Explorer File Dialogs** (`F10` Disk Menu, `Ctrl+S`, `Ctrl+O`) for `.sht` songs and `.asm` / `.sid` / `.prg` export.
- **Included Songs**:
  - `songs/draxish_anthem.sht` — 6-section demo song (Intro / Verse / Refrein / Bridge / Refrein / Outro)
  - `songs/draxish_real.sht` — `0x30`-aligned `Draxish (Taki 1:1)` import

## Key Shortcuts

| Key | Action |
|---|---|
| `F1` / `F2` / `F3` | Play from start / marked green order pos / loop current pattern |
| `F4` / `Shift+F4` | Stop / Mute current channel |
| `F5`..`F9` | Pattern / Orderlist / Instrument / Tables / Song Info |
| `F10` | Disk & Export Menu (Windows Explorer dialogs) |
| `Shift+F10` | Smart Mods panel (`OFF`/`TEST`/`41HR`/`TAKI`, Filter, Arp, Pulse) |
| `F11` | Cycle Multispeed (`1x` / `2x` / `4x` / `8x`) |
| `F12` | Help / Key Reference |
| `Ctrl+F` | Open/Close Virtual SID Filter Visualizer |
| `Space` | Edit/Jam mode (Pattern) or mark green `F2` start block (Orderlist) |
| `Enter` | Release `---` (note col), open Smart Mods (Instr), jump to table / Filter window |
| `Backspace` / `Shift+Backspace` | Clear cell / Delete row and shift up |
| `Numpad -` / `Numpad +` | Previous / Next instrument |
| `Alt+S` / `Alt+P` | Toggle 6581/8580 / Toggle PAL/NTSC |

## Building on Windows (MSYS2 / MinGW-w64)

```bat
build.bat
```

Requires MSYS2 packages: `mingw-w64-x86_64-gcc`, `mingw-w64-x86_64-make`, `mingw-w64-x86_64-SDL2`.
