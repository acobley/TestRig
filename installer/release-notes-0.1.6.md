# TestRig 0.1.6

TestRig is a test bench for audio plug-ins. It loads a VST3 or Audio Unit
instrument or effect and checks it for aliasing, denormals, NaN or Inf
output, and (for effects) frequency and phase response, with graphs and a
PDF report. TestRigCli runs the same tests from Terminal.

## Changes since 0.1.5

- **Reports say what they were run on.** The Summary tab, the text report,
  `summary.txt` and the PDF have a new "Tested on" line: the OS and its
  version, the type of machine (a Mac's model; a PC's maker and model, or
  its motherboard if it's self-built), the processor and cores, the memory,
  and whether TestRig ran as arm64 or x86-64 (or under Rosetta). It leaves
  out the computer's name, serial number and user name.
- **TestRigCli `--csv` writes the text report too**, as `summary.txt` beside
  the CSV files, so they come with the details of the run. The CSV files
  themselves haven't changed.

## Install

Double-click `TestRig-0.1.6.pkg`. It installs `/Applications/TestRig.app`
and, unless you untick it, `/usr/local/bin/TestRigCli`. It is signed with a
Developer ID and notarised by Apple.

Requires macOS 11 or later. Universal: runs natively on Apple silicon and Intel.

**Windows (x64):** `TestRig-0.1.6-windows-setup.exe`, built by GitHub
Actions from the same tag and attached a few minutes after the release
appears. Run it to install TestRig into Program Files with a Start menu
shortcut (VST3 plug-ins only; uninstall from Settings > Apps). The Windows
release is the app only: TestRigCli is not included. The installer is
self-signed (publisher "AE Cobley"), not signed by an authority Windows
trusts, so SmartScreen warns: choose More info > Run anyway. Its SHA-256
is in `TestRig-0.1.6-windows-setup.exe.sha256` beside it.

**Windows without installing:** `TestRig-0.1.6-windows-portable.zip`, for
PCs that won't run an installer (university networks, for one). Unzip it
anywhere and run `TestRig.exe` from the folder; nothing is installed, and
deleting the folder removes it. The same signed `TestRig.exe` as the
installer's; SHA-256 in `TestRig-0.1.6-windows-portable.zip.sha256`.

## Uninstall

On the Mac:

```bash
sudo rm -rf /Applications/TestRig.app /usr/local/bin/TestRigCli
```

On Windows: Settings > Apps > Installed apps > TestRig > Uninstall.

## Checksum

SHA-256 of `TestRig-0.1.6.pkg`:

```
76accc82110c1b310de033d1f7be4315caf7708cf037654b72100435eedbb7ff
```
