# Glitch Grid — ECHOSCAPE

![Glitch Grid](docs/screenshots/glitch-grid.png)

A step-sequenced multi-effect for the Akai MPC Live 3 and other MPC standalone units (MPC OS 3.10.1+), with
desktop ports for **Windows (VST2 + CLAP)** and **Linux (CLAP)**. Fourteen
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

**Effectrix preset import:** drop your own `.sbe` / `.scs` files into `Content/Effectrix Presets/` (see the README
there). None are included in this repository.

**MPC Sample (Knob FX):** Mix / Pattern / Chaos; SHIFT: Swing / Loop Len / Gain.

## Skin

16 pages on 3 function keys: MAIN + LANES on key 1; lanes 1–7 on key 2; lanes 8–14 on key 3 (sub-tabs).

**Browser tile:** `skins/browser_images/soundsmode.png` (270×110) becomes `Plugin Skins/browser_images/soundsmode.png`,
the artwork MPC shows in its Sounds browser. Tapping the tile lists the presets in the plugin folder's `Presets/`, so
`Presets/0000-Default.xpl` (the plugin's default state) ships with it.

## Build and install

Build with the [MPC Plugin SDK](https://github.com/Echoscape/mpc-plugin-builder-sdk): put this folder in the SDK's
`plugins/` as `plugins/Glitch Grid`, then

```
python tools/build.py "plugins/Glitch Grid"
```

1. Copy `plugins/Glitch Grid/build/ECHOSCAPE - VST - Glitch Grid/` into a `VST2 Plugins` folder on your MPC's drive.
2. Copy this repo's `Presets/` folder into that plugin folder (beside `Plugin Skins/`).
3. On the MPC, turn on Preferences → Enhancements (Beta) → Enable Enhancements, then External Plugin Support.

It also runs on the **MPC Sample** as Knob FX (firmware 1.4.0 or later: MIDI Config → Dev Enhancements (Beta) →
Custom Plug-In Support), installed through the microSD card in SD Card Access mode.

## Desktop: Windows VST2 / CLAP and Linux CLAP

Ready-made downloads are in [`releases/`](releases):

| File | For | Install |
|---|---|---|
| `Glitch Grid 1.0.0 - Windows VST2 + CLAP (x64).zip` | Windows 10/11, 64-bit | `Glitch Grid` folder into your VST2 folder (e.g. `C:\Program Files\VSTPlugins`) and/or `C:\Program Files\Common Files\CLAP` |
| `Glitch Grid 1.0.0 - Linux CLAP (x86_64).zip` | Linux x86_64, glibc 2.38+ | `Glitch Grid` folder into `~/.clap` |

Same DSP as the MPC version. On desktop there is no neon skin: the DAW shows its generic parameter editor. The
factory programs (and any Effectrix presets in `Content/Effectrix Presets` beside the plugin file) are in the DAW's
preset list on VST2 and in the **Program** parameter on CLAP. Keep the `Content` folder next to the plugin file.

**How the port works:** `desktop/clap/mpc_clap.cpp` is a small, generic CLAP adapter for MPC Plugin SDK plugins. It
plays the host's part for the SDK's VST2-style plugin: audio, parameters (plain units, sample-accurate block
splitting), the CLAP transport as tempo/position/play state, state save/load and latency. The Windows VST2 build is
the MPC source compiled as a DLL. `desktop/third_party/mpc-sdk-framework` holds the SDK headers (MIT) so the desktop
build needs nothing else; CMake fetches the CLAP headers (MIT, free-audio/clap 1.2.11).

**Build from source:**
```
cmake -S desktop -B build -DCMAKE_BUILD_TYPE=Release   # Windows (Visual Studio): add -A x64, build with --config Release
cmake --build build                                    # -> glitch-grid.dll / .so (VST2) and glitch-grid.clap
build/claphost build/glitch-grid.clap                  # Linux/macOS: CLAP self-test (31 checks)
```

## Status

- **MPC:** SDK host simulator 20/20, AddressSanitizer/UBSan render of every lane and program, `validate.py`. The ARM
  binaries come from your build; not yet heard on hardware.
- **Linux CLAP:** `desktop/test/claphost.cpp` 31/31 (descriptor, 194 parameters, program switch, transport-locked
  render with block sizes 37 to 1024, parameter events and flush, state round trip into a second instance), clean
  under AddressSanitizer/UBSan, Effectrix import from `Content/` beside the `.clap` (36 programs).
- **Windows:** VST2 DLL and CLAP cross-compiled with llvm-mingw (clang 19), zero warnings, exports checked
  (`VSTPluginMain`; `clap_entry`), statically linked (needs only the Windows 10/11 C runtime). Not yet run on Windows.

## Artwork

`docs/screenshots/glitch-grid.png` (1280×628, Open MPC Plugin Manager catalog screenshot) and the 270×110 tile are
drawn by `art/art.py` from the skin's own backgrounds (`rsvg-convert` renders the SVGs). `art/pages.py` renders the
page previews.

## Support ECHOSCAPE

If you enjoy this, you can support ECHOSCAPE and find more music and plugins here:

- **Bandcamp:** [thumper1.bandcamp.com](https://thumper1.bandcamp.com/)
- **Ko-fi:** [ko-fi.com/jamiestarrmusic](https://ko-fi.com/jamiestarrmusic)

## License

MIT, © 2026 ECHOSCAPE. See [LICENSE](LICENSE).
