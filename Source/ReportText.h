#pragma once

#include "TestTypes.h"

/** The report as plain text: what TestRigCli prints, and the summary.txt
    that the app's Export Report writes next to the graphs. */
namespace ReportText
{
    juce::String make (const TestReport&);

    /** One CSV row per swept note and sample rate. */
    juce::String aliasCsv (const TestReport&);

    /** One CSV row per NaN/Inf case. */
    juce::String nanCsv (const TestReport&);

    /** Effects: one CSV row per sample rate and frequency, gain and phase per channel. */
    juce::String responseCsv (const TestReport&);

    /** One CSV row per sample rate: THD, THD+N and H2..H10 in dB re the fundamental. */
    juce::String distortionCsv (const TestReport&);

    /** The distortion test's spectrum, dB re the fundamental, per bin 20 Hz..20 kHz (or Nyquist). */
    juce::String distortionSpectrumCsv (const TestReport&);

    /** The plug-in's settings as tested: the changed parameters, then a count of the rest. */
    juce::String settingsText (const PluginSettings&);

    /** One CSV row per parameter as tested. */
    juce::String settingsCsv (const TestReport&);

    /** An instrument tested through its audio input: which input, the reach check, any settings TestRig changed. Empty otherwise. */
    juce::String extInputText (const TestReport&);
}
