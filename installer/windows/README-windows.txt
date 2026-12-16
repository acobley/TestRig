TestRig for Windows (x64)
=========================

TestRig is a test bench for VST3 audio plug-ins: it loads an instrument or
an effect and checks it for aliasing, denormals, NaN or Inf output and (for
effects) frequency and phase response, with graphs and a PDF report.

Install
-------
Run TestRig-<version>-windows-setup.exe. It installs TestRig into
C:\Program Files\TestRig, adds TestRig to the Start menu (and, if you tick
it, the desktop), and needs administrator rights. Installing a newer
version replaces the old one.

Windows SmartScreen will warn the first time: TestRig is signed with a
self-signed certificate (publisher "AE Cobley"), which proves the files
haven't changed since they were built but isn't from an authority Windows
trusts. Choose "More info", then "Run anyway".

Needs 64-bit Windows 10 or 11. No Visual C++ Redistributable is needed.

Without installing
------------------
Where installers aren't allowed (a university or work PC, for one), use
TestRig-<version>-windows-portable.zip instead. Unzip it anywhere you can
write, such as Documents or a USB stick, and run TestRig.exe from the
folder. Nothing is installed and no administrator rights are needed; to
remove it, delete the folder. Settings are kept in your user profile
(%APPDATA%\TestRig), the same as the installed version.

Uninstall
---------
Settings > Apps > Installed apps > TestRig > Uninstall (or Control Panel >
Programs and Features). Your saved settings, such as extra scan folders,
are left in place.

Plug-ins
--------
Windows TestRig hosts VST3 plug-ins only (Audio Units are macOS-only).
Scan finds them in the standard folders:

    C:\Program Files\Common Files\VST3
    %LOCALAPPDATA%\Programs\Common\VST3

Folders... adds more folders to scan (and suggests Cubase's and
Cakewalk's own plug-in folders when they're installed): Cubase keeps its
bundled plug-ins in C:\Program Files\Steinberg\Cubase <n>\VST3, not in
Common Files. Add... loads a .vst3 from anywhere else, such as a plug-in's
build folder.

The line under the list says how many instruments and effects were found
and whether any failed to scan; hover over it for the folders searched and
the failures. Effects are on the Effects tab, instruments on Instruments.

VST3 ONLY: VST2 plug-ins (.dll) are not listed. Reaper's ReaPlugs and many
of Cakewalk's own plug-ins are VST2 (or DirectX), so they won't appear.

Command line
------------
TestRigCli, the command-line version of the tests, is not part of the
Windows release: it is built and tested with TestRig, but only the app is
installed. Help > About TestRig shows the version and the commit it was
built from.

Denormal timings
----------------
The denormal test's CPU figures are measured on this PC's processor and are
named in the report. x86-64 processors are slow at denormal arithmetic, so
the figures here show a cost that Apple Silicon Macs largely hide.
