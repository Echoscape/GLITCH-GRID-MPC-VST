# Glitch Grid — ECHOSCAPE

![Glitch Grid](docs/screenshots/glitch-grid.png)

A step-sequenced multi-effect for the Akai MPC Live 3 and other MPC standalone units (MPC OS 3.10.1+), with
desktop ports: **Windows VST3 + CLAP** downloads, and VST3 / CLAP / VST2 builds from source for Linux. Fourteen
effect lanes run in series; paint blocks of steps on each lane's 32-step row and the effect fires for that block,
locked to the MPC transport. Modelled on the workflow of Sugar Bytes Effectrix 2. Original DSP and code; no Sugar
Bytes code or assets.

🎧 [Demo (MP3)](docs/glitch-grid-demo.mp3)

| Main | Lanes on/off |
|---|---|
| ![Main](docs/screenshots/pages/page-main.png) | ![Lanes](docs/screenshots/pages/page-lanes.png) |
| **Lane 1: Looper A** | **Lane 12: Delay** |
| ![Looper A](docs/screenshots/pages/page-lane01-looper-a.png) | ![Delay](docs/screenshots/pages/page-lane12-delay.png) |

## The lanes

| # | Lane | Engine | P1 / P2 / P3 / P4 (value text shows the meaning) |
|---|------|--------|---------------------------------------------------|
| 1 | Looper A | sync looper | Size, Swing, Trigger, Amp |
| 2 | Looper B | pitch looper | Size, Pattern, Trigger, Decay |
| 3 | Grain | granular freeze/stretch | Position, Grain size, Distance, Pitch |
| 4 | Ring | ring modulator | Freq, Depth, Spread, Tone |
| 5 | Vinyl | tape stop / scratch | Size, Slow down, Down slope, Up slope |
| 6 | Spectrum | resonant spectral bank | Detune, Frequency, Resonance, Bands |
| 7 | Tonalizer | tuned comb (scale modes) | Note L, Note R, Feedback, Hold |
| 8 | Crush | bit/rate crush + drive | Volume, Pan, Crush, Rate |
| 9 | Filter | LP/HP/BP/Comb | Cutoff, Cutoff R, Reso L, Reso R |
| 10 | Phaser | 4/6/8 stage | Phase, Feedback, Depth, Width |
| 11 | Modulation | flanger / chorus | Delay, Spread, Feedback, Filter |
| 12 | Delay | pattern delay (wet only, with tail) | Time, Pattern, Pitch, Decay |
| 13 | Reverb | hall (wet only, with tail) | Size, Time, Reflect, Input |
| 14 | Level | volume/pan gate | Volume, Pan, Crush, Rate |

**Per lane:** On, Mix, Mode, P1–P4, Chance (probability a block fires), Retrig (Block / every Step), and the step
source: **Grid** (stored pattern), **Euclid** (Hits / Block / Rotate, programmable from Q-Links) or **Hold**.

**Global:** Mix + Mix Mode (Linear, Equal, Dry+Wet, Wet Only), Pattern 1–12, Resolution (1/16, 1/32, 1/8, 1/16T),
Loop Len 1–32, Swing, Chaos (random lane flips), Grid Set, Clock (Host / Free), Gain, Master. An output limiter
keeps stacked lanes under 0 dBFS.

**Programs:** Grid Init, Shrine Stutter, Tape Ghost, Neon Rain, Hyperpop Grit, Slice Arcade, Dream Gate, Scratch
Tokyo, Euclid Machine. The current 12-pattern grid is saved with your project.

**Effectrix preset import (1.1.0):** drop your own Effectrix 2 presets into `Content/Effectrix Presets/`: the 2.x
`.sbe2` format and the older `.sbe`, plus `.scs` Crush presets. Category folders are scanned two levels deep, so you
can copy Effectrix 2's whole `Presets` folder (up to 540 presets). Imported: every block on all 14 lanes in all 12
patterns, the selected pattern with its loop start, loop length and step resolution (1/4 and 1/2 patterns are written
out at 1/8 with held steps), and the preset title. Not imported: knob values and per-block settings, lane reordering,
`.sbes` single-effect presets. The `.sbe2` reader (with its own small DEFLATE decoder) is in `src/effectrix_import.h`,
reverse-engineered from user-made test presets. No presets are included in this repository; see the README in that
folder.

**MPC Sample (Knob FX):** Mix / Pattern / Chaos; SHIFT: Swing / Loop Len / Gain.

## Skin

The 1.1.0 skin is white line art on black with a cyan/pink colour split, built around the ECHOSCAPE cube logo
(`art/logo_cube.jpg`). `art/make_skin2.py logo_cube.jpg out` draws the backgrounds, knob filmstrips and switches;
`art/preview2.py` renders the page previews.

20 pages on 4 function keys: MAIN + LANES on key 1; **GRID** on key 2; lanes 1–7 on key 3; lanes 8–14 on key 4
(sub-tabs).

**Step grid (1.2.0):** the GRID key holds an Effectrix-style block grid in four sub-tabs: lanes 1–7 and 8–14, each
as steps 1–16 and 17–32 (48 × 56 px cells, big enough to tap). Tap a step to switch it, tap a lane name to bypass the
lane; Pattern, Loop Len, Resolution and Swing sit under the grid on the Q-Links. The grid shows and edits the
selected pattern: change Pattern and it fills with that pattern. Each cell is a parameter of its own (448, appended
after the others, not automatable), which is how the MPC's touch screen can show and edit them;
`art/make_grid.py` draws the grid pictures and adds the pages to the generated skin.

| Grid: lanes 1–7, steps 1–16 | Grid: lanes 8–14, steps 17–32 |
|---|---|
| ![Grid 1](docs/screenshots/pages/page-grid-1.png) | ![Grid 4](docs/screenshots/pages/page-grid-4.png) |

