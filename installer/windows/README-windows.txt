TestRig for Windows (x64)
=========================

TestRig is a test bench for VST3 audio plug-ins: it loads an instrument or
an effect and checks it for aliasing, denormals, NaN or Inf output and (for
effects) frequency and phase response, with graphs and a PDF report.
TestRigCli.exe runs the same tests from a command prompt.

Install
-------
Nothing to install. Unzip the folder anywhere (for example your Documents
folder) and run TestRig.exe.

If Windows has blocked the download, right-click the zip > Properties >
tick Unblock, then unzip it again.

Windows SmartScreen will warn the first time, because TestRig is not code
signed on Windows: choose "More info", then "Run anyway".

Needs 64-bit Windows 10 or 11. No Visual C++ Redistributable is needed.

Plug-ins
--------
Windows TestRig hosts VST3 plug-ins only (Audio Units are macOS-only).
Scan finds them in the standard folders:

    C:\Program Files\Common Files\VST3
    %LOCALAPPDATA%\Programs\Common\VST3

Add... loads a .vst3 from anywhere else, such as a plug-in's build folder.

Command line
------------
    TestRigCli.exe "C:\Program Files\Common Files\VST3\Some Synth.vst3" --csv reports

Run TestRigCli.exe with no arguments for the options. It exits 0 when the
plug-in passes, 1 when it fails and 2 when it couldn't run the tests.

Denormal timings
----------------
The denormal test's CPU figures are measured on this PC's processor and are
named in the report. x86-64 processors are slow at denormal arithmetic, so
the figures here show a cost that Apple Silicon Macs largely hide.
