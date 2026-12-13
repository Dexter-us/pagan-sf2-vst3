# Heretic VST3

[Read the full user guide online](https://dexter-us.github.io/pagan-sf2-vst3/)
([HTML source](docs/user-guide.html))

Heretic is an independent native VST3 instrument by Dexter U.S. targeting Windows,
reimplementing Pagan's SF2 playback workflow. It accepts MIDI, loads a user-selected
SF2 file, exposes the SoundFont presets, and renders audio through FluidSynth. It
also loads user-selected WAV samples in three playback modes.

Pagan is an Android/Kotlin sequencer with its own GPL-licensed implementation.
This plugin does not reuse or translate Pagan's Kotlin code or sampler engine.
FluidSynth provides the native SF2 playback engine.

## Validation status

The Linux VST3 build and WAV/MIDI behavior tests pass. Windows x64 GitHub Actions
builds the VST3 and runs the same tests before packaging it with its FluidSynth
runtime DLLs. Playback in a Windows DAW has not yet been verified.
The FreePats SF2 smoke test confirmed FluidSynth loads the bank and renders audio;
it was not a Windows-host test.

GitHub Actions builds the Windows x64 VST3 on pushes and pull requests to `main`.
Successful runs publish a ZIP containing the plugin bundle, FluidSynth runtime
DLLs, and license/readme files as a downloadable workflow artifact.

The Pagan repository does not include a redistributable SF2 bank. Heretic does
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
ctest --test-dir build/windows-x64-release --output-on-failure
```

CMake downloads the pinned JUCE 8.0.15 source. The vcpkg manifest installs
FluidSynth for x64 Windows. The VST3 bundle is generated under
`build/windows-x64-release/PaganVST3_artefacts/Release/VST3/`.

To install the plugin, copy the `Heretic.vst3` bundle to:

```text
C:\Program Files\Common Files\VST3
```

The `Heretic-Windows-VST3` GitHub Actions artifact includes the FluidSynth runtime
DLLs, the plugin bundle, and the relevant license/readme files.

## Linux development build

Install CMake, Ninja, a C++17 compiler, JUCE's Linux GUI build prerequisites, and
FluidSynth development files. Then run:

```sh
cmake --preset linux-vst3-release
cmake --build --preset linux-vst3-release
ctest --test-dir build/linux-vst3-release --output-on-failure
```

## Current scope

- Stereo VST3 instrument with MIDI input
- Optional MIDI output for sequencer-generated notes only; incoming MIDI is not echoed
- User-selected SF2 loading
- SF2 preset selection and MIDI program-change handling
- User-selected WAV samples in pitched, unpitched, or key/range-mapped modes
- Output gain control
- Persisted SoundFont path and selected preset
- Persisted audio source, WAV paths, playback mode, root keys, and mapped ranges
- An 8-bar arrangement with four editable pattern lanes
- A full 128-note MIDI piano roll with a vertical scrollbar, variable-length
  notes, nested subdivisions, and individually adjustable subdivision widths;
  cells are numbered across the bar and note blocks have their own `N` numbers
- A per-note 0–100% play chance with a fresh decision for each playback occurrence
- Early/late micro-timing for a whole grid column and for individual notes,
  measured as cell fractions or milliseconds
- Host transport/tempo sync while the DAW is playing; local tempo preview while stopped
- Saved arrangement clips, full-range note patterns, and tempo

In SoundFont mode, all lanes use the currently selected SF2 preset, and grid note
lengths send note-off events to the preset. SF2 release envelopes may ring briefly
after note-off. All WAV playback modes also follow grid note length and fade out
over a short release to avoid clicks. This is a desktop-focused reimplementation
of Pagan's arrangement workflow, not a full port of its Android app or Kotlin
SoundFont engine.

## Arranger controls

- Switch between the **NOTES** and **ARRANGEMENT** tabs to focus on one editor.
  Inside **NOTES**, choose **TRACK 1–4** to edit each lane's separate pattern.
- Click an empty bar to add a one-bar clip. Drag a `PATTERN` block sideways to
  move it by fine amounts; clips stay within the eight-bar timeline and do not
  overlap other clips on the same track. Click a block to remove it.
- Select a track, then click an empty piano-roll cell to add a note.
- Click a beat header, choose a division count from 2–16, and press **Split Cell**.
  Split smaller cells again for nested tuplets and other uneven rhythms.
- Drag a divider between numbered cells within a split beat to transfer width
  between those adjacent cells; the column width applies across the full
  piano-roll lane. Use the beat-number row to resize beat boundaries.
- Drag a beat-header divider to resize the beat before it. This changes the
  custom loop's actual playback duration; when synced to a DAW, the loop follows
  that duration and may drift from the DAW's bar markers. Beat widths are saved
  with the project. A beat can range from one-sixteenth of a standard beat to
  four standard beats.
- Drag a note body to move its start by partial-cell amounts; movement is not
  snapped to cell boundaries. Drag its right edge to resize by partial-cell
  amounts; notes on the same pitch row can overlap, and lengths stay within the bar.
- Double-click a note block to erase it.
- Load a Scala `.scl` scale with **LOAD SCL**. A `.kbm` keyboard map is optional
  and can be loaded separately; without one, scale degrees map in order with
  MIDI C4 as the scale root. **12-TET** clears the custom tuning.
- Micro-tuning affects SoundFont playback and pitched WAV modes; unpitched WAV
  one-shots keep their recorded pitch. With **MIDI OUT** enabled, Heretic sends
  MIDI Tuning Standard single-note SysEx to compatible host instruments. Hosts
  or instruments that filter or ignore SysEx will not retune. Disabling MIDI
  OUT sends a 12-tone equal-temperament reset after a custom tuning was sent.
- Use **Micro Timing** to shift playback earlier or later without moving the
  visible note box.
- Right-click a note or cell to open its command editor. Choose `<` or `>` for
  early/late timing, `+R` or `-R` to resize and reflow the subdivision, or `+N`
  or `-N` to transfer width to or from the next cell. Enter an amount from 1–9;
  for example, `>7` means seven-tenths late and `+R7` widens the cell by
  seven-tenths of its current width. Apply one command at a time with Enter or
  **APPLY (ENTER)**; reopen the editor to make another change. The command editor
  shows the active track, beat, cell, and note.
- Right-click a note and choose **Chance %** to enter a whole-number chance from
  0–100. Every note block displays its current percentage, including 100%;
  at 100% it always plays and at 0% it never plays. The value is saved with the
  project and restored by Undo/Redo.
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
- Use **MIDI OUT ON/OFF** to send sequencer note-on/note-off events to a host MIDI
  track or connected instrument. It does not echo live MIDI input, and switching
  output off releases any sequencer notes already sent to the host.
- Choose **SoundFont (SF2)** or **WAV samples** from the source menu. WAV mode can
  pitch one sample across notes from its **Root MIDI Key**, play it unpitched, or
  map multiple files to inclusive MIDI key ranges. In **Key/range map** mode, use
  **Add WAV Map** to choose a file and set its low key, high key, and root key;
  ranges cannot overlap. WAV files are limited to 128 MB each. The source choice
  and sample mappings are saved with the project. Sample audio is decoded before
  playback, not in the real-time callback.

## License

This project is released under AGPLv3, including the JUCE modules used under
JUCE's AGPLv3 option. Paid distribution is allowed, but you must provide the
corresponding source under AGPLv3 and preserve the license notices. FluidSynth
has separate LGPL-2.1-or-later terms; see `FLUIDSYNTH-LICENSE`.

The plugin does not contain Pagan source code. The local FreePats test soundfont
is CC0 and excluded from the repository and plugin bundle. See `LICENSING.md` for
the project and dependency license summary.

Reference project: https://codeberg.org/quintinfsmith/pagan
