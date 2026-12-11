# TestRig 0.1.1

TestRig is a test bench for audio plug-ins. It loads a VST3 or Audio Unit
instrument or effect and checks it for aliasing, denormals, NaN or Inf
output, and (for effects) frequency and phase response, with graphs and a
PDF report. TestRigCli runs the same tests from Terminal.

## Changes since 0.1.0

- **Settings tab.** The report now records the plug-in's settings as the
  tests ran them: every parameter with its value and default, changed ones
  in bold (including settings a host can't automate, such as a patch). The
  Summary lists the changes in one line, the text report and PDF have a
  settings section/page, and exports include `settings.csv`.
- **Aliasing measures much deeper.** A 7-term Blackman-Harris window and a
  double-precision FFT take the measurement's own floor from about -92 dBc
  to about -177 dBc, so clean plug-ins are no longer reported at -92 dBc.
  Spurs within 6 dB of the floor are reported as "below the measurement
  floor" rather than as a number. Pass/warn/fail limits are unchanged.
- **No more denormal false alarms on tiny tails.** A tail that never reaches
  exact zero only warns when it is genuinely in the denormal range (below
  about -758 dBFS) or still above -140 dBFS; a tail like -466 dBFS, a normal
  float far below audibility, is now an information line.

## Install

Double-click `TestRig-0.1.1.pkg`. It installs `/Applications/TestRig.app`
and, unless you untick it, `/usr/local/bin/TestRigCli`. It is signed with a
Developer ID and notarised by Apple.

Requires macOS 11 or later. Universal: runs natively on Apple silicon and Intel.

## Uninstall

```bash
sudo rm -rf /Applications/TestRig.app /usr/local/bin/TestRigCli
```

## Checksum

SHA-256 of `TestRig-0.1.1.pkg`:

```
5fbd354165f34396d86a2385654959f463bb940b5242b83dbbb9edb251ee5de7
```
