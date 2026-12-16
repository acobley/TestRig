# TestRig 0.1.5

TestRig is a test bench for audio plug-ins. It loads a VST3 or Audio Unit
instrument or effect and checks it for aliasing, denormals, NaN or Inf
output, and (for effects) frequency and phase response, with graphs and a
PDF report. TestRigCli runs the same tests from Terminal.

## Changes since 0.1.4

- **Parameter noise test.** A new, opt-in test listens for clicks and
  zipper noise as each parameter moves. It isn't part of Run Tests: the
  Parameter Noise button (with a box to filter parameters by name) runs it
  on its own. Notes are held (an effect gets tones) while each parameter
  settles, sweeps slowly and fast, and jumps, and each change is compared
  with the same notes rendered with nothing moving. It reports PASS, WARN
  or FAIL for each parameter. The Param noise tab graphs the result, shows
  the output around the worst moment, and plays or saves it as a WAV. It is
  also in the export, PDF and CSV. TestRigCli: `--param-sweep`.
- **No more crash with plug-ins that have several outputs.** TestRig used to
  turn off a plug-in's extra output buses, and some plug-ins write to every
  output regardless. KORG's M1 (8 stereo outputs) crashed TestRig. Extra
  outputs are now left on. Only the main output is tested, as before.
- **A plug-in crash is named.** If a plug-in crashes TestRig while it is
  loading or being tested, the next launch says which plug-in it was and
  which test was running. TestRigCli prints the same on stderr. macOS still
  writes its own crash report.
- **KORG plug-ins register in a TestRig you build yourself.** KORG's M1 and
  MS-20 check the signature of the app they run in. A local build is now
  signed (ad hoc), so they no longer open in demo mode. The installed
  release was signed already and wasn't affected.
- **Windows: a portable zip.** Beside the installer, each release now has
  `TestRig-0.1.5-windows-portable.zip` with `TestRig.exe` in it, to run
  without installing on PCs that block installers.

## Install

Double-click `TestRig-0.1.5.pkg`. It installs `/Applications/TestRig.app`
and, unless you untick it, `/usr/local/bin/TestRigCli`. It is signed with a
Developer ID and notarised by Apple.

Requires macOS 11 or later. Universal: runs natively on Apple silicon and Intel.

**Windows (x64):** `TestRig-0.1.5-windows-setup.exe`, built by GitHub
Actions from the same tag and attached a few minutes after the release
appears. Run it to install TestRig into Program Files with a Start menu
shortcut (VST3 plug-ins only; uninstall from Settings > Apps). The Windows
release is the app only: TestRigCli is not included. The installer is
self-signed (publisher "AE Cobley"), not signed by an authority Windows
trusts, so SmartScreen warns: choose More info > Run anyway. Its SHA-256
is in `TestRig-0.1.5-windows-setup.exe.sha256` beside it.

**Windows without installing:** `TestRig-0.1.5-windows-portable.zip`, for
PCs that won't run an installer (university networks, for one). Unzip it
anywhere and run `TestRig.exe` from the folder; nothing is installed, and
deleting the folder removes it. The same signed `TestRig.exe` as the
installer's; SHA-256 in `TestRig-0.1.5-windows-portable.zip.sha256`.

## Uninstall

On the Mac:

```bash
sudo rm -rf /Applications/TestRig.app /usr/local/bin/TestRigCli
```

On Windows: Settings > Apps > Installed apps > TestRig > Uninstall.

## Checksum

SHA-256 of `TestRig-0.1.5.pkg`:

```
fd4930a0184726094481f0300c9cbe97438d65a2c14d51cd59f89347d44ae00d
```
