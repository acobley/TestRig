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
}
