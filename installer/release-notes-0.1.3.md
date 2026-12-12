# TestRig 0.1.3

TestRig is a test bench for audio plug-ins. It loads a VST3 or Audio Unit
instrument or effect and checks it for aliasing, denormals, NaN or Inf
output, and (for effects) frequency and phase response, with graphs and a
PDF report. TestRigCli runs the same tests from Terminal.

## Changes since 0.1.2

- **Windows installer.** Windows now ships as a signed setup installer,
  `TestRig-0.1.3-windows-setup.exe`, replacing the zip. It installs TestRig
  with a Start menu shortcut and an optional desktop icon, and it
  uninstalls from Settings > Apps.
- **TestRigCli** is no longer in the Windows release. The Mac pkg still
  offers it.

## Install

Double-click `TestRig-0.1.3.pkg`. It installs `/Applications/TestRig.app`
and, unless you untick it, `/usr/local/bin/TestRigCli`. It is signed with a
Developer ID and notarised by Apple.

Requires macOS 11 or later. Universal: runs natively on Apple silicon and Intel.

**Windows (x64):** `TestRig-0.1.3-windows-setup.exe`, built by GitHub
Actions from the same tag and attached a few minutes after the release
appears. Run it to install TestRig into Program Files with a Start menu
shortcut and, if you tick it, a desktop icon (VST3 plug-ins only;
uninstall from Settings > Apps). The Windows release is the app only:
TestRigCli is not included. The installer is
self-signed (publisher "AE Cobley"), not signed by an authority Windows
trusts, so SmartScreen warns: choose More info > Run anyway. Its SHA-256
is in `TestRig-0.1.3-windows-setup.exe.sha256` beside it.

## Uninstall

On the Mac:

```bash
sudo rm -rf /Applications/TestRig.app /usr/local/bin/TestRigCli
```

On Windows: Settings > Apps > Installed apps > TestRig > Uninstall.

## Checksum

SHA-256 of `TestRig-0.1.3.pkg`:

```
4103ebc1e856dddf67691c6ed0423e085bd3208476d249cd0d3e4ad9dc8cc6d7
```
