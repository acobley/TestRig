# TestRig 0.1.7

TestRig is a test bench for audio plug-ins. It loads a VST3 or Audio Unit
instrument or effect and checks it for aliasing, denormals, NaN or Inf
output, and (for effects) frequency and phase response, with graphs and a
PDF report. TestRigCli runs the same tests from Terminal.

## Changes since 0.1.6

- **Saved files say which test was run.** Save PDF..., Export... and
  Save clip... put the test's name in the file name, such as
  `MS-20 - Ext In - 2026-12-27 1600.pdf`:
  - `Full test`: every standard test
  - `Aliasing`, or `Aliasing + Distortion`: only the tests that ran
  - `Param test`: the Parameter Noise sweep
  - `Ext In`: an instrument tested through its audio input (`Ext In
    Aliasing` if only that test ran)
- **Exported files are renamed to match.** The export folder has the same
  name as its PDF (which was `report.pdf`), and the other files in it start
  with the test's name: `summary.txt` is now `Full test - summary.txt`, for
  example. TestRigCli's `--csv` files keep their names.

## Install

Double-click `TestRig-0.1.7.pkg`. It installs `/Applications/TestRig.app`
and, unless you untick it, `/usr/local/bin/TestRigCli`. It is signed with a
Developer ID and notarised by Apple.

Requires macOS 11 or later. Universal: runs natively on Apple silicon and Intel.

**Windows (x64):** `TestRig-0.1.7-windows-setup.exe`, built by GitHub
Actions from the same tag and attached a few minutes after the release
appears. Run it to install TestRig into Program Files with a Start menu
shortcut (VST3 plug-ins only; uninstall from Settings > Apps). The Windows
release is the app only: TestRigCli is not included. The installer is
self-signed (publisher "AE Cobley"), not signed by an authority Windows
trusts, so SmartScreen warns: choose More info > Run anyway. Its SHA-256
is in `TestRig-0.1.7-windows-setup.exe.sha256` beside it.

**Windows without installing:** `TestRig-0.1.7-windows-portable.zip`, for
PCs that won't run an installer (university networks, for one). Unzip it
anywhere and run `TestRig.exe` from the folder; nothing is installed, and
deleting the folder removes it. The same signed `TestRig.exe` as the
installer's; SHA-256 in `TestRig-0.1.7-windows-portable.zip.sha256`.

## Uninstall

On the Mac:

```bash
sudo rm -rf /Applications/TestRig.app /usr/local/bin/TestRigCli
```

On Windows: Settings > Apps > Installed apps > TestRig > Uninstall.

## Checksum

SHA-256 of `TestRig-0.1.7.pkg`:

```
5e4368046f21752b6bd5087b0614325812eb488079965551e1d9f44b7d92d2cd
```
