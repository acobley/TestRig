# TestRig __VERSION__

TestRig is a test bench for audio plug-ins. It loads a VST3 or Audio Unit
instrument or effect and checks it for aliasing, denormals, NaN or Inf
output, and (for effects) frequency and phase response, with graphs and a
PDF report. TestRigCli runs the same tests from Terminal.

## Changes

- ...

## Install

Double-click `TestRig-__VERSION__.pkg`. It installs `/Applications/TestRig.app`
and, unless you untick it, `/usr/local/bin/TestRigCli`. It is signed with a
Developer ID and notarised by Apple.

Requires macOS 11 or later. Universal: runs natively on Apple silicon and Intel.

**Windows (x64):** `TestRig-__VERSION__-windows-x64.zip`, built by GitHub
Actions from the same tag and attached a few minutes after the release
appears. Unzip anywhere and run `TestRig.exe` (VST3 plug-ins only). It is
self-signed (publisher "AE Cobley"), not signed by an authority Windows
trusts, so SmartScreen warns: choose More info > Run anyway. Its SHA-256
is in `TestRig-__VERSION__-windows-x64.zip.sha256` beside it.

## Uninstall

```bash
sudo rm -rf /Applications/TestRig.app /usr/local/bin/TestRigCli
```

## Checksum

SHA-256 of `TestRig-__VERSION__.pkg`:

```
__SHA256__
```
