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

    /** One results tab as plain text, for copying: the section's verdict and
        summary, its findings, then its numbers (more than make() gives). */
    juce::String aliasingText (const TestReport&);
    juce::String denormalText (const TestReport&);
    juce::String nanText (const TestReport&);
    juce::String responseText (const TestReport&);
    juce::String distortionText (const TestReport&);

    /** Parameter noise: the verdict, then one line per parameter, worst first. */
    juce::String paramNoiseText (const TestReport&);

    /** Parameter noise: one CSV row per parameter moved. */
    juce::String paramNoiseCsv (const TestReport&);

    /** Parameter noise: a WAV (24-bit, the test's rate) of the half second
        round each parameter's worst moment, named "<prefix><verdict> <name>.wav", in
        `folder` (made if needed). Only the WARN and FAIL ones unless `all`.
        Returns how many were written. */
    int writeParamNoiseClips (const TestReport&, const juce::File& folder, bool all, const juce::String& prefix = {});

    /** One parameter's clip as a WAV file. */
    bool writeClip (const ParamNoiseCase&, double sampleRate, const juce::File&);

    /** Parameters as a tab-separated table (pastes into a spreadsheet), with a heading row. */
    juce::String paramTable (const std::vector<const ParamSetting*>&);

    /** Copy Full Report: make(), then every tab's text and every parameter. */
    juce::String full (const TestReport&);

    /** An instrument tested through its audio input: which input, the reach check, any settings TestRig changed. Empty otherwise. */
    juce::String extInputText (const TestReport&);
}