**Browser tile:** the MPC shows Sounds-browser tiles for instruments only, so 1.2.0 no longer ships
`browser_images/`; the 270×110 tile stays in `art/tile.png` for catalogs. `Presets/0000-Default.xpl` (the plugin's default state)
ships in the plugin folder's `Presets/`.

## Build and install

Build with the [MPC Plugin SDK](https://github.com/inmusic-software/mpc-plugin-builder-sdk) 1.2: put this folder in the SDK's
`plugins/` as `plugins/Glitch Grid`, then

```
python tools/build.py "plugins/Glitch Grid"
```

1. Copy `plugins/Glitch Grid/build/ECHOSCAPE - VST - Glitch Grid/` into a `VST2 Plugins` folder on your MPC's drive.
2. Copy this repo's `Presets/` folder into that plugin folder (beside `Plugin Skins/`).
3. On the MPC, turn on Preferences → Enhancements (Beta) → Enable Enhancements, then External Plugin Support.

It also runs on the **MPC Sample** as Knob FX (firmware 1.4.0 or later: MIDI Config → Dev Enhancements (Beta) →
Custom Plug-In Support), installed through the microSD card in SD Card Access mode.

## Desktop: Windows and Linux (VST3 + CLAP)

Downloads are on the [Releases page](https://github.com/Echoscape/glitch-grid-mpc-vst/releases):

| File | For | Install |
|---|---|---|
| `Glitch Grid 1.2.0 - MPC Gen1 (32-bit).zip` | MPC X, Live, Live II, One, Key 61/37, Force | `ECHOSCAPE - VST - Glitch Grid` folder into `VST2 Plugins` on the MPC's drive |
| `Glitch Grid 1.2.0 - MPC Gen2 (64-bit).zip` | MPC Live III, XL, MPC Sample | as above (MPC Sample: microSD card, SD Card Access mode) |
| `Glitch Grid 1.2.0 - Windows VST3 (x64).zip` | Windows 10/11, 64-bit | `Glitch Grid.vst3` into `C:\Program Files\Common Files\VST3` |
| `Glitch Grid 1.2.0 - Windows CLAP (x64).zip` | Windows 10/11, 64-bit | `Glitch Grid.clap` into `C:\Program Files\Common Files\CLAP` |

The 1.0.0 Windows VST2 + CLAP and Linux CLAP zips stay in [`releases/`](releases) for older setups.

Same DSP as the MPC version. On desktop there is no neon skin: the DAW shows its generic parameter editor. The
factory programs (and any Effectrix presets in `Content/Effectrix Presets` beside the plugin file) are in the DAW's
preset list on VST2/VST3 and in the **Program** parameter on CLAP. Keep the `Content` folder next to the plugin file.

**How the port works:** `desktop/clap/mpc_clap.cpp` is a small, generic CLAP adapter for MPC Plugin SDK plugins. It
plays the host's part for the SDK's VST2-style plugin: audio, parameters (plain units, sample-accurate block
splitting), the CLAP transport as tempo/position/play state, state save/load and latency. The Windows VST2 build is
the MPC source compiled as a DLL. `desktop/third_party/mpc-sdk-framework` holds the SDK headers (MIT) so the desktop
build needs nothing else; CMake fetches the CLAP headers (MIT, free-audio/clap 1.2.11).

**Build from source (VST3 + CLAP, as released):** `desktop/clap-first/CMakeLists.txt` wraps the same adapter with
[clap-wrapper](https://github.com/free-audio/clap-wrapper) (MIT) against the VST3 SDK v3.8.0_build_66 (MIT); the
commands are at the top of that file, including cross-compiling for Windows with llvm-mingw.

**Build from source (VST2 + CLAP):**
```
cmake -S desktop -B build -DCMAKE_BUILD_TYPE=Release   # Windows (Visual Studio): add -A x64, build with --config Release
cmake --build build                                    # -> glitch-grid.dll / .so (VST2) and glitch-grid.clap
build/claphost build/glitch-grid.clap                  # Linux/macOS: CLAP self-test (31 checks)
```

## Status

- **MPC (1.1.0):** SDK `validate` 0 errors / 0 warnings; host simulator 20/20 with 98 programs loaded (62 Effectrix 2
  presets in category folders). The ARM binaries come from the SDK build.
- **Effectrix 2 import:** 62 of 62 `.sbe2` presets read (54 factory presets across six categories and 8 test
  presets), with the test presets checked against Effectrix 2 screenshots.
- **Linux:** VST3 passes Steinberg's validator (47/47); CLAP passes a load/render/state test; the VST2 + CLAP build's
  `desktop/test/claphost.cpp` passes.
- **Windows:** VST3 and CLAP cross-compiled with llvm-mingw, statically linked (needs only the Windows 10/11 C
  runtime), exports checked (`GetPluginFactory`; `clap_entry`). Not yet run on Windows.

## Artwork

`docs/screenshots/glitch-grid.png` (1280×628, Open MPC Plugin Manager catalog screenshot, also `art/catalog.png`)
and the 270×110 tile (`art/tile.png`, shipped as `skins/browser_images/soundsmode.png`) use the ECHOSCAPE cube logo.

## Support ECHOSCAPE

If you enjoy this, you can support ECHOSCAPE and find more music and plugins here:

- **Bandcamp:** [thumper1.bandcamp.com](https://thumper1.bandcamp.com/)
- **Ko-fi:** [ko-fi.com/jamiestarrmusic](https://ko-fi.com/jamiestarrmusic)

## License

MIT, © 2026 ECHOSCAPE. See [LICENSE](LICENSE).
