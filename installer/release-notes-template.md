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

**Windows (x64):** `TestRig-__VERSION__-windows-setup.exe`, built by GitHub
Actions from the same tag and attached a few minutes after the release
appears. Run it to install TestRig into Program Files with a Start menu
shortcut (VST3 plug-ins only; uninstall from Settings > Apps). The Windows
release is the app only: TestRigCli is not included. The installer is
self-signed (publisher "AE Cobley"), not signed by an authority Windows
trusts, so SmartScreen warns: choose More info > Run anyway. Its SHA-256
is in `TestRig-__VERSION__-windows-setup.exe.sha256` beside it.

**Windows without installing:** `TestRig-__VERSION__-windows-portable.zip`, for
PCs that won't run an installer (university networks, for one). Unzip it
anywhere and run `TestRig.exe` from the folder; nothing is installed, and
deleting the folder removes it. The same signed `TestRig.exe` as the
installer's; SHA-256 in `TestRig-__VERSION__-windows-portable.zip.sha256`.

## Uninstall

On the Mac:

```bash
sudo rm -rf /Applications/TestRig.app /usr/local/bin/TestRigCli
```

On Windows: Settings > Apps > Installed apps > TestRig > Uninstall.

## Checksum

SHA-256 of `TestRig-__VERSION__.pkg`:

```
__SHA256__
```
