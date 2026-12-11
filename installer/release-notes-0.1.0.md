# TestRig 0.1.0

TestRig is a test bench for audio plug-ins. It loads a VST3 or Audio Unit
instrument or effect and checks it for aliasing, denormals, NaN or Inf
output, and (for effects) frequency and phase response, with graphs and a
PDF report. TestRigCli runs the same tests from Terminal.

## Changes

- First release: aliasing, denormal, NaN/Inf and (for effects) frequency-response tests for VST3 and Audio Unit plug-ins, with graphs, a note picker, CSV export and PDF reports.
- Tests run with the plug-in's current settings and leave them as they were.

## Install

Double-click `TestRig-0.1.0.pkg`. It installs `/Applications/TestRig.app`
and, unless you untick it, `/usr/local/bin/TestRigCli`. It is signed with a
Developer ID and notarised by Apple.

Requires macOS 11 or later. Universal: runs natively on Apple silicon and Intel.

## Uninstall

```bash
sudo rm -rf /Applications/TestRig.app /usr/local/bin/TestRigCli
```

## Checksum

SHA-256 of `TestRig-0.1.0.pkg`:

```
24b9dacb016ccd0cf1136a4f885bfeaf6b6ed00e071222c92c0cddf1b6e31a94
```
