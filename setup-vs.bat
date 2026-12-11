@echo off
rem Configure TestRig for Visual Studio (x64) into build\, the Windows
rem counterpart of build.sh. Extra arguments go to CMake, e.g.
rem   setup-vs.bat -DJUCE_DIR=C:\src\JUCE
rem Then: cmake --build build --config Release   (or open build\TestRig.sln)
rem       ctest --test-dir build -C Release --output-on-failure
cmake -S "%~dp0." -B "%~dp0build" -A x64 %*
