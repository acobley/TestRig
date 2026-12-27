# TestRig

A desktop app that loads a VST3 or Audio Unit instrument or effect, drives it (MIDI notes
for an instrument, test audio for an effect), renders its output offline and
tests it for three faults (and measures an effect's frequency response), with graphs of what it found:

| Test | What it does | Fails when |
|---|---|---|
| **Aliasing** | Plays each note of a sweep (default C2-C8, every semitone) at each ticked sample rate; an effect is fed a sine at each note's pitch instead, at the **FX input** level. FFTs the output (4-term Blackman-Harris, 3 averaged frames, ~2.7 Hz bins), finds the fundamental, and treats every peak that is not a whole multiple of it as an alias. | The worst non-harmonic spur is above -40 dBc (warn above -60 dBc), relative to the strongest harmonic. |
| **Denormals** | Plays a chord for 1 s (an effect: the same four pitches as sines), stops it, then renders 20 s of silence. Does it three times: host flush-to-zero off, off again, then on. Times every block and checks every sample. | The silent tail costs >1.5x more CPU with FTZ off than on. Warns if the output differs with FTZ on vs off (it computes with denormals and has no FTZ guard of its own), if it outputs denormal samples, or if it never reaches exact zero. |
| **NaN / Inf** | Checks every output sample of every render, plus ~50 edge cases: 22.05-192 kHz, block sizes 1 to 8192 and random, a 0-sample block, a rate change mid-note, extreme MIDI (notes 0/127, all 128 notes, 200 retriggers, pitch bend, sustain, All Notes Off, every channel), reset() mid-note, and **every parameter at its minimum and maximum**. An effect gets 11 input signals instead of the MIDI cases (unless it takes MIDI): a 0 dBFS sine, +12 dBFS, a full-scale square, a tone at 0.45 x the sample rate, the Nyquist pattern, a sweep to Nyquist, a DC step, an impulse, white noise, denormal input, and a sine stopped dead, all at min, all at max and 8 random settings. | Any NaN or Inf anywhere. Warns if the output blows past +60 dBFS. |
| **Response** (effects) | Feeds a 3 s log sine sweep (10 Hz to just under Nyquist, at the **FX input** level) through the effect at each ticked rate, deconvolves the output into an impulse response, and windows out the harmonic distortion. Graphs gain (dB) and phase against frequency per channel, with the reported latency taken out as a host would. | Fails on NaN/Inf in the sweep. Warns if there's no output, or if the output peaks *earlier* than the reported latency (a host would play it early). A peak later than the latency is reported, not failed: linear-phase EQs, delays and reverbs do that. |
| **Distortion** | Plays one steady sine near the **Distortion** frequency (1 kHz by default) at the **FX input** level through an effect, placed on an odd bin of a 65536-point FFT (131072 above 50 kHz) as The Lab does, so every harmonic lands exactly on a bin; the bin is also chosen so harmonics folded back from above Nyquist land well clear of the harmonics. An instrument holds the note nearest that frequency (B5 for 1 kHz). Reports THD (every harmonic below Nyquist, as The Lab's THD), THD over H2-H10, THD+N (20 Hz-20 kHz) and H2-H10 in dB re the fundamental, measured on the left channel, each harmonic as the power in its window's main lobe. | Information (INFO), never a fail: a saturator is meant to add harmonics, and an instrument's harmonics are its sound. Warns only if nothing came out. A harmonic within 10 dB of the noise around it is marked `<`, an upper bound. |

## Build

```sh
cd ~/AudioTools/TestRig
./build.sh                  # builds and opens build/TestRig_artefacts/Release/TestRig.app
./build.sh --test           # also runs the unit tests and checks FaultySynth fails all three
JUCE_DIR=../SimpleDaw/build/_deps/juce-src ./build.sh   # reuse SimpleDaw's JUCE instead of fetching it
```

The same layout as SimpleDaw: CMake, JUCE 8.0.10 (fetched once), the same
JUCE VST3 MIDI CC patch, universal binary for macOS 11+.

`ctest --test-dir build -C Release --output-on-failure` runs the same checks
as `--test` (the analysis unit tests and the FaultySynth/FaultyFX checks), on
macOS and Windows. On Windows, see [Windows](#windows).

## Using it

1. **Pick an instrument or an effect** on the left: they are on separate
   **Instruments** and **Effects** tabs. The first launch scans the standard
   VST3 folders and every Audio Unit on the system; **Scan** does it again.
   Each row is tagged **VST3** or **AU**, so a plug-in installed in both
   formats shows twice. **Add...** takes a `.vst3` or `.component` bundle
   from anywhere, such as a plug-in's own build folder, without installing
   it, and switches to its tab. AU MIDI effects aren't listed (no audio).
   **Folders...** adds extra folders to scan for VST3s (saved; on Windows it
   suggests Cubase's and Cakewalk's own folders). The line under the list
   counts the instruments and effects and says if any failed to scan; hover
   over it for the folders searched and the failures.
   A plug-in is loaded asynchronously, as a DAW does, then given a second on
   the message thread before Edit or Run is enabled: some (Korg's wavestate)
   finish setting up there, such as checking their licence, and play
   silence if they're processed straight away.
2. **Edit patch...** opens the instrument's editor. Tests use the patch as it
   is when you press Run, and restore it afterwards. For the aliasing test
   use a plain patch: one oscillator, filter open, no unison, detune, chorus,
   noise or ring mod, since anything that is not a harmonic of the note counts
   against it. (A sub-oscillator an octave or two down, or the whole patch
   transposed by octaves, is recognised.) For an effect, turn off anything
   that adds non-harmonic sound by design: modulation, noise, pitch shifting,
   long reverb tails between tones. Harmonic distortion is fine: only what is
   *not* a multiple of the input tone counts. Raise **FX input** to drive a
   saturator harder.

   **Your settings are kept.** Before testing, TestRig lets anything you
   changed reach the plug-in (a VST3 processor only hears about an edit when
   it next processes audio, and TestRig plays nothing while idle), then saves
   the plug-in's own state and the value of every parameter. Each test starts
   from those, and they're put back at the end. The Log tab lists, as each
   test starts, the parameters that aren't at their defaults (or the first 20
   if they all are). If the plug-in's saved state doesn't bring a parameter
   back, TestRig sets it directly and the Summary, text report and PDF carry
   a note (not a fail) naming it, since a DAW reopening a project would lose
   that setting. A setting that is neither a parameter nor in the saved state
   can't be kept by TestRig or any host.

   The **Settings** tab lists the plug-in's settings as the tests ran them:
   every parameter, with its value and default, changed ones in bold with a
   bar (**Changed only** and a search box narrow the list). Parameters a
   host can't automate (a patch, say) are included and marked; JUCE's
   "MIDI CC" stand-in parameters are left out. The Summary shows the changed
   ones in a line that opens the tab; the text report, `summary.txt` and the
   PDF (a "Plug-in settings" page after the first) list them too, and
   `settings.csv` has every parameter.
3. Choose the settings and press **Run Tests**. A full run of a light synth
   takes 10-60 s.
4. **Save PDF...** saves the report as one PDF (A4 landscape): the verdict
   and the text summary first, then a page per results tab that ran
   (Summary, Aliasing at the worst note, Denormals, NaN / Inf, and Response
   for an effect), after the plug-in's settings, each with its verdict. The tabs are drawn at a fixed size,
   so the PDF looks the same whatever the window's size.
   **Export...** writes PNGs of every tab, `summary.txt`, `aliasing.csv`,
   `nan-cases.csv`, `settings.csv` (and `response.csv` for an effect), the log and the same
   PDF into a new folder.
   **File names** say which test was run: `MS-20 - Ext In - 2026-12-27 1600.pdf`,
   and the same name for the export folder. The test is **Full test** (every
   standard test), the tests that ran (**Aliasing**, or **Aliasing +
   Distortion**), **Param test** (the Parameter Noise sweep) or **Ext In** (an
   instrument tested through its audio input; **Ext In Aliasing** if only that
   ran). A stopped run is named for the tests that finished. Every file in the
   folder starts with it too, such as `Ext In - summary.txt`. Names you give
   yourself (`--pdf`) and TestRigCli's `--csv` files stay as they are.
   Every report has a **Tested on** line (the Summary tab, the text report,
   `summary.txt` and the PDF): the OS and its version, the type of machine
   (a Mac's model, a PC's maker and model, or its motherboard if it's
   self-built), the processor and cores, the memory, and whether TestRig ran
   as arm64 or x86-64 (or under Rosetta). It never includes the computer's
   name, serial number or user.
5. **Copying text** to paste elsewhere:
   - **Highlight and copy**: drag over any text in a results tab (the
     Summary's header and cards, findings, NaN/Inf cases, titles, legends,
     axis labels) to highlight it, then Cmd/Ctrl+C copies just that. A
     selection runs across lines and blocks in reading order; double-click
     selects a word, shift-click extends, a click anywhere clears it, and
     **Edit > Select All** (Cmd/Ctrl+A) selects the whole tab. A click (not a
     drag) on a Summary card or link still opens its tab, and a drag on a
     graph still picks notes. In the Settings list, drag down the rows to
     select them; Copy gives those rows as a table.
   - **Edit > Copy** (Cmd+C on a Mac, Ctrl+C on Windows) with nothing
     highlighted copies the current tab's results as plain text: the Summary tab gives the text report
     (`summary.txt`), the others their section with every number (the
     aliasing table, every NaN/Inf case, the distortion findings), and the
     Settings tab the parameters shown (or the rows you selected) as a
     tab-separated table that pastes into a spreadsheet. In the Log, or the
     parameter search box, it copies the selected text.
   - **Edit > Copy Full Report** (Cmd/Ctrl+Shift+C): the text report, then
     every tab's text and every parameter.
   - **Right-click** (or Ctrl-click on a Mac) in a results tab: copy the card,
     line, NaN/Inf case or parameter row under the mouse, the highlighted
     text, that tab, the
     summary, or the full report.
   - The **Log** tab is ordinary text: drag to select, Cmd/Ctrl+A for all.

### Parameter noise (clicks and zipper noise when a parameter moves)

Not part of **Run Tests**: press **Parameter Noise** (under the settings) to
run it on its own. Type part of a name in the box beside it (`cut, res`) to
move only the parameters whose names contain one of the comma-separated
parts, for instance to rerun the ones that failed; leave it empty for all of
them (up to the NaN/Inf test's 256, read-only meters and the MIDI CC
stand-ins left out).

Clicks come from how a plug-in smooths (or doesn't) a change, which hardly
depends on the note, so it doesn't play every note: it holds **C2, C4 and C6**
(an effect gets sine tones at their pitches) at the first ticked sample rate
and the block size set, and moves one parameter at a time, about 5 s each:

1. settle at 0, then a **slow sweep** 0 -> 1 over 2 s, one value per host
   block (zipper noise)
2. **fast sweeps** 1 -> 0 -> 1 over 20 ms, a new value every 32 samples
3. **jumps** 1 -> 0 -> 1 and to six random values (a switch's own steps),
   half on host block boundaries and half inside a block (TestRig splits the
   block there, as a host with sample-accurate automation does), then back
   to its setting

It renders offline, so a whole synth takes seconds (Minisonic's 64
parameters: 2.5 s). The same notes are rendered once with nothing moving,
from the same reset. Each moment's sharpest step (second difference) is
compared with what that render does at the same sample, scaled to the level,
so a waveform's own sharp edges (a saw's reset) cancel and only what the move
added stands out. The loudest moment during each change is then judged against
the loudest the parameter's own settled holds reach (the yardstick), which
keeps a plug-in that doesn't repeat exactly (random phases, noise, a
free-running LFO) or a tuning control from tripping it: **WARN from +6 dB,
FAIL from +12 dB**. A switch or few-way choice (2 to 64 steps) is WARN at
worst, since a jump there is a real change of sound: listen before blaming
it. NaN or Inf while a parameter moves is a FAIL.

The **Param noise** tab lists the parameters worst first. For the one
picked it graphs the click score through the render (each change shaded, red
or amber where it crossed a line; hover for the step and its figure) and the
half second of output round its worst moment. **Listen** plays that in your
default audio player; **Save clip...** saves it. Export writes
`param-noise.csv` and a WAV of each WARN and FAIL parameter in
`param-noise-clips/`.

The sound you test with matters: a bright raw saw's edges set a high
yardstick, so only clicks bigger than them show; a darker patch (the filter
partly closed, one oscillator) is the most sensitive test.

### Instruments with an audio input (Ext In, side-chain)

Some instruments take audio in as well as notes: an **Ext In** or side-chain
bus that feeds their own filter, ring modulator or vocoder (Minisonic's EXT IN
jack, for one). TestRig lists them on the **Effects** tab too, tagged
**Instrument · ext in**, and keeps them on the Instruments tab as before.
Picked from the Effects tab, the instrument is tested as an effect: the
aliasing tones, the denormal chord of sines, the NaN/Inf input signals, the
response sweep and the distortion tone all go into that input (stereo, or
mono if it won't take stereo; any other input gets silence), and **A4 is held
from the first sample of each test signal to the last**, so an envelope or
VCA that only opens on a note is open. A4 because it's 0 V on most
keyboards' CV, so key tracking leaves the filter where it's set. The MIDI
edge cases are left to the Instruments tab.

The input is chosen by name (Sidechain, SC, Ext In, Aux, Key), else the only
one, else bus 1. A VST3 instrument's side-chain is usually off until a host
routes one, and a VST3 scan doesn't see buses that are off, so TestRig loads
each VST3 instrument it hasn't seen before once, in the background, to look
(not while a test runs; the answer is kept against the file's date). An AU's
scan already sees its input.

**First, a check that the input reaches the output.** With the note held,
TestRig renders half a second with the input silent and half a second with
three probe tones in it (311 Hz, 1.37 kHz and 4.7 kHz, between A4's
harmonics, so a low-, band- or high-pass lets one through) and measures each
tone in the output. If none comes out 20 dB above the silent run, nothing
else runs: the report says the external input isn't reaching the output, and
what to check, rather than passing every test on silence. If the input gets
through but the instrument makes sound of its own with the input silent
(an oscillator or noise still in the mix), the check warns: the tests would
count that sound too.

**Minisonic** needs a patch change for its input to be heard at all: its
default patch leaves EXT IN unplugged. If nothing is patched from EXT IN,
TestRig patches EXT IN into FILTER IN1 for the run and unplugs OSC2's path to
ES2 and the envelope sweep into the filter's CV2, so the response is the
filter (at FREQ, RESP and the ES/VCA1 level as you set them) and nothing else.
These are labelled in the report and marked on the Settings tab, and your
patch is put back afterwards. Patch EXT IN yourself and TestRig leaves your
patch alone; `--no-profile` turns this off. Other instruments get no changes:
the held note opens them and your patch or preset decides the mix (turn the
oscillators down and the input up).

### Reading the graphs

- **Aliasing / Sweep spectrogram**: one column per note, frequency up the
  side. Harmonics fan upwards as notes rise; aliases fold back from Nyquist
  and run *down* as notes rise. A clean oscillator leaves dark gaps between
  the harmonics. Columns that look clean in a naive oscillator are notes whose
  period divides the sample rate exactly, so the aliases land on harmonics.
- **Worst alias spur per note**: one line per sample rate, with the warn and
  fail lines. The spectrum below it is for one note, the worst one to start
  with: pick another in the **Note** box (**Tone** for an effect), which lists
  every note with its worst spur, step with **<** / **>** or the left and
  right arrow keys, go back with **Worst**, or click a note here or in the
  spectrogram. The spectrum has the harmonic positions ticked in green along
  the top and the non-harmonic peaks dotted in red. Switching sample rate
  keeps the same note.
- **Denormals**: CPU time per block (log scale) and output level per block
  in dBFS, all the way down to the smallest float. The red band is the
  denormal range. Blue is host FTZ off, orange is FTZ on.
- **NaN / Inf**: the parameter grid (min/max per parameter) first, then every
  other case. Hover a cell for the detail.
- **Response** (effects): gain in dB and phase in degrees against frequency
  (log), one line per sample rate. Pick the channel, smoothing (none, 1/12,
  1/6 or 1/3 octave) and whether to unwrap the phase. Hover for values.
- **Distortion**: the output spectrum in dB re the fundamental on a log
  20 Hz-20 kHz axis, 0 to -160 dB, as The Lab's Distortion view, with the
  fundamental and H2-H10 marked (a hollow marker is at the noise floor) and
  the median noise floor dashed. Pick the sample rate; hover for values. A
  spike right beside a harmonic marker is not that harmonic: an aliased
  harmonic, or (in a plug-in that resamples internally) an image around its
  internal rate, which lands close to the harmonics when the tone is near
  1 kHz. The marker reads the harmonic's own bin.

The report names the processor the denormal CPU figures were measured on.
**On Apple Silicon** denormal arithmetic is cheap in hardware, so the CPU
comparison understates what an Intel Mac or a Windows PC would pay. The FTZ
on/off output comparison does not depend on the CPU, and it is what flags a
missing `ScopedNoDenormals`. Rosetta translates the x86 code to ARM, so it
is unlikely to reproduce Intel's timing either. Run the Windows build (or
`TestRigCli.exe`) on a PC for real x86 numbers.

**Help > About TestRig** (on macOS also TestRig > About TestRig) opens an
About box over the window, laid out as WornVinyl's: the version, the git
commit it was built from (and branch, and whether the tree had local
changes), when it was compiled, the platform and architecture, what it
hosts, the JUCE version, where it is running from, and the authors. Any
click, Escape or Close closes it. `TestRigCli --version` prints the same in
one line.

## Command line

```sh
build/TestRigCli_artefacts/Release/TestRigCli ~/Library/Audio/Plug-Ins/VST3/R2Synth.vst3 \
    --rates 44100,96000 --notes 36-108 --step 1 --tail 20 --set "Cutoff=1" --csv out/
```

The exit code is 0 for pass or warn, 1 for fail and 2 if it could not run.
`TestRigCli --list` scans and prints every plug-in it finds (format,
instrument or effect, name, maker, file), the folders searched and anything
that failed; `--list --path <folder>` (repeatable) scans only those folders,
VST3s only.
`--param-sweep` runs the parameter noise test (above) on its own; `--param-sweep "cut,res"` moves only parameters whose names contain one of those parts, and with `--csv` (which writes `summary.txt`, the text report, beside the CSVs) it also writes `param-noise.csv` and the WAV clips (`param-noise-clips/`).
`--only aliasing,denormals,nan,response,distortion` picks tests; `--sweep 3` sets the response sweep's length. `--level -6` sets an effect's test-tone level. `--thd-hz 1000` and `--thd-level -6` set the distortion test's tone (default: `--level`). `--program "Telephone Line"` picks one of the plug-in's factory programs by name or number before testing (`--program list` prints them). `--set "Name=0.5"` sets a
parameter (0-1) first, and the report ends with its value after the run; a value that isn't a number is the parameter's text (`--set "Patch Filter In 1=EXT IN"`).
`--as-effect` (or `--sidechain`) tests an instrument with an audio input as an effect, through that input (see above); `--input-bus 1` picks the input, `--gate-note 69` the note held, `--no-gate` holds none, `--no-profile` skips Minisonic's EXT IN patch. `--list` tags instruments with an input `[ext in: "<bus>"]`, loading VST3 instruments to find out (`--no-probe` skips that). `--settle 1` is how long the message loop runs after the
plug-in loads, before testing (see above). Both the CLI and the app take a
`.vst3` or a `.component` path, or an Audio Unit identifier as the app's list
stores it, such as `"AudioUnit:Synths/aumu,NTWS,KORG"`. The app takes
`TestRig <plugin> [--set "Name=0.5"] [--as-effect] [--param-sweep ["part,part"]] [--export <folder>] [--pdf <file.pdf>] --quit`
to run, save the report (a folder, a PDF or both) and quit.

## FaultySynth, FaultyFX and SidechainSynth

`tests/FaultySynth` and `tests/FaultyFX` are a deliberately broken VST3
instrument and effect, built alongside (not installed), used to check that
the tests catch what they claim:

- aliasing: FaultySynth's naive saw (set **Oscillator** to PolyBLEP for a
  cleaner one), FaultyFX's hard clipper with no oversampling (**Drive** 0 is clean)
- denormals: 64 unflushed one-pole smoothers with no `ScopedNoDenormals`
  (turn off **Denormal trap**)
- NaN: **Resonance** at maximum divides by zero
- response: FaultyFX's **Latency lie** reports 64 samples of latency and adds
  none (should warn); its **Tone** is an honest one-pole low-pass at
  20 Hz x 1000^Tone (0.5 = 632 Hz: -3 dB and -45 degrees there)
- saved state: FaultySynth's **Not saved** is left out of its state chunk;
  TestRig should note it and still test with, and leave, the value you set
- parameter noise: FaultySynth's **Level** is applied with no smoothing, so
  every jump clicks (FAIL), while **Cutoff** moves a one-pole's coefficient,
  which leaves no step in the output (PASS), and **Resonance** at 1 gives NaN

`tests/SidechainSynth` is an instrument with a side-chain input (off by
default, as Minisonic's is) through a one-pole low-pass (**Cutoff**, 0.5 =
1 kHz) and an amp that opens only with a note held (**Needs note**).
**Input level** 0 cuts the input off and **Osc level** mixes in a saw of its
own: the tests check that `--as-effect` measures the low-pass, says the input
isn't reaching the output with it cut off or with no note held, and warns
about the saw.

`./build.sh --test` runs them, expects all three tests to fail, and checks
that they pass with the faults switched off. It also checks that the CLI's
"After the run:" lines show each `--set` parameter still at its value.

## Limits

- Plug-ins load in-process, so a plug-in that crashes takes TestRig with it.
  A plug-in that crashes the *scan* is skipped the next time. One that
  crashes while loading or testing is named on the next launch, with the
  test it was in (TestRigCli prints the same on stderr); the system's own
  crash report is still written.
- Tests run offline, as fast as the plug-in can go. The block times are
  relative (FTZ on vs off, before vs after), not real-time headroom.
- Only the main output bus is checked, at most its first two channels for
  the spectra. Extra output buses are left on (some plug-ins write to every
  output whether it's on or not), and not read. An effect's side-chain
  inputs are switched off.
- An effect with a long tail (reverb, delay) gets up to 3 s to go quiet
  between aliasing tones, then a reset(); anything still ringing counts as
  non-harmonic. Set it dry or short for the aliasing test.

## Icon

The app icon (a flask, one wave in, rainbow waves out) is `Resources/TestRigIcon.svg`, made by `python3 tools/make-icon.py Resources/TestRigIcon.svg`; the build turns it into the .icns.

## Installer

`installer/build-installer.sh` builds a signed, notarised `.pkg` (TestRig.app to /Applications, TestRigCli to /usr/local/bin). See `installer/README.md`.

`installer/publish-release.sh` publishes it as a GitHub Release and starts the
Windows build for the same tag (see below and `installer/README.md`).

## Windows

TestRig builds on Windows (x64) from the same source, hosting **VST3 only**:
Audio Units are macOS-only. GitHub Actions builds it; there is no Windows
machine in the loop yet.

**GitHub Actions**

- `.github/workflows/build.yml`: on every push to `main`, every pull request,
  and by hand (Actions > Build > Run workflow). The Windows job configures,
  builds Release, runs `ctest`, builds the installer and uploads it as
  **TestRig-windows-installer** (`TestRig-<version>-windows-setup.exe`):
  Actions > the run > Artifacts. CI is Windows only: the Mac is built, tested, signed and
  notarised locally with `build.sh` and `installer/build-installer.sh`.
- `.github/workflows/windows-release.yml`: started by `publish-release.sh`
  after it creates a release, or by hand with a tag. It checks out the tag,
  checks the tag matches `APP_VERSION`, builds, runs `ctest`, builds and
  signs the installer, zips the same signed `TestRig.exe` (with
  `README-windows.txt`) into `TestRig-<version>-windows-portable.zip`, and
  attaches both, each with its `.sha256`, to that release. The zip is for PCs
  that won't run an installer, such as university networks. The Windows release is the app only:
  TestRigCli is built and tested but not shipped.

Both cache JUCE (keyed on its version) and hand it to FetchContent with
`FETCHCONTENT_SOURCE_DIR_JUCE`.

**On a PC with Visual Studio 2022** (and CMake):

```bat
setup-vs.bat
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

`setup-vs.bat` configures for Visual Studio x64 into `build\`; extra arguments
go to CMake (`setup-vs.bat -DJUCE_DIR=C:\src\JUCE`). The app is
`build\TestRig_artefacts\Release\TestRig.exe`.

**CMake choices for Windows, and why**

- **Static C++ runtime** (`CMAKE_MSVC_RUNTIME_LIBRARY` MultiThreaded): the exe
  runs on a PC without the Visual C++ Redistributable.
- **No `/arch:AVX` or `/arch:AVX2`**: MSVC's default x64 baseline runs on old
  PCs; an AVX build crashes on a processor without it.
- **VST3 only** (`JUCE_PLUGINHOST_AU=0`); no CoreAudioKit, no signing, no
  universal binary: those are inside `if(APPLE)` or apply to the Mac only.
- **No plug-in copy after build**: FaultySynth and FaultyFX stay in the build
  folder (copying into `Common Files\VST3` needs admin rights); the tests load
  them from there.
- The `-Wno-deprecated-declarations` and `-ffile-prefix-map` flags are
  Clang/GCC-only and are skipped under MSVC.

**Running it on a PC**: run `TestRig-<version>-windows-setup.exe`; it installs
TestRig into Program Files with a Start menu shortcut (see
`installer/windows/README-windows.txt`, which it installs too). Where
installers aren't allowed, unzip `TestRig-<version>-windows-portable.zip`
anywhere and run `TestRig.exe` from it: nothing is installed. It is
self-signed, so SmartScreen warns: More info > Run anyway. Scan finds
VST3s in `C:\Program Files\Common Files\VST3` and
`%LOCALAPPDATA%\Programs\Common\VST3`.

**Not yet tested**: everything that needs a real PC. Only GitHub's runner has
built it and run the tests (and not until the first Actions run). Untested:
the GUI on Windows (DPI scaling, the file choosers), scanning and loading
third-party VST3s, a plug-in crash during a scan, PDF/Export to a Windows
folder, the denormal timings on a real x86 PC, and the installer itself.
