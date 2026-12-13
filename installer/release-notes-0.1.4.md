# TestRig 0.1.4

TestRig is a test bench for audio plug-ins. It loads a VST3 or Audio Unit
instrument or effect and checks it for aliasing, denormals, NaN or Inf
output, and (for effects) frequency and phase response, with graphs and a
PDF report. TestRigCli runs the same tests from Terminal.

## Changes since 0.1.3

- **Distortion test.** A new test plays one steady tone near 1 kHz into an
  effect (or holds B5 on an instrument) and measures the harmonics in dB re
  the fundamental: THD as a % and in dB, THD over H2-H10, THD+N, the
  even/odd split and the noise floor. It has a Summary card and a
  Distortion tab drawn like The Lab's view (20 Hz-20 kHz, f0 and H2-H10
  marked), and appears in the text report, PDF and export. It is
  information, not pass/fail. TestRigCli: `--only distortion`, `--thd-hz`,
  `--thd-level`, and `--program` to pick a factory preset by name.
- **Instruments with an audio input can be tested as effects.** An
  instrument with an external or side-chain input (MiniSonic's EXT IN, for
  one) is listed on the Effects tab too, tagged "Instrument · ext in". The
  test signals go into that input while a note is held so the envelope is
  open. A reach check runs first: if the input doesn't reach the output,
  nothing runs and the report says what to check. For MiniSonic, TestRig
  patches EXT IN into the filter for the run only and says so in the
  report. TestRigCli: `--as-effect`, `--input-bus`, `--gate-note`,
  `--no-gate`, `--no-profile`, and `--set` takes a parameter's text.
- **Select and copy results as text.** Drag over the text in any results
  tab to highlight it (double-click selects a word), and Cmd/Ctrl+C copies
  it. The new Edit menu has Copy, Copy Full Report (Cmd/Ctrl+Shift+C) and
  Select All, and right-clicking copies the card, line or row under the
  mouse, the tab, or the full report.
- **No false state warnings from read-only parameters.** Meters and live
  readouts (such as R2Synth's "VCF Cutoff (live)") are no longer reported
  as "didn't bring back" by the state check, or moved by any test. They
  are listed on the Settings tab marked "read-only, live".
- **Effects progress names the tone, not a note,** e.g. "440 Hz tone (A4)
  at -6 dBFS", since effects are fed tones and not MIDI.
- **Results cards fit narrow and low-resolution windows.** Cards go two
  across when they would be too narrow, text wraps instead of being cut
  off, the page scrolls, and hovering a card shows its full text.
- **Denormal timing.** A slow silent tail no longer fails a plug-in on
  timing alone when its output is bit-identical with flush-to-zero on and
  off and holds no denormals; the ratio is reported as information.

## Install

Double-click `TestRig-0.1.4.pkg`. It installs `/Applications/TestRig.app`
and, unless you untick it, `/usr/local/bin/TestRigCli`. It is signed with a
Developer ID and notarised by Apple.

Requires macOS 11 or later. Universal: runs natively on Apple silicon and Intel.

**Windows (x64):** `TestRig-0.1.4-windows-setup.exe`, built by GitHub
Actions from the same tag and attached a few minutes after the release
appears. Run it to install TestRig into Program Files with a Start menu
shortcut (VST3 plug-ins only; uninstall from Settings > Apps). The Windows
release is the app only: TestRigCli is not included. The installer is
self-signed (publisher "AE Cobley"), not signed by an authority Windows
trusts, so SmartScreen warns: choose More info > Run anyway. Its SHA-256
is in `TestRig-0.1.4-windows-setup.exe.sha256` beside it.

## Uninstall

On the Mac:

```bash
sudo rm -rf /Applications/TestRig.app /usr/local/bin/TestRigCli
```

On Windows: Settings > Apps > Installed apps > TestRig > Uninstall.

## Checksum

SHA-256 of `TestRig-0.1.4.pkg`:

```
3d336a50dd4fd77cc6da29fa1e63c9ca4feec2a743927d52a30c6c42d4016687
```
