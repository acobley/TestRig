#pragma once

#include <juce_core/juce_core.h>

//==============================================================================
/** What this build is: shown by Help > About TestRig and TestRigCli --version.
    The commit comes from cmake/git-version.cmake, stamped on every build. */
namespace BuildInfo
{
    juce::String version();     // APP_VERSION from CMakeLists.txt
    juce::String build();       // "commit 1a2b3c4 on main + local changes", or "not built from git"
    juce::String compiled();    // when this build's version information was compiled
    juce::String architecture();  // what this process runs as: "arm64", "x86-64"
    juce::String platform();    // "macOS 26.2, arm64" / "Windows 11, x86-64"
    juce::String juce();        // "JUCE v8.0.10"
    juce::String formats();     // the plug-in formats this build hosts
    juce::String authors();

    /** One line: "TestRig 0.1.1 (commit 1a2b3c4 on main), compiled ..., macOS 26.2, arm64, JUCE v8.0.10" */
    juce::String oneLine();
}
