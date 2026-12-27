#pragma once

#include <juce_core/juce_core.h>

//==============================================================================
/** The computer a test ran on, for the report: which OS, and what type of
    machine. Never its name, serial number or user: reports get passed on. */
struct MachineInfo
{
    juce::String os;         // "macOS 26.2" / "Windows 11 24H2 (build 26100.2033)"
    juce::String machine;    // "MacBook Pro (14-inch, Nov 2024), Mac16,1" / "LENOVO ThinkPad T14 Gen 3"; empty if unknown
    juce::String processor;  // "Apple M4, 10 cores"
    juce::String memory;     // "24 GB memory"
    juce::String process;    // how TestRig ran: "arm64", "x86-64 (translated by Rosetta)"

    static MachineInfo current();

    bool isEmpty() const { return os.isEmpty(); }

    /** "macOS 26.2; MacBook Pro (14-inch, Nov 2024), Mac16,1; Apple M4, 10 cores; 24 GB memory; TestRig running as arm64" */
    juce::String describe() const;

    /** A PC's maker and model from what its BIOS says, without the
        placeholders a self-built PC's leaves in. Empty if there's nothing useful. */
    static juce::String pcModel (const juce::String& manufacturer, const juce::String& product, const juce::String& version);
};
