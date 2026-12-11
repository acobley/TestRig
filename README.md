# TestRig

A desktop app that loads a VST3 instrument, plays it with MIDI, renders its
output offline and tests it for three faults, with graphs of what it found:

| Test | What it does | Fails when |
|---|---|---|
| **Aliasing** | Plays each note of a sweep (default C2-C8, every semitone) at each ticked sample rate. FFTs the instrument's own output (4-term Blackman-Harris, 3 averaged frames, ~2.7 Hz bins), finds the fundamental, and treats every peak that is not a whole multiple of it as an alias. | The worst non-harmonic spur is above -40 dBc (warn above -60 dBc), relative to the strongest harmonic. |
| **Denormals** | Plays a chord for 1 s, releases it, then renders 20 s of silence. Does it three times: host flush-to-zero off, off again, then on. Times every block and checks every sample. | The silent tail costs >1.5x more CPU with FTZ off than on. Warns if the output differs with FTZ on vs off (it computes with denormals and has no FTZ guard of its own), if it outputs denormal samples, or if it never reaches exact zero. |
| **NaN / Inf** | Checks every output sample of every render, plus ~50 edge cases: 22.05-192 kHz, block sizes 1 to 8192 and random, a 0-sample block, a rate change mid-note, extreme MIDI (notes 0/127, all 128 notes, 200 retriggers, pitch bend, sustain, All Notes Off, every channel), reset() mid-note, and **every parameter at its minimum and maximum**, all at min, all at max and 8 random settings. | Any NaN or Inf anywhere. Warns if the output blows past +60 dBFS. |

## Build

```sh
cd ~/AudioTools/TestRig
./build.sh                  # builds and opens build/TestRig_artefacts/Release/TestRig.app
./build.sh --test           # also runs the unit tests and checks FaultySynth fails all three
JUCE_DIR=../SimpleDaw/build/_deps/juce-src ./build.sh   # reuse SimpleDaw's JUCE instead of fetching it
```

The same layout as SimpleDaw: CMake, JUCE 8.0.10 (fetched once), the same
JUCE VST3 MIDI CC patch, universal binary for macOS 11+.

## Using it

1. **Pick an instrument** on the left. The first launch scans the standard
   VST3 folders. **Add .vst3...** takes a bundle from anywhere, such as a
   plug-in's own build folder, without installing it.
2. **Edit patch...** opens the instrument's editor. Tests use the patch as it
   is when you press Run, and restore it afterwards. For the aliasing test
   use a plain patch: one oscillator, filter open, no unison, detune, chorus,
   noise or ring mod, since anything that is not a harmonic of the note counts
   against it. (A sub-oscillator an octave or two down, or the whole patch
   transposed by octaves, is recognised.)
3. Choose the settings and press **Run Tests**. A full run of a light synth
   takes 10-60 s.
4. **Export Report...** writes PNGs of every tab, `summary.txt`,
   `aliasing.csv`, `nan-cases.csv` and the log into a new folder.

### Reading the graphs

- **Aliasing / Sweep spectrogram**: one column per note, frequency up the
  side. Harmonics fan upwards as notes rise; aliases fold back from Nyquist
  and run *down* as notes rise. A clean oscillator leaves dark gaps between
  the harmonics. Columns that look clean in a naive oscillator are notes whose
  period divides the sample rate exactly, so the aliases land on harmonics.
- **Worst alias spur per note**: one line per sample rate, with the warn and
  fail lines. Click a note (here or in the spectrogram) to see its spectrum
  below, with the harmonic positions ticked in green along the top and the
  non-harmonic peaks dotted in red.
- **Denormals**: CPU time per block (log scale) and output level per block
  in dBFS, all the way down to the smallest float. The red band is the
  denormal range. Blue is host FTZ off, orange is FTZ on.
- **NaN / Inf**: the parameter grid (min/max per parameter) first, then every
  other case. Hover a cell for the detail.

**On Apple Silicon** denormal arithmetic is cheap in hardware, so the CPU
comparison understates what an Intel Mac or a Windows PC would pay. The FTZ
on/off output comparison does not depend on the CPU, and it is what flags a
missing `ScopedNoDenormals`. Rosetta translates the x86 code to ARM, so it
is unlikely to reproduce Intel's timing either. Run `TestRigCli` on the PC
for real x86 numbers.

## Command line

```sh
build/TestRigCli_artefacts/Release/TestRigCli ~/Library/Audio/Plug-Ins/VST3/R2Synth.vst3 \
    --rates 44100,96000 --notes 36-108 --step 1 --tail 20 --set "Cutoff=1" --csv out/
```

The exit code is 0 for pass or warn, 1 for fail and 2 if it could not run.
`--only aliasing,denormals,nan` picks tests. `--set "Name=0.5"` sets a
parameter (0-1) first. The app takes `TestRig <plugin.vst3> --export <folder> --quit`
to run, save the report and quit.

## FaultySynth

`tests/FaultySynth` is a deliberately broken VST3 instrument, built alongside
(not installed), used to check that the tests catch what they claim:

- a naive saw (aliasing; set **Oscillator** to PolyBLEP for a cleaner one)
- 64 unflushed one-pole smoothers per voice with no `ScopedNoDenormals`
  (denormals; turn off **Denormal trap**)
- **Resonance** at maximum divides by zero (NaN)

`./build.sh --test` runs it and expects all three to fail.

## Limits

- Plug-ins load in-process, so a plug-in that crashes takes TestRig with it.
  A plug-in that crashes the *scan* is skipped the next time.
- Tests run offline, as fast as the plug-in can go. The block times are
  relative (FTZ on vs off, before vs after), not real-time headroom.
- Only the main output bus is checked, at most its first two channels for
  the spectra.
