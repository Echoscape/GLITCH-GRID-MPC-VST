Glitch Grid - Effectrix preset import
=====================================
Drop Sugar Bytes Effectrix 2 presets here (sub-folders up to two levels deep are scanned, so you can copy
Effectrix 2's whole "Presets" folder with its category folders):
  *.sbe2 full presets (Effectrix 2.x) -> programs named "E: <title>"
  *.sbe  full presets (older format)  -> programs named "E: <title>"
  *.scs  Crush presets  -> programs named "C: <name>", and used by any .sbe preset whose Crush slot has the same name

Read when the plugin loads (restart the plugin after adding files; up to 540 presets).
Imported exactly: the step grid (blocks per effect lane, all 12 patterns) and the loop length.
.sbe2 presets also bring the selected pattern, its loop start (the grid is shifted so the loop starts on
step 1) and its step resolution. Glitch Grid's slowest step is 1/8, so 1/4 and 1/2 patterns are written
out at 1/8 with each step held for 2 or 4 steps (when the loop fits in 32 steps).
Not imported: Effectrix knob values and per-block settings (the DSP is original, so they have no 1:1
meaning here), effect-lane reordering, and .sbes single-effect presets. For older .sbe files, per-effect
preset names such as "Lowpass Follow", "Slow Stop" or "Distortion" pick a matching Glitch Grid voicing.

Presets you copy here are your own files, not part of Glitch Grid: delete them before sharing the plugin.
