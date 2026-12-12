# TestRig 0.1.2

TestRig is a test bench for audio plug-ins. It loads a VST3 or Audio Unit
instrument or effect and checks it for aliasing, denormals, NaN or Inf
output, and (for effects) frequency and phase response, with graphs and a
PDF report. TestRigCli runs the same tests from Terminal.

## Changes since 0.1.1

- **Windows build.** TestRig and TestRigCli now build for 64-bit Windows 10
  and 11 (VST3 plug-ins only), as a zip attached to this release. The scan
  line under the plug-in list says how many instruments and effects were
  found and which failed, **Folders...** adds extra folders to scan (it
  suggests Cubase's and Cakewalk's own plug-in folders when they're
  installed), and `TestRigCli --list [--path <folder>]` shows what a scan
  finds. The window opens with its title bar on screen on small or scaled
  displays.
- **Help > About TestRig** shows the version, the commit it was built from
  and the build details; `TestRigCli --version` prints the same.
- **Installer** is signed and notarised by default; an unsigned build is
  written to a separate `-unsigned.pkg` file, so it can't be mistaken for
  the release.

## Install

Double-click `TestRig-0.1.2.pkg`. It installs `/Applications/TestRig.app`
and, unless you untick it, `/usr/local/bin/TestRigCli`. It is signed with a
Developer ID and notarised by Apple.

Requires macOS 11 or later. Universal: runs natively on Apple silicon and Intel.

**Windows (x64):** `TestRig-0.1.2-windows-x64.zip`, built by GitHub
Actions from the same tag and attached a few minutes after the release
appears. Unzip anywhere and run `TestRig.exe` (VST3 plug-ins only). It is
self-signed (publisher "AE Cobley"), not signed by an authority Windows
trusts, so SmartScreen warns: choose More info > Run anyway. Its SHA-256
is in `TestRig-0.1.2-windows-x64.zip.sha256` beside it.

## Uninstall

```bash
sudo rm -rf /Applications/TestRig.app /usr/local/bin/TestRigCli
```

## Checksum

SHA-256 of `TestRig-0.1.2.pkg`:

```
e245b433cab1d7b14a982a9cbbd6cdc8e7755ce59ceff75a57566d4e1025c8b6
```
