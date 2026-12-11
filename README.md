# Pagan SF2 VST3

An independent native VST3 instrument targeting Windows, reimplementing Pagan's
SF2 playback workflow. It accepts MIDI, loads a user-selected SF2 file, exposes
the SoundFont presets, and renders audio through FluidSynth.

Pagan is an Android/Kotlin sequencer with its own GPL-licensed implementation.
This plugin does not reuse or translate Pagan's Kotlin code or sampler engine.
FluidSynth provides the native SF2 playback engine.

## Validation status

The Linux VST3 build succeeds. Windows x64 GitHub Actions builds and packages the
VST3 with its FluidSynth runtime DLLs. Playback in a Windows DAW has not yet been
verified.
The FreePats SF2 smoke test confirmed FluidSynth loads the bank and renders audio;
it was not a Windows-host test.

GitHub Actions builds the Windows x64 VST3 on pushes and pull requests to `main`.
Successful runs publish a ZIP containing the plugin bundle, FluidSynth runtime
DLLs, and license/readme files as a downloadable workflow artifact.

The Pagan repository does not include a redistributable SF2 bank. This plugin does
not bundle a SoundFont: load your own `.sf2` file from the plugin window. Verify
the license of any SoundFont you distribute with the plugin.

For local playback checks, the project uses FreePats' World Percussion SF2 bank,
published as CC0. The downloaded test copy is ignored by Git and Replit packaging
and is not part of the plugin bundle:
https://freepats.zenvoid.org/Percussion/world-and-rare-percussion.html

## Windows build

Requirements:

- Visual Studio 2022 with the C++ desktop workload
- CMake 3.25 or newer
- Git
- vcpkg

In PowerShell, set `VCPKG_ROOT` to your vcpkg folder, then run:

```powershell
cmake --preset windows-x64-release
cmake --build --preset windows-x64-release
```

CMake downloads the pinned JUCE 8.0.15 source. The vcpkg manifest installs
FluidSynth for x64 Windows. The VST3 bundle is generated under
`build/windows-x64-release/PaganVST3_artefacts/Release/VST3/`.

To install the plugin, copy the `Pagan SF2.vst3` bundle to:

```text
C:\Program Files\Common Files\VST3
```

The GitHub Actions artifact includes the FluidSynth runtime DLLs, the plugin
bundle, and the relevant license/readme files.

## Linux development build

Install CMake, Ninja, a C++17 compiler, JUCE's Linux GUI build prerequisites, and
FluidSynth development files. Then run:

```sh
cmake --preset linux-vst3-release
cmake --build --preset linux-vst3-release
```

## Current scope

- Stereo VST3 instrument with MIDI input
- User-selected SF2 loading
- SF2 preset selection and MIDI program-change handling
- Output gain control
- Persisted SoundFont path and selected preset
- An 8-bar arrangement with four editable pattern lanes
- A 12-note piano roll with variable-length notes, nested subdivisions, and
  individually adjustable subdivision widths; cells are numbered across the bar
  and note blocks have their own `N` numbers
- A per-note 0–100% play chance with a fresh decision for each playback occurrence
- Early/late micro-timing for a whole grid column and for individual notes,
  measured as cell fractions or milliseconds
- Host transport/tempo sync while the DAW is playing; local tempo preview while stopped
- Saved arrangement clips, note patterns, root octave, and tempo

All lanes use the currently selected SF2 preset. This is a desktop-focused
reimplementation of Pagan's arrangement workflow, not a full port of its Android
app or Kotlin SoundFont engine.

## Arranger controls

- Click a bar in a track lane to add or remove its one-bar clip.
- Select a track, then click an empty piano-roll cell to add a note.
- Click a beat header, choose a division count from 2–16, and press **Split Cell**.
  Split smaller cells again for nested tuplets and other uneven rhythms.
- Drag a note's right edge to change its length.
- Right-click a note or cell to open its command editor. Choose `<` or `>` for
  early/late timing, `+R` or `-R` to resize and reflow the subdivision, or `+N`
  or `-N` to transfer width to or from the next cell. Enter an amount from 1–9;
  for example, `>7` means seven-tenths late and `+R7` widens the cell by
  seven-tenths of its current width. The command editor shows the active track,
  beat, cell, and note.
- Select a note and set **NOTE CHANCE** from 0–100%. At 100% it always plays;
  at 0% it never plays. Lower chances show as a percentage on wider note blocks,
  and the chance value is saved with the project.
- Set the timing target to **Note** to offset one selected note, or **Column** to
  offset all notes starting in the selected grid column. In Column mode, click
  an empty grid cell to select it without adding a note. Column and note offsets
  add together.
- Choose **Early** or **Late** to set an off-grid offset. Cell mode uses tenths
  of the current cell (`<6` or `>6`); millisecond mode uses absolute
  milliseconds (`<6ms` or `>6ms`).
- Grid cell numbers run left to right across the bar; note blocks use a separate
  `N1`, `N2`, … sequence. The status line shows the active track, beat, cell,
  and selected note number.
- Use Undo/Redo for arrangement and note edits.
- Press Play to run. The VST follows DAW tempo and position while transport runs,
  and uses the selected BPM for preview while stopped.

## License

This project is released under AGPLv3, including the JUCE modules used under
JUCE's AGPLv3 option. Paid distribution is allowed, but you must provide the
corresponding source under AGPLv3 and preserve the license notices. FluidSynth
has separate LGPL-2.1-or-later terms; see `FLUIDSYNTH-LICENSE`.

The plugin does not contain Pagan source code. The local FreePats test soundfont
is CC0 and excluded from the repository and plugin bundle. See `LICENSING.md` for
the project and dependency license summary.

Reference project: https://codeberg.org/quintinfsmith/pagan
